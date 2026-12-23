// SPDX-License-Identifier: Apache-2.0
#include "ProgressorSession.h"

namespace openforcegauge {

ProgressorSession::ProgressorSession()
    : connected_(false),
      subscribed_(false),
      startRequested_(false),
      backendReady_(true),
      epochUs_(0) {}

void ProgressorSession::connected() {
  connected_ = true;
  subscribed_ = false;
  startRequested_ = false;
  epochUs_ = 0;
}

void ProgressorSession::disconnected() {
  connected_ = false;
  subscribed_ = false;
  startRequested_ = false;
  epochUs_ = 0;
}

void ProgressorSession::subscribed(bool enabled) {
  subscribed_ = connected_ && enabled;
  if (!subscribed_) {
    startRequested_ = false;
    epochUs_ = 0;
  }
}

void ProgressorSession::backendReady(bool ready) {
  backendReady_ = ready;
  if (!ready) {
    startRequested_ = false;
    epochUs_ = 0;
  }
}

void ProgressorSession::start(uint64_t acquiredAtUs) {
  if (!connected_ || !backendReady_) {
    return;
  }
  startRequested_ = true;
  epochUs_ = acquiredAtUs;
}

void ProgressorSession::stop() {
  startRequested_ = false;
  epochUs_ = 0;
}

void ProgressorSession::tare() {
  // Tare terminates the current epoch. This prevents pre-tare samples from
  // leaking into a new offset and requires an explicit subsequent start.
  stop();
}

bool ProgressorSession::isConnected() const { return connected_; }
bool ProgressorSession::isSubscribed() const { return subscribed_; }

bool ProgressorSession::isStreaming() const {
  return connected_ && subscribed_ && startRequested_ && backendReady_;
}

uint32_t ProgressorSession::sessionTimestamp(uint64_t acquiredAtUs) const {
  if (epochUs_ == 0 || acquiredAtUs <= epochUs_) {
    return 0;
  }
  return static_cast<uint32_t>(acquiredAtUs - epochUs_);
}

}  // namespace openforcegauge
