// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stdint.h>

namespace openforcegauge {

class ProgressorSession {
 public:
  ProgressorSession();

  void connected();
  void disconnected();
  void subscribed(bool enabled);
  void backendReady(bool ready);
  void start(uint64_t acquiredAtUs);
  void stop();
  void tare();

  bool isConnected() const;
  bool isSubscribed() const;
  bool isStreaming() const;
  uint32_t sessionTimestamp(uint64_t acquiredAtUs) const;

 private:
  bool connected_;
  bool subscribed_;
  bool startRequested_;
  bool backendReady_;
  uint64_t epochUs_;
};

}  // namespace openforcegauge
