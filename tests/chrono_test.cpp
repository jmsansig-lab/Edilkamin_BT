#include "Chrono.h"
#include <assert.h>
#include <stdio.h>
#include <string>
#include <string.h>

// Registers read on JMS's Celia on 28/11/2026 (0x04CC..0x04F7), checked
// against photos of The Mind remote.
static const char *Hex =
    "00BE00D2A555AA95"
    "55565555AAAA556A5555AA9555565555AAAA556A5555AA55AAAAAAAAAAAA556A"
    "5555AA9555565555AAAA556A5555AA9555565555AAAA556A5555555555555555"
    "59A555AA55559555AAAAAAAAAAAA55AA";

static std::string runs(const char *day) {
  std::string out;
  for (int i = 0; i < 48;) {
    int j = i;
    while (j < 48 && day[j] == day[i]) ++j;
    if (day[i] == '2') {
      char buf[32];
      snprintf(buf, sizeof(buf), "%s%02d:%02d-%02d:%02d", out.empty() ? "" : ",", i / 2,
               i % 2 * 30, j / 2, j % 2 * 30);
      out += buf;
    }
    i = j;
  }
  return out;
}

int main() {
  uint8_t bytes[Chrono::Registers * 2];
  for (unsigned i = 0; i < sizeof(bytes); ++i) {
    unsigned v;
    sscanf(Hex + 2 * i, "%2x", &v);
    bytes[i] = static_cast<uint8_t>(v);
  }
  assert(Chrono::Blocks == 3);
  uint8_t cmd[6];
  Chrono::Image image = {};
  for (unsigned b = 0; b < Chrono::Blocks; ++b) {
    assert(Chrono::request(cmd, b));
    assert(Chrono::blockOf(cmd) == static_cast<int>(b));
    assert(!image.complete());
    assert(!Chrono::store(image, b, bytes + b * 32, 2));
    assert(Chrono::store(image, b, bytes + b * 32, Chrono::blockCount(b) * 2u));
  }
  assert(cmd[2] == 0x04 && cmd[3] == 0xec && cmd[5] == 12);
  assert(image.complete());
  char day[49];
  const char *expected[] = {"03:00-04:00,05:30-08:30,16:00-21:30", "05:30-08:30,16:00-21:30",
                            "06:00-21:30", "05:30-08:30,16:00-21:30", "05:30-08:30,16:00-21:30",
                            "17:00-18:00,18:30-19:00,20:00-22:00", "07:30-22:00"};
  for (unsigned d = 0; d < 7; ++d) {
    Chrono::dayText(image, d, day);
    assert(runs(day) == expected[d]);
    uint16_t words[6];
    assert(Chrono::encodeDay(day, 48, words));
    for (unsigned r = 0; r < 6; ++r) assert(words[r] == Chrono::reg(image, Chrono::WeekA + d * 6 + r));
  }
  char json[480];
  assert(Chrono::stateJson(image, json, sizeof(json)));
  assert(std::string(json).find("{\"t1\":19.0,\"t2\":21.0,\"days\":[\"") == 0);
  assert(!Chrono::stateJson(image, json, 40));

  unsigned dayIndex;
  uint16_t words[6];
  std::string cmdText = std::string("5:") + std::string(34, '1') + "22" + std::string(12, '1');
  assert(Chrono::parseDayCommand(cmdText.c_str(), cmdText.size(), dayIndex, words));
  assert(dayIndex == 5 && words[4] == 0x55A5 && words[0] == 0x5555);
  for (auto bad : {std::string("7:") + std::string(48, '1'), std::string("5:") + std::string(47, '1'),
                   std::string("5:") + std::string(47, '1') + "3", std::string("5-") + std::string(48, '1')})
    assert(!Chrono::parseDayCommand(bad.c_str(), bad.size(), dayIndex, words));

  uint16_t tenths;
  assert(Chrono::parseTemperature("19", 2, tenths) && tenths == 190);
  assert(Chrono::parseTemperature("21.5", 4, tenths) && tenths == 215);
  assert(Chrono::parseTemperature("19.00", 5, tenths) && tenths == 190);
  for (auto bad : {"19.3", "4.5", "30.5", "", "abc", "19.", "-5", "1e2", "19.05"})
    assert(!Chrono::parseTemperature(bad, strlen(bad), tenths));

  Chrono::Writer writer;
  assert(writer.beginDay(5, words));
  assert(!writer.beginTemperature(Chrono::T1, 190));
  unsigned n = 0;
  while (writer.take(cmd)) {
    const uint16_t address = (uint16_t(cmd[2]) << 8) | cmd[3];
    assert(cmd[1] == 6);
    assert(address == (n < 6 ? 0x04ec : 0x0516) + n % 6);
    assert(((uint16_t(cmd[4]) << 8) | cmd[5]) == words[n % 6]);
    ++n;
  }
  assert(n == 12 && !writer.busy());
  assert(!writer.beginTemperature(0x0525, 190));
  assert(writer.beginTemperature(Chrono::T2, 215));
  assert(writer.take(cmd) && cmd[2] == 0x04 && cmd[3] == 0xcd && cmd[5] == 215 && !writer.take(cmd));
  puts("Chrono tests passed");
}
