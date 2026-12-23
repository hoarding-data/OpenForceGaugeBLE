// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <HX711.h>
#include <OpenForceGaugeBLE.h>
#include <stdint.h>

class Hx711Acquisition {
 public:
  enum class Collection : uint8_t { None, Tare, CalibrationLoad };

  Hx711Acquisition();
  void begin(uint8_t dataPin, uint8_t clockPin);
  bool poll(openforcegauge::ForceSample* sample);
  void beginTare();
  bool beginCalibration(float knownMassKg);
  void cancelCollection();

  openforcegauge::CalibrationModel& calibration();
  const char* error() const;
  bool healthy() const;
  bool collecting() const;
  int32_t lastRaw() const;
  uint32_t measuredSamples() const;
  uint32_t collectionCount() const;

 private:
  void consumeCollection(int32_t raw);
  void setError(const char* error);

  HX711 hx711_;
  openforcegauge::CalibrationModel calibration_;
  Collection collection_;
  float knownMassKg_;
  int64_t collectionSum_;
  uint32_t collectionCount_;
  int32_t lastRaw_;
  int32_t pendingZero_;
  bool pendingZeroValid_;
  uint32_t measuredSamples_;
  uint64_t lastReadyUs_;
  bool healthy_;
  char error_[96];
};
