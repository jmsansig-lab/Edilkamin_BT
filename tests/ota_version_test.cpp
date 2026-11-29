#include "OtaUpdate.h"
#include <assert.h>
#include <stdio.h>
#include <string>

int main() {
  unsigned v[3];
  assert(OtaVersion::parse("3.4.1", v) && v[0] == 3 && v[1] == 4 && v[2] == 1);
  assert(OtaVersion::parse("10", v) && v[0] == 10 && v[1] == 0);
  for (auto bad : {"", "3..1", "3.4.1.2", "v3.4", "3.4.", ".3", "12345"})
    assert(!OtaVersion::parse(bad, v));
  assert(OtaVersion::compare("3.4.1", "3.4.0") > 0);
  assert(OtaVersion::compare("3.4.0", "3.4.0") == 0);
  assert(OtaVersion::compare("3.10.0", "3.9.9") > 0);
  assert(OtaVersion::compare("3.3.2", "3.4") < 0);
  assert(OtaVersion::compare("garbage", "3.4.0") < 0);
  uint8_t d[32];
  std::string hex(64, 'a');
  assert(OtaVersion::hexDigest(hex.c_str(), d) && d[0] == 0xaa && d[31] == 0xaa);
  hex[10] = 'g';
  assert(!OtaVersion::hexDigest(hex.c_str(), d));
  assert(!OtaVersion::hexDigest("abc", d));
  char json[200];
  assert(OtaVersion::stateJson(json, sizeof(json), "3.4.1", "", false, -1));
  assert(std::string(json) == "{\"installed_version\":\"3.4.1\",\"latest_version\":\"3.4.1\",\"in_progress\":false,\"update_percentage\":null}");
  assert(OtaVersion::stateJson(json, sizeof(json), "3.4.1", "3.4.2", true, 40));
  assert(std::string(json).find("\"in_progress\":true,\"update_percentage\":40}") != std::string::npos);
  assert(!OtaVersion::stateJson(json, 20, "3.4.1", "3.4.2", false, -1));
  puts("OTA version tests passed");
}
