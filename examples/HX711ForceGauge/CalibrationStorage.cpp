// SPDX-License-Identifier: Apache-2.0
#include "CalibrationStorage.h"

#include <Preferences.h>

#include "GaugeConfig.h"

namespace {
constexpr const char* kRecordKey = "record";
}

bool CalibrationStorage::load(openforcegauge::CalibrationModel* model) {
  if (model == nullptr) return false;
  Preferences preferences;
  if (!preferences.begin(gaugeconfig::kPreferencesNamespace, true)) return false;
  openforcegauge::CalibrationRecord record{};
  const size_t length = preferences.getBytesLength(kRecordKey);
  const size_t read = length == sizeof(record)
                          ? preferences.getBytes(kRecordKey, &record, sizeof(record))
                          : 0;
  preferences.end();
  return read == sizeof(record) && model->restore(record);
}

bool CalibrationStorage::save(
    const openforcegauge::CalibrationModel& model) {
  if (!model.valid()) return false;
  Preferences preferences;
  if (!preferences.begin(gaugeconfig::kPreferencesNamespace, false)) return false;
  const openforcegauge::CalibrationRecord record = model.record();
  const size_t written = preferences.putBytes(kRecordKey, &record, sizeof(record));
  preferences.end();
  return written == sizeof(record);
}

bool CalibrationStorage::clear() {
  Preferences preferences;
  if (!preferences.begin(gaugeconfig::kPreferencesNamespace, false)) return false;
  const bool result = preferences.remove(kRecordKey);
  preferences.end();
  return result;
}
