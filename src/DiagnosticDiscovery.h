#pragma once
#include "Diagnostics.h"
#include "TechMenu.h"
#include "UserSettings.h"
#include <ArduinoJson.h>
#include <stdio.h>
#include <string.h>

namespace DiagnosticDiscovery {
inline void topic(char *out, size_t size, unsigned id, const char *suffix) {
  snprintf(out, size, "edilkamin/322707E4/%s/%s", Diagnostics::fields[id].key, suffix);
}
inline void configTopic(char *out, size_t size, unsigned id) {
  snprintf(out, size, "homeassistant/%s/edilkamin_322707E4_%s/config",
           Diagnostics::binary(id) ? "binary_sensor" : "sensor", Diagnostics::fields[id].key);
}
inline void availability(JsonDocument &config, const char *dataTopic = nullptr) {
  config["availability_mode"] = "all";
  JsonArray list = config["availability"].to<JsonArray>();
  JsonObject bridge = list.add<JsonObject>();
  bridge["topic"] = "edilkamin/322707E4/bridge/availability";
  bridge["payload_available"] = "ONLINE";
  bridge["payload_not_available"] = "OFFLINE";
  if (dataTopic) {
    JsonObject data = list.add<JsonObject>();
    data["topic"] = dataTopic;
    data["payload_available"] = "ONLINE";
    data["payload_not_available"] = "OFFLINE";
  }
}
inline void device(JsonDocument &config) {
  config["device"]["identifiers"].to<JsonArray>().add("322707E4");
  config["entity_category"] = "diagnostic";
}
inline void build(JsonDocument &config, unsigned id) {
  config.clear();
  const Diagnostics::Field &f = Diagnostics::fields[id];
  char buffer[120];
  config["name"] = f.name;
  snprintf(buffer, sizeof(buffer), "322707E4_edilkamin_%s", f.key);
  config["unique_id"] = buffer;
  topic(buffer, sizeof(buffer), id, "state");
  config["state_topic"] = buffer;
  device(config);
  if (f.unit) {
    config["unit_of_measurement"] = f.unit;
    if (id == Diagnostics::ServiceHours) {
      // Counts down to the next service, so never "total_increasing".
      config["device_class"] = "duration";
      config["state_class"] = "measurement";
    } else if (id == Diagnostics::ServiceInterval) {
      config["device_class"] = "duration";
    } else if (!strcmp(f.unit, "h")) {
      config["device_class"] = "duration";
      config["state_class"] = "total_increasing";
    } else if (!strcmp(f.unit, "s") || !strcmp(f.unit, "min")) {
      config["device_class"] = "duration";
      config["state_class"] = "measurement";
    } else {
      // Live combustion values: regular sensors, not diagnostics.
      config.remove("entity_category");
      config["state_class"] = "measurement";
      if (!strcmp(f.unit, "\u00b0C")) config["device_class"] = "temperature";
      else if (!strcmp(f.unit, "rpm") || !strcmp(f.unit, "%")) config["icon"] = "mdi:fan";
      else if (!strcmp(f.unit, "Pa")) config["device_class"] = "pressure";
      else if (!strcmp(f.unit, "Hz")) config["device_class"] = "frequency";
      else if (!strcmp(f.unit, "V")) config["device_class"] = "voltage";
      else if (!strcmp(f.unit, "dBm")) config["device_class"] = "signal_strength";
      else config["icon"] = "mdi:gauge";
    }
  }
  topic(buffer, sizeof(buffer), id, "availability");
  availability(config, buffer);
}
// Writable settings: entity_category "config". The state and availability
// topics are the ones of the matching diagnostic (single source of truth).
inline void setting(JsonDocument &config, unsigned id) {
  config.clear();
  char buffer[120];
  const bool pellet = id == Diagnostics::PelletQuantity;
  const UserSettings::Setting *user = UserSettings::find(id);
  config["name"] = user ? Diagnostics::fields[id].name
                 : pellet ? "Quantit\u00e9 pellets" : "D\u00e9lai de standby";
  snprintf(buffer, sizeof(buffer), "322707E4_edilkamin_%s_setting", Diagnostics::fields[id].key);
  config["unique_id"] = buffer;
  topic(buffer, sizeof(buffer), id, "state");
  config["state_topic"] = buffer;
  topic(buffer, sizeof(buffer), id, "set");
  config["command_topic"] = buffer;
  config["optimistic"] = false;
  config["retain"] = false;
  config["device"]["identifiers"].to<JsonArray>().add("322707E4");
  config["entity_category"] = "config";
  if (user) {
    config["icon"] = user->icon;
    if (!user->toggle) {
      const double scale = user->tenths ? 10.0 : 1.0;
      config["unit_of_measurement"] = Diagnostics::fields[id].unit;
      config["min"] = user->min / scale;
      config["max"] = user->max / scale;
      config["step"] = user->step / scale;
      config["mode"] = "box";
    }
  } else if (pellet) {
    config["icon"] = "mdi:grain";
    JsonArray options = config["options"].to<JsonArray>();
    options.add("Bas");
    options.add("Moyen");
    options.add("Haut");
  } else {
    config["icon"] = "mdi:timer-sand";
    config["device_class"] = "duration";
    config["unit_of_measurement"] = "s";
    config["min"] = 60;
    config["max"] = 1800;
    config["step"] = 30;
    config["mode"] = "box";
  }
  topic(buffer, sizeof(buffer), id, "availability");
  availability(config, buffer);
}
inline void settingConfigTopic(char *out, size_t size, unsigned id) {
  snprintf(out, size, "homeassistant/%s/edilkamin_322707E4_%s/config",
           id == Diagnostics::PelletQuantity ? "select"
           : UserSettings::find(id) && UserSettings::find(id)->toggle ? "switch" : "number",
           Diagnostics::fields[id].key);
}
inline bool isSetting(unsigned id) {
  return id == Diagnostics::PelletQuantity || id == Diagnostics::StandbyDelay ||
         UserSettings::find(id);
}
inline void techTopic(char *out, size_t size, unsigned id, const char *suffix) {
  snprintf(out, size, "edilkamin/322707E4/%s/%s", TechMenu::params[id].key, suffix);
}
inline void techConfigTopic(char *out, size_t size, unsigned id) {
  snprintf(out, size, "homeassistant/sensor/edilkamin_322707E4_%s/config",
           TechMenu::params[id].key);
}
// Technical menu values: read-only diagnostics, no statistics (constants).
inline void tech(JsonDocument &config, unsigned id) {
  config.clear();
  const TechMenu::Param &p = TechMenu::params[id];
  char buffer[120];
  config["name"] = p.name;
  snprintf(buffer, sizeof(buffer), "322707E4_edilkamin_%s", p.key);
  config["unique_id"] = buffer;
  techTopic(buffer, sizeof(buffer), id, "state");
  config["state_topic"] = buffer;
  device(config);
  if (p.unit) {
    config["unit_of_measurement"] = p.unit;
    if (!strcmp(p.unit, "\u00b0C")) config["device_class"] = "temperature";
    else if (!strcmp(p.unit, "s") || !strcmp(p.unit, "min")) config["device_class"] = "duration";
    else if (!strcmp(p.unit, "rpm")) config["icon"] = "mdi:fan";
    else config["icon"] = "mdi:percent";
  } else {
    config["icon"] = "mdi:gauge";
  }
  techTopic(buffer, sizeof(buffer), id, "availability");
  availability(config, buffer);
}
inline void button(JsonDocument &config, bool alarm) {
  config.clear();
  config["name"] = alarm ? "Alarm quittieren" : "Diagnose aktualisieren";
  config["unique_id"] = alarm ? "322707E4_edilkamin_alarm_reset" : "322707E4_edilkamin_diagnostics_refresh";
  config["command_topic"] = alarm ? "edilkamin/322707E4/alarm_reset/set" : "edilkamin/322707E4/diagnostics/refresh";
  config["payload_press"] = "PRESS";
  config["retain"] = false;
  config["icon"] = alarm ? "mdi:alarm-check" : "mdi:refresh";
  device(config);
  availability(config, alarm ? "edilkamin/322707E4/alarm_reset/availability" : nullptr);
}
// No confirmation exists in an MQTT button: the dashboard adds it, and the
// firmware only accepts the exact payload "RESET".
inline void maintenanceButton(JsonDocument &config) {
  config.clear();
  config["name"] = "Remise \u00e0 z\u00e9ro entretien";
  config["unique_id"] = "322707E4_edilkamin_maintenance_reset";
  config["command_topic"] = "edilkamin/322707E4/maintenance_reset/set";
  config["payload_press"] = "RESET";
  config["retain"] = false;
  config["icon"] = "mdi:wrench-check";
  config["entity_category"] = "config";
  device(config);
  availability(config, nullptr);
}
// v3.4.4: writes the ESP's local time (NTP, Europe/Paris) into the stove clock.
inline void clockButton(JsonDocument &config) {
  config.clear();
  config["name"] = "Mettre le po\u00eale \u00e0 l'heure";
  config["unique_id"] = "322707E4_edilkamin_stove_clock_sync";
  config["command_topic"] = "edilkamin/322707E4/stove_clock/set";
  config["payload_press"] = "SYNC";
  config["retain"] = false;
  config["icon"] = "mdi:clock-check-outline";
  config["entity_category"] = "config";
  device(config);
  availability(config, nullptr);
}
// v3.4.5: outcome of each clock write, e.g. "0316:OK 0317:OK 0318:EXC02 0319:OK".
static const char *const ClockResultTopic = "edilkamin/322707E4/stove_clock/result";
inline void clockResultSensor(JsonDocument &config) {
  config.clear();
  config["name"] = "R\u00e9sultat mise \u00e0 l'heure";
  config["unique_id"] = "322707E4_edilkamin_stove_clock_result";
  config["state_topic"] = ClockResultTopic;
  config["icon"] = "mdi:clock-alert-outline";
  device(config);
  availability(config, nullptr);
}
// v3.4.0 stove chrono. State: edilkamin/322707E4/chrono/state (JSON, retained).
static const char *const ChronoStateTopic = "edilkamin/322707E4/chrono/state";
static const char *const ChronoAvailabilityTopic = "edilkamin/322707E4/chrono/availability";
inline void chronoSensor(JsonDocument &config) {
  config.clear();
  config["name"] = "Chrono planning";
  config["unique_id"] = "322707E4_edilkamin_chrono_planning";
  config["state_topic"] = ChronoStateTopic;
  // State = T2 hours per week; the whole week is in the attributes.
  config["value_template"] =
      "{{ ((value_json.days | join('') | list | select('eq', '2') | list | length) / 2) | round(1) }}";
  config["json_attributes_topic"] = ChronoStateTopic;
  config["unit_of_measurement"] = "h";
  config["icon"] = "mdi:calendar-clock";
  config["device"]["identifiers"].to<JsonArray>().add("322707E4");
  availability(config, ChronoAvailabilityTopic);
}
inline void chronoNumber(JsonDocument &config, bool t2) {
  config.clear();
  config["name"] = t2 ? "Chrono T2" : "Chrono T1";
  config["unique_id"] = t2 ? "322707E4_edilkamin_chrono_t2" : "322707E4_edilkamin_chrono_t1";
  config["command_topic"] = t2 ? "edilkamin/322707E4/chrono_t2/set" : "edilkamin/322707E4/chrono_t1/set";
  config["state_topic"] = ChronoStateTopic;
  config["value_template"] = t2 ? "{{ value_json.t2 }}" : "{{ value_json.t1 }}";
  config["min"] = 5;
  config["max"] = 30;
  config["step"] = 0.5;
  config["mode"] = "box";
  config["unit_of_measurement"] = "°C";
  config["device_class"] = "temperature";
  config["retain"] = false;
  config["icon"] = t2 ? "mdi:thermometer-chevron-up" : "mdi:thermometer-chevron-down";
  config["device"]["identifiers"].to<JsonArray>().add("322707E4");
  availability(config, ChronoAvailabilityTopic);
}
inline void result(JsonDocument &config) {
  config.clear();
  config["name"] = "Alarm acknowledgment status";
  config["unique_id"] = "322707E4_edilkamin_alarm_reset_result";
  config["state_topic"] = "edilkamin/322707E4/alarm_reset_result/state";
  device(config);
  availability(config);
}
} // namespace DiagnosticDiscovery
