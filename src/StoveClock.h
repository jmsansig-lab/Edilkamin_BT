#pragma once

#include <stdint.h>

// v3.4.4: stove clock registers 0x0316-0x0319 (see docs/registers.md).
namespace StoveClock {
static const uint16_t FirstRegister = 0x0316;
static const uint8_t Registers = 4;
// The Mind 1.3.6 (DateTimeSettingsViewModel.setFireplaceDate) writes a fifth
// register in the same FC16 frame: 0x031A = 0x0100, "clock configured". Without
// it the stove acknowledges the write but keeps its own time.
static const uint8_t WriteRegisters = Registers + 1;
static const uint16_t ApplyFlag = 0x0100;
static const uint8_t FrameSize = 7 + 2 * WriteRegisters;

// Local wall-clock time to the four register words. weekday: Monday = 0.
// Returns false for values the stove could not hold.
inline bool encode(unsigned year, unsigned month, unsigned day, unsigned hour,
                   unsigned minute, unsigned second, unsigned weekday,
                   uint16_t out[Registers]) {
  if (year < 2000 || year > 2099 || month < 1 || month > 12 || day < 1 || day > 31 ||
      hour > 23 || minute > 59 || second > 59 || weekday > 6)
    return false;
  out[0] = static_cast<uint16_t>((month << 8) | day);
  out[1] = static_cast<uint16_t>(year);
  out[2] = static_cast<uint16_t>((minute << 8) | hour);
  out[3] = static_cast<uint16_t>((weekday << 8) | second);
  return true;
}

// Complete FC16 request, without CRC.
inline void buildFrame(const uint16_t words[Registers], uint8_t out[FrameSize]) {
  out[0] = 1;
  out[1] = 0x10;
  out[2] = FirstRegister >> 8;
  out[3] = FirstRegister & 0xff;
  out[4] = 0;
  out[5] = WriteRegisters;
  out[6] = 2 * WriteRegisters;
  for (uint8_t i = 0; i < WriteRegisters; ++i) {
    const uint16_t word = i < Registers ? words[i] : ApplyFlag;
    out[7 + 2 * i] = static_cast<uint8_t>(word >> 8);
    out[8 + 2 * i] = static_cast<uint8_t>(word);
  }
}
} // namespace StoveClock
