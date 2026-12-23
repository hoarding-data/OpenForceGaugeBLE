// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stdint.h>

namespace openforcegauge {

constexpr uint32_t kCalibrationMagic = 0x4F464743UL;  // "OFGC"
constexpr uint16_t kCalibrationSchema = 1;

struct CalibrationRecord {
  uint32_t magic;
  uint16_t schema;
  uint16_t reserved;
  int32_t zeroCounts;
  float countsPerNewton;
  uint32_t checksum;
};

class CalibrationModel {
 public:
  CalibrationModel();

  bool configure(int32_t unloadedCounts, int32_t loadedCounts,
                 float knownMassKg);
  bool restore(const CalibrationRecord& record);
  CalibrationRecord record() const;
  void reset();
  void tare(int32_t rawCounts);

  bool valid() const;
  float newtons(int32_t rawCounts) const;
  int32_t calibrationZero() const;
  int32_t activeZero() const;
  float countsPerNewton() const;

  static uint32_t checksum(const CalibrationRecord& record);

 private:
  int32_t calibrationZero_;
  int32_t tareZero_;
  float countsPerNewton_;
  bool valid_;
};

}  // namespace openforcegauge
