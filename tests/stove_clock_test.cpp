#include <cassert>
#include <cstdio>
#include <cstring>
#include "Diagnostics.h"
#include "StoveClock.h"

int main() {
  // Frame read on 23/12/2026 at 20:46:51 with the clock moved +10 min.
  const uint8_t frame[8] = {0x0C, 0x17, 0x07, 0xEA, 0x39, 0x14, 0x02, 0x22};
  char out[24];
  assert(Diagnostics::decode(Diagnostics::StoveClock, frame, 8, out, sizeof(out)));
  assert(!strcmp(out, "23/12/2026 20:57:34"));
  const uint8_t bad[8] = {0x0D, 0x17, 0x07, 0xEA, 0x39, 0x14, 0x02, 0x22};
  assert(!Diagnostics::decode(Diagnostics::StoveClock, bad, 8, out, sizeof(out)));
  assert(!Diagnostics::decode(Diagnostics::StoveClock, frame, 6, out, sizeof(out)));
  uint16_t w[StoveClock::Registers];
  assert(StoveClock::encode(2026, 12, 23, 20, 57, 34, 2, w));
  assert(w[0] == 0x0C17 && w[1] == 0x07EA && w[2] == 0x3914 && w[3] == 0x0222);
  assert(!StoveClock::encode(2026, 13, 1, 0, 0, 0, 0, w));
  assert(!StoveClock::encode(2026, 1, 1, 24, 0, 0, 0, w));
  assert(!StoveClock::encode(2026, 1, 1, 0, 0, 0, 7, w));
  assert(StoveClock::encode(2026, 12, 23, 20, 57, 34, 2, w));
  uint8_t built[StoveClock::FrameSize];
  StoveClock::buildFrame(w, built);
  const uint8_t expected[] = {1, 0x10, 3, 0x16, 0, 5, 10, 0x0C, 0x17, 0x07, 0xEA, 0x39, 0x14, 0x02, 0x22, 1, 0};
  assert(sizeof(expected) == sizeof(built) && !memcmp(expected, built, sizeof(built)));
  puts("Stove clock tests passed");
}
