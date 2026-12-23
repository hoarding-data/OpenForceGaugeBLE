// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <OpenForceGaugeBLE.h>

class CalibrationStorage {
 public:
  bool load(openforcegauge::CalibrationModel* model);
  bool save(const openforcegauge::CalibrationModel& model);
  bool clear();
};
