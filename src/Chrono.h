#pragma once

#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

// Stove-side weekly chrono (the "programme chrono" of The Mind remote).
// Decoded on a Celia (docs/registers.md, 28/11/2026):
//   0x04CC  T1 (tenths of °C)          0x04CD  T2 (tenths of °C)
//   0x04CE..0x04F7  week A: 7 days x 6 registers (Monday first)
//   0x04F8..0x0521  week B: exact copy of A, rewritten together with A
//   0x0522  chrono ON/OFF (already handled by SET_ON_OFF_CHRONO)
// A day is 48 half-hours of 2 bits (1 = T1, 2 = T2). Inside a day the
// registers are little-endian (low byte first) and each byte holds four slots,
// least significant pair first. The stove applies the chrono by itself.
namespace Chrono {
static const uint16_t T1 = 0x04cc;
static const uint16_t T2 = 0x04cd;
static const uint16_t WeekA = 0x04ce;
static const uint16_t WeekB = 0x04f8;
static const uint8_t Days = 7;
static const uint8_t DayRegisters = 6;
static const uint8_t Slots = 48;
static const uint16_t First = T1;
static const uint16_t Last = WeekA + Days * DayRegisters - 1; // 0x04F7, week A only
static const uint8_t Registers = Last - First + 1;            // 44
static const uint8_t BlockRegisters = 16;
static const unsigned Blocks = (Registers + BlockRegisters - 1) / BlockRegisters; // 3
static const uint16_t MinTenths = 50, MaxTenths = 300;

struct Image {
  uint16_t regs[Registers];
  bool blockValid[Blocks];
  bool complete() const {
    for (unsigned b = 0; b < Blocks; ++b)
      if (!blockValid[b]) return false;
    return true;
  }
};

inline uint16_t blockStart(unsigned block) { return First + block * BlockRegisters; }
inline uint8_t blockCount(unsigned block) {
  const unsigned remaining = Last + 1u - blockStart(block);
  return remaining < BlockRegisters ? remaining : BlockRegisters;
}
inline bool request(uint8_t out[6], unsigned block) {
  memset(out, 0, 6);
  if (block >= Blocks) return false;
  const uint16_t start = blockStart(block);
  out[0] = 1;
  out[1] = 3;
  out[2] = static_cast<uint8_t>(start >> 8);
  out[3] = static_cast<uint8_t>(start);
  out[5] = blockCount(block);
  return true;
}
inline int blockOf(const uint8_t cmd[6]) {
  if (cmd[0] != 1 || cmd[1] != 3 || cmd[4] != 0) return -1;
  const uint16_t start = (uint16_t(cmd[2]) << 8) | cmd[3];
  for (unsigned b = 0; b < Blocks; ++b)
    if (start == blockStart(b) && cmd[5] == blockCount(b)) return static_cast<int>(b);
  return -1;
}
// data/size: validated FC03 payload of the block.
inline bool store(Image &image, unsigned block, const uint8_t *data, size_t size) {
  if (block >= Blocks || !data || size != blockCount(block) * 2u) return false;
  for (unsigned i = 0; i < blockCount(block); ++i)
    image.regs[block * BlockRegisters + i] = (uint16_t(data[2 * i]) << 8) | data[2 * i + 1];
  image.blockValid[block] = true;
  return true;
}
inline uint16_t reg(const Image &image, uint16_t address) { return image.regs[address - First]; }

// Day as 48 digits '0'..'3', 00:00 first. out needs 49 bytes.
inline void dayText(const Image &image, unsigned day, char *out) {
  unsigned slot = 0;
  for (unsigned r = 0; r < DayRegisters; ++r) {
    const uint16_t value = reg(image, WeekA + day * DayRegisters + r);
    const uint8_t bytes[2] = {static_cast<uint8_t>(value), static_cast<uint8_t>(value >> 8)};
    for (unsigned b = 0; b < 2; ++b)
      for (unsigned k = 0; k < 4; ++k) out[slot++] = '0' + ((bytes[b] >> (2 * k)) & 3);
  }
  out[Slots] = '\0';
}
// Parses 48 digits '1'/'2' into the six register values of one day.
inline bool encodeDay(const char *text, size_t length, uint16_t out[DayRegisters]) {
  if (!text || length != Slots) return false;
  for (unsigned r = 0; r < DayRegisters; ++r) {
    uint8_t bytes[2] = {0, 0};
    for (unsigned b = 0; b < 2; ++b)
      for (unsigned k = 0; k < 4; ++k) {
        const char c = text[r * 8 + b * 4 + k];
        if (c != '1' && c != '2') return false;
        bytes[b] |= static_cast<uint8_t>((c - '0') << (2 * k));
      }
    out[r] = static_cast<uint16_t>(bytes[0] | (bytes[1] << 8));
  }
  return true;
}
// "<day 0-6>:<48 digits>" (0 = Monday).
inline bool parseDayCommand(const char *msg, size_t length, unsigned &day,
                            uint16_t out[DayRegisters]) {
  if (!msg || length != 2u + Slots || msg[1] != ':' || msg[0] < '0' || msg[0] > '6') return false;
  day = static_cast<unsigned>(msg[0] - '0');
  return encodeDay(msg + 2, Slots, out);
}
// "19", "19.0", "19.5": 5.0..30.0 °C in 0.5 steps, returned in tenths.
inline bool parseTemperature(const char *msg, size_t length, uint16_t &tenths) {
  char buffer[8];
  if (!msg || length == 0 || length >= sizeof(buffer)) return false;
  memcpy(buffer, msg, length);
  buffer[length] = '\0';
  unsigned whole = 0, frac = 0, digits = 0;
  size_t i = 0;
  for (; i < length && buffer[i] >= '0' && buffer[i] <= '9'; ++i) {
    whole = whole * 10 + (buffer[i] - '0');
    ++digits;
  }
  if (!digits || digits > 2) return false;
  if (i < length) {
    if (buffer[i++] != '.' || i == length) return false;
    frac = buffer[i++] - '0';
    if (frac > 9) return false;
    for (; i < length; ++i)
      if (buffer[i] != '0') return false;
  }
  tenths = static_cast<uint16_t>(whole * 10 + frac);
  return tenths >= MinTenths && tenths <= MaxTenths && tenths % 5 == 0;
}
// JSON state: {"t1":19.0,"t2":21.0,"days":["111...",...]}
inline bool stateJson(const Image &image, char *out, size_t size) {
  if (!image.complete() || !out) return false;
  const uint16_t t1 = reg(image, T1), t2 = reg(image, T2);
  int n = snprintf(out, size, "{\"t1\":%u.%u,\"t2\":%u.%u,\"days\":[", t1 / 10, t1 % 10, t2 / 10, t2 % 10);
  if (n < 0 || static_cast<size_t>(n) >= size) return false;
  size_t used = n;
  for (unsigned d = 0; d < Days; ++d) {
    char day[Slots + 1];
    dayText(image, d, day);
    n = snprintf(out + used, size - used, "%s\"%s\"", d ? "," : "", day);
    if (n < 0 || static_cast<size_t>(n) >= size - used) return false;
    used += n;
  }
  n = snprintf(out + used, size - used, "]}");
  return n >= 0 && static_cast<size_t>(n) < size - used;
}

// Sequential FC06 writes (at most one day in both weeks, or one temperature),
// followed by a fresh read of the whole chrono.
struct Writer {
  uint16_t address[2 * DayRegisters];
  uint16_t value[2 * DayRegisters];
  uint8_t count = 0, next = 0;
  bool busy() const { return next < count; }
  void cancel() { count = next = 0; }
  bool beginDay(unsigned day, const uint16_t words[DayRegisters]) {
    if (busy() || day >= Days) return false;
    count = next = 0;
    for (unsigned week = 0; week < 2; ++week)
      for (unsigned r = 0; r < DayRegisters; ++r) {
        address[count] = (week ? WeekB : WeekA) + day * DayRegisters + r;
        value[count++] = words[r];
      }
    return true;
  }
  bool beginTemperature(uint16_t address_, uint16_t tenths) {
    if (busy() || (address_ != T1 && address_ != T2)) return false;
    address[0] = address_;
    value[0] = tenths;
    count = 1;
    next = 0;
    return true;
  }
  bool take(uint8_t out[6]) {
    if (!busy()) return false;
    out[0] = 1;
    out[1] = 6;
    out[2] = static_cast<uint8_t>(address[next] >> 8);
    out[3] = static_cast<uint8_t>(address[next]);
    out[4] = static_cast<uint8_t>(value[next] >> 8);
    out[5] = static_cast<uint8_t>(value[next]);
    ++next;
    return true;
  }
};
} // namespace Chrono
