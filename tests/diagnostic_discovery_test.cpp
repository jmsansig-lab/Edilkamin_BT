#include "DiagnosticDiscovery.h"
#include "SensorDiscovery.h"
#include <assert.h>
#include <fstream>
#include <iterator>
#include <set>
#include <string>

int main() {
  std::set<std::string> ids, topics;
  for (unsigned i = 0; i < Diagnostics::Count; ++i) {
    JsonDocument config;
    DiagnosticDiscovery::build(config, i);
    std::string payload; serializeJson(config, payload);
    assert(payload.size() + 120 < 2048);
    assert(ids.insert(config["unique_id"].as<std::string>()).second);
    char topic[120]; DiagnosticDiscovery::configTopic(topic, sizeof(topic), i);
    assert(topics.insert(topic).second);
    assert((strstr(topic, "/binary_sensor/") != nullptr) == Diagnostics::binary(i));
    assert(!Diagnostics::binary(i) || !DiagnosticDiscovery::isSetting(i));
    const char *unit = Diagnostics::fields[i].unit;
    const bool live = unit && strcmp(unit, "h") && strcmp(unit, "s") && strcmp(unit, "min");
    assert(live ? config["entity_category"].isNull()
                : config["entity_category"] == "diagnostic");
    assert(config["command_topic"].isNull());
    DiagnosticDiscovery::topic(topic, sizeof(topic), i, "availability");
    assert(config["availability"][1]["topic"].as<std::string>() == topic);
    if (Diagnostics::fields[i].kind == Diagnostics::Text) {
      assert(config["state_class"].isNull());
      assert(config["unit_of_measurement"].isNull());
    }
  }
  {
    JsonDocument c;
    DiagnosticDiscovery::build(c, Diagnostics::StandbyDelay);
    assert(c["device_class"] == "duration" && c["state_class"] == "measurement");
    DiagnosticDiscovery::build(c, Diagnostics::WorkingHoursP1);
    assert(c["state_class"] == "total_increasing");
    DiagnosticDiscovery::build(c, Diagnostics::FumesTarget);
    assert(c["device_class"] == "temperature" && c["unit_of_measurement"] == "\u00b0C");
    DiagnosticDiscovery::build(c, Diagnostics::ExtractorSpeed);
    assert(c["device_class"].isNull() && c["unit_of_measurement"] == "rpm");
  }
  {
    JsonDocument c;
    DiagnosticDiscovery::setting(c, Diagnostics::PelletQuantity);
    assert(c["entity_category"] == "config" && c["options"].size() == 3);
    assert(c["command_topic"] == "edilkamin/322707E4/pellet_quantity/set");
    assert(c["state_topic"] == "edilkamin/322707E4/pellet_quantity/state");
    assert(ids.insert(c["unique_id"].as<std::string>()).second);
    DiagnosticDiscovery::setting(c, Diagnostics::StandbyDelay);
    assert(c["min"] == 60 && c["max"] == 1800 && c["step"] == 30);
    assert(c["command_topic"] == "edilkamin/322707E4/standby_delay/set");
    assert(ids.insert(c["unique_id"].as<std::string>()).second);
    char t[120];
    DiagnosticDiscovery::settingConfigTopic(t, sizeof(t), Diagnostics::PelletQuantity);
    assert(!strcmp(t, "homeassistant/select/edilkamin_322707E4_pellet_quantity/config"));
    for (unsigned i = 0; i < UserSettings::Count; ++i) {
      const auto &u = UserSettings::settings[i];
      DiagnosticDiscovery::setting(c, u.id);
      std::string payload; serializeJson(c, payload);
      assert(payload.size() + 120 < 2048);
      assert(c["entity_category"] == "config" && c["retain"] == false);
      assert(ids.insert(c["unique_id"].as<std::string>()).second);
      assert(c["min"].isNull() == u.toggle);
      DiagnosticDiscovery::settingConfigTopic(t, sizeof(t), u.id);
      assert(strstr(t, u.toggle ? "/switch/" : "/number/"));
      // Only user parameters and the room hysteresis may ever be listed.
      const uint16_t reg = Diagnostics::fields[u.id].reg;
      assert((reg >= 0x0523 && reg <= 0x0538) || reg == 0x0579);
    }
    DiagnosticDiscovery::setting(c, Diagnostics::RoomHysteresis);
    assert(c["min"] == 0.5 && c["max"] == 2.0 && c["step"] == 0.1);
    DiagnosticDiscovery::build(c, Diagnostics::ServiceHours);
    assert(c["state_class"] == "measurement");
    for (unsigned i = 0; i < TechMenu::Count; ++i) {
      DiagnosticDiscovery::tech(c, i);
      assert(c["entity_category"] == "diagnostic");
      assert(c["state_class"].isNull());
      assert(ids.insert(c["unique_id"].as<std::string>()).second);
    }
    DiagnosticDiscovery::build(c, Diagnostics::Leonardo);
    assert(c["entity_category"].isNull() && c["icon"] == "mdi:gauge");
  }
  for (bool alarm : {false, true}) {
    JsonDocument config; DiagnosticDiscovery::button(config, alarm);
    assert(config["payload_press"] == "PRESS");
    assert(config["retain"] == false);
    assert(config["entity_category"] == "diagnostic");
    assert(config["availability"].size() == (alarm ? 2 : 1));
    assert(ids.insert(config["unique_id"].as<std::string>()).second);
  }
  // v3.6.1: a diagnostic must never share the state topic of a main entity.
  for (const char *path : {"src/main.cpp", "src/Helper.h", "src/FanDiscovery.h"}) {
    std::ifstream file(path);
    assert(file);
    const std::string code((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    for (unsigned i = 0; i < Diagnostics::Count; ++i)
      assert(code.find(std::string("322707E4/") + Diagnostics::fields[i].key + "/state") == std::string::npos);
  }
  for (unsigned i = 0; i < Diagnostics::Count; ++i)
    for (unsigned j = 0; j < SensorDiscovery::Count; ++j) {
      char a[120], b[120];
      DiagnosticDiscovery::topic(a, sizeof(a), i, "state");
      SensorDiscovery::topic(b, sizeof(b), static_cast<SensorDiscovery::Id>(j), "state");
      assert(strcmp(a, b));
    }
  puts("Diagnostic discovery tests passed");
}
