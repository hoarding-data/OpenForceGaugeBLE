// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stdint.h>

namespace gaugeconfig {

constexpr uint8_t kHx711DataPin = 4;
constexpr uint8_t kHx711ClockPin = 5;
constexpr uint16_t kExpectedSamplesPerSecond = 80;
constexpr uint32_t kSensorTimeoutMs = 1000;
constexpr uint8_t kCalibrationSamples = 20;
constexpr int32_t kSaturationMarginCounts = 256;
constexpr const char* kAdvertisedName = "Progressor_DIY_HX711";
constexpr const char* kPreferencesNamespace = "ofg-cal";

}  // namespace gaugeconfig
