// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace openforcegauge {

constexpr float kStandardGravity = 9.80665f;
constexpr size_t kProgressorHeaderSize = 2;
constexpr size_t kWeightRecordSize = 8;
constexpr size_t kSingleWeightPacketSize = 10;

enum class Command : uint8_t {
  Tare = 0x64,
  StartMeasurement = 0x65,
  StopMeasurement = 0x66,
  StartPeakRfd = 0x67,
  StartPeakRfdSeries = 0x68,
  AddCalibrationPoint = 0x69,
  SaveCalibration = 0x6A,
  GetFirmwareVersion = 0x6B,
  GetErrorInformation = 0x6C,
  ClearErrorInformation = 0x6D,
  Shutdown = 0x6E,
  GetBatteryVoltage = 0x6F,
  GetDeviceId = 0x70,
};

enum class ParseResult : uint8_t {
  Ok,
  Empty,
  Malformed,
  Unsupported,
  Unknown,
};

struct ParsedCommand {
  ParseResult result;
  Command command;
  float calibrationMassKg;
};

ParsedCommand parseCommand(const uint8_t* data, size_t length);

bool encodeWeight(float forceNewtons, uint32_t timestampUs, uint8_t* output,
                  size_t capacity, size_t* written);
bool encodeCommandText(const char* text, uint8_t* output, size_t capacity,
                       size_t* written);
bool encodeBatteryVoltage(uint32_t millivolts, uint8_t* output,
                          size_t capacity, size_t* written);
bool encodeDeviceId(uint64_t deviceId, uint8_t* output, size_t capacity,
                    size_t* written);

}  // namespace openforcegauge
