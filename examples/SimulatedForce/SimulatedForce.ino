// SPDX-License-Identifier: Apache-2.0
#include <Arduino.h>
#include <OpenForceGaugeBLE.h>
#include <esp_timer.h>
#include <math.h>

using namespace openforcegauge;

namespace {
constexpr uint32_t kSamplePeriodUs = 12500;  // 80 samples/s.
constexpr float kAmplitudeN = 196.133f;      // 20 kgf peak.

ProgressorBleServer gauge;
uint64_t nextSampleUs = 0;
uint32_t sampleIndex = 0;
float tareOffsetN = 0.0f;

float simulatedForce(uint32_t index) {
  // Exactly repeatable 8-second raised-sine cycle (starts and ends at zero).
  const float phase = static_cast<float>(index % 640) / 640.0f;
  return kAmplitudeN * 0.5f * (1.0f - cosf(phase * 2.0f * PI));
}

class SimulationCommands final : public CommandHandler {
 public:
  void onTare() override {
    tareOffsetN = simulatedForce(sampleIndex);
    Serial.println("Tare applied; send Start again to begin a new epoch");
  }

  void onStart() override {
    sampleIndex = 0;
    nextSampleUs = static_cast<uint64_t>(esp_timer_get_time());
    Serial.println("Simulated measurement started");
  }

  void onStop() override { Serial.println("Simulated measurement stopped"); }
};

SimulationCommands commands;

void printStats() {
  static uint32_t lastPrintMs = 0;
  if (millis() - lastPrintMs < 5000) return;
  lastPrintMs = millis();
  const ServerStats stats = gauge.stats();
  Serial.printf("BLE connected=%d subscribed=%d streaming=%d accepted=%llu "
                "emitted=%llu dropped=%llu rejected=%llu notify_fail=%lu qmax=%u "
                "interval=%.2fms latency=%u mtu=%u\n",
                gauge.connected(), gauge.subscribed(), gauge.streaming(),
                stats.acceptedSamples, stats.emittedSamples,
                stats.droppedSamples, stats.rejectedSamples,
                static_cast<unsigned long>(stats.notificationFailures),
                stats.sampleQueueHighWater,
                static_cast<double>(stats.connectionIntervalUnits) * 1.25,
                stats.connectionLatency, stats.attMtu);
}
}  // namespace

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("OpenForceGaugeBLE deterministic simulation (NOT a real sensor)");

  DeviceInfo info;
  info.firmwareVersion = "OpenForceGaugeBLE/0.2.0-sim";
  info.deviceId = ESP.getEfuseMac();
  if (!gauge.begin("Progressor_DIY_Sim", info, &commands)) {
    Serial.println("BLE initialization failed");
    while (true) delay(1000);
  }
}

void loop() {
  gauge.poll();
  const uint64_t nowUs = static_cast<uint64_t>(esp_timer_get_time());
  if (gauge.streaming() && nowUs >= nextSampleUs) {
    const float forceN = simulatedForce(sampleIndex) - tareOffsetN;
    gauge.submitSample({forceN, nextSampleUs});
    ++sampleIndex;
    nextSampleUs += kSamplePeriodUs;
    // Never create a large synthetic backlog after a stalled loop.
    if (nowUs - nextSampleUs > kSamplePeriodUs * 4ULL) {
      nextSampleUs = nowUs + kSamplePeriodUs;
    }
  }
  printStats();
  delay(1);
}
