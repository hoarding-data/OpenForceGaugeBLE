// SPDX-License-Identifier: Apache-2.0
#include "Hx711Acquisition.h"

#include <Arduino.h>
#include <esp_timer.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>

#include "GaugeConfig.h"

Hx711Acquisition::Hx711Acquisition()
    : collection_(Collection::None),
      knownMassKg_(0.0f),
      collectionSum_(0),
      collectionCount_(0),
      lastRaw_(0),
      pendingZero_(0),
      pendingZeroValid_(false),
      measuredSamples_(0),
      lastReadyUs_(0),
      healthy_(false) {
  error_[0] = '\0';
}

void Hx711Acquisition::begin(uint8_t dataPin, uint8_t clockPin) {
  hx711_.begin(dataPin, clockPin, 128);
  lastReadyUs_ = static_cast<uint64_t>(esp_timer_get_time());
  healthy_ = false;
  setError("Waiting for HX711 data-ready");
}

bool Hx711Acquisition::poll(openforcegauge::ForceSample* sample) {
  const uint64_t nowUs = static_cast<uint64_t>(esp_timer_get_time());
  if (!hx711_.is_ready()) {
    if (nowUs - lastReadyUs_ > gaugeconfig::kSensorTimeoutMs * 1000ULL) {
      healthy_ = false;
      setError("HX711 data-ready timeout; no force is being published");
    }
    return false;
  }

  // Timestamp the conversion when data-ready is observed, before clocking it out.
  const int32_t raw = static_cast<int32_t>(hx711_.read());
  lastReadyUs_ = nowUs;
  lastRaw_ = raw;
  ++measuredSamples_;
  if (raw <= (-0x800000 + gaugeconfig::kSaturationMarginCounts) ||
      raw >= (0x7FFFFF - gaugeconfig::kSaturationMarginCounts)) {
    healthy_ = false;
    setError("HX711 is saturated; check wiring, excitation, and applied load");
    return false;
  }

  healthy_ = true;
  error_[0] = '\0';
  if (collection_ != Collection::None) {
    consumeCollection(raw);
    return false;
  }
  if (!calibration_.valid() || sample == nullptr) {
    if (!calibration_.valid()) {
      setError("No valid calibration; use tare, calibrate <mass_kg>, then save");
    }
    return false;
  }

  const float force = calibration_.newtons(raw);
  if (!isfinite(force)) {
    setError("Calibrated force is not finite");
    return false;
  }
  sample->newtons = force;
  sample->acquiredAtUs = nowUs;
  return true;
}

void Hx711Acquisition::beginTare() {
  collection_ = Collection::Tare;
  collectionSum_ = 0;
  collectionCount_ = 0;
  setError("Tare in progress");
}

bool Hx711Acquisition::beginCalibration(float knownMassKg) {
  if (!isfinite(knownMassKg) || knownMassKg <= 0.0f) return false;
  collection_ = Collection::CalibrationLoad;
  knownMassKg_ = knownMassKg;
  collectionSum_ = 0;
  collectionCount_ = 0;
  setError("Loaded calibration point collection in progress");
  return true;
}

void Hx711Acquisition::cancelCollection() {
  collection_ = Collection::None;
  collectionSum_ = 0;
  collectionCount_ = 0;
}

void Hx711Acquisition::consumeCollection(int32_t raw) {
  collectionSum_ += raw;
  ++collectionCount_;
  if (collectionCount_ < gaugeconfig::kCalibrationSamples) return;

  const int32_t average = static_cast<int32_t>(
      collectionSum_ / static_cast<int64_t>(collectionCount_));
  if (collection_ == Collection::Tare) {
    if (calibration_.valid()) {
      calibration_.tare(average);
      Serial.printf("Tare complete: temporary zero=%ld\n",
                    static_cast<long>(average));
    } else {
      // Preserve this unloaded point for the following two-point calibration.
      pendingZero_ = average;
      pendingZeroValid_ = true;
      Serial.printf("Unloaded point captured: %ld; now apply a known load and "
                    "run calibrate <mass_kg>\n",
                    static_cast<long>(average));
    }
  } else if (collection_ == Collection::CalibrationLoad) {
    const int32_t unloaded =
        calibration_.valid() ? calibration_.activeZero() : pendingZero_;
    if (pendingZeroValid_ || calibration_.valid()) {
      if (calibration_.configure(unloaded, average, knownMassKg_)) {
        pendingZeroValid_ = false;
        Serial.printf("Calibration ready: zero=%ld loaded=%ld slope=%.6f "
                      "counts/N (not saved yet)\n",
                      static_cast<long>(unloaded), static_cast<long>(average),
                      calibration_.countsPerNewton());
      } else {
        setError("Calibration rejected: invalid mass or slope too small");
      }
    } else {
      setError("Calibration rejected: run tare unloaded before calibrating");
    }
  }
  collection_ = Collection::None;
  collectionSum_ = 0;
  collectionCount_ = 0;
}

openforcegauge::CalibrationModel& Hx711Acquisition::calibration() {
  return calibration_;
}
const char* Hx711Acquisition::error() const { return error_; }
bool Hx711Acquisition::healthy() const { return healthy_; }
bool Hx711Acquisition::collecting() const {
  return collection_ != Collection::None;
}
int32_t Hx711Acquisition::lastRaw() const { return lastRaw_; }
uint32_t Hx711Acquisition::measuredSamples() const { return measuredSamples_; }
uint32_t Hx711Acquisition::collectionCount() const { return collectionCount_; }

void Hx711Acquisition::setError(const char* error) {
  snprintf(error_, sizeof(error_), "%s", error == nullptr ? "" : error);
}
