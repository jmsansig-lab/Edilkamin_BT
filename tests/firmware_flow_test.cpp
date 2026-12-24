#include "Helper.h"
#include "FanControl.h"
#include "StoveProtocol.h"
#include "SensorDiscovery.h"
#include "ModbusResponse.h"
#include "Diagnostics.h"
#include "DiagnosticDiscovery.h"
#include "AlarmReset.h"
#include "BleFrame.h"
#include "RegisterScan.h"
#include "ScanDiscovery.h"
#include "AlarmLog.h"
#include "TechMenu.h"
#include "Chrono.h"
#include "StoveClock.h"
#include "UserSettings.h"
#include <assert.h>
#include <map>
#include <string>
#include <vector>
#include <initializer_list>

struct String : std::string {
  using std::string::string;
  String(const std::string &value) : std::string(value) {}
  size_t write(uint8_t c) { push_back(static_cast<char>(c)); return 1; }
  size_t write(const uint8_t *data, size_t size) {
    append(reinterpret_cast<const char *>(data), size); return size;
  }
};
#define F(x) x
#define debug(...)
#define debugln(...)
struct WiFiClient {};
struct PubSubClient {
  std::map<std::string, std::string> states;
  std::map<std::string, bool> retained;
  explicit PubSubClient(WiFiClient &) {}
  bool publish(const char *topic, const char *value, bool retain = false) {
    states[topic] = value;
    retained[topic] = retain;
    return true;
  }
};
struct Transport {
  std::vector<std::vector<byte>> writes;
  bool working = true;
  bool disconnected = false;
  bool writeValue(const byte *data, size_t) {
    if (!working) return false;
    writes.emplace_back(data, data + (data[1] == 0x10 ? 9 : 6));
    return true;
  }
  void disconnect() { disconnected = true; }
} transport;
Transport *pRemoteCharacteristicWrite = &transport, *pClient = &transport;
Helper h;
bool doBtConnect = true, bleConnected = true;
bool bleRequestPending = false;
unsigned long fakeMillis = 0;
unsigned long millis() { return fakeMillis; }
void hexDebug(byte *, size_t) {}
// Only encryption/physical transport is mocked; production protocol validation,
// MQTT callback, queue selection and response processing are compiled below.
size_t Helper::createBtPacket(byte *cmd, size_t len, byte *out) {
  memset(out, 0, 32);
  memcpy(out, cmd, len);
  return 32;
}
bool Helper::aesDecrypt(const byte *input, byte *output, size_t length) {
  memcpy(output, input, length);
  return true;
}
#include "firmware_under_test.inc"

static void reset() {
  for (auto &entry : btWriteQueue) entry.name = Helper::NO_CMD;
  controlTransaction.cancel();
  alarmReset = AlarmReset::Transaction();
  diagnosticNext = Diagnostics::Count;
  techNext = TechMenu::Blocks;
  chronoNext = Chrono::Blocks;
  chronoWriter.cancel();
  chronoImage = Chrono::Image();
  chronoSeen = chronoValid = false;
  chronoWritten = chronoRetryPending = chronoRetryUsed = false;
  memset(techSeen, 0, sizeof(techSeen));
  memset(techValid, 0, sizeof(techValid));
  currentDiagnostic = -1;
  bleMtu = 300;
  operatingStateKnown = false;
  memset(diagnosticSeen, 0, sizeof(diagnosticSeen));
  memset(diagnosticValid, 0, sizeof(diagnosticValid));
  fanRefreshStep = fanRefreshComplete;
  fans = FanControl();
  fans.setEquipment(3);
  fans.setRelax(false);
  fans.updatePair(2, 3);
  fan1PowerValid = fan1PowerFresh = true;
  currentFan1Level = 6;
  currentPowerLevel = 2;
  automatic = false;
  mqttClient.states.clear();
  transport.writes.clear();
  transport.working = true;
  transport.disconnected = false;
  memset(sensorSeen, 0, sizeof(sensorSeen));
  memset(sensorValid, 0, sizeof(sensorValid));
  scanner = RegisterScan::Scanner();
  scanAnnounced = false;
  currentScanChunk = -1;
  alarmLogIndex = alarmLogCount = alarmLogReadIndex = alarmLogRequestedIndex = -1;
  alarmLogPending = false;
  alarmHistoryNext = AlarmLog::HistoryGroups;
  bleConnected = true;
}
static void mqtt(const char *topic, const std::string &value) {
  mqttCallback(String("edilkamin/322707E4/") + topic,
               reinterpret_cast<byte *>(const_cast<char *>(value.data())), value.size());
}
static void sent(std::initializer_list<byte> command) {
  assert(!transport.writes.empty());
  assert(transport.writes.back() == std::vector<byte>(command));
}
static bool reply(std::initializer_list<byte> frame, bool corrupt = false) {
  byte buffer[BleFrame::MaxSize] = {};
  const size_t length = ((frame.size() + 22) / 16 + 1) * 16;
  assert(length <= sizeof(buffer));
  memcpy(buffer + 20, frame.begin(), frame.size());
  const auto crc = Modbus::crc16(buffer + 20, frame.size());
  buffer[20 + frame.size()] = (crc & 0xff) ^ (corrupt ? 1 : 0);
  buffer[21 + frame.size()] = crc >> 8;
  return processBtResponseData(buffer, length);
}
static std::string state(const char *suffix) {
  return mqttClient.states[std::string("edilkamin/322707E4/") + suffix];
}
// Reply to the counters block 0x0334..0x033A, alarm header last.
bool replyBlock(std::vector<byte> frame) {
  byte buffer[BleFrame::MaxSize] = {};
  memcpy(buffer + 20, frame.data(), frame.size());
  const auto crc = Modbus::crc16(buffer + 20, frame.size());
  buffer[20 + frame.size()] = crc & 0xff;
  buffer[21 + frame.size()] = crc >> 8;
  return processBtResponseData(buffer, ((frame.size() + 22) / 16 + 1) * 16);
}
bool replyCounters(byte index, byte count) {
  return replyBlock({1, 3, 14, 6, 0x72, 2, 0x9a, 2, 0x67, 4, 0x0d, 1, 0xa1, 1, 0x28, index, count});
}

int main() {
  reset();
  for (auto topic : {"hvac_mode/set", "automatic_mode/set", "relax/set",
                     "chrono_mode/set", "standby/set", "bluetooth/set",
                     "fan_mode/set", "preset_mode/set", "target_temperature/set"}) {
    mqtt(topic, "garbage");
    assert(!writeQueueHasElements());
    mqtt(topic, "");
    assert(!writeQueueHasElements());
  }
  mqtt("hvac_mode/set", std::string("heat\0off", 8));
  assert(!writeQueueHasElements());
  for (auto value : {"24", "24.0", "24.00"}) {
    mqtt("target_temperature/set", value);
    assert(writeBtData());
    sent({1, 6, 5, 37, 0, 240});
    assert(reply({1, 6, 5, 37, 0, 240}));
    assert(state("target_temperature/state") == "24.0");
  }
  mqtt("target_temperature/set", "24.50");
  assert(writeBtData()); sent({1, 6, 5, 37, 0, 245});
  assert(reply({1, 6, 5, 37, 0, 245}));
  mqtt("standby/set", "ON");
  assert(writeBtData()); sent({1, 6, 5, 44, 1, 0});
  assert(reply({1, 6, 5, 44, 1, 0}));
  assert(state("standby/state") == "ON");

  reset();
  mqtt("hvac_mode/set", "heat");
  mqtt("chrono_mode/set", "ON");
  assert(writeBtData()); sent({1, 3, 3, 28, 0, 1});
  mqtt("hvac_mode/set", "off"); // Must remain behind the older Chrono request.
  assert(!reply({1, 3, 2, 4, 0xa0}, true)); // No transition on a bad CRC.
  assert(controlTransaction.pending());
  assert(reply({1, 3, 2, 4, 0xa0}));
  fanRefreshStep = 0; // A fan refresh cannot interrupt a prepared shared write.
  assert(writeBtData()); sent({1, 6, 3, 28, 4, 0xa1});
  assert(reply({1, 6, 3, 28, 4, 0xa1}));
  assert(state("hvac_mode/state") == "heat");
  fanRefreshStep = fanRefreshComplete;
  assert(writeBtData()); sent({1, 3, 5, 34, 0, 1});
  assert(reply({1, 3, 2, 9, 0}));
  assert(writeBtData()); sent({1, 6, 5, 34, 9, 1});
  assert(reply({1, 6, 5, 34, 9, 1}));
  assert(writeBtData()); sent({1, 3, 3, 28, 0, 1});
  assert(reply({1, 3, 2, 0x55, 0xff}));
  assert(writeBtData()); sent({1, 6, 3, 28, 0x55, 0xfe});
  assert(reply({1, 6, 3, 28, 0x55, 0xfe}));
  assert(state("hvac_mode/state") == "off");
  assert(!writeQueueHasElements());

  // AirKare: read-modify-write of bit 10 only, stove ON preserved.
  reset();
  mqtt("airkare/set", "maybe");
  assert(!writeQueueHasElements());
  mqtt("airkare/set", "ON");
  assert(writeBtData()); sent({1, 3, 3, 28, 0, 1});
  assert(reply({1, 3, 2, 0x00, 0x01}));
  assert(writeBtData()); sent({1, 6, 3, 28, 0x04, 0x01});
  assert(reply({1, 6, 3, 28, 0x04, 0x01}));
  assert(state("airkare/state") == "ON" && state("hvac_mode/state") == "heat");
  mqtt("airkare/set", "OFF");
  assert(writeBtData()); sent({1, 3, 3, 28, 0, 1});
  assert(reply({1, 3, 2, 0x04, 0x01}));
  assert(writeBtData()); sent({1, 6, 3, 28, 0x00, 0x01});
  assert(reply({1, 6, 3, 28, 0x00, 0x01}));
  assert(state("airkare/state") == "OFF" && state("hvac_mode/state") == "heat");
  // Stove OFF never clears AirKare.
  mqtt("hvac_mode/set", "off");
  assert(writeBtData()); sent({1, 3, 3, 28, 0, 1});
  assert(reply({1, 3, 2, 0x04, 0x01}));
  assert(writeBtData()); sent({1, 6, 3, 28, 0x04, 0x00});
  assert(reply({1, 6, 3, 28, 0x04, 0x00}));
  assert(state("airkare/state") == "ON" && state("hvac_mode/state") == "off");
  // Polled read publishes the AirKare state.
  queueBtCommand(Helper::READ_FIREPLACE_COMMANDS, h.readFireplaceCommands);
  assert(writeBtData()); assert(reply({1, 3, 2, 0x00, 0x01}));
  assert(state("airkare/state") == "OFF");

  reset();
  mqtt("chrono_mode/set", "OFF");
  assert(writeBtData());
  assert(reply({1, 0x83, 2})); // Unsupported register cancels the dependent write.
  assert(!controlTransaction.pending());
  assert(!writeBtData());
  mqtt("hvac_mode/set", "heat");
  assert(writeBtData());
  handleBtFailure(); // Timeout handler must cancel the same transaction.
  assert(!writeBtData());
  mqtt("hvac_mode/set", "heat");
  transport.working = false;
  assert(!writeBtData());
  assert(transport.disconnected && !controlTransaction.pending());

  reset();
  automatic = true;
  mqtt("preset_mode/set", "Man. P4");
  assert(writeBtData()); sent({1, 6, 5, 35, 0, 1});
  assert(!reply({1, 6, 5, 35, 1, 1})); // Wrong echo cannot unlock the power write.
  assert(reply({1, 6, 5, 35, 0, 1}));
  assert(!automatic);
  assert(writeBtData()); sent({1, 6, 5, 41, 6, 4});
  assert(reply({1, 6, 5, 41, 6, 4}));
  assert(state("preset_mode/state") == "Man. P4");
  mqtt("preset_mode/set", "Man. P1");
  assert(writeBtData());
  handleBtFailure();
  assert(!writeBtData()); // No power write after a missing Automatic-OFF echo.

  reset();
  queueBtCommand(Helper::READ_MAIN_ENV_TEMP, h.readMainEnvTemp);
  assert(writeBtData()); assert(reply({1, 3, 2, 1, 44}));
  assert(state("temperature/state") == "30.0");
  queueBtCommand(Helper::READ_MAIN_ENV_TEMP, h.readMainEnvTemp);
  assert(writeBtData()); assert(reply({1, 3, 2, 1, 0}));
  assert(state("temperature/state") == "25.6");
  queueBtCommand(Helper::READ_MAIN_ENV_TEMP, h.readMainEnvTemp);
  assert(writeBtData()); assert(reply({1, 3, 2, 0, 0}));
  assert(state("temperature/state") == "0.0");
  queueBtCommand(Helper::READ_FIREPLACE_COMMANDS, h.readFireplaceCommands);
  assert(writeBtData()); assert(reply({1, 3, 2, 4, 0x81}));
  assert(state("hvac_mode/state") == "heat");
  queueBtCommand(Helper::READ_ALARM, h.readAlarm);
  assert(writeBtData()); assert(reply({1, 3, 2, 12, 99}));
  assert(state("alarm_code/state") == "12");
  queueBtCommand(Helper::READ_WARNING_FLAGS, h.readWarningFlags);
  assert(writeBtData()); assert(reply({1, 3, 4, 0x10, 5, 0x80, 0x20}));
  assert(state("warning_flags/state") == "10058020");
  assert(state("pellet_reserve/state") == "ON");
  assert(state("maintenance_due/state") == "ON");
  assert(state("pellet_level/state") == "Reserve");
  queueBtCommand(Helper::READ_WARNING_FLAGS, h.readWarningFlags);
  assert(writeBtData()); assert(reply({1, 3, 4, 0x10, 1, 0x80, 0x20}));
  assert(state("pellet_reserve/state") == "OFF");
  assert(state("pellet_level/state") == "Ok");
  queueBtCommand(Helper::READ_CANALIZED_2, h.readCanalized2);
  assert(writeBtData()); assert(reply({1, 3, 2, 1, 44}));
  assert(state("channel2_temperature/state") == "30.0");
  assert(sensorSeen[SensorDiscovery::Channel2] && sensorValid[SensorDiscovery::Channel2]);
  queueBtCommand(Helper::READ_CANALIZED_2, h.readCanalized2);
  assert(writeBtData()); assert(reply({1, 0x83, 2}));
  assert(state("channel2_temperature/availability") == "OFFLINE");
  assert(!sensorValid[SensorDiscovery::Channel2]);
  queueBtCommand(Helper::READ_CANALIZED_3, h.readCanalized3);
  assert(writeBtData()); assert(reply({1, 3, 2, 0, 215}));
  assert(state("channel3_temperature/state") == "21.5");
  queueBtCommand(Helper::READ_FIREPLACE_MAIN_STATUS, h.readFireplaceMainStatus);
  assert(writeBtData()); assert(reply({1, 3, 2, 0, 5}));
  assert(state("status/state") == "Final cleaning");
  assert(state("status_code/state") == "5/0");
  queueBtCommand(Helper::READ_FIREPLACE_MAIN_STATUS, h.readFireplaceMainStatus);
  assert(writeBtData()); assert(reply({1, 3, 2, 9, 123}));
  assert(state("status/state") == "Unknown (main=123, sub=9)");

  reset();
  mqtt("diagnostics/refresh", "invalid");
  assert(!writeQueueHasElements());
  mqtt("diagnostics/refresh", "PRESS");
  assert(writeBtData()); sent({1, 3, 0, 0x0a, 0, 8});
  assert(!reply({1,3,16,'2','1','4','3','6','5','8','7',0,0,0,0,0,0,0,0}, true));
  assert(!diagnosticSeen[Diagnostics::MotherboardSerial]);
  assert(reply({1,3,16,'2','1','4','3','6','5','8','7',0,0,0,0,0,0,0,0}));
  assert(state("motherboard_serial/state") == "12345678");
  assert(writeBtData()); sent({1,3,0,0x12,0,8});
  assert(reply({1,3,16,'X','L','3','0','0','2','2',' ', '0','.',0,0,0,0,0,0}));
  assert(state("motherboard_name/state") == "LX0320 2.0");
  publishDiagnosticDiscovery();
  JsonDocument config;
  assert(!deserializeJson(config, mqttClient.states["homeassistant/sensor/edilkamin_322707E4_motherboard_name/config"]));
  assert(config["entity_category"] == "diagnostic");
  assert(config["state_topic"] == "edilkamin/322707E4/motherboard_name/state");
  // A real Modbus exception on a long read still fits a 32-byte notification.
  assert(writeBtData()); sent({1,3,0,0x1a,0,8});
  assert(reply({1,0x83,2}));
  assert(!diagnosticValid[Diagnostics::MotherboardBootloader]);
  assert(writeBtData()); sent({1,3,0,0x22,0,8});

  reset();
  bleMtu = 23;
  mqtt("diagnostics/refresh", "PRESS");
  assert(!writeBtData());
  assert(transport.writes.empty() && diagnosticNext == Diagnostics::Count);

  reset();
  mqtt("diagnostics/refresh", "PRESS");
  assert(fans.request(2, 4));
  assert(writeBtData()); sent({1,6,5,42,2,4});
  assert(reply({1,6,5,42,2,4}));
  assert(diagnosticNext == 0); // User controls precede background diagnostics.

  reset();
  queueBtCommand(Helper::READ_FIREPLACE_STOVE_STATUS, h.readFireplaceStoveStatus);
  assert(writeBtData()); assert(reply({1,3,2,7,9}));
  assert(diagnosticValid[Diagnostics::OperationalDetail]);
  assert(diagnosticValid[Diagnostics::OperatingState] && operatingStateKnown);
  assert(state("alarm_reset/availability") == "ONLINE");
  queueBtCommand(Helper::READ_FIREPLACE_STOVE_STATUS, h.readFireplaceStoveStatus);
  assert(writeBtData()); assert(reply({1,0x83,2}));
  assert(!diagnosticValid[Diagnostics::OperationalDetail]);
  assert(!diagnosticValid[Diagnostics::OperatingState] && !operatingStateKnown);
  assert(state("alarm_reset/availability") == "OFFLINE");

  // Alarm log: header 0x033A (index 81, 80 entries) -> newest slot 80.
  reset();
  diagnosticNext = Diagnostics::LoggedAlarmCount; // same register as AlarmLogIndex
  assert(writeBtData()); sent({1,3,3,0x34,0,7});
  assert(replyCounters(81,80));
  assert(alarmLogPending && alarmLogIndex == 81 && alarmLogCount == 80);
  diagnosticNext = Diagnostics::Count;
  assert(writeQueueHasElements());
  assert(writeBtData()); sent({1,3,4,0x7c,0,4});
  assert(reply({1,3,8,0x52,0xfd,0x6a,0x02,0,0x15,0,0xff}));
  assert(state("last_alarm/state") == "Power outage");
  {
    JsonDocument attrs;
    assert(!deserializeJson(attrs, state("last_alarm/attributes")));
    assert(attrs["code"] == 21 && attrs["slot"] == 80);
    assert(attrs["date"] == "2026-05-11T22:06:53Z");
    assert(attrs["label_fr"] == "Coupure de courant");
    assert(attrs["logged_alarms"] == 80);
  }
  // v3.5.0 history: groups of slots 80-83, 76-79, 72-75, 68-71.
  for (byte step = 0; step < AlarmLog::HistoryGroups; ++step) {
    const uint16_t start = 0x033c + (20 - step) * 16;
    assert(state("alarm_history/state").empty());
    assert(writeBtData()); sent({1, 3, (byte)(start >> 8), (byte)start, 0, 16});
    std::vector<byte> frame = {1, 3, 32};
    for (byte i = 0; i < 4; ++i)
      for (byte b : {(byte)0x52, (byte)0xfd, (byte)0x6a, (byte)0x02, (byte)0, (byte)(4 * (20 - step) + i - 67), (byte)0, (byte)0xff})
        frame.push_back(b);
    byte buffer[BleFrame::MaxSize] = {};
    memcpy(buffer + 20, frame.data(), frame.size());
    const auto crc = Modbus::crc16(buffer + 20, frame.size());
    buffer[20 + frame.size()] = crc & 0xff;
    buffer[21 + frame.size()] = crc >> 8;
    assert(processBtResponseData(buffer, ((frame.size() + 22) / 16 + 1) * 16));
  }
  {
    JsonDocument history;
    assert(state("alarm_history/state").size() < 1900);
    assert(!deserializeJson(history, state("alarm_history/state")));
    assert(history["alarmes"].size() == 10);
    for (int i = 0; i < 10; ++i) assert(history["alarmes"][i]["code"] == 13 - i); // newest first
  }
  // Same header again: nothing new to read.
  diagnosticNext = Diagnostics::LoggedAlarmCount; // same register as AlarmLogIndex
  assert(writeBtData()); assert(replyCounters(81,80));
  diagnosticNext = Diagnostics::Count;
  assert(!alarmLogPending && !writeBtData());
  // A new alarm advances the ring index; a failed read is retried later.
  diagnosticNext = Diagnostics::LoggedAlarmCount; // same register as AlarmLogIndex
  assert(writeBtData()); assert(replyCounters(82,81));
  diagnosticNext = Diagnostics::Count;
  assert(writeBtData()); sent({1,3,4,0x80,0,4});
  handleBtFailure();
  assert(alarmLogRequestedIndex == -1 && alarmLogReadIndex == 81);
  // A failed history read stops there and starts over at the next refresh.
  reset();
  alarmLogReadIndex = 81; alarmLogCount = 100;
  startAlarmHistory(0); // the ring wraps: slots 0-3, then 96-99
  assert(writeBtData()); sent({1, 3, 3, 0x3c, 0, 16});
  assert(writeBtData()); sent({1, 3, 4, 0xbc, 0, 16});
  handleBtFailure();
  assert(!writeQueueHasElements() && alarmLogReadIndex == -1);

  // Board texts are read once an hour, live values at each refresh.
  reset();
  publishDiagnostic(Diagnostics::MotherboardName, "LX0320 1.2");
  fakeMillis += 6UL * 60 * 1000;
  diagnosticNext = Diagnostics::MotherboardName;
  assert(writeBtData()); sent({1, 3, 0, 0x1a, 0, 8}); // name skipped, still fresh
  assert(diagnosticUpdated[Diagnostics::MotherboardName] == fakeMillis);
  fakeMillis += diagnosticTextInterval;
  diagnosticNext = Diagnostics::MotherboardName;
  assert(writeBtData()); sent({1, 3, 0, 0x12, 0, 8});

  // v3.6.0: one block read publishes all its values. A missed reply keeps
  // them (bounded by diagnosticMaxAge), a refusal hides them.
  reset();
  diagnosticNext = Diagnostics::MotherboardHardwareRevision; // first field of 0x02F4..0x02FE
  {
    const unsigned first = diagnosticNext;
    assert(writeBtData()); sent({1, 3, 2, 0xf4, 0, 11});
    assert(replyBlock({1, 3, 22, 1, 0x20, 0, 0x10, 0, 90, 0, 0x41, 0, 0, 0, 0, 0, 0, 0, 0, 0, 25, 0, 0, 0, 0}));
    assert(state("easy_timer_active/state") == "ON" && state("relax_active/state") == "ON");
    assert(state("airkare_active/state") == "OFF" && state("room_temperature_missing/state") == "ON");
    assert(state("remote_present/state") == "ON" && state("app_present/state") == "OFF");
    assert(state("standby_entry/state") == "25" && state("cycle_time/state") == "90");
    diagnosticNext = first;
    assert(writeBtData());
    handleBtFailure();
    assert(diagnosticValid[Diagnostics::RelaxActive]);
    diagnosticNext = first;
    assert(writeBtData()); assert(reply({1, 0x83, 2}));
    assert(!diagnosticValid[Diagnostics::RelaxActive] && !diagnosticValid[Diagnostics::RemotePresent]);
  }
  // Reading the machine block keeps the alarm-reset gate up to date.
  assert(!operatingStateKnown);
  diagnosticNext = Diagnostics::OperationalPhase;
  assert(writeBtData()); sent({1, 3, 2, 0xe4, 0, 16});
  {
    std::vector<byte> frame = {1, 3, 32, 0, 4, 7, 0};
    frame.resize(35, 0);
    assert(replyBlock(frame));
  }
  assert(operatingStateKnown && operatingState == 7);
  // A whole refresh: 14 board texts, the blocks, technical menu and chrono.
  reset();
  refreshDiagnostics();
  {
    unsigned requests = 0;
    while (writeBtData()) ++requests;
    assert(requests == 14 + Diagnostics::BlockCount + TechMenu::Blocks + Chrono::Blocks);
  }

  reset();
  mqtt("alarm_reset/set", "invalid"); assert(!alarmReset.busy());
  mqtt("alarm_reset/set", "PRESS");
  assert(writeBtData()); sent({1,3,2,0xe5,0,1});
  assert(reply({1,3,2,0,0}));
  assert(state("alarm_reset_result/state") == "No active alarm");
  assert(!writeBtData()); // No write at all on a non-alarm stove.
  assert(transport.writes.size() == 1);

  reset();
  mqtt("alarm_reset/set", "PRESS");
  assert(writeBtData()); assert(reply({1,3,2,7,0}));
  assert(writeBtData()); sent({1,3,3,0x1c,0,1});
  assert(reply({1,3,2,0x55,0xa0}));
  assert(writeBtData()); sent({1,0x10,3,0x1c,0,1,2,0x55,0xa2});
  assert(!reply({1,0x10,3,0x1c,0,2}));
  assert(alarmReset.busy());
  assert(reply({1,0x10,3,0x1c,0,1}));
  assert(state("alarm_reset_result/state") == "Pending");
  assert(writeBtData()); sent({1,3,2,0xe5,0,1});
  assert(reply({1,3,2,0,0}));
  assert(writeBtData()); sent({1,3,2,0xe6,0,1});
  assert(reply({1,3,2,0,0}));
  assert(state("alarm_reset_result/state") == "Alarm cleared");
  assert(!writeBtData());
  assert(mqttClient.states.count("edilkamin/322707E4/hvac_mode/state") == 0);
  unsigned resetWrites = 0;
  for (const auto &write : transport.writes) if (write[1] == 0x10) ++resetWrites;
  assert(resetWrites == 1); // No implicit clear, pulse, retry or ignition.

  reset();
  mqtt("alarm_reset/set", "PRESS");
  assert(writeBtData()); assert(reply({1,3,2,7,0}));
  assert(writeBtData()); assert(reply({1,3,2,0,2}));
  assert(state("alarm_reset_result/state") == "Reset already set");
  assert(!writeBtData()); assert(transport.writes.size() == 2);

  reset();
  mqtt("alarm_reset/set", "PRESS");
  assert(writeBtData()); assert(reply({1,3,2,7,0}));
  assert(writeBtData()); assert(reply({1,3,2,0x55,0xa1}));
  assert(state("alarm_reset_result/state") == "Power command is on");
  assert(!writeBtData()); assert(transport.writes.size() == 2);

  reset();
  mqtt("alarm_reset/set", "PRESS");
  assert(writeBtData());
  handleBtFailure();
  assert(state("alarm_reset_result/state") == "Request failed");
  assert(!writeBtData());
  // ---- Read-only exploration scan ----
  reset();
  mqtt("scan/set", "garbage");
  assert(!scanner.active() && !writeQueueHasElements());
  fakeMillis = 1000;
  mqtt("scan/set", "ON");
  assert(scanner.active() && scanAnnounced && scanDiscoveryDirty);
  assert(state("scan/state") == "ON");
  publishScanDiscovery();
  assert(!scanDiscoveryDirty);
  {
    JsonDocument cfg;
    assert(!deserializeJson(cfg, mqttClient.states["homeassistant/switch/edilkamin_322707E4_scan/config"]));
    assert(cfg["command_topic"] == "edilkamin/322707E4/scan/set");
    assert(cfg["retain"] == false);
    assert(!deserializeJson(cfg, mqttClient.states["homeassistant/sensor/edilkamin_322707E4_scan_02b0/config"]));
    assert(cfg["state_topic"] == "edilkamin/322707E4/scan_02b0/state");
    assert(cfg["entity_category"] == "diagnostic");
    assert(cfg["name"] == "Exploration 0x02B0");
    assert(mqttClient.states.count("homeassistant/sensor/edilkamin_322707E4_scan_06f0/config") == 1);
  }
  // Slots alternate: first slot is the scan, second is the normal poll.
  assert(queueScanSlot());
  assert(!queueScanSlot());
  assert(writeBtData()); sent({1, 3, 0, 0x00, 0, 16});
  assert(currentScanChunk == 0);
  assert(reply({1, 3, 32, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09,
                0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15,
                0x16, 0x17, 0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f}));
  assert(state("scan_0000/state") ==
         "000102030405060708090A0B0C0D0E0F101112131415161718191A1B1C1D1E1F");
  assert(state("scan_progress/state") == "Passe 1 : 1/112");
  assert(currentScanChunk == -1);
  // A bad CRC is ignored and leaves the chunk value untouched.
  assert(queueScanSlot());
  assert(writeBtData()); sent({1, 3, 0, 0x10, 0, 16});
  assert(!reply({1, 3, 32, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9,
                 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9}, true));
  assert(mqttClient.states.count("edilkamin/322707E4/scan_0010/state") == 0);
  // A Modbus exception marks the chunk as failed (skipped after two failures).
  assert(reply({1, 0x83, 2}));
  assert(state("scan_0010/state") == "ERREUR");
  assert(!scanner.failed(1));
  // Every scan command is a function-3 read of 16 registers: never a write.
  for (const auto &write : transport.writes) {
    assert(write[1] == 3);
    assert(write[4] == 0 && write[5] == 16);
  }
  // Per-window budget: 6 scan slots, then only normal polls until newWindow().
  reset();
  mqtt("scan/set", "ON");
  unsigned scanSlots = 0;
  for (int i = 0; i < 40; ++i) {
    if (queueScanSlot()) {
      ++scanSlots;
      assert(writeBtData());
      assert(reply({1, 0x83, 2}));
    }
  }
  assert(scanSlots == RegisterScan::Scanner::ChunksPerWindow);
  scanner.newWindow();
  assert(queueScanSlot());
  // Small MTU: no scan request is ever sent.
  reset();
  bleMtu = 23;
  mqtt("scan/set", "ON");
  for (int i = 0; i < 10; ++i) assert(!queueScanSlot());
  assert(transport.writes.empty());
  // Not connected: the scan never takes the wake-up slot.
  reset();
  mqtt("scan/set", "ON");
  bleConnected = false;
  assert(!queueScanSlot());
  bleConnected = true;
  // OFF stops scheduling; CLEAR removes retained entities.
  mqtt("scan/set", "OFF");
  assert(!scanner.active() && state("scan/state") == "OFF");
  assert(state("scan_progress/state") == "Arrete");
  assert(!queueScanSlot());
  publishScanDiscovery();
  mqtt("scan/set", "CLEAR");
  assert(mqttClient.states["homeassistant/sensor/edilkamin_322707E4_scan_02b0/config"] == "");
  assert(!scanAnnounced);
  // A stale queued scan command with a forged write function is refused.
  reset();
  {
    byte forged[6] = {1, 6, 2, 0xb0, 0, 16};
    queueBtCommand(Helper::READ_SCAN, forged);
    assert(!writeBtData());
    assert(transport.writes.empty());
  }
  // HA restart re-announces the switch.
  reset();
  scanDiscoveryDirty = false;
  mqttCallback(String("homeassistant/status"), reinterpret_cast<byte *>(const_cast<char *>("online")), 6);
  assert(scanDiscoveryDirty);
  // v3.4.3: the same HA restart reads the setpoint at once, and never writes it.
  assert(writeBtData());
  assert(transport.writes.size() == 1);
  assert(transport.writes.back() == std::vector<byte>(h.readTemperature, h.readTemperature + 6));
  assert(transport.writes.back()[1] == 3);
  assert(reply({1, 3, 2, 0, 220}));
  assert(state("target_temperature/state") == "22.0");
  assert(!writeQueueHasElements());
  reset();
  mqttCallback(String("homeassistant/status"), reinterpret_cast<byte *>(const_cast<char *>("offline")), 7);
  assert(!writeQueueHasElements());
  // Climate states are retained so the broker replays them to a restarted HA.
  {
    const char *topics[] = {"target_temperature", "temperature", "hvac_mode", "preset_mode", "fan_mode"};
    mqttClient.retained.clear();
    queueBtCommand(Helper::READ_TEMPERATURE, h.readTemperature);
    assert(writeBtData()); assert(reply({1, 3, 2, 0, 200}));
    queueBtCommand(Helper::READ_MAIN_ENV_TEMP, h.readMainEnvTemp);
    assert(writeBtData()); assert(reply({1, 3, 2, 0, 201}));
    queueBtCommand(Helper::READ_FIREPLACE_COMMANDS, h.readFireplaceCommands);
    assert(writeBtData()); assert(reply({1, 3, 2, 0, 1}));
    queueBtCommand(Helper::READ_AUTOMATIC, h.readAutomatic);
    assert(writeBtData()); assert(reply({1, 3, 2, 1, 0}));
    queueBtCommand(Helper::READ_FAN, h.readFan);
    assert(writeBtData()); assert(reply({1, 3, 2, 6, 2}));
    for (auto topic : topics)
      assert(mqttClient.retained[std::string("edilkamin/322707E4/") + topic + "/state"]);
  }
  // Climate discovery now reports tenths of a degree.
  {
    JsonDocument cfg;
    assert(!deserializeJson(cfg, h.jsonAutodiscover));
    const double precision = cfg["precision"].as<double>();
    assert(precision > 0.0999 && precision < 0.1001);
    assert(cfg["temp_step"].as<double>() == 0.5);
  }

  // v3.3.0 pellet quantity: high byte written, low byte kept from a fresh read.
  reset();
  for (auto bad : {"", "bas", "Haut ", "0", "-15"}) {
    mqtt("pellet_quantity/set", bad);
    assert(!writeQueueHasElements());
  }
  mqtt("pellet_quantity/set", "Moyen");
  assert(writeBtData()); sent({1, 3, 5, 70, 0, 1});
  assert(reply({1, 3, 2, 0xf1, 0xf1}));
  assert(state("pellet_quantity/state") == "Bas");
  assert(writeBtData()); sent({1, 6, 5, 70, 0x00, 0xf1});
  assert(reply({1, 6, 5, 70, 0x00, 0xf1}));
  assert(state("pellet_quantity/state") == "Moyen");
  mqtt("pellet_quantity/set", "Haut");
  assert(writeBtData()); sent({1, 3, 5, 70, 0, 1});
  assert(reply({1, 3, 2, 0x00, 0x23}));
  assert(writeBtData()); sent({1, 6, 5, 70, 0x0f, 0x23});
  assert(reply({1, 6, 5, 70, 0x0f, 0x23}));
  assert(state("pellet_quantity/state") == "Haut");
  // A failed prerequisite read never writes.
  mqtt("pellet_quantity/set", "Bas");
  assert(writeBtData()); sent({1, 3, 5, 70, 0, 1});
  assert(reply({1, 0x83, 2}));
  assert(!controlTransaction.pending());
  assert(!writeBtData());
  // Standby delay: whole register, 60..1800 s by 30 s.
  reset();
  for (auto bad : {"", "30", "1830", "301", "300.5", "abc", "-300"}) {
    mqtt("standby_delay/set", bad);
    assert(!writeQueueHasElements());
  }
  mqtt("standby_delay/set", "600.0");
  assert(writeBtData()); sent({1, 6, 5, 45, 2, 0x58});
  assert(reply({1, 6, 5, 45, 2, 0x58}));
  assert(state("standby_delay/state") == "600");
  // v3.4.8 Relax and automatic DST share 0x052B: each keeps the other byte.
  reset();
  mqtt("relax/set", "ON");
  assert(writeBtData()); sent({1, 3, 5, 43, 0, 1});
  assert(reply({1, 3, 2, 0, 0}));
  assert(writeBtData()); sent({1, 6, 5, 43, 0, 1});
  assert(reply({1, 6, 5, 43, 0, 1}));
  assert(state("relax/state") == "ON");
  mqtt("dst_auto/set", "ON");
  assert(writeBtData()); sent({1, 3, 5, 43, 0, 1});
  assert(reply({1, 3, 2, 0, 1}));
  assert(state("dst_auto/state") == "OFF");
  assert(writeBtData()); sent({1, 6, 5, 43, 1, 1});
  assert(reply({1, 6, 5, 43, 1, 1}));
  assert(state("dst_auto/state") == "OFF"); // not before the read back
  assert(writeBtData()); sent({1, 3, 5, 43, 0, 1});
  assert(reply({1, 3, 2, 1, 1}));
  assert(state("dst_auto/state") == "ON");
  mqtt("relax/set", "OFF");
  assert(writeBtData()); sent({1, 3, 5, 43, 0, 1});
  assert(reply({1, 3, 2, 1, 1}));
  assert(writeBtData()); sent({1, 6, 5, 43, 1, 0});
  assert(reply({1, 6, 5, 43, 1, 0}));
  assert(state("relax/state") == "OFF");
  // Hysteresis: 0.5..2.0 C only, whole register, then read back.
  reset();
  for (auto bad : {"", "0", "0.4", "2.1", "1.05", "10", "-1", "abc", "1.", "ON"}) {
    mqtt("room_hysteresis/set", bad);
    assert(!writeQueueHasElements());
  }
  mqtt("room_hysteresis/set", "1.5");
  assert(writeBtData()); sent({1, 6, 5, 0x79, 0, 15});
  assert(reply({1, 6, 5, 0x79, 0, 15}));
  assert(writeBtData()); sent({1, 3, 5, 0x79, 0, 1});
  assert(reply({1, 3, 2, 0, 10}));
  assert(state("room_hysteresis/state") == "1.0"); // refused by the stove: shown
  mqtt("remote_probe_offset/set", "-1.5");
  assert(writeBtData()); sent({1, 6, 5, 0x37, 0xff, 0xf1});
  // Low byte setting keeps the high byte.
  reset();
  mqtt("remote_brightness/set", "50");
  assert(writeBtData()); sent({1, 3, 5, 0x2f, 0, 1});
  assert(reply({1, 3, 2, 20, 10}));
  assert(state("remote_brightness_idle/state") == "20");
  assert(writeBtData()); sent({1, 6, 5, 0x2f, 20, 50});
  // Combustion parameters have no command topic.
  reset();
  for (auto key : {"tm_screw_pmax/set", "service_hours/set", "stove_probe/set"}) {
    mqtt(key, "10");
    assert(!writeQueueHasElements());
  }
  // Technical menu: five read-only block reads, decoded per byte/word.
  reset();
  refreshDiagnostics();
  diagnosticNext = Diagnostics::Count;
  assert(writeBtData()); sent({1, 3, 5, 0x77, 0, 16});
  {
    std::vector<byte> frame = {1, 3, 32};
    const uint16_t words[16] = {6, 0x0101, 10, 850, 20, 20, 1100, 300, 1200, 200, 30, 140, 90, 170, 50, 180};
    for (uint16_t w : words) { frame.push_back(w >> 8); frame.push_back(w & 0xff); }
    byte buffer[BleFrame::MaxSize] = {};
    memcpy(buffer + 20, frame.data(), frame.size());
    const auto crc = Modbus::crc16(buffer + 20, frame.size());
    buffer[20 + frame.size()] = crc & 0xff;
    buffer[21 + frame.size()] = crc >> 8;
    assert(processBtResponseData(buffer, ((frame.size() + 22) / 16 + 1) * 16));
  }
  assert(state("tm_fumes_fan1_on/state") == "110.0");
  assert(state("tm_flame_wait/state") == "50");
  assert(state("tm_hot_cleaning_leonardo/state") == "180");
  assert(state("tm_flame_wait/availability") == "ONLINE");
  assert(writeBtData()); sent({1, 3, 5, 0x87, 0, 16});
  assert(writeBtData()); sent({1, 3, 5, 0x97, 0, 16});
  assert(writeBtData()); sent({1, 3, 5, 0xa7, 0, 16});
  assert(writeBtData()); sent({1, 3, 5, 0xb7, 0, 9});
  assert(reply({1, 3, 18, 0x14, 0x64, 0x2d, 0x1e, 0x64, 0x3c, 0x46, 0x41, 0x55, 0x4b,
                0x00, 0x64, 0x29, 0x28, 0x2c, 0x2a, 0x00, 0x2e}));
  assert(state("tm_fan1_v5/state") == "100" && state("tm_fan2_v1/state") == "20");
  assert(state("tm_fan3_v5/state") == "100");
  assert(state("tm_emergency_p1/state") == "40" && state("tm_emergency_p4/state") == "44");
  assert(state("tm_emergency_p5/state") == "46");
  // The same refresh then reads the stove chrono (v3.4.0).
  assert(writeBtData()); sent({1, 3, 4, 0xcc, 0, 16});
  assert(writeBtData()); sent({1, 3, 4, 0xdc, 0, 16});
  assert(writeBtData()); sent({1, 3, 4, 0xec, 0, 12});
  assert(!writeQueueHasElements());

  // v3.3.2 maintenance reset: exact payload only, five FC06 writes of 0.
  reset();
  for (auto bad : {"", "PRESS", "reset", "RESET "}) {
    mqtt("maintenance_reset/set", bad);
    assert(!writeQueueHasElements());
  }
  mqtt("maintenance_reset/set", "RESET");
  for (int r = 0x24; r <= 0x28; ++r) {
    assert(writeBtData()); sent({1, 6, 6, (byte)r, 0, 0});
    assert(reply({1, 6, 6, (byte)r, 0, 0}));
  }
  assert(!writeQueueHasElements());
  queueBtCommand(Helper::READ_WARNING_FLAGS, h.readWarningFlags);
  assert(writeBtData()); assert(reply({1, 3, 4, 0, 0, 0, 0x40}));
  assert(state("maintenance_due/state") == "OFF");

  // v3.4.0 stove chrono: three FC03 reads, JSON state, day and T1/T2 writes.
  reset();
  for (auto bad : {std::string(), std::string("5"), "7:" + std::string(48, '1'), "5:" + std::string(48, '3')}) {
    mqtt("chrono_day/set", bad);
    assert(!writeQueueHasElements());
  }
  for (auto bad : {"", "19.3", "40", "abc"}) {
    mqtt("chrono_t1/set", bad);
    assert(!writeQueueHasElements());
  }
  mqtt("chrono/refresh", "PRESS");
  assert(writeBtData()); sent({1, 3, 4, 0xcc, 0, 16});
  {
    std::vector<byte> frame = {1, 3, 32, 0, 0xbe, 0, 0xd2};
    for (int i = 0; i < 14; ++i) { frame.push_back(0x55); frame.push_back(0x55); }
    byte buffer[BleFrame::MaxSize] = {};
    memcpy(buffer + 20, frame.data(), frame.size());
    const auto crc = Modbus::crc16(buffer + 20, frame.size());
    buffer[20 + frame.size()] = crc & 0xff;
    buffer[21 + frame.size()] = crc >> 8;
    assert(processBtResponseData(buffer, ((frame.size() + 22) / 16 + 1) * 16));
    assert(state("chrono/state").empty());
    assert(writeBtData()); sent({1, 3, 4, 0xdc, 0, 16});
    frame = {1, 3, 32};
    for (int i = 0; i < 16; ++i) { frame.push_back(0x55); frame.push_back(0x55); }
    memset(buffer, 0, sizeof(buffer));
    memcpy(buffer + 20, frame.data(), frame.size());
    auto crc2 = Modbus::crc16(buffer + 20, frame.size());
    buffer[20 + frame.size()] = crc2 & 0xff;
    buffer[21 + frame.size()] = crc2 >> 8;
    assert(processBtResponseData(buffer, ((frame.size() + 22) / 16 + 1) * 16));
    assert(writeBtData()); sent({1, 3, 4, 0xec, 0, 12});
    frame = {1, 3, 24};
    for (int i = 0; i < 12; ++i) { frame.push_back(i == 4 ? 0x55 : 0x55); frame.push_back(i == 4 ? 0xa5 : 0x55); }
    memset(buffer, 0, sizeof(buffer));
    memcpy(buffer + 20, frame.data(), frame.size());
    crc2 = Modbus::crc16(buffer + 20, frame.size());
    buffer[20 + frame.size()] = crc2 & 0xff;
    buffer[21 + frame.size()] = crc2 >> 8;
    assert(processBtResponseData(buffer, ((frame.size() + 22) / 16 + 1) * 16));
  }
  assert(state("chrono/state").find("{\"t1\":19.0,\"t2\":21.0,") == 0);
  assert(state("chrono/state").find("\"" + std::string(34, '1') + "22" + std::string(12, '1') + "\",\"" + std::string(48, '1') + "\"]}") !=
         std::string::npos);
  assert(state("chrono/availability") == "ONLINE");
  assert(!writeQueueHasElements());
  mqtt("chrono_day/set", "0:" + std::string(12, '1') + std::string(4, '2') + std::string(32, '1'));
  assert(state("chrono_result/state") == "ENVOI");
  mqtt("chrono_t2/set", "21.5"); // Busy: rejected, never interleaved with a day.
  for (int n = 0; n < 12; ++n) {
    const byte r = static_cast<byte>((n < 6 ? 0xce : 0xf8) + n % 6);
    const byte hi = n % 6 == 1 ? 0xaa : 0x55, lo = n % 6 == 1 ? 0x55 : 0x55;
    assert(writeBtData()); sent({1, 6, 4, r, hi, lo});
    assert(reply({1, 6, 4, r, hi, lo}));
  }
  assert(state("chrono_result/state") == "OK");
  assert(writeBtData()); sent({1, 3, 4, 0xcc, 0, 16}); // Read-back starts at once.
  reset();
  mqtt("chrono_t2/set", "21.5");
  assert(writeBtData()); sent({1, 6, 4, 0xcd, 0, 215});
  assert(reply({1, 6, 4, 0xcd, 0, 215}));
  assert(state("chrono_result/state") == "OK");
  reset();
  mqtt("chrono_day/set", "6:" + std::string(48, '2'));
  assert(writeBtData()); sent({1, 6, 4, 0xf2, 0xaa, 0xaa});
  assert(reply({1, 0x86, 2}));
  assert(state("chrono_result/state") == "ERREUR");
  assert(!chronoWriter.busy() && chronoNext == 0);

  // v3.4.9: a failed chrono read keeps the last value and is retried once.
  const auto okBlock = [](unsigned block) {
    assert(writeBtData());
    sent({1, 3, 4, (byte)(0xcc + 16 * block), 0, (byte)(block == 2 ? 12 : 16)});
    std::vector<byte> frame = {1, 3, (byte)(block == 2 ? 24 : 32)};
    frame.resize(3 + frame[2], 0x55);
    if (block == 0) { frame[3] = 0; frame[4] = 0xc8; frame[5] = 0; frame[6] = 0xdc; }
    byte buffer[BleFrame::MaxSize] = {};
    memcpy(buffer + 20, frame.data(), frame.size());
    const auto crc = Modbus::crc16(buffer + 20, frame.size());
    buffer[20 + frame.size()] = crc & 0xff;
    buffer[21 + frame.size()] = crc >> 8;
    assert(processBtResponseData(buffer, ((frame.size() + 22) / 16 + 1) * 16));
  };
  for (unsigned bad = 0; bad < Chrono::Blocks; ++bad) {
    reset();
    bleConnected = true;
    mqtt("chrono/refresh", "PRESS");
    for (unsigned b = 0; b < Chrono::Blocks; ++b) okBlock(b);
    assert(state("chrono/availability") == "ONLINE");
    const std::string known = state("chrono/state");
    mqttClient.states.clear();
    chronoNext = 0;
    for (unsigned b = 0; b < Chrono::Blocks; ++b) {
      if (b != bad) { okBlock(b); continue; }
      assert(writeBtData());
      handleBtFailure();
    }
    // Nothing published: Home Assistant keeps the retained last value.
    assert(chronoValid && state("chrono/availability").empty() && state("chrono/state").empty());
    retryChronoRead(); // Same window: too early.
    assert(!writeQueueHasElements());
    fakeMillis += chronoRetryDelay;
    bleConnected = false;
    retryChronoRead(); // Never opens a connection by itself.
    assert(!writeQueueHasElements());
    bleConnected = true;
    retryChronoRead();
    if (bad == 1) { // The retry fails too: no second retry.
      assert(writeBtData());
      handleBtFailure();
      okBlock(1); okBlock(2);
      fakeMillis += chronoRetryDelay;
      retryChronoRead();
      assert(!writeQueueHasElements() && chronoValid && state("chrono/state").empty());
      continue;
    }
    for (unsigned b = 0; b < Chrono::Blocks; ++b) okBlock(b);
    assert(state("chrono/state") == known && state("chrono/availability") == "ONLINE");
  }
  // After a write the old value is obsolete: a failed read-back hides it.
  reset();
  mqtt("chrono/refresh", "PRESS");
  for (unsigned b = 0; b < Chrono::Blocks; ++b) okBlock(b);
  mqtt("chrono_t2/set", "21.5");
  assert(writeBtData()); sent({1, 6, 4, 0xcd, 0, 215});
  assert(reply({1, 6, 4, 0xcd, 0, 215}));
  assert(writeBtData());
  handleBtFailure();
  assert(!chronoValid && state("chrono/availability") == "OFFLINE");

  puts("Firmware MQTT / BLE flow tests passed (transport and AES mocked)");
}
