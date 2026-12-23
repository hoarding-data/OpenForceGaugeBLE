// SPDX-License-Identifier: Apache-2.0
#include <Arduino.h>
#include <OpenForceGaugeBLE.h>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "CalibrationStorage.h"
#include "GaugeConfig.h"
#include "Hx711Acquisition.h"

using namespace openforcegauge;

namespace {
ProgressorBleServer gauge;
Hx711Acquisition acquisition;
CalibrationStorage storage;
bool calibrationSavePending = false;
char serialLine[96];
size_t serialLength = 0;

const char* errorProvider(void*) { return acquisition.error(); }

void saveCalibrationNow() {
  Serial.println(storage.save(acquisition.calibration())
                     ? "Remote calibration saved"
                     : "Remote calibration save failed");
}

class GaugeCommands final : public CommandHandler {
 public:
  void onTare() override {
    acquisition.beginTare();
    Serial.println("Remote tare started; send Start again after tare completes");
  }
  void onStart() override { Serial.println("Remote start received"); }
  void onStop() override { Serial.println("Remote stop received"); }
  void onAddCalibrationPoint(float massKg) override {
    if (acquisition.beginCalibration(massKg)) {
      Serial.printf("Remote calibration capture started for %.6f kg\n", massKg);
    }
  }
  void onSaveCalibration() override {
    if (acquisition.collecting()) {
      calibrationSavePending = true;
      return;
    }
    saveCalibrationNow();
  }
  void onClearErrors() override {
    // Sensor faults clear only after a valid conversion. This command does not
    // erase calibration or hide an active hardware failure.
    Serial.println("Clear-errors received; active sensor faults remain truthful");
  }
  void onShutdown() override {
    Serial.println("Shutdown command received; no power latch is configured");
  }
};

GaugeCommands commands;

void printHelp() {
  Serial.println("Commands:");
  Serial.println("  tare                 capture an unloaded temporary zero (20 samples)");
  Serial.println("  calibrate <mass_kg>  capture the currently applied known load");
  Serial.println("  save                 persist the validated two-point calibration");
  Serial.println("  reset-calibration    erase persistent and in-memory calibration");
  Serial.println("  status               show raw/calibration/rate/BLE diagnostics");
  Serial.println("  help");
}

void printStatus() {
  const ServerStats stats = gauge.stats();
  Serial.printf("raw=%ld sensor=%s calibration=%s collecting=%s slope=%.6f "
                "counts/N zero=%ld expected_rate=%u SPS\n",
                static_cast<long>(acquisition.lastRaw()),
                acquisition.healthy() ? "ready" : "fault/warmup",
                acquisition.calibration().valid() ? "valid" : "INVALID",
                acquisition.collecting() ? "yes" : "no",
                acquisition.calibration().countsPerNewton(),
                static_cast<long>(acquisition.calibration().activeZero()),
                gaugeconfig::kExpectedSamplesPerSecond);
  Serial.printf("ble connected=%d subscribed=%d streaming=%d accepted=%llu "
                "emitted=%llu dropped=%llu rejected=%llu notify_fail=%lu qmax=%u "
                "interval=%.2fms latency=%u mtu=%u error=\"%s\"\n",
                gauge.connected(), gauge.subscribed(), gauge.streaming(),
                stats.acceptedSamples, stats.emittedSamples,
                stats.droppedSamples, stats.rejectedSamples,
                static_cast<unsigned long>(stats.notificationFailures),
                stats.sampleQueueHighWater,
                static_cast<double>(stats.connectionIntervalUnits) * 1.25,
                stats.connectionLatency, stats.attMtu, acquisition.error());
}

void processSerialLine(char* line) {
  while (*line != '\0' && isspace(static_cast<unsigned char>(*line))) ++line;
  char* end = line + strlen(line);
  while (end > line && isspace(static_cast<unsigned char>(end[-1]))) --end;
  *end = '\0';

  if (strcmp(line, "tare") == 0) {
    acquisition.beginTare();
    Serial.println("Collecting unloaded point...");
  } else if (strncmp(line, "calibrate ", 10) == 0) {
    char* parseEnd = nullptr;
    const float massKg = strtof(line + 10, &parseEnd);
    if (parseEnd == line + 10 || *parseEnd != '\0' ||
        !acquisition.beginCalibration(massKg)) {
      Serial.println("Invalid mass; usage: calibrate <positive_mass_kg>");
    } else {
      Serial.printf("Collecting loaded point for %.6f kg...\n", massKg);
    }
  } else if (strcmp(line, "save") == 0) {
    Serial.println(storage.save(acquisition.calibration())
                       ? "Calibration saved"
                       : "Save failed: calibration is invalid or NVS failed");
  } else if (strcmp(line, "reset-calibration") == 0) {
    acquisition.calibration().reset();
    const bool removed = storage.clear();
    Serial.printf("Calibration reset (stored record %s)\n",
                  removed ? "removed" : "was absent or could not be removed");
  } else if (strcmp(line, "status") == 0) {
    printStatus();
  } else if (strcmp(line, "help") == 0 || line[0] == '\0') {
    printHelp();
  } else {
    Serial.println("Unknown command; enter help");
  }
}

void pollSerial() {
  while (Serial.available() > 0) {
    const char input = static_cast<char>(Serial.read());
    if (input == '\n' || input == '\r') {
      if (serialLength != 0) {
        serialLine[serialLength] = '\0';
        processSerialLine(serialLine);
        serialLength = 0;
      }
    } else if (serialLength + 1 < sizeof(serialLine)) {
      serialLine[serialLength++] = input;
    } else {
      serialLength = 0;
      Serial.println("Serial command too long; discarded");
    }
  }
}

void printRatePeriodically() {
  static uint32_t previousMs = 0;
  static uint32_t previousSamples = 0;
  const uint32_t now = millis();
  if (now - previousMs < 5000) return;
  const uint32_t samples = acquisition.measuredSamples();
  const float rate = previousMs == 0
                         ? 0.0f
                         : (samples - previousSamples) * 1000.0f /
                               static_cast<float>(now - previousMs);
  Serial.printf("HX711 measured rate=%.2f SPS samples=%lu (RATE pin determines "
                "10/80 SPS hardware mode)\n",
                rate, static_cast<unsigned long>(samples));
  previousMs = now;
  previousSamples = samples;
}
}  // namespace

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("OpenForceGaugeBLE HX711 reference firmware");
  Serial.println("EXPERIMENTAL INSTRUMENT: keep people out of the load path");

  acquisition.begin(gaugeconfig::kHx711DataPin, gaugeconfig::kHx711ClockPin);
  Serial.println(storage.load(&acquisition.calibration())
                     ? "Validated calibration restored from NVS"
                     : "No valid calibration in NVS; force output is disabled");

  DeviceInfo info;
  info.firmwareVersion = "OpenForceGaugeBLE/0.2.0-hx711";
  info.deviceId = ESP.getEfuseMac();
  info.errorText = errorProvider;
  if (!gauge.begin(gaugeconfig::kAdvertisedName, info, &commands)) {
    Serial.println("BLE initialization failed");
    while (true) delay(1000);
  }
  printHelp();
}

void loop() {
  gauge.poll();
  pollSerial();

  ForceSample sample{};
  const bool haveSample = acquisition.poll(&sample);
  if (calibrationSavePending && !acquisition.collecting()) {
    calibrationSavePending = false;
    saveCalibrationNow();
  }
  const bool ready = acquisition.healthy() &&
                     acquisition.calibration().valid() &&
                     !acquisition.collecting();
  gauge.setBackendReady(ready);
  if (haveSample && gauge.streaming()) {
    gauge.submitSample(sample);
  }
  printRatePeriodically();
  delay(1);
}
