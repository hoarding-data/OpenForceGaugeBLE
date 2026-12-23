// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stdint.h>

namespace openforcegauge {

struct ForceSample {
  float newtons;
  uint64_t acquiredAtUs;
};

}  // namespace openforcegauge
