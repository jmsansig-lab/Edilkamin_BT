#pragma once

#include <stdint.h>

// v3.4.4: stove clock registers 0x0316-0x0319 (see docs/registers.md).
namespace StoveClock {
static const uint16_t FirstRegister = 0x0316;
static const uint8_t Registers = 4;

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
} // namespace StoveClock
