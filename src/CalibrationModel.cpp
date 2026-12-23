// SPDX-License-Identifier: Apache-2.0
#include "CalibrationModel.h"

#include <math.h>
#include <string.h>

#include "ProgressorCodec.h"

namespace openforcegauge {
namespace {
constexpr float kMinimumSlopeMagnitude = 1.0e-6f;
}

CalibrationModel::CalibrationModel() { reset(); }

bool CalibrationModel::configure(int32_t unloadedCounts, int32_t loadedCounts,
                                 float knownMassKg) {
  if (!isfinite(knownMassKg) || knownMassKg <= 0.0f) {
    return false;
  }
  const float slope = static_cast<float>(loadedCounts - unloadedCounts) /
                      (knownMassKg * kStandardGravity);
  if (!isfinite(slope) || fabsf(slope) < kMinimumSlopeMagnitude) {
    return false;
  }
  calibrationZero_ = unloadedCounts;
  tareZero_ = unloadedCounts;
  countsPerNewton_ = slope;
  valid_ = true;
  return true;
}

bool CalibrationModel::restore(const CalibrationRecord& input) {
  if (input.magic != kCalibrationMagic || input.schema != kCalibrationSchema ||
      input.checksum != checksum(input) || !isfinite(input.countsPerNewton) ||
      fabsf(input.countsPerNewton) < kMinimumSlopeMagnitude) {
    reset();
    return false;
  }
  calibrationZero_ = input.zeroCounts;
  tareZero_ = input.zeroCounts;
  countsPerNewton_ = input.countsPerNewton;
  valid_ = true;
  return true;
}

CalibrationRecord CalibrationModel::record() const {
  CalibrationRecord result = {kCalibrationMagic, kCalibrationSchema, 0,
                              calibrationZero_, countsPerNewton_, 0};
  result.checksum = checksum(result);
  return result;
}

void CalibrationModel::reset() {
  calibrationZero_ = 0;
  tareZero_ = 0;
  countsPerNewton_ = 0.0f;
  valid_ = false;
}

void CalibrationModel::tare(int32_t rawCounts) {
  if (valid_) {
    tareZero_ = rawCounts;
  }
}

bool CalibrationModel::valid() const { return valid_; }

float CalibrationModel::newtons(int32_t rawCounts) const {
  if (!valid_) {
    return NAN;
  }
  return static_cast<float>(rawCounts - tareZero_) / countsPerNewton_;
}

int32_t CalibrationModel::calibrationZero() const { return calibrationZero_; }
int32_t CalibrationModel::activeZero() const { return tareZero_; }
float CalibrationModel::countsPerNewton() const { return countsPerNewton_; }

uint32_t CalibrationModel::checksum(const CalibrationRecord& input) {
  CalibrationRecord copy = input;
  copy.checksum = 0;
  const uint8_t* bytes = reinterpret_cast<const uint8_t*>(&copy);
  uint32_t hash = 2166136261UL;
  for (size_t index = 0; index < sizeof(copy); ++index) {
    hash ^= bytes[index];
    hash *= 16777619UL;
  }
  return hash;
}

}  // namespace openforcegauge
