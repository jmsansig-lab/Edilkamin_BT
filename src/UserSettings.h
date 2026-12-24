#pragma once

#include "Diagnostics.h"
#include <stdint.h>

// v3.4.8: comfort settings writable from Home Assistant. Registers and bytes
// come from Edilkamin Service 2.4.260529 (docs/registers.md). Combustion,
// alarm and installer parameters are deliberately absent from this table:
// a register that is not listed here cannot be written through this path.
namespace UserSettings {
enum Part : uint8_t { Word, High, Low };
struct Setting {
  Diagnostics::Id id;
  Part part;
  bool toggle;      // ON/OFF switch, otherwise a number
  bool tenths;      // stored value = shown value x 10
  int16_t min, max; // raw stored units
  int16_t step;     // raw stored units
  const char *icon;
};
static const Setting settings[] = {
  {Diagnostics::DstAuto, High, true, false, 0, 1, 1, "mdi:sun-clock"},
  {Diagnostics::WebTime, Low, true, false, 0, 1, 1, "mdi:web-clock"},
  {Diagnostics::RemoteSound, High, true, false, 0, 1, 1, "mdi:volume-high"},
  {Diagnostics::RemoteBrightness, Low, false, false, 5, 100, 5, "mdi:brightness-6"},
  {Diagnostics::RemoteBrightnessIdle, High, false, false, 5, 100, 5, "mdi:brightness-4"},
  {Diagnostics::RemoteScreenTime, Low, false, false, 5, 60, 5, "mdi:timer-outline"},
  {Diagnostics::RemoteScreenTimeIdle, High, false, false, 5, 60, 5, "mdi:timer-outline"},
  {Diagnostics::RemoteProbeOffset, Word, false, true, -50, 50, 1, "mdi:thermometer-plus"},
  // Technician parameter, but comfort only: how far below the setpoint the
  // stove restarts. Bounded to 0.5..2.0 C.
  {Diagnostics::RoomHysteresis, Word, false, true, 5, 20, 1, "mdi:thermometer-lines"},
};
static const unsigned Count = sizeof(settings) / sizeof(settings[0]);

inline const Setting *find(unsigned id) {
  for (unsigned i = 0; i < Count; ++i)
    if (settings[i].id == id) return &settings[i];
  return nullptr;
}

// Strict: "ON"/"OFF", or a decimal with at most one significant fraction digit.
inline bool parse(const Setting &s, const char *text, int16_t &raw) {
  if (!text) return false;
  if (s.toggle) {
    if (!strcmp(text, "ON")) raw = 1;
    else if (!strcmp(text, "OFF")) raw = 0;
    else return false;
    return true;
  }
  const bool negative = *text == '-';
  if (negative) ++text;
  if (*text < '0' || *text > '9') return false;
  long value = 0;
  while (*text >= '0' && *text <= '9') {
    value = value * 10 + (*text++ - '0');
    if (value > 1000) return false;
  }
  value *= 10;
  if (*text == '.') {
    ++text;
    if (*text < '0' || *text > '9') return false;
    value += *text++ - '0';
    while (*text == '0') ++text;
  }
  if (*text) return false;
  if (!s.tenths) {
    if (value % 10) return false;
    value /= 10;
  }
  if (negative) value = -value;
  if (value < s.min || value > s.max || (value - s.min) % s.step) return false;
  raw = static_cast<int16_t>(value);
  return true;
}

// FC06 request. Byte settings carry the value in their own byte; the other
// byte is filled from a fresh read by StoveProtocol::ControlTransaction.
inline void command(const Setting &s, int16_t raw, uint8_t out[6]) {
  const uint16_t reg = Diagnostics::fields[s.id].reg;
  const uint16_t word = s.part == High ? static_cast<uint16_t>(raw << 8)
                                       : static_cast<uint16_t>(raw);
  out[0] = 1;
  out[1] = 6;
  out[2] = static_cast<uint8_t>(reg >> 8);
  out[3] = static_cast<uint8_t>(reg);
  out[4] = static_cast<uint8_t>(word >> 8);
  out[5] = static_cast<uint8_t>(word);
}
} // namespace UserSettings
