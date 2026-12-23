// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "ForceSample.h"

namespace openforcegauge {

constexpr const char* kProgressorServiceUuid =
    "7e4e1701-1ea6-40c9-9dcc-13d34ffead57";
constexpr const char* kProgressorDataUuid =
    "7e4e1702-1ea6-40c9-9dcc-13d34ffead57";
constexpr const char* kProgressorControlUuid =
    "7e4e1703-1ea6-40c9-9dcc-13d34ffead57";

using BatteryVoltageProvider = bool (*)(void* context, uint32_t* millivolts);
using ErrorTextProvider = const char* (*)(void* context);

struct DeviceInfo {
  const char* firmwareVersion;
  uint64_t deviceId;
  BatteryVoltageProvider batteryVoltage;
  ErrorTextProvider errorText;
  void* providerContext;

  DeviceInfo()
      : firmwareVersion("OpenForceGaugeBLE/0.2.0"),
        deviceId(0),
        batteryVoltage(nullptr),
        errorText(nullptr),
        providerContext(nullptr) {}
};

class CommandHandler {
 public:
  virtual ~CommandHandler() = default;
  virtual void onTare() {}
  virtual void onStart() {}
  virtual void onStop() {}
  virtual void onAddCalibrationPoint(float) {}
  virtual void onSaveCalibration() {}
  virtual void onClearErrors() {}
  virtual void onShutdown() {}
};

struct ServerStats {
  uint64_t acceptedSamples;
  uint64_t emittedSamples;
  uint64_t droppedSamples;
  uint64_t rejectedSamples;
  uint32_t notificationFailures;
  uint16_t sampleQueueHighWater;
  uint16_t commandQueueDrops;
  // NimBLE reports the connection interval in 1.25 ms units. These link
  // fields are zero while disconnected or before link details are available.
  uint16_t connectionIntervalUnits;
  uint16_t connectionLatency;
  uint16_t attMtu;
};

class ProgressorBleServer {
 public:
  ProgressorBleServer();
  ~ProgressorBleServer();

  ProgressorBleServer(const ProgressorBleServer&) = delete;
  ProgressorBleServer& operator=(const ProgressorBleServer&) = delete;

  bool begin(const char* advertisedName, const DeviceInfo& info,
             CommandHandler* handler = nullptr);
  void end();
  void poll();

  bool submitSample(const ForceSample& sample);
  void setBackendReady(bool ready);
  bool connected() const;
  bool subscribed() const;
  bool streaming() const;
  ServerStats stats() const;

 private:
  class Impl;
  Impl* impl_;
};

}  // namespace openforcegauge
