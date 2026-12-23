// SPDX-License-Identifier: Apache-2.0
/*
  OpenForceGaugeBLE real-PoC sketch

  Target: ESP32-C3 + HX711 + four-wire strain-gauge load cell
  Arduino libraries:
    - OpenForceGaugeBLE 0.2.0
    - NimBLE-Arduino 2.6.0
    - HX711 by bogde 0.7.5

  This is an experimental measuring instrument, not PPE, a climbing anchor,
  fall-arrest equipment, or a certified scale. Test with safe known weights on
  a bench. Keep people and valuable equipment out of the load path.
*/

#include <Arduino.h>
#include <HX711.h>
#include <OpenForceGaugeBLE.h>
#include <Preferences.h>
#include <ctype.h>
#include <esp_timer.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

using namespace openforcegauge;

// -------------------------- User configuration --------------------------
constexpr uint8_t HX711_DOUT_PIN = 4;
constexpr uint8_t HX711_SCK_PIN = 5;
constexpr uint16_t EXPECTED_HX711_SPS = 80;  // Documentation/diagnostics only.
constexpr uint8_t CALIBRATION_SAMPLE_COUNT = 20;
constexpr uint32_t HX711_TIMEOUT_MS = 1000;
constexpr int32_t HX711_SATURATION_MARGIN = 256;
constexpr char BLE_NAME[] = "Progressor_DIY_PoC";
constexpr char FIRMWARE_VERSION[] =
    "OpenForceGaugeBLE/0.2.0-poc";
// -----------------------------------------------------------------------

namespace {
constexpr char NVS_NAMESPACE[] = "ofg-cal";
constexpr char NVS_RECORD_KEY[] = "record";

enum class CollectionMode : uint8_t { None, Tare, CalibrationLoad };

ProgressorBleServer bleGauge;
HX711 hx711;
CalibrationModel calibration;
CollectionMode collectionMode = CollectionMode::None;

float calibrationMassKg = 0.0f;
int64_t collectionSum = 0;
uint8_t collectionCount = 0;
int32_t pendingUnloadedCounts = 0;
bool pendingUnloadedValid = false;

int32_t lastRawCounts = 0;
uint64_t lastReadyUs = 0;
uint32_t acquiredConversions = 0;
bool sensorHealthy = false;
bool rawLogging = false;
bool calibrationSavePending = false;
char currentError[128] = "Starting";

char serialLine[96];
size_t serialLength = 0;

void setError(const char* text) {
  snprintf(currentError, sizeof(currentError), "%s", text == nullptr ? "" : text);
}

const char* errorProvider(void*) { return currentError; }

bool loadCalibration() {
  Preferences preferences;
  if (!preferences.begin(NVS_NAMESPACE, true)) return false;
  CalibrationRecord record{};
  const size_t storedLength = preferences.getBytesLength(NVS_RECORD_KEY);
  const size_t read = storedLength == sizeof(record)
                          ? preferences.getBytes(NVS_RECORD_KEY, &record,
                                                 sizeof(record))
                          : 0;
  preferences.end();
  return read == sizeof(record) && calibration.restore(record);
}

bool saveCalibration() {
  if (!calibration.valid()) return false;
  Preferences preferences;
  if (!preferences.begin(NVS_NAMESPACE, false)) return false;
  const CalibrationRecord record = calibration.record();
  const size_t written =
      preferences.putBytes(NVS_RECORD_KEY, &record, sizeof(record));
  preferences.end();
  return written == sizeof(record);
}

void saveCalibrationNow() {
  Serial.println(saveCalibration() ? "BLE calibration saved to NVS"
                                   : "BLE calibration save failed");
}

bool eraseCalibration() {
  Preferences preferences;
  if (!preferences.begin(NVS_NAMESPACE, false)) return false;
  const bool removed = preferences.remove(NVS_RECORD_KEY);
  preferences.end();
  calibration.reset();
  pendingUnloadedValid = false;
  return removed;
}

void startTare() {
  collectionMode = CollectionMode::Tare;
  collectionSum = 0;
  collectionCount = 0;
  setError("Tare in progress; send Start again after completion");
  Serial.println("Collecting 20 unloaded conversions for tare...");
}

bool startCalibration(float knownMassKg) {
  if (!isfinite(knownMassKg) || knownMassKg <= 0.0f) return false;
  if (!calibration.valid() && !pendingUnloadedValid) {
    Serial.println("Run 'tare' unloaded before 'calibrate <mass_kg>'");
    return false;
  }
  calibrationMassKg = knownMassKg;
  collectionMode = CollectionMode::CalibrationLoad;
  collectionSum = 0;
  collectionCount = 0;
  setError("Loaded calibration point collection in progress");
  Serial.printf("Collecting 20 conversions with %.6f kg applied...\n",
                knownMassKg);
  return true;
}

void consumeCollection(int32_t raw) {
  collectionSum += raw;
  ++collectionCount;
  if (collectionCount < CALIBRATION_SAMPLE_COUNT) return;

  const int32_t average = static_cast<int32_t>(
      collectionSum / static_cast<int64_t>(collectionCount));
  if (collectionMode == CollectionMode::Tare) {
    if (calibration.valid()) {
      calibration.tare(average);
      Serial.printf("Temporary tare complete: active zero=%ld counts\n",
                    static_cast<long>(average));
    } else {
      pendingUnloadedCounts = average;
      pendingUnloadedValid = true;
      Serial.printf("Unloaded point captured: %ld counts\n",
                    static_cast<long>(average));
      Serial.println("Apply a known load, then run: calibrate <mass_kg>");
    }
  } else if (collectionMode == CollectionMode::CalibrationLoad) {
    const int32_t unloaded = calibration.valid()
                                 ? calibration.activeZero()
                                 : pendingUnloadedCounts;
    if (calibration.configure(unloaded, average, calibrationMassKg)) {
      pendingUnloadedValid = false;
      Serial.printf("Calibration accepted: zero=%ld loaded=%ld "
                    "slope=%.6f counts/N\n",
                    static_cast<long>(unloaded), static_cast<long>(average),
                    calibration.countsPerNewton());
      Serial.println("Remove/reapply the load, inspect 'status', then run 'save'.");
    } else {
      setError("Calibration rejected: invalid mass or slope too small");
      Serial.println(currentError);
    }
  }

  collectionMode = CollectionMode::None;
  collectionSum = 0;
  collectionCount = 0;
}

bool pollHx711(ForceSample* sample) {
  const uint64_t nowUs = static_cast<uint64_t>(esp_timer_get_time());
  if (!hx711.is_ready()) {
    if (nowUs - lastReadyUs > HX711_TIMEOUT_MS * 1000ULL) {
      sensorHealthy = false;
      setError("HX711 data-ready timeout; no force is being published");
    }
    return false;
  }

  // Timestamp at data-ready observation, before clocking the conversion out.
  const int32_t raw = static_cast<int32_t>(hx711.read());
  lastReadyUs = nowUs;
  lastRawCounts = raw;
  ++acquiredConversions;

  if (raw <= (-0x800000 + HX711_SATURATION_MARGIN) ||
      raw >= (0x7FFFFF - HX711_SATURATION_MARGIN)) {
    sensorHealthy = false;
    setError("HX711 saturated; check wiring, excitation, and applied load");
    return false;
  }
  sensorHealthy = true;

  if (collectionMode != CollectionMode::None) {
    consumeCollection(raw);
    return false;
  }
  if (!calibration.valid()) {
    setError("Not calibrated; run tare, calibrate <mass_kg>, then save");
    return false;
  }

  const float forceN = calibration.newtons(raw);
  if (!isfinite(forceN)) {
    setError("Calibrated force is not finite");
    return false;
  }
  currentError[0] = '\0';
  if (sample != nullptr) {
    sample->newtons = forceN;
    sample->acquiredAtUs = nowUs;
  }
  return true;
}

class PocCommands final : public CommandHandler {
 public:
  void onTare() override { startTare(); }
  void onStart() override { Serial.println("BLE Start received"); }
  void onStop() override { Serial.println("BLE Stop received"); }
  void onAddCalibrationPoint(float massKg) override {
    startCalibration(massKg);
  }
  void onSaveCalibration() override {
    if (collectionMode != CollectionMode::None) {
      calibrationSavePending = true;
      return;
    }
    saveCalibrationNow();
  }
  void onClearErrors() override {
    Serial.println("Errors clear only when the underlying sensor fault recovers");
  }
  void onShutdown() override {
    Serial.println("Shutdown received; this PoC has no software power latch");
  }
};

PocCommands commandHandler;

void printHelp() {
  Serial.println("\nSerial commands:");
  Serial.println("  tare                 collect unloaded zero (20 conversions)");
  Serial.println("  calibrate <mass_kg>  collect the applied known load");
  Serial.println("  save                 persist a valid calibration to NVS");
  Serial.println("  reset-calibration    erase calibration and disable force output");
  Serial.println("  raw on|off           rate-limited raw-count logging");
  Serial.println("  status               sensor/calibration/BLE/drop diagnostics");
  Serial.println("  help");
}

void printStatus() {
  const ServerStats stats = bleGauge.stats();
  Serial.printf("raw=%ld sensor=%s calibrated=%s collecting=%u "
                "active_zero=%ld slope=%.6f counts/N error=\"%s\"\n",
                static_cast<long>(lastRawCounts),
                sensorHealthy ? "ready" : "fault/warmup",
                calibration.valid() ? "yes" : "NO",
                static_cast<unsigned>(collectionCount),
                static_cast<long>(calibration.activeZero()),
                calibration.countsPerNewton(), currentError);
  Serial.printf("BLE connected=%d subscribed=%d streaming=%d "
                "accepted=%llu emitted=%llu dropped=%llu rejected=%llu "
                "notify_fail=%lu queue_max=%u command_drops=%u "
                "interval=%.2fms latency=%u mtu=%u\n",
                bleGauge.connected(), bleGauge.subscribed(),
                bleGauge.streaming(), stats.acceptedSamples,
                stats.emittedSamples, stats.droppedSamples,
                stats.rejectedSamples,
                static_cast<unsigned long>(stats.notificationFailures),
                stats.sampleQueueHighWater, stats.commandQueueDrops,
                static_cast<double>(stats.connectionIntervalUnits) * 1.25,
                stats.connectionLatency, stats.attMtu);
}

void processSerialCommand(char* line) {
  while (*line != '\0' && isspace(static_cast<unsigned char>(*line))) ++line;
  char* end = line + strlen(line);
  while (end > line && isspace(static_cast<unsigned char>(end[-1]))) --end;
  *end = '\0';

  if (strcmp(line, "tare") == 0) {
    startTare();
  } else if (strncmp(line, "calibrate ", 10) == 0) {
    char* parseEnd = nullptr;
    const float massKg = strtof(line + 10, &parseEnd);
    if (parseEnd == line + 10 || *parseEnd != '\0' ||
        !startCalibration(massKg)) {
      Serial.println("Usage: calibrate <positive_mass_kg>");
    }
  } else if (strcmp(line, "save") == 0) {
    Serial.println(saveCalibration()
                       ? "Calibration saved to NVS"
                       : "Save failed: calibration is invalid or NVS failed");
  } else if (strcmp(line, "reset-calibration") == 0) {
    const bool removed = eraseCalibration();
    Serial.printf("Calibration reset; stored record %s\n",
                  removed ? "removed" : "was absent or NVS removal failed");
  } else if (strcmp(line, "raw on") == 0) {
    rawLogging = true;
    Serial.println("Raw logging enabled");
  } else if (strcmp(line, "raw off") == 0) {
    rawLogging = false;
    Serial.println("Raw logging disabled");
  } else if (strcmp(line, "status") == 0) {
    printStatus();
  } else if (strcmp(line, "help") == 0 || line[0] == '\0') {
    printHelp();
  } else {
    Serial.println("Unknown command; enter 'help'");
  }
}

void pollSerial() {
  while (Serial.available() > 0) {
    const char input = static_cast<char>(Serial.read());
    if (input == '\n' || input == '\r') {
      if (serialLength != 0) {
        serialLine[serialLength] = '\0';
        processSerialCommand(serialLine);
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

void printPeriodicDiagnostics() {
  static uint32_t previousRateMs = 0;
  static uint32_t previousConversions = 0;
  static uint32_t previousRawMs = 0;
  const uint32_t nowMs = millis();

  if (rawLogging && nowMs - previousRawMs >= 250) {
    previousRawMs = nowMs;
    const float forceN = calibration.newtons(lastRawCounts);
    Serial.printf("raw=%ld force_N=%.4f force_kgf=%.4f\n",
                  static_cast<long>(lastRawCounts), forceN,
                  forceN / kStandardGravity);
  }

  if (nowMs - previousRateMs >= 5000) {
    const float measuredSps = previousRateMs == 0
                                  ? 0.0f
                                  : (acquiredConversions - previousConversions) *
                                        1000.0f /
                                        static_cast<float>(nowMs - previousRateMs);
    Serial.printf("HX711 measured=%.2f SPS expected=%u SPS conversions=%lu\n",
                  measuredSps, EXPECTED_HX711_SPS,
                  static_cast<unsigned long>(acquiredConversions));
    previousRateMs = nowMs;
    previousConversions = acquiredConversions;
  }
}
}  // namespace

void setup() {
  Serial.begin(115200);
  delay(700);
  Serial.println("\nOpenForceGaugeBLE ESP32-C3/HX711 real-PoC firmware");
  Serial.printf("Pins: HX711 DOUT=GPIO%u SCK=GPIO%u; BLE name=%s\n",
                HX711_DOUT_PIN, HX711_SCK_PIN, BLE_NAME);
  Serial.println("Keep people out of the load path; use safe bench weights only.");

  hx711.begin(HX711_DOUT_PIN, HX711_SCK_PIN, 128);
  lastReadyUs = static_cast<uint64_t>(esp_timer_get_time());
  setError("Waiting for HX711 data-ready");

  Serial.println(loadCalibration()
                     ? "Validated calibration restored from NVS"
                     : "No valid NVS calibration; force streaming is disabled");

  DeviceInfo info;
  info.firmwareVersion = FIRMWARE_VERSION;
  info.deviceId = ESP.getEfuseMac();
  info.errorText = errorProvider;
  if (!bleGauge.begin(BLE_NAME, info, &commandHandler)) {
    Serial.println("FATAL: BLE initialization failed");
    while (true) delay(1000);
  }
  printHelp();
}

void loop() {
  bleGauge.poll();
  pollSerial();

  ForceSample sample{};
  const bool haveSample = pollHx711(&sample);
  if (calibrationSavePending && collectionMode == CollectionMode::None) {
    calibrationSavePending = false;
    saveCalibrationNow();
  }
  const bool backendReady = sensorHealthy && calibration.valid() &&
                            collectionMode == CollectionMode::None;
  bleGauge.setBackendReady(backendReady);
  if (haveSample && bleGauge.streaming()) {
    bleGauge.submitSample(sample);
  }

  printPeriodicDiagnostics();
  delay(1);
}
