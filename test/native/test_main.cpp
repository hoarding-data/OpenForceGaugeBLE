// SPDX-License-Identifier: Apache-2.0
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>

#include "CalibrationModel.h"
#include "BoundedQueue.h"
#include "ProgressorCodec.h"
#include "ProgressorSession.h"

using namespace openforcegauge;

namespace {
int failures = 0;

#define CHECK(condition)                                                     \
  do {                                                                       \
    if (!(condition)) {                                                      \
      std::cerr << __FILE__ << ':' << __LINE__ << " check failed: "        \
                << #condition << '\n';                                       \
      ++failures;                                                            \
    }                                                                        \
  } while (false)

void checkBytes(const uint8_t* actual, const uint8_t* expected, size_t size) {
  CHECK(std::memcmp(actual, expected, size) == 0);
}

void testWeightGoldenVectors() {
  uint8_t packet[10]{};
  size_t written = 99;

  CHECK(encodeWeight(10.0f * kStandardGravity, 12500, packet,
                     sizeof(packet), &written));
  const uint8_t tenKg[] = {0x01, 0x08, 0x00, 0x00, 0x20,
                           0x41, 0xD4, 0x30, 0x00, 0x00};
  CHECK(written == sizeof(tenKg));
  checkBytes(packet, tenKg, sizeof(tenKg));

  CHECK(encodeWeight(0.0f, 0, packet, sizeof(packet), &written));
  const uint8_t zero[] = {0x01, 0x08, 0, 0, 0, 0, 0, 0, 0, 0};
  checkBytes(packet, zero, sizeof(zero));

  CHECK(encodeWeight(-2.5f * kStandardGravity, 0xFFFFFFFFu, packet,
                     sizeof(packet), &written));
  const uint8_t negative[] = {0x01, 0x08, 0x00, 0x00, 0x20,
                              0xC0, 0xFF, 0xFF, 0xFF, 0xFF};
  checkBytes(packet, negative, sizeof(negative));

  CHECK(encodeWeight(0.125f * kStandardGravity, 7, packet, sizeof(packet),
                     &written));
  const uint8_t fractional[] = {0x01, 0x08, 0x00, 0x00, 0x00,
                                0x3E, 0x07, 0x00, 0x00, 0x00};
  checkBytes(packet, fractional, sizeof(fractional));

  CHECK(!encodeWeight(std::numeric_limits<float>::infinity(), 0, packet,
                      sizeof(packet), &written));
  CHECK(!encodeWeight(std::numeric_limits<float>::quiet_NaN(), 0, packet,
                      sizeof(packet), &written));
  CHECK(!encodeWeight(1.0f, 0, packet, 9, &written));
  CHECK(written == 0);
}

void testCommandResponses() {
  uint8_t packet[32]{};
  size_t written = 0;
  CHECK(encodeCommandText("0.1.0", packet, sizeof(packet), &written));
  const uint8_t version[] = {0x00, 0x05, '0', '.', '1', '.', '0'};
  CHECK(written == sizeof(version));
  checkBytes(packet, version, sizeof(version));

  CHECK(encodeBatteryVoltage(3300, packet, sizeof(packet), &written));
  const uint8_t battery[] = {0x00, 0x04, 0xE4, 0x0C, 0x00, 0x00};
  checkBytes(packet, battery, sizeof(battery));

  CHECK(encodeDeviceId(0x0123456789ABCDEFULL, packet, sizeof(packet),
                       &written));
  const uint8_t id[] = {0x00, 0x08, 0xEF, 0xCD, 0xAB,
                        0x89, 0x67, 0x45, 0x23, 0x01};
  checkBytes(packet, id, sizeof(id));
}

void testCommandParser() {
  CHECK(parseCommand(nullptr, 0).result == ParseResult::Empty);
  const uint8_t unknown[] = {0x01};
  CHECK(parseCommand(unknown, sizeof(unknown)).result == ParseResult::Unknown);
  const uint8_t malformed[] = {0x64, 0x00};
  CHECK(parseCommand(malformed, sizeof(malformed)).result ==
        ParseResult::Malformed);

  const uint8_t supported[] = {0x64, 0x65, 0x66, 0x6A, 0x6B, 0x6C,
                               0x6D, 0x6E, 0x6F, 0x70};
  for (uint8_t opcode : supported) {
    const ParsedCommand result = parseCommand(&opcode, 1);
    CHECK(result.result == ParseResult::Ok);
    CHECK(static_cast<uint8_t>(result.command) == opcode);
  }
  const uint8_t calibration[] = {0x69, 0x00, 0x00, 0x20, 0x41};
  const ParsedCommand calibrationResult =
      parseCommand(calibration, sizeof(calibration));
  CHECK(calibrationResult.result == ParseResult::Ok);
  CHECK(calibrationResult.command == Command::AddCalibrationPoint);
  CHECK(calibrationResult.calibrationMassKg == 10.0f);

  const uint8_t shortCalibration[] = {0x69};
  CHECK(parseCommand(shortCalibration, sizeof(shortCalibration)).result ==
        ParseResult::Malformed);
  const uint8_t zeroCalibration[] = {0x69, 0x00, 0x00, 0x00, 0x00};
  CHECK(parseCommand(zeroCalibration, sizeof(zeroCalibration)).result ==
        ParseResult::Malformed);
  const uint8_t infiniteCalibration[] = {0x69, 0x00, 0x00, 0x80, 0x7F};
  CHECK(parseCommand(infiniteCalibration, sizeof(infiniteCalibration)).result ==
        ParseResult::Malformed);

  const uint8_t deferred[] = {0x67, 0x68};
  for (uint8_t opcode : deferred) {
    CHECK(parseCommand(&opcode, 1).result == ParseResult::Unsupported);
  }
}

void testSessionState() {
  ProgressorSession session;
  CHECK(!session.isConnected());
  session.connected();
  CHECK(session.isConnected());
  session.start(1000);  // Start-before-subscribe is remembered.
  CHECK(!session.isStreaming());
  session.subscribed(true);
  CHECK(session.isStreaming());
  CHECK(session.sessionTimestamp(1350) == 350);
  CHECK(session.sessionTimestamp(1000 + 0x100000005ULL) == 5);

  session.stop();
  CHECK(!session.isStreaming());
  session.start(2000);
  CHECK(session.isStreaming());
  session.start(3000);  // Repeated start resets the epoch.
  CHECK(session.sessionTimestamp(3010) == 10);
  session.tare();
  CHECK(!session.isStreaming());
  session.start(4000);
  session.subscribed(false);
  CHECK(!session.isStreaming());
  session.subscribed(true);
  CHECK(!session.isStreaming());  // Resubscribe requires a new start.
  session.start(5000);
  session.backendReady(false);
  CHECK(!session.isStreaming());
  session.backendReady(true);
  CHECK(!session.isStreaming());
  session.start(6000);
  session.disconnected();
  CHECK(!session.isConnected());
  CHECK(!session.isStreaming());
  session.connected();
  session.subscribed(true);
  CHECK(!session.isStreaming());  // Reconnect cannot replay a stale start.
}

void testCalibration() {
  CalibrationModel model;
  CHECK(!model.valid());
  CHECK(std::isnan(model.newtons(10)));
  CHECK(!model.configure(100, 100, 10.0f));
  CHECK(!model.configure(100, 200, 0.0f));
  CHECK(model.configure(1000, 1981, 10.0f));
  CHECK(model.valid());
  CHECK(std::fabs(model.newtons(1981) - 98.1f) < 0.2f);
  model.tare(1100);
  CHECK(std::fabs(model.newtons(1100)) < 0.0001f);

  CalibrationRecord stored = model.record();
  CalibrationModel restored;
  CHECK(restored.restore(stored));
  CHECK(restored.activeZero() == 1000);  // Temporary tare is not persistent.
  stored.checksum ^= 1;
  CHECK(!restored.restore(stored));
  CHECK(!restored.valid());

  CalibrationModel reversed;
  CHECK(reversed.configure(2000, 1000, 10.0f));
  CHECK(reversed.countsPerNewton() < 0.0f);
  CHECK(std::fabs(reversed.newtons(1000) - 98.0665f) < 0.01f);
}

void testBoundedQueue() {
  BoundedQueue<int, 2> queue;
  CHECK(queue.push(10));
  CHECK(queue.push(20));
  CHECK(!queue.push(30));  // Drop-newest policy.
  CHECK(queue.size() == 2);
  CHECK(queue.highWater() == 2);
  int value = 0;
  CHECK(queue.pop(&value));
  CHECK(value == 10);
  CHECK(queue.pop(&value));
  CHECK(value == 20);
  CHECK(!queue.pop(&value));
  CHECK(queue.push(40));
  queue.clear();
  CHECK(queue.size() == 0);
  CHECK(queue.highWater() == 2);
}

}  // namespace

int main() {
  testWeightGoldenVectors();
  testCommandResponses();
  testCommandParser();
  testSessionState();
  testCalibration();
  testBoundedQueue();
  if (failures != 0) {
    std::cerr << failures << " test(s) failed\n";
    return 1;
  }
  std::cout << "All OpenForceGaugeBLE native tests passed\n";
  return 0;
}
