// SPDX-License-Identifier: Apache-2.0
#include "ProgressorCodec.h"

#include <math.h>
#include <string.h>

namespace openforcegauge {
namespace {

void writeU32Le(uint32_t value, uint8_t* output) {
  output[0] = static_cast<uint8_t>(value);
  output[1] = static_cast<uint8_t>(value >> 8);
  output[2] = static_cast<uint8_t>(value >> 16);
  output[3] = static_cast<uint8_t>(value >> 24);
}

void writeU64Le(uint64_t value, uint8_t* output) {
  for (size_t index = 0; index < 8; ++index) {
    output[index] = static_cast<uint8_t>(value >> (index * 8));
  }
}

bool commandIsKnown(uint8_t opcode) {
  return opcode >= static_cast<uint8_t>(Command::Tare) &&
         opcode <= static_cast<uint8_t>(Command::GetDeviceId);
}

float readF32Le(const uint8_t* input) {
  const uint32_t bits = static_cast<uint32_t>(input[0]) |
                        (static_cast<uint32_t>(input[1]) << 8) |
                        (static_cast<uint32_t>(input[2]) << 16) |
                        (static_cast<uint32_t>(input[3]) << 24);
  float value = 0.0f;
  static_assert(sizeof(bits) == sizeof(value),
                "float32 is required by the Progressor wire format");
  memcpy(&value, &bits, sizeof(value));
  return value;
}

bool commandIsImplemented(uint8_t opcode) {
  switch (static_cast<Command>(opcode)) {
    case Command::Tare:
    case Command::StartMeasurement:
    case Command::StopMeasurement:
    case Command::AddCalibrationPoint:
    case Command::SaveCalibration:
    case Command::GetFirmwareVersion:
    case Command::GetErrorInformation:
    case Command::ClearErrorInformation:
    case Command::Shutdown:
    case Command::GetBatteryVoltage:
    case Command::GetDeviceId:
      return true;
    default:
      return false;
  }
}

}  // namespace

ParsedCommand parseCommand(const uint8_t* data, size_t length) {
  if (data == nullptr || length == 0) {
    return {ParseResult::Empty, Command::Tare, 0.0f};
  }

  const uint8_t opcode = data[0];
  if (!commandIsKnown(opcode)) {
    return {ParseResult::Unknown, Command::Tare, 0.0f};
  }

  const Command command = static_cast<Command>(opcode);
  if (command == Command::AddCalibrationPoint) {
    if (length != 5) {
      return {ParseResult::Malformed, command, 0.0f};
    }
    const float massKg = readF32Le(data + 1);
    if (!isfinite(massKg) || massKg <= 0.0f) {
      return {ParseResult::Malformed, command, 0.0f};
    }
    return {ParseResult::Ok, command, massKg};
  }

  // Parameterless commands are exactly one byte. Accepting trailing bytes
  // would hide malformed writes or unsupported command variants.
  if (length != 1) {
    return {ParseResult::Malformed, command, 0.0f};
  }
  if (!commandIsImplemented(opcode)) {
    return {ParseResult::Unsupported, command, 0.0f};
  }
  return {ParseResult::Ok, command, 0.0f};
}

bool encodeWeight(float forceNewtons, uint32_t timestampUs, uint8_t* output,
                  size_t capacity, size_t* written) {
  if (written != nullptr) {
    *written = 0;
  }
  if (output == nullptr || capacity < kSingleWeightPacketSize ||
      !isfinite(forceNewtons)) {
    return false;
  }

  const float kilogramsForce = forceNewtons / kStandardGravity;
  uint32_t bits = 0;
  static_assert(sizeof(bits) == sizeof(kilogramsForce),
                "float32 is required by the Progressor wire format");
  memcpy(&bits, &kilogramsForce, sizeof(bits));

  output[0] = 0x01;
  output[1] = kWeightRecordSize;
  writeU32Le(bits, output + 2);
  writeU32Le(timestampUs, output + 6);
  if (written != nullptr) {
    *written = kSingleWeightPacketSize;
  }
  return true;
}

bool encodeCommandText(const char* text, uint8_t* output, size_t capacity,
                       size_t* written) {
  if (written != nullptr) {
    *written = 0;
  }
  if (text == nullptr || output == nullptr) {
    return false;
  }
  const size_t length = strlen(text);
  if (length > 255 || capacity < length + kProgressorHeaderSize) {
    return false;
  }
  output[0] = 0x00;
  output[1] = static_cast<uint8_t>(length);
  memcpy(output + 2, text, length);
  if (written != nullptr) {
    *written = length + kProgressorHeaderSize;
  }
  return true;
}

bool encodeBatteryVoltage(uint32_t millivolts, uint8_t* output,
                          size_t capacity, size_t* written) {
  if (written != nullptr) {
    *written = 0;
  }
  if (output == nullptr || capacity < 6) {
    return false;
  }
  output[0] = 0x00;
  output[1] = 4;
  writeU32Le(millivolts, output + 2);
  if (written != nullptr) {
    *written = 6;
  }
  return true;
}

bool encodeDeviceId(uint64_t deviceId, uint8_t* output, size_t capacity,
                    size_t* written) {
  if (written != nullptr) {
    *written = 0;
  }
  if (output == nullptr || capacity < 10) {
    return false;
  }
  output[0] = 0x00;
  output[1] = 8;
  writeU64Le(deviceId, output + 2);
  if (written != nullptr) {
    *written = 10;
  }
  return true;
}

}  // namespace openforcegauge
