#include <Arduino.h>
#include <ArduinoJson.h>
#include <Helper.h>
#include "FanControl.h"
#include "FanDiscovery.h"
#include "ModbusResponse.h"
#include "StoveProtocol.h"
#include "SensorDiscovery.h"
#include "FirmwareVersion.h"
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
#include "OtaUpdate.h"
#include <LittleFS.h>
#include <NimBLEDevice.h>
#include <PubSubClient.h>
#include <TelnetStream.h>
#include <WiFi.h>
#include <WiFiManager.h>
#include "WebUpdate.h"

#define DEBUG 1 // 0 = Off, 1 = Local, 2 = Telnet
#if DEBUG == 1
#define debug(x) Serial.print(x)
#define debugln(x) Serial.println(x)
#elif DEBUG == 2
#define debug(x) TelnetStream.print(x)
#define debugln(x) TelnetStream.println(x)
#else
#define debug(x)
#define debugln(x)
#endif

const char *hostname PROGMEM = "edilkaminble";

char mqtt_server[40];
char mqtt_port[6] = "1883";
char mqtt_user[32];
char mqtt_pass[32];
char ntp_server[40] = "pool.ntp.org";
char ntp_offset[6] = "7200";

// Flag for saving data
bool shouldSaveConfig = false;
// True once /config.json was read with a non-empty MQTT server.
bool configLoaded = false;

// MQTT credential recovery: five consecutive "bad credentials" / "not
// authorized" answers (rc 4/5, about 25 s) write /portal and restart; the
// next boot removes the flag and opens the configuration portal with the
// stored values pre-filled. Without a save it closes after 5 minutes and the
// stored configuration is used again unchanged.
const char *PortalFlagFile = "/portal";
uint8_t mqttAuthFailures = 0;
const uint8_t MqttAuthFailuresBeforePortal = 5;
bool recoveryPortal = false;
unsigned long msLastMqttAttempt = 0;
const unsigned long mqttRetryInterval = 5000;

void copyConfig(JsonDocument &json, const char *key, char *out, size_t size) {
  const char *value = json[key] | "";
  if (value[0]) strlcpy(out, value, size);
}

// Callback notifying us of the need to save config
void saveConfigCallback() {
  Serial.println("Should save config");
  shouldSaveConfig = true;
}

enum states {
  START,
  BT_CONNECT_CHECK,
  BT_CHECK_ON_OFF_TIMES,
  CHECK_BT_WRITE_QUEUE,
  DO_NEXT_QUERY,
  BT_WRITE_REQUEST,
  AWAIT_BT_RESPONSE,
  PROCESSING_BT_RESPONSE,
  DONE_PROCESSING_BT_RESPONSE,
};

Helper h;
uint8_t status = START;
bool doBtConnect = true;
volatile bool btResponse = false;
volatile bool bleRequestPending = false;
bool btWriteRequest = false;
static BLEUUID serviceUUID("abf0");
static BLEUUID charUUIDWrite("abf1");
static BLEUUID charUUIDRead("abf2");
static boolean bleDoConnect = false;
static boolean bleConnected = false;
static boolean bleDoScan = false;
static BLERemoteCharacteristic *pRemoteCharacteristicWrite;
static BLERemoteCharacteristic *pRemoteCharacteristicRead;
static BLEAdvertisedDevice *myDevice;
static BLEClient *pClient;
unsigned long currentMillis = 0;
unsigned long msLastQuery = 0;
unsigned long msLastMqttConnect = 0;
unsigned long msLastBleConnect = 0;
unsigned long writeTimestamp = 0;
unsigned long bleLastConnect = 0;
unsigned long bleLastSwitchOff = 0;
// v3.4.2: short, dense BLE windows so the stove's remote keeps its link
// (the stove accepts one BLE client at a time). Each window polls the whole
// rotation once (~18 reads); commands still connect immediately.
const long queryInterval = 500;
const long responseTimeout = 2000;
const long connectTimeout = 1000 * 30;     // 30 sec
const long bleConnectTimeout = 1000 * 300; // 5 min
const long bleOnTime = 1000 * 15;          // 15 sec
const long bleOffTime = 1000 * 165;        // 2 min 45 -> one window every 3 min

FanControl fans;
bool fanDiscoveryDirty = true;
bool fan1PowerValid = false;
bool fan1PowerFresh = false;
// Bootstrap reads run once per connection, independently of the rotating poll.
const uint8_t fanRefreshComplete = 4;
uint8_t fanRefreshStep = fanRefreshComplete;
volatile bool bleDisconnected = false;
byte currentFan1Level = 0;
byte currentPowerLevel = 0;
bool automatic = false;
StoveProtocol::ControlTransaction controlTransaction;
Helper::btCmds transactionOp = Helper::NO_CMD;
bool sensorDiscoveryDirty = true;
bool sensorSeen[SensorDiscovery::Count] = {};
bool sensorValid[SensorDiscovery::Count] = {};
char sensorValues[SensorDiscovery::Count][32] = {};
unsigned long sensorUpdated[SensorDiscovery::Count] = {};
// Polls span several BLE windows; stale data must eventually become unavailable.
const unsigned long sensorMaxAge = 10UL * 60 * 1000;
AlarmReset::Transaction alarmReset;
bool diagnosticDiscoveryDirty = true;
bool diagnosticSeen[Diagnostics::Count] = {};
bool diagnosticValid[Diagnostics::Count] = {};
char diagnosticValues[Diagnostics::Count][24] = {};
unsigned long diagnosticUpdated[Diagnostics::Count] = {};
// Board names and versions do not change while running: read them once an hour
// so that new live values do not lengthen the BLE window.
unsigned long diagnosticTextRead[Diagnostics::Count] = {};
const unsigned long diagnosticTextInterval = 60UL * 60 * 1000;
// Refreshed about every 6 min: long enough to survive one missed block.
const unsigned long diagnosticMaxAge = 15UL * 60 * 1000;
unsigned diagnosticNext = 0;
int currentDiagnostic = -1;
unsigned long diagnosticLastRefresh = 0;
// Technical menu (read-only), refreshed with every diagnostics pass.
bool techSeen[TechMenu::Count] = {};
bool techValid[TechMenu::Count] = {};
char techValues[TechMenu::Count][8] = {};
unsigned long techUpdated[TechMenu::Count] = {};
unsigned techNext = 0;
// v3.4.1 firmware update from GitHub, started from the HA update entity.
bool otaInstallRequested = false;
// v3.4.0 stove chrono: image of T1/T2 + week A, sequential FC06 writer.
Chrono::Image chronoImage = {};
unsigned chronoNext = 0;
Chrono::Writer chronoWriter;
bool chronoSeen = false;
bool chronoValid = false;
unsigned long chronoUpdated = 0;
// v3.4.9: one failed read keeps the last value and is retried once.
bool chronoWritten = false;     // written since the last complete read
bool chronoRetryPending = false;
bool chronoRetryUsed = false;   // at most one retry per refresh
unsigned long chronoFailedAt = 0;
const unsigned long chronoRetryDelay = 60UL * 1000; // leaves the failed BLE window
uint16_t bleMtu = 23;
bool operatingStateKnown = false;
uint8_t operatingState = 0xff;
unsigned long operatingStateUpdated = 0;
const char *alarmResetResult = "Idle";
// Read-only register exploration (off at boot, switched from Home Assistant).
RegisterScan::Scanner scanner;
bool scanDiscoveryDirty = true;
bool scanAnnounced = false;
// Exploration on/off survives restarts (OTA, watchdog): flag file /scan.
const char *ScanFlagFile = "/scan";
bool scanPersistDirty = false;
int currentScanChunk = -1;
// Newest alarm-log entry: read once per change of the ring index.
int alarmLogIndex = -1;
int alarmLogCount = -1;
int alarmLogReadIndex = -1;
int alarmLogRequestedIndex = -1;
bool alarmLogPending = false;
bool alarmLogDiscoveryDirty = true;
// v3.5.0: the ten newest alarms, read again only after a new one.
AlarmLog::Entry alarmHistory[AlarmLog::HistorySize] = {};
uint8_t alarmHistoryNewest = 0;
uint8_t alarmHistoryNext = AlarmLog::HistoryGroups;
static byte lastBtPacket[BleFrame::MaxRequestSize];
static size_t lastBtPacketSize = 32;
static byte lastBtCommand[StoveClock::FrameSize];
// v3.4.6: one FC16 frame writing 0x0316-0x031A (clock + apply flag) at once.
static byte clockFrame[StoveClock::FrameSize];
static bool clockFramePending = false;
// v3.4.5: per-register outcome of the last clock sync, published retained.
static char clockResult[64] = "";
static int lastModbusException = -1;
void recordClockWrite(const char *status);
static size_t lastBtCommandLength = 6;

struct btWriteMapping {
  Helper::btCmds name;
  byte cmd[6];
};

uint8_t btWriteQueueIndex = 0;
const uint8_t btWriteQueueLength = 10;
btWriteMapping btWriteQueue[btWriteQueueLength] = {};

WiFiClient wifiClient;
PubSubClient mqttClient(wifiClient);
Helper::btCmds currentOp;

struct queryLookup {
  const Helper::btCmds name;
  const byte *cmd;
};
uint8_t queryIndex = 0;
const queryLookup queryQueue[] = {
    {Helper::READ_FIREPLACE_COMMANDS, h.readFireplaceCommands},
    {Helper::READ_ALARM, h.readAlarm},
    {Helper::READ_CANALIZED_2, h.readCanalized2},
    {Helper::READ_CANALIZED_3, h.readCanalized3},
    {Helper::READ_POWER, h.readPower},
    {Helper::READ_AUTOMATIC, h.readAutomatic},
    {Helper::READ_ON_OFF_CHRONO, h.readOnOffChrono},
    {Helper::READ_MAIN_ENV_TEMP, h.readMainEnvTemp},
    {Helper::READ_THERMOCOUPLE_TEMP, h.readThermocoupleTemperature},
    {Helper::READ_TEMPERATURE, h.readTemperature},
    {Helper::READ_FAN, h.readFan},
    {Helper::READ_NUMBER_FAN, h.readNumberFan},
    {Helper::READ_FAN_23, h.readFan23},
    {Helper::READ_RELAX, h.readRelax},
    {Helper::READ_FIREPLACE_MAIN_STATUS, h.readFireplaceMainStatus},
    {Helper::READ_FIREPLACE_STOVE_STATUS, h.readFireplaceStoveStatus},
    {Helper::READ_STANDBY_STATUS, h.readStandbyStatus},
    {Helper::READ_WARNING_FLAGS, h.readWarningFlags}};
const size_t queryQueueElements = sizeof(queryQueue) / sizeof(queryQueue[0]);

void publishFanAvailability() {
  for (uint8_t fan = 2; fan <= 3; ++fan) {
    char topic[80];
    snprintf(topic, sizeof(topic), "edilkamin/322707E4/fan%u_mode/availability", fan);
    mqttClient.publish(topic, fans.canAccept(fan) ? "ONLINE" : "OFFLINE", true);
  }
}

void publishExtraFanStates() {
  for (uint8_t fan = 2; fan <= 3; ++fan) {
    if (!fans.hasFan(fan))
      continue;
    char topic[80];
    snprintf(topic, sizeof(topic), "edilkamin/322707E4/fan%u_mode/state", fan);
    const byte level = fan == 2 ? fans.fan2() : fans.fan3();
    mqttClient.publish(topic, fans.pairValid() ? FanControl::mode(level) : "None",
                       true);
  }
  publishFanAvailability();
}

void publishFanDiscovery() {
  if (!mqttClient.connected())
    return;
  JsonDocument climate;
  if (!FanDiscovery::climate(climate, h.jsonAutodiscover, fans))
    return;
  String payload;
  serializeJson(climate, payload);
  bool success = mqttClient.publish(
      "homeassistant/climate/edilkamin_322707E4/config", payload.c_str(), true);
  for (uint8_t fan = 2; fan <= 3; ++fan) {
    char configTopic[96];
    snprintf(configTopic, sizeof(configTopic),
             "homeassistant/select/edilkamin_322707E4_fan%u/config", fan);
    // Do not delete retained entities merely because detection is not ready.
    if (!fans.equipmentKnown())
      continue;
    if (!fans.hasFan(fan)) {
      success = mqttClient.publish(configTopic, "", true) && success;
      char stateTopic[80];
      snprintf(stateTopic, sizeof(stateTopic),
               "edilkamin/322707E4/fan%u_mode/state", fan);
      success = mqttClient.publish(stateTopic, "", true) && success;
      continue;
    }
    JsonDocument config;
    FanDiscovery::extraFan(config, fan);
    payload = "";
    serializeJson(config, payload);
    success = mqttClient.publish(configTopic, payload.c_str(), true) && success;
  }
  fanDiscoveryDirty = !success;
  publishExtraFanStates();
}

void publishSensor(SensorDiscovery::Id id, const char *value) {
  if (!sensorSeen[id]) sensorDiscoveryDirty = true;
  sensorSeen[id] = sensorValid[id] = true;
  sensorUpdated[id] = millis();
  snprintf(sensorValues[id], sizeof(sensorValues[id]), "%s", value);
  char topic[100];
  SensorDiscovery::topic(topic, sizeof(topic), id, "state");
  const bool sent = mqttClient.publish(topic, value, true);
  SensorDiscovery::topic(topic, sizeof(topic), id, "availability");
  if (!mqttClient.publish(topic, sent ? "ONLINE" : "OFFLINE", true) || !sent)
    sensorDiscoveryDirty = true;
}

void invalidateSensor(SensorDiscovery::Id id) {
  sensorValid[id] = false;
  char topic[100];
  SensorDiscovery::topic(topic, sizeof(topic), id, "availability");
  if (!mqttClient.publish(topic, "OFFLINE", true)) sensorDiscoveryDirty = true;
}

void publishSensorDiscovery() {
  bool success = true;
  for (unsigned i = 0; i < SensorDiscovery::Count; ++i) {
    const auto id = static_cast<SensorDiscovery::Id>(i);
    char topic[100];
    // Never announce a temperature on a stove that has not returned this sensor.
    if (sensorSeen[i]) {
      JsonDocument config;
      SensorDiscovery::build(config, id);
      String payload;
      serializeJson(config, payload);
      SensorDiscovery::configTopic(topic, sizeof(topic), id);
      success = mqttClient.publish(topic, payload.c_str(), true) && success;
      SensorDiscovery::topic(topic, sizeof(topic), id, "state");
      success = mqttClient.publish(topic, sensorValues[i], true) && success;
    }
    SensorDiscovery::topic(topic, sizeof(topic), id, "availability");
    success = mqttClient.publish(topic, sensorValid[i] && success ? "ONLINE" : "OFFLINE", true) && success;
  }
  sensorDiscoveryDirty = !success;
}

void publishAlarmAvailability() {
  const bool available = operatingStateKnown && operatingState == 7 &&
      millis() - operatingStateUpdated < sensorMaxAge && !alarmReset.busy();
  if (!mqttClient.publish("edilkamin/322707E4/alarm_reset/availability",
                          available ? "ONLINE" : "OFFLINE", true))
    diagnosticDiscoveryDirty = true;
}

void publishAlarmResult() {
  switch (alarmReset.result()) {
  case AlarmReset::Result::Pending: alarmResetResult = "Pending"; break;
  case AlarmReset::Result::NotAlarm: alarmResetResult = "No active alarm"; break;
  case AlarmReset::Result::AlreadySet: alarmResetResult = "Reset already set"; break;
  case AlarmReset::Result::PowerOn: alarmResetResult = "Power command is on"; break;
  case AlarmReset::Result::Cleared: alarmResetResult = "Alarm cleared"; break;
  case AlarmReset::Result::StillActive: alarmResetResult = "Alarm active at verification"; break;
  case AlarmReset::Result::Failed: alarmResetResult = "Request failed"; break;
  }
  if (!mqttClient.publish("edilkamin/322707E4/alarm_reset_result/state", alarmResetResult, true))
    diagnosticDiscoveryDirty = true;
  publishAlarmAvailability();
}

void invalidateDiagnostic(unsigned id) {
  diagnosticValid[id] = false;
  char topic[120];
  DiagnosticDiscovery::topic(topic, sizeof(topic), id, "availability");
  if (!mqttClient.publish(topic, "OFFLINE", true)) diagnosticDiscoveryDirty = true;
}

void publishDiagnostic(unsigned id, const char *value) {
  if (!diagnosticSeen[id]) diagnosticDiscoveryDirty = true;
  diagnosticSeen[id] = diagnosticValid[id] = true;
  diagnosticUpdated[id] = diagnosticTextRead[id] = millis();
  snprintf(diagnosticValues[id], sizeof(diagnosticValues[id]), "%s", value);
  char topic[120];
  DiagnosticDiscovery::topic(topic, sizeof(topic), id, "state");
  const bool sent = mqttClient.publish(topic, value, true);
  DiagnosticDiscovery::topic(topic, sizeof(topic), id, "availability");
  if (!mqttClient.publish(topic, sent ? "ONLINE" : "OFFLINE", true) || !sent)
    diagnosticDiscoveryDirty = true;
}

void invalidateTech(unsigned id) {
  techValid[id] = false;
  char topic[120];
  DiagnosticDiscovery::techTopic(topic, sizeof(topic), id, "availability");
  if (!mqttClient.publish(topic, "OFFLINE", true)) diagnosticDiscoveryDirty = true;
}

void publishTech(unsigned id, const char *value) {
  if (!techSeen[id]) diagnosticDiscoveryDirty = true;
  techSeen[id] = techValid[id] = true;
  techUpdated[id] = millis();
  snprintf(techValues[id], sizeof(techValues[id]), "%s", value);
  char topic[120];
  DiagnosticDiscovery::techTopic(topic, sizeof(topic), id, "state");
  const bool sent = mqttClient.publish(topic, value, true);
  DiagnosticDiscovery::techTopic(topic, sizeof(topic), id, "availability");
  if (!mqttClient.publish(topic, sent ? "ONLINE" : "OFFLINE", true) || !sent)
    diagnosticDiscoveryDirty = true;
}

void invalidateChrono() {
  chronoValid = false;
  if (!mqttClient.publish(DiagnosticDiscovery::ChronoAvailabilityTopic, "OFFLINE", true))
    diagnosticDiscoveryDirty = true;
}

// A missed read says nothing about the programme: keep showing the last one
// until sensorMaxAge, unless a write has made it obsolete.
void failChronoRead(unsigned block) {
  if (block < Chrono::Blocks) chronoImage.blockValid[block] = false;
  if (chronoWritten || !chronoValid) invalidateChrono();
  if (!chronoRetryUsed) {
    chronoRetryPending = true;
    chronoFailedAt = millis();
  }
}

// Reads the chrono again in a later BLE window. Never opens a connection.
void retryChronoRead() {
  if (!chronoRetryPending || !bleConnected || chronoNext < Chrono::Blocks ||
      chronoWriter.busy() || millis() - chronoFailedAt < chronoRetryDelay)
    return;
  chronoRetryPending = false;
  chronoRetryUsed = true;
  chronoNext = 0;
}

void publishChrono() {
  char json[480];
  if (!Chrono::stateJson(chronoImage, json, sizeof(json))) return;
  chronoWritten = chronoRetryPending = chronoRetryUsed = false;
  if (!chronoSeen) diagnosticDiscoveryDirty = true;
  chronoSeen = chronoValid = true;
  chronoUpdated = millis();
  const bool sent = mqttClient.publish(DiagnosticDiscovery::ChronoStateTopic, json, true);
  if (!mqttClient.publish(DiagnosticDiscovery::ChronoAvailabilityTopic, sent ? "ONLINE" : "OFFLINE", true) ||
      !sent)
    diagnosticDiscoveryDirty = true;
}

void refreshDiagnostics() {
  // A second press coalesces with the current pass; it cannot restart a read.
  if (diagnosticNext >= Diagnostics::Count && currentDiagnostic < 0) {
    diagnosticNext = 0;
    diagnosticLastRefresh = millis();
  }
  if (techNext >= TechMenu::Blocks) techNext = 0;
  chronoRetryPending = chronoRetryUsed = false;
  if (chronoNext >= Chrono::Blocks && !chronoWriter.busy()) chronoNext = 0;
  doBtConnect = true;
}

void decodeDiagnostics(const byte *frame) {
  const uint16_t reg = StoveProtocol::word(lastBtCommand + 2);
  const uint16_t count = StoveProtocol::word(lastBtCommand + 4);
  for (unsigned i = 0; i < Diagnostics::Count; ++i) {
    if (!Diagnostics::covers(reg, count, i)) continue;
    char value[24];
    if (Diagnostics::decodeReply(i, reg, frame + 3, frame[2], value, sizeof(value)))
      publishDiagnostic(i, value);
    else
      invalidateDiagnostic(i);
  }
  const int block = TechMenu::blockOf(lastBtCommand);
  if (block >= 0) {
    for (unsigned i = 0; i < TechMenu::Count; ++i) {
      if (!TechMenu::inBlock(i, static_cast<unsigned>(block))) continue;
      char value[8];
      if (TechMenu::decode(i, static_cast<unsigned>(block), frame + 3, frame[2], value, sizeof(value)))
        publishTech(i, value);
      else
        invalidateTech(i);
    }
  }
  const int chronoBlock = Chrono::blockOf(lastBtCommand);
  if (chronoBlock >= 0 && currentOp == Helper::READ_CHRONO) {
    if (Chrono::store(chronoImage, static_cast<unsigned>(chronoBlock), frame + 3, frame[2]) &&
        chronoBlock == static_cast<int>(Chrono::Blocks) - 1 && chronoImage.complete())
      publishChrono();
  }
  if (Diagnostics::covers(reg, count, Diagnostics::LoggedAlarmCount) && frame[2] == 2 * count) {
    const byte *header = frame + 3 + (AlarmLog::HeaderRegister - reg) * 2;
    uint8_t slot;
    alarmLogCount = header[1];
    if (AlarmLog::newestSlot(header[0], header[1], slot)) {
      alarmLogIndex = header[0];
      if (alarmLogIndex != alarmLogReadIndex) alarmLogPending = true;
    }
  }
  if (Diagnostics::covers(reg, count, Diagnostics::OperatingState) && frame[2] == 2 * count) {
    operatingState = frame[3 + (0x02e5 - reg) * 2];
    operatingStateKnown = true;
    operatingStateUpdated = millis();
    publishAlarmAvailability();
  }
}

void publishDiagnosticDiscovery() {
  bool success = true;
  char topic[120];
  String payload;
  JsonDocument config;
  for (unsigned i = 0; i < Diagnostics::Count; ++i) {
    if (diagnosticSeen[i]) {
      if (DiagnosticDiscovery::isSetting(i)) {
        // v3.3.0: the read-only sensor becomes a writable config entity.
        DiagnosticDiscovery::configTopic(topic, sizeof(topic), i);
        success = mqttClient.publish(topic, "", true) && success;
        DiagnosticDiscovery::setting(config, i);
        DiagnosticDiscovery::settingConfigTopic(topic, sizeof(topic), i);
      } else {
        DiagnosticDiscovery::build(config, i);
        DiagnosticDiscovery::configTopic(topic, sizeof(topic), i);
      }
      payload = ""; serializeJson(config, payload);
      success = mqttClient.publish(topic, payload.c_str(), true) && success;
      DiagnosticDiscovery::topic(topic, sizeof(topic), i, "state");
      success = mqttClient.publish(topic, diagnosticValues[i], true) && success;
    }
    DiagnosticDiscovery::topic(topic, sizeof(topic), i, "availability");
    success = mqttClient.publish(topic, diagnosticValid[i] ? "ONLINE" : "OFFLINE", true) && success;
  }
  for (unsigned i = 0; i < TechMenu::Count; ++i) {
    if (techSeen[i]) {
      DiagnosticDiscovery::tech(config, i);
      payload = ""; serializeJson(config, payload);
      DiagnosticDiscovery::techConfigTopic(topic, sizeof(topic), i);
      success = mqttClient.publish(topic, payload.c_str(), true) && success;
      DiagnosticDiscovery::techTopic(topic, sizeof(topic), i, "state");
      success = mqttClient.publish(topic, techValues[i], true) && success;
    }
    DiagnosticDiscovery::techTopic(topic, sizeof(topic), i, "availability");
    success = mqttClient.publish(topic, techValid[i] ? "ONLINE" : "OFFLINE", true) && success;
  }
  if (chronoSeen) {
    DiagnosticDiscovery::chronoSensor(config);
    payload = ""; serializeJson(config, payload);
    success = mqttClient.publish("homeassistant/sensor/edilkamin_322707E4_chrono_planning/config",
                                 payload.c_str(), true) && success;
    for (unsigned t = 0; t < 2; ++t) {
      DiagnosticDiscovery::chronoNumber(config, t != 0);
      payload = ""; serializeJson(config, payload);
      success = mqttClient.publish(t ? "homeassistant/number/edilkamin_322707E4_chrono_t2/config"
                                     : "homeassistant/number/edilkamin_322707E4_chrono_t1/config",
                                   payload.c_str(), true) && success;
    }
  }
  success = mqttClient.publish(DiagnosticDiscovery::ChronoAvailabilityTopic,
                               chronoValid ? "ONLINE" : "OFFLINE", true) && success;
  DiagnosticDiscovery::maintenanceButton(config);
  payload = ""; serializeJson(config, payload);
  success = mqttClient.publish("homeassistant/button/edilkamin_322707E4_maintenance_reset/config",
                               payload.c_str(), true) && success;
  DiagnosticDiscovery::clockButton(config);
  payload = ""; serializeJson(config, payload);
  success = mqttClient.publish("homeassistant/button/edilkamin_322707E4_stove_clock_sync/config",
                               payload.c_str(), true) && success;
  DiagnosticDiscovery::clockResultSensor(config);
  payload = ""; serializeJson(config, payload);
  success = mqttClient.publish("homeassistant/sensor/edilkamin_322707E4_stove_clock_result/config",
                               payload.c_str(), true) && success;
  for (unsigned alarm = 0; alarm < 2; ++alarm) {
    DiagnosticDiscovery::button(config, alarm != 0);
    payload = ""; serializeJson(config, payload);
    success = mqttClient.publish(alarm ?
        "homeassistant/button/edilkamin_322707E4_alarm_reset/config" :
        "homeassistant/button/edilkamin_322707E4_diagnostics_refresh/config", payload.c_str(), true) && success;
  }
  DiagnosticDiscovery::result(config);
  payload = ""; serializeJson(config, payload);
  success = mqttClient.publish("homeassistant/sensor/edilkamin_322707E4_alarm_reset_result/config", payload.c_str(), true) && success;
  success = mqttClient.publish("edilkamin/322707E4/alarm_reset_result/state", alarmResetResult, true) && success;
  diagnosticDiscoveryDirty = !success;
  publishAlarmAvailability();
}

void publishLastAlarmDiscovery() {
  JsonDocument config;
  config["name"] = "Last alarm";
  config["unique_id"] = "322707E4_edilkamin_last_alarm";
  config["state_topic"] = "edilkamin/322707E4/last_alarm/state";
  config["json_attributes_topic"] = "edilkamin/322707E4/last_alarm/attributes";
  config["icon"] = "mdi:alert";
  DiagnosticDiscovery::device(config);
  DiagnosticDiscovery::availability(config);
  config.remove("entity_category");
  String payload;
  serializeJson(config, payload);
  alarmLogDiscoveryDirty = !mqttClient.publish(
      "homeassistant/sensor/edilkamin_322707E4_last_alarm/config", payload.c_str(), true);
  config["name"] = "Historique des alarmes";
  config["unique_id"] = "322707E4_edilkamin_alarm_history";
  config["state_topic"] = "edilkamin/322707E4/alarm_history/state";
  config["value_template"] = "{{ value_json.alarmes | count }}";
  config["json_attributes_topic"] = "edilkamin/322707E4/alarm_history/state";
  config["icon"] = "mdi:history";
  config["entity_category"] = "diagnostic";
  payload = "";
  serializeJson(config, payload);
  if (!mqttClient.publish("homeassistant/sensor/edilkamin_322707E4_alarm_history/config",
                          payload.c_str(), true))
    alarmLogDiscoveryDirty = true;
}

void publishAlarmHistory() {
  JsonDocument doc;
  JsonArray list = doc["alarmes"].to<JsonArray>();
  for (const auto &entry : alarmHistory) {
    if (!entry.code) continue;
    char label[48];
    char date[24];
    AlarmLog::text(entry.code, true, label, sizeof(label));
    if (!AlarmLog::isoDate(entry.timestamp, date, sizeof(date))) continue;
    JsonObject item = list.add<JsonObject>();
    item["date"] = date;
    item["code"] = entry.code;
    item["alarme"] = label;
  }
  String payload;
  serializeJson(doc, payload);
  mqttClient.publish("edilkamin/322707E4/alarm_history/state", payload.c_str(), true);
}

void startAlarmHistory(uint8_t newest) {
  memset(alarmHistory, 0, sizeof(alarmHistory));
  alarmHistoryNewest = newest;
  alarmHistoryNext = 0;
}

// data/size: validated FC03 payload of the group requested last.
void storeAlarmHistory(const byte *data, size_t size) {
  constexpr size_t entrySize = AlarmLog::EntryRegisters * 2;
  if (size != AlarmLog::GroupSlots * entrySize || alarmHistoryNext == 0) return;
  const uint8_t group = AlarmLog::historyGroup(alarmHistoryNewest, alarmHistoryNext - 1);
  for (uint8_t i = 0; i < AlarmLog::GroupSlots; ++i) {
    const uint8_t rank = AlarmLog::historyRank(alarmHistoryNewest, group * AlarmLog::GroupSlots + i);
    AlarmLog::Entry entry;
    if (rank < AlarmLog::HistorySize && rank < alarmLogCount &&
        AlarmLog::decode(data + i * entrySize, entrySize, entry))
      alarmHistory[rank] = entry;
  }
  if (alarmHistoryNext >= AlarmLog::HistoryGroups) publishAlarmHistory();
}

void publishLastAlarm(const AlarmLog::Entry &entry, uint8_t slot) {
  char label[48];
  char labelFr[48];
  char date[24];
  AlarmLog::text(entry.code, false, label, sizeof(label));
  AlarmLog::text(entry.code, true, labelFr, sizeof(labelFr));
  if (!AlarmLog::isoDate(entry.timestamp, date, sizeof(date))) date[0] = '\0';
  JsonDocument attributes;
  attributes["code"] = entry.code;
  attributes["label_fr"] = labelFr;
  attributes["date"] = date;
  attributes["timestamp"] = entry.timestamp;
  attributes["slot"] = slot;
  if (alarmLogCount >= 0) attributes["logged_alarms"] = alarmLogCount;
  String payload;
  serializeJson(attributes, payload);
  // Attributes first so an automation triggered by the state sees them.
  mqttClient.publish("edilkamin/322707E4/last_alarm/attributes", payload.c_str(), true);
  mqttClient.publish("edilkamin/322707E4/last_alarm/state", label, true);
}

void publishScanProgress() {
  char value[48];
  if (!scanner.active())
    snprintf(value, sizeof(value), "Arrete");
  else if (scanner.waiting())
    snprintf(value, sizeof(value), "Passe %u terminee", scanner.pass());
  else
    snprintf(value, sizeof(value), "Passe %u : %u/%u", scanner.pass(), scanner.next(),
             RegisterScan::chunkCount());
  mqttClient.publish(ScanDiscovery::StateTopic, scanner.active() ? "ON" : "OFF", true);
  mqttClient.publish(ScanDiscovery::ProgressTopic, value, true);
}

void publishScanChunk(unsigned index, const char *value) {
  char topic[100];
  ScanDiscovery::topic(topic, sizeof(topic), index, "state");
  mqttClient.publish(topic, value, true);
}

void publishScanDiscovery() {
  bool success = true;
  JsonDocument config;
  String payload;
  ScanDiscovery::scanSwitch(config);
  serializeJson(config, payload);
  success = mqttClient.publish(ScanDiscovery::SwitchConfigTopic, payload.c_str(), true) && success;
  ScanDiscovery::progress(config);
  payload = ""; serializeJson(config, payload);
  success = mqttClient.publish(ScanDiscovery::ProgressConfigTopic, payload.c_str(), true) && success;
  if (scanAnnounced) {
    char topic[120];
    for (unsigned i = 0; i < RegisterScan::chunkCount(); ++i) {
      ScanDiscovery::chunk(config, i);
      payload = ""; serializeJson(config, payload);
      ScanDiscovery::configTopic(topic, sizeof(topic), i);
      success = mqttClient.publish(topic, payload.c_str(), true) && success;
    }
  }
  scanDiscoveryDirty = !success;
  publishScanProgress();
}

// Removes the retained chunk entities and values from the broker/HA.
void clearScanEntities() {
  char topic[120];
  for (unsigned i = 0; i < RegisterScan::chunkCount(); ++i) {
    ScanDiscovery::configTopic(topic, sizeof(topic), i);
    mqttClient.publish(topic, "", true);
    ScanDiscovery::topic(topic, sizeof(topic), i, "state");
    mqttClient.publish(topic, "", true);
  }
  scanAnnounced = false;
}

void publishTemperature(const char *topic, const byte *data) {
  char value[12];
  StoveProtocol::temperature(StoveProtocol::word(data), value, sizeof(value));
  // v3.4.3: retained, so Home Assistant gets it back as soon as it restarts.
  mqttClient.publish(topic, value, true);
}

void hexDebug(byte *data, size_t length) {
  char output[(length * 2) + 1];
  char *ptr = &output[0];
  int i;
  for (i = 0; i < length; i++) {
    ptr += sprintf(ptr, "%02X", (int)data[i]);
  }
  debug(output);
}

bool queueBtCommand(Helper::btCmds name, const byte *cmd) {
  for (uint8_t i = 0; i < btWriteQueueLength; i++) {
    if (btWriteQueue[i].name == Helper::NO_CMD) {
      btWriteQueue[i].name = name;
      memcpy(btWriteQueue[i].cmd, cmd, 6);
      debug(F(", queued at index:"));
      debug(i);
      debugln();
      doBtConnect = true;
      return true;
    }
  }
  debugln(F("Command queue full: command rejected"));
  return false;
}

void nextQuery() {
  // Candidate channels follow the detected equipment; a valid sensor reply
  // is additionally required before discovery/state publication.
  while ((queryQueue[queryIndex].name == Helper::READ_FAN_23 && !fans.hasExtraFans()) ||
         (queryQueue[queryIndex].name == Helper::READ_CANALIZED_2 && !fans.hasFan(2)) ||
         (queryQueue[queryIndex].name == Helper::READ_CANALIZED_3 && !fans.hasFan(3)))
    queryIndex = (queryIndex + 1) % queryQueueElements;
  byte btCmd[6];
  debugln();
  debug(F("Next Query Command:"));
  debug(queryQueue[queryIndex].name);
  debug(F(",command:"));
  hexDebug((unsigned char *)queryQueue[queryIndex].cmd, 6);
  memcpy(btCmd, queryQueue[queryIndex].cmd, 6);
  queueBtCommand(queryQueue[queryIndex].name, btCmd);

  if (queryIndex < queryQueueElements - 1)
    queryIndex++;
  else
    queryIndex = 0;
}

// Gives every other poll slot of a BLE window to the exploration scan.
bool queueScanSlot() {
  if (!bleConnected) return false;
  byte cmd[6];
  unsigned index;
  if (!scanner.takeSlot(millis(), bleMtu, cmd, index)) return false;
  if (!queueBtCommand(Helper::READ_SCAN, cmd)) return false;
  publishScanProgress();
  return true;
}

bool writeQueueHasElements() {
  if (fanRefreshStep < fanRefreshComplete || fans.pending() || controlTransaction.pending() ||
      alarmReset.busy() || clockFramePending || diagnosticNext < Diagnostics::Count ||
      techNext < TechMenu::Blocks || alarmLogPending || chronoWriter.busy() ||
      chronoNext < Chrono::Blocks || alarmHistoryNext < AlarmLog::HistoryGroups)
    return true;
  for (uint8_t i = 0; i < btWriteQueueLength; i++) {
    if (btWriteQueue[i].name != Helper::NO_CMD)
      return true;
  }
  return false;
}

void handleBtFailure() {
  controlTransaction.cancel();
  if (currentOp == Helper::SET_CLOCK) {
    char status[8];
    if (lastModbusException >= 0) snprintf(status, sizeof(status), "EXC%02X", lastModbusException);
    else snprintf(status, sizeof(status), "ECHEC");
    recordClockWrite(status);
  }
  if (currentOp == Helper::READ_SCAN && currentScanChunk >= 0) {
    // Skip an unreadable chunk for the rest of this boot.
    scanner.markFailed(static_cast<unsigned>(currentScanChunk));
    publishScanChunk(static_cast<unsigned>(currentScanChunk), "ERREUR");
    publishScanProgress();
  }
  currentScanChunk = -1;
  if (currentOp == Helper::READ_ALARM_LOG) alarmLogRequestedIndex = -1;
  if (currentOp == Helper::READ_ALARM_HISTORY) {
    alarmHistoryNext = AlarmLog::HistoryGroups;
    alarmLogReadIndex = -1; // starts over at the next refresh
  }
  if (alarmReset.busy()) {
    alarmReset.fail();
    publishAlarmResult();
  }
  if (lastBtCommand[1] == 3) {
    const uint16_t reg = StoveProtocol::word(lastBtCommand + 2);
    const uint16_t count = StoveProtocol::word(lastBtCommand + 4);
    // A block holds many values: a missed reply keeps them until
    // diagnosticMaxAge, only a refusal by the stove hides them at once.
    if (lastModbusException >= 0)
      for (unsigned i = 0; i < Diagnostics::Count; ++i)
        if (Diagnostics::covers(reg, count, i)) invalidateDiagnostic(i);
  }
  const int block = TechMenu::blockOf(lastBtCommand);
  if (block >= 0)
    for (unsigned i = 0; i < TechMenu::Count; ++i)
      if (TechMenu::inBlock(i, static_cast<unsigned>(block))) invalidateTech(i);
  if (currentOp == Helper::READ_CHRONO) {
    const int failed = Chrono::blockOf(lastBtCommand);
    if (failed >= 0) failChronoRead(static_cast<unsigned>(failed));
  }
  if (currentOp == Helper::SET_CHRONO) {
    // Stop the remaining writes and show what the stove really holds.
    chronoWriter.cancel();
    mqttClient.publish("edilkamin/322707E4/chrono_result/state", "ERREUR");
    chronoNext = 0;
  }
  currentDiagnostic = -1;
  if (lastBtCommand[1] == 3 &&
      Diagnostics::covers(StoveProtocol::word(lastBtCommand + 2),
                          StoveProtocol::word(lastBtCommand + 4), Diagnostics::OperatingState)) {
    operatingStateKnown = false;
    publishAlarmAvailability();
  }
  if (currentOp == Helper::READ_ALARM) invalidateSensor(SensorDiscovery::Alarm);
  if (currentOp == Helper::READ_WARNING_FLAGS) {
    invalidateSensor(SensorDiscovery::Warnings);
    invalidateSensor(SensorDiscovery::PelletReserve);
    invalidateSensor(SensorDiscovery::MaintenanceDue);
  }
  if (currentOp == Helper::READ_CANALIZED_2) invalidateSensor(SensorDiscovery::Channel2);
  if (currentOp == Helper::READ_CANALIZED_3) invalidateSensor(SensorDiscovery::Channel3);
  if (currentOp == Helper::READ_FIREPLACE_MAIN_STATUS) invalidateSensor(SensorDiscovery::StatusCode);
  if (currentOp == Helper::READ_FAN || currentOp == Helper::READ_POWER ||
      currentOp == Helper::SET_FAN_1 || currentOp == Helper::SET_WRITE_NEW_POWER)
    fan1PowerFresh = false;
  if (currentOp == Helper::SET_FAN_2 || currentOp == Helper::SET_FAN_3 ||
      currentOp == Helper::READ_FAN_23) {
    fans.failWrite();
    publishExtraFanStates();
  }
  if (currentOp == Helper::READ_NUMBER_FAN) {
    fans.setEquipment(FanControl::UnknownEquipment);
    fanDiscoveryDirty = true;
    publishFanAvailability();
  }
  if (currentOp == Helper::READ_RELAX || currentOp == Helper::SET_RELAX_STATUS) {
    fans.cancelPending();
    fans.requireRefresh();
  }
}

bool writeBtData() {
  currentDiagnostic = -1;
  currentScanChunk = -1;
  lastBtCommandLength = 6;
  // Finish a confirmed prerequisite before any bootstrap or queued operation.
  bool selected = controlTransaction.take(lastBtCommand);
  if (selected) currentOp = transactionOp;
  if (!selected && clockFramePending) {
    clockFramePending = false;
    memcpy(lastBtCommand, clockFrame, sizeof(clockFrame));
    lastBtCommandLength = sizeof(clockFrame);
    currentOp = Helper::SET_CLOCK;
    selected = true;
  }
  if (!selected && alarmReset.requestReady()) {
    selected = alarmReset.take(lastBtCommand, lastBtCommandLength);
    if (selected) currentOp = Helper::ACKNOWLEDGE_ALARM;
  }
  while (fanRefreshStep < fanRefreshComplete && !selected) {
    const uint8_t step = fanRefreshStep++;
    if (step == 0) {
      currentOp = Helper::READ_NUMBER_FAN;
      memcpy(lastBtCommand, h.readNumberFan, 6);
    } else if (step == 1) {
      currentOp = Helper::READ_RELAX;
      memcpy(lastBtCommand, h.readRelax, 6);
    } else if (step == 2) {
      currentOp = Helper::READ_FAN;
      memcpy(lastBtCommand, h.readFan, 6);
    } else if (fans.hasExtraFans()) {
      currentOp = Helper::READ_FAN_23;
      memcpy(lastBtCommand, h.readFan23, 6);
    } else {
      continue;
    }
    selected = true;
  }
  for (int i = 0; i < btWriteQueueLength && !selected; ++i) {
    if (btWriteQueue[i].name == Helper::NO_CMD)
      continue;
    currentOp = btWriteQueue[i].name;
    memcpy(lastBtCommand, btWriteQueue[i].cmd, 6);
    // Keep arrival order even when new MQTT commands arrive during a request.
    for (uint8_t j = i; j + 1 < btWriteQueueLength; ++j)
      btWriteQueue[j] = btWriteQueue[j + 1];
    btWriteQueue[btWriteQueueLength - 1].name = Helper::NO_CMD;
    --i; // The next candidate moved into this slot if validation rejects it.
    if (currentOp == Helper::READ_SCAN) {
      // Only FC03 chunk reads built by RegisterScan are accepted here.
      if (!RegisterScan::isScanRequest(lastBtCommand) ||
          BleFrame::expectedResponseSize(lastBtCommand) + 3 > bleMtu)
        continue;
      currentScanChunk = RegisterScan::chunkIndex(StoveProtocol::word(lastBtCommand + 2));
    }
    if (currentOp == Helper::SET_FAN_1) {
      if (!fan1PowerFresh || !fans.settingsFresh() || !fans.canAccept(1))
        continue;
      lastBtCommand[5] = currentPowerLevel;
    } else if (currentOp == Helper::SET_WRITE_NEW_POWER) {
      if (!fan1PowerFresh)
        continue;
      lastBtCommand[4] = currentFan1Level;
    }
    if (currentOp == Helper::SET_ON_OFF || currentOp == Helper::SET_ON_OFF_CHRONO ||
        currentOp == Helper::SET_WRITE_NEW_POWER || currentOp == Helper::SET_AIRKARE ||
        currentOp == Helper::SET_PELLET_QUANTITY || currentOp == Helper::SET_RELAX_STATUS ||
        currentOp == Helper::SET_SETTING_HIGH || currentOp == Helper::SET_SETTING_LOW) {
      transactionOp = currentOp;
      if (!controlTransaction.begin(lastBtCommand,
                                    transactionOp == Helper::SET_AIRKARE
                                        ? StoveProtocol::ControlTransaction::AirKareBit
                                    : transactionOp == Helper::SET_PELLET_QUANTITY ||
                                              transactionOp == Helper::SET_SETTING_HIGH
                                        ? StoveProtocol::ControlTransaction::HighByte
                                    : transactionOp == Helper::SET_RELAX_STATUS ||
                                              transactionOp == Helper::SET_SETTING_LOW
                                        ? StoveProtocol::ControlTransaction::LowByte
                                        : StoveProtocol::ControlTransaction::OnOffBit))
        continue;
      currentOp = transactionOp == Helper::SET_ON_OFF || transactionOp == Helper::SET_AIRKARE
                      ? Helper::READ_FIREPLACE_COMMANDS :
                  transactionOp == Helper::SET_ON_OFF_CHRONO ? Helper::READ_ON_OFF_CHRONO :
                  transactionOp == Helper::SET_RELAX_STATUS ? Helper::READ_RELAX :
                  transactionOp == Helper::SET_PELLET_QUANTITY ||
                          transactionOp == Helper::SET_SETTING_HIGH ||
                          transactionOp == Helper::SET_SETTING_LOW ? Helper::READ_DIAGNOSTIC :
                  Helper::SET_CHANGE_AUTO_SWITCH;
    }
    selected = true;
  }
  if (!selected && chronoWriter.take(lastBtCommand)) {
    currentOp = Helper::SET_CHRONO;
    chronoWritten = true;
    selected = true;
  }
  if (!selected && fans.pending()) {
    selected = fans.beginWrite(lastBtCommand);
    currentOp = Helper::SET_FAN_2; // Both values use the same register/echo.
    if (!selected) {
      fans.cancelPending();
      debugln(F("Fan command cancelled: fresh settings unavailable or Relax active"));
    }
  }
  while (!selected && diagnosticNext < Diagnostics::Count) {
    const unsigned id = diagnosticNext++;
    if (Diagnostics::duplicateRead(id)) continue; // published with its twin
    if (Diagnostics::fields[id].kind == Diagnostics::Text && diagnosticValid[id] &&
        millis() - diagnosticTextRead[id] < diagnosticTextInterval) {
      diagnosticUpdated[id] = millis();
      continue;
    }
    Diagnostics::request(lastBtCommand, id);
    // The app negotiates a larger MTU for complete characteristic values.
    // Never turn an unsupported long notification into a disconnect loop.
    if (BleFrame::expectedResponseSize(lastBtCommand) + 3 > bleMtu) {
      for (unsigned i = 0; i < Diagnostics::Count; ++i)
        if (i == id || (Diagnostics::blockOf(id) >= 0 &&
                        Diagnostics::blockOf(i) == Diagnostics::blockOf(id)))
          invalidateDiagnostic(i);
      continue;
    }
    currentDiagnostic = static_cast<int>(id);
    currentOp = Helper::READ_DIAGNOSTIC;
    selected = true;
  }
  while (!selected && techNext < TechMenu::Blocks) {
    const unsigned block = techNext++;
    TechMenu::request(lastBtCommand, block);
    if (BleFrame::expectedResponseSize(lastBtCommand) + 3 > bleMtu) {
      for (unsigned i = 0; i < TechMenu::Count; ++i)
        if (TechMenu::inBlock(i, block)) invalidateTech(i);
      continue;
    }
    currentOp = Helper::READ_TECH_MENU;
    selected = true;
  }
  while (!selected && chronoNext < Chrono::Blocks && !chronoWriter.busy()) {
    const unsigned block = chronoNext++;
    Chrono::request(lastBtCommand, block);
    if (BleFrame::expectedResponseSize(lastBtCommand) + 3 > bleMtu) {
      failChronoRead(block);
      continue;
    }
    if (block == 0)
      for (unsigned b = 0; b < Chrono::Blocks; ++b) chronoImage.blockValid[b] = false;
    currentOp = Helper::READ_CHRONO;
    selected = true;
  }
  if (!selected && alarmLogPending) {
    uint8_t slot;
    alarmLogPending = false;
    if (alarmLogIndex >= 0 && alarmLogCount >= 0 &&
        AlarmLog::newestSlot(static_cast<uint8_t>(alarmLogIndex),
                             static_cast<uint8_t>(alarmLogCount), slot) &&
        AlarmLog::request(lastBtCommand, slot)) {
      alarmLogRequestedIndex = alarmLogIndex;
      currentOp = Helper::READ_ALARM_LOG;
      selected = true;
    }
  }
  if (!selected && alarmHistoryNext < AlarmLog::HistoryGroups) {
    AlarmLog::requestGroup(lastBtCommand,
                           AlarmLog::historyGroup(alarmHistoryNewest, alarmHistoryNext++));
    if (BleFrame::expectedResponseSize(lastBtCommand) + 3 > bleMtu) {
      alarmHistoryNext = AlarmLog::HistoryGroups;
    } else {
      currentOp = Helper::READ_ALARM_HISTORY;
      selected = true;
    }
  }
  if (!selected)
    return false;
  debug(F("-> Write cmd:"));
  debug(currentOp);
  debug(F(", data:"));
  hexDebug(lastBtCommand, lastBtCommandLength);
  debugln();
  lastBtPacketSize = h.createBtPacket(lastBtCommand, lastBtCommandLength, lastBtPacket);
  if (!lastBtPacketSize || lastBtPacketSize + 3 > bleMtu) {
    if (currentOp == Helper::SET_CLOCK) {
      char status[12];
      snprintf(status, sizeof(status), "MTU%u", static_cast<unsigned>(bleMtu));
      recordClockWrite(status);
      currentOp = Helper::NO_CMD;
    }
    handleBtFailure();
    return false;
  }
  bleRequestPending = true;
  if (!pRemoteCharacteristicWrite->writeValue(lastBtPacket, lastBtPacketSize)) {
    bleRequestPending = false;
    handleBtFailure();
    pClient->disconnect();
    return false;
  }
  return true;
}
void recordClockWrite(const char *status) {
  const size_t used = strlen(clockResult);
  snprintf(clockResult + used, sizeof(clockResult) - used, "%s%02X%02X:%s", used ? " " : "",
           lastBtCommand[2], lastBtCommand[3], status);
  mqttClient.publish(DiagnosticDiscovery::ClockResultTopic, clockResult, true);
}
bool processBtResponseData(byte *btData, size_t length = 32) {
  debug(F("<- BLE frame bytes: "));
  debugln(length);
  debug(F("<- Read, data:"));
  Helper::structDatagram d;
  byte decrypted[BleFrame::MaxSize];
  if (!BleFrame::notificationSizeValid(length, lastBtCommand) ||
      !h.aesDecrypt(btData, decrypted, length)) return false;
  const Modbus::Response response =
      Modbus::validate(decrypted + 20, length - 20, lastBtCommand);
  if (response == Modbus::Response::Invalid) {
    debugln(F("Ignoring invalid/mismatched Modbus response"));
    return false;
  }
  if (response == Modbus::Response::Exception) {
    bleRequestPending = false;
    debug(F("Modbus exception: "));
    debugln(decrypted[22]);
    lastModbusException = decrypted[22];
    handleBtFailure();
    lastModbusException = -1;
    return true;
  }
  bleRequestPending = false;
  if (response == Modbus::Response::Read) decodeDiagnostics(decrypted + 20);
  currentDiagnostic = -1;
  if (currentOp == Helper::ACKNOWLEDGE_ALARM) {
    alarmReset.accept(decrypted + 20, length - 20);
    publishAlarmResult();
    return true;
  }
  controlTransaction.acknowledge(decrypted + 20);
  memcpy(&d, decrypted, sizeof(d));
  hexDebug(d.payload, 6);
  debugln();
  if ((d.payload[1] == 6 || d.payload[1] == 0x10) && currentOp == Helper::SET_CLOCK)
    recordClockWrite("OK");
  if (d.payload[1] == 6) { // Set Response
    debug(F("Set-Response for cmd:"));
    debug(currentOp);
    debug("; data:");
    hexDebug(d.payload, 6);
    debugln("");
    if (currentOp == Helper::SET_FAN_2 || currentOp == Helper::SET_FAN_3) {
      fans.updatePair(d.payload[4], d.payload[5]);
      publishExtraFanStates();
    } else if (currentOp == Helper::SET_ON_OFF || currentOp == Helper::SET_AIRKARE) {
      mqttClient.publish("edilkamin/322707E4/hvac_mode/state",
                         (d.payload[5] & 1) ? "heat" : "off", true);
      mqttClient.publish("edilkamin/322707E4/airkare/state",
                         (d.payload[4] & 0x04) ? "ON" : "OFF");
    } else if (currentOp == Helper::SET_RELAX_STATUS) {
      fans.setRelax(d.payload[5] != 0); // high byte = automatic DST
      publishFanAvailability();
      if (d.payload[5] == 0)
        mqttClient.publish("edilkamin/322707E4/relax/state", "OFF");
      else if (d.payload[5] == 1)
        mqttClient.publish("edilkamin/322707E4/relax/state", "ON");
    } else if (currentOp == Helper::SET_WRITE_NEW_POWER && !automatic) {
      currentFan1Level = d.payload[4];
      currentPowerLevel = d.payload[5];
      switch (d.payload[5]) {
      case 1:
        mqttClient.publish("edilkamin/322707E4/preset_mode/state", "Man. P1", true);
        break;
      case 2:
        mqttClient.publish("edilkamin/322707E4/preset_mode/state", "Man. P2", true);
        break;
      case 3:
        mqttClient.publish("edilkamin/322707E4/preset_mode/state", "Man. P3", true);
        break;
      case 4:
        mqttClient.publish("edilkamin/322707E4/preset_mode/state", "Man. P4", true);
        break;
      case 5:
        mqttClient.publish("edilkamin/322707E4/preset_mode/state", "Man. P5", true);
        break;
      }
    } else if (currentOp == Helper::SET_FAN_1) {
      currentFan1Level = d.payload[4];
      currentPowerLevel = d.payload[5];
      switch (d.payload[4]) {
      case 1:
        mqttClient.publish("edilkamin/322707E4/fan_mode/state", "20%", true);
        break;
      case 2:
        mqttClient.publish("edilkamin/322707E4/fan_mode/state", "40%", true);
        break;
      case 3:
        mqttClient.publish("edilkamin/322707E4/fan_mode/state", "60%", true);
        break;
      case 4:
        mqttClient.publish("edilkamin/322707E4/fan_mode/state", "80%", true);
        break;
      case 5:
        mqttClient.publish("edilkamin/322707E4/fan_mode/state", "100%", true);
        break;
      case 6:
        mqttClient.publish("edilkamin/322707E4/fan_mode/state", "Auto", true);
        break;
      }
    } else if (currentOp == Helper::SET_CHRONO) {
      if (!chronoWriter.busy()) {
        mqttClient.publish("edilkamin/322707E4/chrono_result/state", "OK");
        chronoNext = 0; // Read back what the stove now holds.
      }
    } else if (currentOp == Helper::SET_ON_OFF_CHRONO) {
      if (d.payload[5] == 0)
        mqttClient.publish("edilkamin/322707E4/chrono_mode/state", "OFF");
      else if (d.payload[5] == 1)
        mqttClient.publish("edilkamin/322707E4/chrono_mode/state", "ON");
    } else if (currentOp == Helper::SET_STANDBY_STATUS) {
      if (d.payload[4] == 0 && d.payload[5] == 0)
        mqttClient.publish("edilkamin/322707E4/standby/state", "OFF");
      else if (d.payload[4] == 1 && d.payload[5] == 0)
        mqttClient.publish("edilkamin/322707E4/standby/state", "ON");
    } else if (currentOp == Helper::SET_CHANGE_AUTO_SWITCH) {
      if (d.payload[4] == 0) {
        automatic = false;
        mqttClient.publish("edilkamin/322707E4/automatic_mode/state", "OFF");
      } else if (d.payload[4] == 1) {
        automatic = true;
        mqttClient.publish("edilkamin/322707E4/automatic_mode/state", "ON");
        mqttClient.publish("edilkamin/322707E4/preset_mode/state", "Auto", true);
      }
    } else if (currentOp == Helper::SET_WRITE_NEW_TEMP) {
      publishTemperature("edilkamin/322707E4/target_temperature/state", d.payload + 4);
    } else if (currentOp == Helper::SET_SETTING_WORD || currentOp == Helper::SET_SETTING_HIGH ||
               currentOp == Helper::SET_SETTING_LOW) {
      // The echo only proves reception (see the stove clock): show what the
      // stove holds by reading the register back.
      const byte readBack[6] = {1, 3, d.payload[2], d.payload[3], 0, 1};
      queueBtCommand(Helper::READ_DIAGNOSTIC, readBack);
    } else if (currentOp == Helper::SET_PELLET_QUANTITY ||
               currentOp == Helper::SET_STANDBY_TIME) {
      // The FC06 echo is the stored value: publish it as the new state.
      const unsigned id = currentOp == Helper::SET_PELLET_QUANTITY
                              ? Diagnostics::PelletQuantity : Diagnostics::StandbyDelay;
      char value[24];
      if (Diagnostics::decode(id, d.payload + 4, 2, value, sizeof(value)))
        publishDiagnostic(id, value);
    }
  } else if (d.payload[1] == 3) { // Query Response
    debug(F("Response for query-cmd:"));
    debug(currentOp);
    debug("; data:");
    hexDebug(d.payload, 6);

    debugln();
    if (currentOp == Helper::READ_ALARM_LOG) {
      const byte *frame = decrypted + 20;
      AlarmLog::Entry entry;
      uint8_t slot;
      if (alarmLogRequestedIndex >= 0 &&
          AlarmLog::newestSlot(static_cast<uint8_t>(alarmLogRequestedIndex),
                               static_cast<uint8_t>(alarmLogCount < 0 ? 1 : alarmLogCount), slot) &&
          AlarmLog::decode(frame + 3, frame[2], entry)) {
        publishLastAlarm(entry, slot);
        alarmLogReadIndex = alarmLogRequestedIndex;
        startAlarmHistory(slot);
      }
      alarmLogRequestedIndex = -1;
    } else if (currentOp == Helper::READ_ALARM_HISTORY) {
      storeAlarmHistory(decrypted + 23, decrypted[22]);
    } else if (currentOp == Helper::READ_SCAN) {
      // Validated FC03 reply: byte count at [2], data from [3].
      const byte *frame = decrypted + 20;
      char value[2 * 2 * RegisterScan::ChunkRegisters + 1];
      if (currentScanChunk >= 0 &&
          RegisterScan::hex(frame + 3, frame[2], value, sizeof(value)))
        publishScanChunk(static_cast<unsigned>(currentScanChunk), value);
      currentScanChunk = -1;
      publishScanProgress();
    } else if (currentOp == Helper::READ_FIREPLACE_COMMANDS) {
      mqttClient.publish("edilkamin/322707E4/hvac_mode/state",
                         (d.payload[4] & 1) ? "heat" : "off", true);
      mqttClient.publish("edilkamin/322707E4/airkare/state",
                         (d.payload[3] & 0x04) ? "ON" : "OFF");
    } else if (currentOp == Helper::READ_ALARM) {
      char value[8];
      snprintf(value, sizeof(value), "%u", d.payload[3]);
      publishSensor(SensorDiscovery::Alarm, value);
    } else if (currentOp == Helper::READ_CANALIZED_2 || currentOp == Helper::READ_CANALIZED_3) {
      char value[12];
      StoveProtocol::temperature(StoveProtocol::word(d.payload + 3), value, sizeof(value));
      publishSensor(currentOp == Helper::READ_CANALIZED_2 ? SensorDiscovery::Channel2 :
                    SensorDiscovery::Channel3, value);
    } else if (currentOp == Helper::READ_NUMBER_FAN) {
      const byte previous = fans.equipment();
      fans.setEquipment(d.payload[4]);
      char code[4];
      snprintf(code, sizeof(code), "%u", d.payload[4]);
      mqttClient.publish("edilkamin/322707E4/fan_configuration/state", code, true);
      if (previous != fans.equipment())
        fanDiscoveryDirty = true;
      if (!fans.hasFan(2)) invalidateSensor(SensorDiscovery::Channel2);
      if (!fans.hasFan(3)) invalidateSensor(SensorDiscovery::Channel3);
      publishFanAvailability();
    } else if (currentOp == Helper::READ_FAN_23) {
      fans.updatePair(d.payload[3], d.payload[4]);
      publishExtraFanStates();
    } else if (currentOp == Helper::READ_AUTOMATIC) {
      if (d.payload[3] == 1) {
        automatic = true;
        mqttClient.publish("edilkamin/322707E4/automatic_mode/state", "ON");
        mqttClient.publish("edilkamin/322707E4/preset_mode/state", "Auto", true);
      } else if (d.payload[3] == 0) {
        automatic = false;
        mqttClient.publish("edilkamin/322707E4/automatic_mode/state", "OFF");
      }
    } else if (currentOp == Helper::READ_POWER && !automatic) {
      currentPowerLevel = d.payload[4];
      switch (d.payload[4]) {
      case 1:
        mqttClient.publish("edilkamin/322707E4/preset_mode/state", "Man. P1", true);
        break;
      case 2:
        mqttClient.publish("edilkamin/322707E4/preset_mode/state", "Man. P2", true);
        break;
      case 3:
        mqttClient.publish("edilkamin/322707E4/preset_mode/state", "Man. P3", true);
        break;
      case 4:
        mqttClient.publish("edilkamin/322707E4/preset_mode/state", "Man. P4", true);
        break;
      case 5:
        mqttClient.publish("edilkamin/322707E4/preset_mode/state", "Man. P5", true);
        break;
      }
    } else if (currentOp == Helper::READ_MAIN_ENV_TEMP) {
      publishTemperature("edilkamin/322707E4/temperature/state", d.payload + 3);
    } else if (currentOp == Helper::READ_THERMOCOUPLE_TEMP) {
      publishTemperature("edilkamin/322707E4/thermocouple_temperature/state", d.payload + 3);
    } else if (currentOp == Helper::READ_TEMPERATURE) {
      publishTemperature("edilkamin/322707E4/target_temperature/state", d.payload + 3);
    } else if (currentOp == Helper::READ_FAN) {
      currentFan1Level = d.payload[3];
      currentPowerLevel = d.payload[4];
      fan1PowerValid = fan1PowerFresh =
          currentFan1Level <= 6 && currentPowerLevel <= 5;
      switch (d.payload[3]) {
      case 1:
        mqttClient.publish("edilkamin/322707E4/fan_mode/state", "20%", true);
        break;
      case 2:
        mqttClient.publish("edilkamin/322707E4/fan_mode/state", "40%", true);
        break;
      case 3:
        mqttClient.publish("edilkamin/322707E4/fan_mode/state", "60%", true);
        break;
      case 4:
        mqttClient.publish("edilkamin/322707E4/fan_mode/state", "80%", true);
        break;
      case 5:
        mqttClient.publish("edilkamin/322707E4/fan_mode/state", "100%", true);
        break;
      case 6:
        mqttClient.publish("edilkamin/322707E4/fan_mode/state", "Auto", true);
        break;
      }
    } else if (currentOp == Helper::READ_RELAX) {
      if (d.payload[4] <= 1) {
        fans.setRelax(d.payload[4] == 1);
        publishFanAvailability();
      } else {
        handleBtFailure();
      }
      if (d.payload[4] == 0)
        mqttClient.publish("edilkamin/322707E4/relax/state", "OFF");
      else if (d.payload[4] == 1)
        mqttClient.publish("edilkamin/322707E4/relax/state", "ON");
    } else if (currentOp == Helper::READ_STANDBY_STATUS) {
      if (d.payload[3] == 0)
        mqttClient.publish("edilkamin/322707E4/standby/state", "OFF");
      else if (d.payload[3] == 1)
        mqttClient.publish("edilkamin/322707E4/standby/state", "ON");
    } else if (currentOp == Helper::READ_ON_OFF_CHRONO) {
      if (d.payload[4] == 0)
        mqttClient.publish("edilkamin/322707E4/chrono_mode/state", "OFF");
      else if (d.payload[4] == 1)
        mqttClient.publish("edilkamin/322707E4/chrono_mode/state", "ON");
    } else if (currentOp == Helper::READ_FIREPLACE_MAIN_STATUS) {
      char value[64];
      StoveProtocol::statusText(d.payload[3], d.payload[4], value, sizeof(value));
      mqttClient.publish("edilkamin/322707E4/status/state", value);
      snprintf(value, sizeof(value), "%u/%u", d.payload[4], d.payload[3]);
      publishSensor(SensorDiscovery::StatusCode, value);
    } else if (currentOp == Helper::READ_WARNING_FLAGS) {
      // Two registers = four data bytes. d.payload has only six bytes total;
      // use the validated decrypted frame for the fourth data byte.
      const byte *data = decrypted + 23;
      const bool reserve = StoveProtocol::pelletReserve(data);
      mqttClient.publish("edilkamin/322707E4/pellet_level/state", reserve ? "Reserve" : "Ok");
      publishSensor(SensorDiscovery::PelletReserve, reserve ? "ON" : "OFF");
      publishSensor(SensorDiscovery::MaintenanceDue,
                    StoveProtocol::maintenanceDue(data) ? "ON" : "OFF");
      char value[12];
      snprintf(value, sizeof(value), "%02X%02X%02X%02X", data[0], data[1], data[2], data[3]);
      publishSensor(SensorDiscovery::Warnings, value);
    }
  }
  return true;
}

// MQTT-Callback
void mqttCallback(String topic, byte *message, unsigned int length) {
  debugln();
  debug(F("MQTT-Message arrived with topic: "));
  debug(topic);
  debug(F(". Message: "));
  String msg;
  msg.reserve(length);
  for (unsigned int i = 0; i < length; i++) {
    // debug((char)message[i]);
    msg += (char)message[i];
  }
  if (msg.length() != strlen(msg.c_str())) return; // Reject embedded NUL payloads.
  debug(msg);
  const bool switchTopic = topic == "edilkamin/322707E4/automatic_mode/set" ||
      topic == "edilkamin/322707E4/relax/set" || topic == "edilkamin/322707E4/chrono_mode/set" ||
      topic == "edilkamin/322707E4/standby/set" || topic == "edilkamin/322707E4/bluetooth/set" ||
      topic == "edilkamin/322707E4/airkare/set";
  if (switchTopic && msg != "ON" && msg != "OFF") return;
  // debugln("");
  byte btCmd[6];
  if (topic == "homeassistant/status") {
    if (msg == "online") {
      fanDiscoveryDirty = sensorDiscoveryDirty = diagnosticDiscoveryDirty =
          scanDiscoveryDirty = alarmLogDiscoveryDirty = true;
      // v3.4.3: read the setpoint now instead of waiting for the next BLE
      // window (up to 3 min). Read only: the stove and its chrono own the
      // setpoint, so nothing is ever written back from here.
      queueBtCommand(Helper::READ_TEMPERATURE, h.readTemperature);
    }
  } else if (topic == ScanDiscovery::CommandTopic) {
    scanPersistDirty = true;
    if (msg == "ON") {
      scanner.start(millis());
      if (!scanAnnounced) {
        scanAnnounced = true;
        scanDiscoveryDirty = true;
      }
    } else if (msg == "OFF") {
      scanner.stop();
    } else if (msg == "CLEAR") {
      scanner.stop();
      clearScanEntities();
    } else {
      return;
    }
    publishScanProgress();
  } else if (topic == "edilkamin/322707E4/diagnostics/refresh") {
    if (msg == "PRESS") refreshDiagnostics();
  } else if (topic == "edilkamin/322707E4/maintenance_reset/set") {
    // Same effect as the remote menu 6446 "RESET HEURES": the five maintenance
    // counters are written to 0. Exact payload required (HA asks confirmation).
    if (msg != "RESET") return;
    uint8_t free = 0;
    for (uint8_t i = 0; i < btWriteQueueLength; i++)
      if (btWriteQueue[i].name == Helper::NO_CMD) ++free;
    if (free < StoveProtocol::MaintenanceCount) {
      debugln(F("Maintenance reset rejected: command queue busy"));
      return;
    }
    for (uint8_t i = 0; i < StoveProtocol::MaintenanceCount; i++) {
      const uint16_t reg = StoveProtocol::MaintenanceFirst + i;
      const byte cmd[6] = {1, 6, static_cast<byte>(reg >> 8), static_cast<byte>(reg), 0, 0};
      queueBtCommand(Helper::SET_MAINTENANCE_RESET, cmd);
    }
    doBtConnect = true;
  } else if (topic == "edilkamin/322707E4/stove_clock/set") {
    // v3.4.4: write the ESP's NTP time (Europe/Paris, DST included) into the
    // stove clock 0x0316-0x0319, then re-read it through the diagnostics pass.
    // One FC16 frame, exactly as the official app does (see StoveClock.h).
    if (msg != "SYNC") return;
    time_t now = time(nullptr);
    if (now < 1700000000) {
      debugln(F("Clock sync rejected: NTP time not available"));
      return;
    }
    now += 2; // the write lands about 2 s after this point
    setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);
    tzset();
    struct tm local;
    localtime_r(&now, &local);
    uint16_t words[StoveClock::Registers];
    if (!StoveClock::encode(local.tm_year + 1900, local.tm_mon + 1, local.tm_mday,
                            local.tm_hour, local.tm_min, local.tm_sec,
                            (local.tm_wday + 6) % 7, words))
      return;
    clockResult[0] = '\0';
    StoveClock::buildFrame(words, clockFrame);
    clockFramePending = true;
    refreshDiagnostics();
  } else if (topic == "edilkamin/322707E4/chrono_day/set") {
    // "<day 0-6, Monday first>:<48 digits 1/2, 00:00 first>", week A and B.
    unsigned day;
    uint16_t words[Chrono::DayRegisters];
    if (!Chrono::parseDayCommand(msg.c_str(), msg.length(), day, words) ||
        !chronoWriter.beginDay(day, words))
      return;
    mqttClient.publish("edilkamin/322707E4/chrono_result/state", "ENVOI");
    doBtConnect = true;
  } else if (topic == "edilkamin/322707E4/chrono_t1/set" ||
             topic == "edilkamin/322707E4/chrono_t2/set") {
    uint16_t tenths;
    if (!Chrono::parseTemperature(msg.c_str(), msg.length(), tenths) ||
        !chronoWriter.beginTemperature(topic == "edilkamin/322707E4/chrono_t2/set" ? Chrono::T2
                                                                                    : Chrono::T1,
                                       tenths))
      return;
    mqttClient.publish("edilkamin/322707E4/chrono_result/state", "ENVOI");
    doBtConnect = true;
  } else if (topic == "edilkamin/322707E4/ota/set") {
    if (msg == "INSTALL") otaInstallRequested = true;
  } else if (topic == "edilkamin/322707E4/chrono/refresh") {
    if (msg != "PRESS") return;
    if (chronoNext >= Chrono::Blocks && !chronoWriter.busy()) chronoNext = 0;
    doBtConnect = true;
  } else if (topic == "edilkamin/322707E4/alarm_reset/set") {
    if (msg != "PRESS" || controlTransaction.pending() || alarmReset.busy()) return;
    if (alarmReset.begin()) {
      doBtConnect = true;
      publishAlarmResult();
    }
  } else if (topic == "edilkamin/322707E4/fan2_mode/set" ||
             topic == "edilkamin/322707E4/fan3_mode/set") {
    const byte fan = topic == "edilkamin/322707E4/fan2_mode/set" ? 2 : 3;
    if (!fans.request(fan, FanControl::parseExtraMode(msg.c_str()))) {
      debugln(F("Rejected fan command: invalid mode, absent fan, or Relax active/unknown"));
      return;
    }
    // Also cancel a scheduled disconnect decided in the previous loop iteration.
    doBtConnect = true;
    if (fanRefreshStep == fanRefreshComplete && !fans.ready() && bleConnected)
      fanRefreshStep = 0;
  } else if (topic == "edilkamin/322707E4/bluetooth/set") {
    if (msg == "ON")
      doBtConnect = true;
    if (msg == "OFF")
      doBtConnect = false;
  } else if (topic == "edilkamin/322707E4/hvac_mode/set") {
    if (msg != "heat" && msg != "off") return;
    memcpy(btCmd, h.setOnOff, 6);
    if (msg == "heat")
      btCmd[5] = 1;
    else if (msg == "off")
      btCmd[5] = 0;
    queueBtCommand(Helper::SET_ON_OFF, btCmd);
  } else if (topic == "edilkamin/322707E4/fan_mode/set") {
    const byte level = FanControl::parseMode(msg.c_str());
    if (!level || !fan1PowerValid || !fans.canAccept(1))
      return;
    memcpy(btCmd, h.setFan1, 6);
    btCmd[4] = level;
    btCmd[5] = currentPowerLevel;
    queueBtCommand(Helper::SET_FAN_1, btCmd);
    if (bleConnected && !fan1PowerFresh && fanRefreshStep == fanRefreshComplete)
      fanRefreshStep = 0;
  } else if (topic == "edilkamin/322707E4/automatic_mode/set") {
    memcpy(btCmd, h.setChangeAutoSwitch, 6);
    if (msg == "ON")
      btCmd[4] = 1;
    else if (msg == "OFF")
      btCmd[4] = 0;
    queueBtCommand(Helper::SET_CHANGE_AUTO_SWITCH, btCmd);
  } else if (topic == "edilkamin/322707E4/preset_mode/set" && fan1PowerValid) {
    if (msg == "Auto") {
      memcpy(btCmd, h.setChangeAutoSwitch, 6);
      btCmd[4] = 1;
      queueBtCommand(Helper::SET_CHANGE_AUTO_SWITCH, btCmd);
    } else {
      memcpy(btCmd, h.setWriteNewPower, 6);
      btCmd[4] = currentFan1Level;
      if (msg == "Man. P1")
        btCmd[5] = 1;
      else if (msg == "Man. P2")
        btCmd[5] = 2;
      else if (msg == "Man. P3")
        btCmd[5] = 3;
      else if (msg == "Man. P4")
        btCmd[5] = 4;
      else if (msg == "Man. P5")
        btCmd[5] = 5;
      else
        return;
      queueBtCommand(Helper::SET_WRITE_NEW_POWER, btCmd);
    }
  } else if (topic == "edilkamin/322707E4/target_temperature/set") {
    uint16_t t;
    if (!StoveProtocol::parseTemperature(msg.c_str(), t)) {
      debugln(F("Rejected temperature: expected decimal Celsius in range 5..35"));
      return;
    }
    memcpy(btCmd, h.setWriteNewTemperature, 6);
    btCmd[4] = (uint8_t)(t >> 8);
    btCmd[5] = (uint8_t)t;
    queueBtCommand(Helper::SET_WRITE_NEW_TEMP, btCmd);
  } else if (topic == "edilkamin/322707E4/relax/set") {
    memcpy(btCmd, h.setRelaxStatus, 6);
    if (msg == "ON") {
      btCmd[4] = 0;
      btCmd[5] = 1;
    } else if (msg == "OFF") {
      btCmd[4] = 0;
      btCmd[5] = 0;
    }
    queueBtCommand(Helper::SET_RELAX_STATUS, btCmd);
  } else if (topic == "edilkamin/322707E4/airkare/set") {
    // Only bit 10 is applied; the transaction re-reads 0x031C first and keeps
    // ON/OFF and every other bit unchanged.
    memcpy(btCmd, h.setAirKare, 6);
    btCmd[4] = msg == "ON" ? 0x04 : 0x00;
    btCmd[5] = 0;
    queueBtCommand(Helper::SET_AIRKARE, btCmd);
  } else if (topic == "edilkamin/322707E4/pellet_quantity/set") {
    uint8_t level;
    if (!StoveProtocol::parsePelletQuantity(msg.c_str(), level)) {
      debugln(F("Rejected pellet quantity: expected Bas, Moyen or Haut"));
      return;
    }
    // High byte only; the transaction re-reads 0x0546 and keeps the low byte.
    const byte cmd[6] = {1, 6, 5, 70, level, 0};
    queueBtCommand(Helper::SET_PELLET_QUANTITY, cmd);
    doBtConnect = true;
  } else if (topic == "edilkamin/322707E4/standby_delay/set") {
    uint16_t seconds;
    if (!StoveProtocol::parseStandbyDelay(msg.c_str(), seconds)) {
      debugln(F("Rejected standby delay: expected 60..1800 s in steps of 30"));
      return;
    }
    const byte cmd[6] = {1, 6, 5, 45, static_cast<byte>(seconds >> 8),
                         static_cast<byte>(seconds)};
    queueBtCommand(Helper::SET_STANDBY_TIME, cmd);
    doBtConnect = true;
  } else if (topic == "edilkamin/322707E4/chrono_mode/set") {
    memcpy(btCmd, h.setOnOffChrono, 6);
    if (msg == "ON")
      btCmd[5] = 1;
    else if (msg == "OFF")
      btCmd[5] = 0;
    queueBtCommand(Helper::SET_ON_OFF_CHRONO, btCmd);
  } else if (topic == "edilkamin/322707E4/standby/set") {
    memcpy(btCmd, h.setStandbyStatus, 6);
    if (msg == "ON") {
      btCmd[4] = 1;
      btCmd[5] = 0;
    } else if (msg == "OFF") {
      btCmd[4] = 0;
      btCmd[5] = 0;
    }
    queueBtCommand(Helper::SET_STANDBY_STATUS, btCmd);
  } else {
    // v3.4.8 comfort settings, restricted to the UserSettings table.
    for (unsigned i = 0; i < UserSettings::Count; ++i) {
      const UserSettings::Setting &setting = UserSettings::settings[i];
      char expected[80];
      DiagnosticDiscovery::topic(expected, sizeof(expected), setting.id, "set");
      if (topic != expected) continue;
      int16_t raw;
      if (!UserSettings::parse(setting, msg.c_str(), raw)) {
        debugln(F("Rejected setting: value outside the allowed range"));
        return;
      }
      byte cmd[6];
      UserSettings::command(setting, raw, cmd);
      queueBtCommand(setting.part == UserSettings::Word   ? Helper::SET_SETTING_WORD
                     : setting.part == UserSettings::High ? Helper::SET_SETTING_HIGH
                                                          : Helper::SET_SETTING_LOW,
                     cmd);
      return;
    }
  }
}

// MQTT reconnect (helpers below are outside the host-tested section)
// ---------- v3.4.1 firmware update (HA update entity) ----------
char otaLatest[16] = "";
bool otaDiscoveryDirty = true;
unsigned long otaLastCheck = 0;
bool otaChecked = false;

void publishOtaState(bool inProgress, int percent = -1) {
  char json[200];
  if (OtaVersion::stateJson(json, sizeof(json), EDILKAMIN_VERSION, otaLatest, inProgress, percent))
    mqttClient.publish("edilkamin/322707E4/ota/state", json, true);
}

void publishOtaDiscovery() {
  JsonDocument config;
  config["name"] = "Firmware";
  config["unique_id"] = "322707E4_edilkamin_firmware_update";
  config["device_class"] = "firmware";
  config["entity_category"] = "config";
  config["state_topic"] = "edilkamin/322707E4/ota/state";
  config["command_topic"] = "edilkamin/322707E4/ota/set";
  config["payload_install"] = "INSTALL";
  config["title"] = EDILKAMIN_FIRMWARE_NAME;
  config["release_url"] = "https://github.com/jmsansig-lab/Edilkamin_BT/commits/master";
  config["device"]["identifiers"].to<JsonArray>().add("322707E4");
  JsonArray availability = config["availability"].to<JsonArray>();
  JsonObject bridge = availability.add<JsonObject>();
  bridge["topic"] = "edilkamin/322707E4/bridge/availability";
  bridge["payload_available"] = "ONLINE";
  bridge["payload_not_available"] = "OFFLINE";
  String payload;
  serializeJson(config, payload);
  if (mqttClient.publish("homeassistant/update/edilkamin_322707E4_firmware/config", payload.c_str(), true)) {
    otaDiscoveryDirty = false;
    publishOtaState(false);
  }
}

void otaCheck() {
  otaChecked = true;
  otaLastCheck = millis();
  OtaUpdate::Info info;
  String error;
  if (OtaUpdate::fetchInfo(info, error)) {
    strlcpy(otaLatest, info.version, sizeof(otaLatest));
    mqttClient.publish("edilkamin/322707E4/ota/result", ("Dernière version : " + String(info.version)).c_str(), true);
  } else {
    mqttClient.publish("edilkamin/322707E4/ota/result", ("Vérification impossible : " + error).c_str(), true);
  }
  publishOtaState(false);
}

void otaProgress(int percent) {
  publishOtaState(true, percent);
  mqttClient.loop();
}

void otaInstall() {
  otaInstallRequested = false;
  // Free the BLE link and its memory first; the stove keeps running on its own.
  doBtConnect = false;
  if (pClient && pClient->isConnected()) pClient->disconnect();
  BLEDevice::getScan()->stop();
  publishOtaState(true, 0);
  mqttClient.publish("edilkamin/322707E4/ota/result", "Téléchargement…", true);
  OtaUpdate::Info info;
  String error;
  bool ok = OtaUpdate::fetchInfo(info, error);
  if (ok) {
    strlcpy(otaLatest, info.version, sizeof(otaLatest));
    if (OtaVersion::compare(info.version, EDILKAMIN_VERSION) <= 0) {
      error = "déjà à jour";
      ok = false;
    }
  }
  if (ok) ok = OtaUpdate::install(info, error, otaProgress);
  if (ok) {
    mqttClient.publish("edilkamin/322707E4/ota/result", ("Installé : " + String(info.version) + ", redémarrage").c_str(), true);
    publishOtaState(true, 100);
    mqttClient.loop();
    delay(1500);
    ESP.restart();
  }
  mqttClient.publish("edilkamin/322707E4/ota/result", ("Échec : " + error).c_str(), true);
  publishOtaState(false);
  doBtConnect = true;
}

// MQTT reconnect
void mqttReconnect() {
  debug(F("Attempting MQTT connection..."));
  debug(F(" Server: "));
  debug(mqtt_server);
  debug(F(" User: "));
  debugln(mqtt_user);
  if (mqttClient.connect(hostname, mqtt_user, mqtt_pass,
                         "edilkamin/322707E4/bridge/availability", 1, true,
                         "OFFLINE")) {
    mqttClient.publish("edilkamin/322707E4/bridge/availability", "ONLINE", true);
    mqttClient.publish("edilkamin/322707E4/firmware_version/state", EDILKAMIN_VERSION, true);
    publishFanAvailability();
    fanDiscoveryDirty = sensorDiscoveryDirty = true;
    msLastMqttConnect = millis(); // Reset watchdog on successful connect
    mqttAuthFailures = 0;
    debugln(F("Connected. Subscripting to topics..."));
    mqttClient.subscribe("edilkamin/322707E4/fan_mode/set", true);
    mqttClient.subscribe("edilkamin/322707E4/fan2_mode/set", 1);
    mqttClient.subscribe("edilkamin/322707E4/fan3_mode/set", 1);
    mqttClient.subscribe("homeassistant/status", 1);
    mqttClient.subscribe("edilkamin/322707E4/hvac_mode/set", true);
    mqttClient.subscribe("edilkamin/322707E4/preset_mode/set", true);
    mqttClient.subscribe("edilkamin/322707E4/target_temperature/set", true);
    mqttClient.subscribe("edilkamin/322707E4/relax/set", true);
    mqttClient.subscribe("edilkamin/322707E4/automatic_mode/set", true);
    mqttClient.subscribe("edilkamin/322707E4/airkare/set", true);
    // v3.4.0: the chrono switch no longer retains its command; drop any old
    // retained ON/OFF so a reconnect cannot override the remote.
    mqttClient.publish("edilkamin/322707E4/chrono_mode/set", "", true);
    mqttClient.subscribe("edilkamin/322707E4/chrono_mode/set", true);
    mqttClient.subscribe("edilkamin/322707E4/standby/set", true);
    mqttClient.subscribe("edilkamin/322707E4/bluetooth/set", true);
    mqttClient.subscribe("edilkamin/322707E4/diagnostics/refresh", 1);
    mqttClient.subscribe("edilkamin/322707E4/alarm_reset/set", 1);
    mqttClient.subscribe("edilkamin/322707E4/maintenance_reset/set", 1);
    mqttClient.subscribe("edilkamin/322707E4/stove_clock/set", 1);
    mqttClient.subscribe("edilkamin/322707E4/chrono_day/set", 1);
    mqttClient.subscribe("edilkamin/322707E4/chrono_t1/set", 1);
    mqttClient.subscribe("edilkamin/322707E4/chrono_t2/set", 1);
    mqttClient.subscribe("edilkamin/322707E4/chrono/refresh", 1);
    mqttClient.subscribe("edilkamin/322707E4/ota/set", 1);
    otaDiscoveryDirty = true;
    mqttClient.subscribe("edilkamin/322707E4/pellet_quantity/set", 1);
    mqttClient.subscribe("edilkamin/322707E4/standby_delay/set", 1);
    for (unsigned i = 0; i < UserSettings::Count; ++i) {
      char topic[80];
      DiagnosticDiscovery::topic(topic, sizeof(topic), UserSettings::settings[i].id, "set");
      mqttClient.subscribe(topic, 1);
    }
    mqttClient.subscribe(ScanDiscovery::CommandTopic, 1);
    diagnosticDiscoveryDirty = scanDiscoveryDirty = alarmLogDiscoveryDirty = true;

    debugln("Publishing Autodiscover Config to HA...");
    publishFanDiscovery();
    mqttClient.publish(
        "homeassistant/switch/edilkamin_322707E4_automatic_mode/config",
        h.jsonAutodiscoverAutomaticMode, true);
    mqttClient.publish("homeassistant/switch/edilkamin_322707E4_relax/config",
                       h.jsonAutodiscoverRelax, true);
    mqttClient.publish("homeassistant/switch/edilkamin_322707E4_airkare/config",
                       h.jsonAutodiscoverAirkare, true);
    mqttClient.publish(
        "homeassistant/switch/edilkamin_322707E4_chrono_mode/config",
        h.jsonAutodiscoverCronoMode, true);
    mqttClient.publish("homeassistant/switch/edilkamin_322707E4_standby/config",
                       h.jsonAutodiscoverStandbyMode, true);
    mqttClient.publish("homeassistant/sensor/edilkamin_322707E4_status/config",
                       h.jsonAutodiscoverStatus, true);
    mqttClient.publish(
        "homeassistant/switch/edilkamin_322707E4_bluetooth/config",
        h.jsonAutodiscoverBluetooth, true);
    mqttClient.publish(
        "homeassistant/sensor/edilkamin_322707E4_thermocouple_temp/config",
        h.jsonAutodiscoverThermocouple, true);
    mqttClient.publish(
        "homeassistant/sensor/edilkamin_322707E4_pellet_level/config",
        h.jsonAutodiscoverPelletLevel, true);
  } else {
    debug(F("failed, rc="));
    debug(mqttClient.state());
  }
  //}
}

static uint8_t btDataBuffer[BleFrame::MaxSize];
static size_t btDataLength = 0;
static portMUX_TYPE bleBufferMux = portMUX_INITIALIZER_UNLOCKED;

static void bleNotifyCallback(BLERemoteCharacteristic *pBLERemoteCharacteristic,
                              uint8_t *pData, size_t length, bool isNotify) {
  if (!bleRequestPending || !BleFrame::notificationSizeValid(length, lastBtCommand))
    return;
  portENTER_CRITICAL(&bleBufferMux);
  if (!btResponse) {
    memcpy(btDataBuffer, pData, length);
    btDataLength = length;
    btResponse = true;
  }
  portEXIT_CRITICAL(&bleBufferMux);
}

class MyClientCallback : public BLEClientCallbacks {
  void onConnect(BLEClient *pclient) {}

  void onDisconnect(BLEClient *pclient) {
    bleConnected = false;
    bleDisconnected = true;
    debugln();
    debugln(F("BLE disconnected..."));
  }
};

static MyClientCallback myClientCallback;

bool connectToServer() {
  debug(F("Forming a connection to "));
  debugln(myDevice->getAddress().toString().c_str());

  if (pClient == nullptr) {
    pClient = BLEDevice::createClient();
    debugln(F(" - Created client"));
    pClient->setClientCallbacks(&myClientCallback);
  }

  // Connect to the remote BLE Server.
  if (!pClient->connect(myDevice)) {
    debugln(F(" - Failed to connect to server"));
    return false;
  }
  debugln(F(" - Connected to server"));

  // Obtain a reference to the service we are after in the remote BLE server.
  BLERemoteService *pRemoteService = pClient->getService(serviceUUID);
  if (pRemoteService == nullptr) {
    debug(F("Failed to find our service UUID: "));
    debugln(serviceUUID.toString().c_str());
    pClient->disconnect();
    return false;
  }
  debugln(F(" - Found our service"));

  // Obtain a reference to the characteristic in the service of the remote BLE
  // server.
  pRemoteCharacteristicWrite = pRemoteService->getCharacteristic(charUUIDWrite);
  pRemoteCharacteristicRead = pRemoteService->getCharacteristic(charUUIDRead);
  if (pRemoteCharacteristicWrite == nullptr ||
      pRemoteCharacteristicRead == nullptr) {
    debug(F("Failed to find our characteristic UUID: "));
    // debugln(charUUIDWrite.toString().c_str());
    pClient->disconnect();
    return false;
  }
  debugln(F(" - Found our characteristic"));

  if (pRemoteCharacteristicRead->canNotify()) {
    pRemoteCharacteristicRead->subscribe(true, bleNotifyCallback, false);
  }

  bleConnected = true;
  bleMtu = pClient->getMTU();
  operatingStateKnown = false;
  publishAlarmAvailability();
  debug(F(" - Negotiated BLE MTU: "));
  debugln(bleMtu);
  bleDisconnected = false;
  bleLastConnect = millis();
  scanner.newWindow();
  fans.requireRefresh();
  fan1PowerFresh = false;
  fanRefreshStep = 0;
  btResponse = false;
  bleRequestPending = false;
  status = CHECK_BT_WRITE_QUEUE;
  debugln(F("Publishing Online-state to HA..."));
  mqttClient.publish("edilkamin/322707E4/availability/state", "ONLINE", true);
  return true;
}

/**
 * Scan for BLE servers and find the first one that advertises the service we
 * are looking for.
 */
class MyAdvertisedDeviceCallbacks : public BLEAdvertisedDeviceCallbacks {
  void onResult(BLEAdvertisedDevice *advertisedDevice) {
    debug(F("BLE Advertised Device found: "));
    debugln(advertisedDevice->toString().c_str());

    if (advertisedDevice->haveServiceUUID() &&
        advertisedDevice->isAdvertisingService(serviceUUID)) {
      BLEDevice::getScan()->stop();
      myDevice = advertisedDevice; /** Just save the reference now, no need to
                                      copy the object */
      bleDoConnect = true;
      bleDoScan = true;
    }
  }
};

void setup() {
  Serial.begin(115200);
  Serial.println(EDILKAMIN_FIRMWARE_NAME " " EDILKAMIN_VERSION);

  // Check if Boot Button (GPIO 0) is pressed for factory reset
  pinMode(0, INPUT_PULLUP);
  // Wait to ensure it's a deliberate press (simple debounce/hold check)
  if (digitalRead(0) == LOW) {
    delay(500); // Wait 500ms
    if (digitalRead(0) == LOW) {
      Serial.println("Factory Reset initiated...");

      // Mount FS to delete config
      if (LittleFS.begin(true)) {
        if (LittleFS.exists("/config.json")) {
          LittleFS.remove("/config.json");
          Serial.println("Deleted config.json");
        }
        LittleFS.end();
      }

      WiFiManager wm;
      wm.resetSettings();
      Serial.println("WiFiManager settings reset");

      Serial.println("Restarting...");
      delay(1000);
      ESP.restart();
    }
  }

  // Mount LittleFS
  if (LittleFS.begin(true)) {
    Serial.println("mounted file system");
    if (LittleFS.exists(ScanFlagFile)) {
      Serial.println("Exploration resumed after restart");
      scanner.start(millis());
      scanAnnounced = true;
      scanDiscoveryDirty = true;
    }
    if (LittleFS.exists(PortalFlagFile)) {
      LittleFS.remove(PortalFlagFile);
      recoveryPortal = true;
    }
    if (LittleFS.exists("/config.json")) {
      // file exists, reading and loading
      Serial.println("reading config file");
      File configFile = LittleFS.open("/config.json", "r");
      if (configFile) {
        Serial.println("opened config file");
        JsonDocument json;
        DeserializationError error = deserializeJson(json, configFile);
        if (!error) {
          Serial.println("\nparsed json");
          copyConfig(json, "mqtt_server", mqtt_server, sizeof(mqtt_server));
          copyConfig(json, "mqtt_port", mqtt_port, sizeof(mqtt_port));
          copyConfig(json, "mqtt_user", mqtt_user, sizeof(mqtt_user));
          copyConfig(json, "mqtt_pass", mqtt_pass, sizeof(mqtt_pass));
          copyConfig(json, "ntp_server", ntp_server, sizeof(ntp_server));
          copyConfig(json, "ntp_offset", ntp_offset, sizeof(ntp_offset));
          configLoaded = mqtt_server[0] != '\0';
        } else {
          Serial.println("failed to load json config");
        }
        configFile.close();
      }
    }
  } else {
    Serial.println("failed to mount FS");
  }

  WiFiManagerParameter custom_mqtt_server("server", "mqtt server", mqtt_server,
                                          40);
  WiFiManagerParameter custom_mqtt_port("port", "mqtt port", mqtt_port, 6);
  WiFiManagerParameter custom_mqtt_user("user", "mqtt user", mqtt_user, 32);
  WiFiManagerParameter custom_mqtt_pass("pass", "mqtt pass", mqtt_pass, 32);
  WiFiManagerParameter custom_ntp_server("ntp", "ntp server", ntp_server, 40);
  WiFiManagerParameter custom_ntp_offset("ntp_offset", "ntp offset", ntp_offset,
                                         6);

  WiFiManager wifiManager;

  wifiManager.setSaveConfigCallback(saveConfigCallback);
  wifiManager.addParameter(&custom_mqtt_server);
  wifiManager.addParameter(&custom_mqtt_port);
  wifiManager.addParameter(&custom_mqtt_user);
  wifiManager.addParameter(&custom_mqtt_pass);
  wifiManager.addParameter(&custom_ntp_server);
  wifiManager.addParameter(&custom_ntp_offset);

  wifiManager.setHostname(hostname);
  wifiManager.setTitle("Configuration");

  // Without a stored MQTT configuration (first install, or after the v3
  // partition change) open the portal even if Wi-Fi credentials survived.
  if (recoveryPortal) {
    Serial.println("MQTT credentials refused: opening configuration portal (5 min)");
    wifiManager.setConfigPortalTimeout(300);
  }
  const bool portalOk = (configLoaded && !recoveryPortal)
                            ? wifiManager.autoConnect("Edilkamin_BT_AP")
                            : wifiManager.startConfigPortal("Edilkamin_BT_AP");
  if (!portalOk) {
    Serial.println("failed to connect and hit timeout");
    delay(3000);
    ESP.restart();
    delay(5000);
  }

  Serial.println("connected.");

  strlcpy(mqtt_server, custom_mqtt_server.getValue(), sizeof(mqtt_server));
  strlcpy(mqtt_port, custom_mqtt_port.getValue(), sizeof(mqtt_port));
  strlcpy(mqtt_user, custom_mqtt_user.getValue(), sizeof(mqtt_user));
  strlcpy(mqtt_pass, custom_mqtt_pass.getValue(), sizeof(mqtt_pass));
  strlcpy(ntp_server, custom_ntp_server.getValue(), sizeof(ntp_server));
  strlcpy(ntp_offset, custom_ntp_offset.getValue(), sizeof(ntp_offset));

  if (shouldSaveConfig) {
    Serial.println("saving config");
    JsonDocument json;
    json["mqtt_server"] = mqtt_server;
    json["mqtt_port"] = mqtt_port;
    json["mqtt_user"] = mqtt_user;
    json["mqtt_pass"] = mqtt_pass;
    json["ntp_server"] = ntp_server;
    json["ntp_offset"] = ntp_offset;

    File configFile = LittleFS.open("/config.json", "w");
    if (!configFile) {
      Serial.println("failed to open config file for writing");
    } else {
      serializeJson(json, configFile);
      configFile.close();
      Serial.println("config saved");
    }
  }

  h.getNtpTime(ntp_server, atol(ntp_offset));
  TelnetStream.begin();
  WebUpdate::begin(EDILKAMIN_VERSION, mqtt_pass);
  Serial.print("Web update: http://");
  Serial.print(WiFi.localIP());
  Serial.println("/update");
  mqttClient.setServer(mqtt_server, atoi(mqtt_port));
  mqttClient.setBufferSize(2048);
  mqttClient.setCallback(mqttCallback);
  msLastMqttConnect = millis(); // Reset MQTT watchdog timer
  msLastBleConnect = millis();
  BLEDevice::init("");
  BLEDevice::setMTU(300);
  BLEScan *pBLEScan = BLEDevice::getScan();
  pBLEScan->setAdvertisedDeviceCallbacks(new MyAdvertisedDeviceCallbacks());
  pBLEScan->setInterval(1349);
  pBLEScan->setWindow(449);
  pBLEScan->setActiveScan(true);
  pBLEScan->start(5, false);
}

void loop() {
  currentMillis = millis();
  WebUpdate::handle();
  if (scanPersistDirty) {
    scanPersistDirty = false;
    if (scanner.active()) {
      File flag = LittleFS.open(ScanFlagFile, "w");
      if (flag) flag.close();
    } else if (LittleFS.exists(ScanFlagFile)) {
      LittleFS.remove(ScanFlagFile);
    }
  }
  if (bleDisconnected) {
    bleDisconnected = false;
    if (bleRequestPending) handleBtFailure();
    controlTransaction.cancel();
    fans.failWrite();
    fans.requireRefresh();
    fan1PowerFresh = false;
    fanRefreshStep = fanRefreshComplete;
    btResponse = false;
    bleRequestPending = false;
    if (alarmReset.busy()) {
      alarmReset.fail();
      publishAlarmResult();
    }
    if (currentDiagnostic >= 0) {
      invalidateDiagnostic(static_cast<unsigned>(currentDiagnostic));
      currentDiagnostic = -1;
    }
    status = START;
  }

  // Telnet-Terminal
  switch (TelnetStream.read()) {
  case 'c':
    debugln("Bye...");
    TelnetStream.flush();
    TelnetStream.stop();
    break;
  }

  // BLE Watchdog - Restart ESP if no connect for 5min
  if (!bleConnected) {
    if (currentMillis - msLastBleConnect >= bleConnectTimeout) {
      debugln(F("BLE not connected watchdog triggered - ESP Restart..."));
      ESP.restart();
    }
  } else {
    msLastBleConnect = currentMillis;
  }

  // MQTT Watchdog - Restart ESP if no connect to MQTT-Server
  if (!mqttClient.loop() || !mqttClient.connected()) {
    if (currentMillis - msLastMqttAttempt >= mqttRetryInterval) {
      msLastMqttAttempt = currentMillis;
      mqttReconnect();
      const int rc = mqttClient.state();
      if (rc == MQTT_CONNECT_BAD_CREDENTIALS || rc == MQTT_CONNECT_UNAUTHORIZED) {
        if (++mqttAuthFailures >= MqttAuthFailuresBeforePortal) {
          debugln(F("MQTT credentials refused - restarting into configuration portal"));
          File flag = LittleFS.open(PortalFlagFile, "w");
          if (flag) flag.close();
          delay(200);
          ESP.restart();
        }
      } else if (rc != MQTT_CONNECTED) {
        mqttAuthFailures = 0;
      }
    }
    if (!mqttClient.connected() &&
        (currentMillis - msLastMqttConnect >= connectTimeout)) {
      msLastMqttConnect = currentMillis;
      const int rc = mqttClient.state();
      debug(F("MQTT not connected watchdog triggered (rc="));
      debug(rc);
      debugln(F(") - ESP Restart..."));
      ESP.restart();
    }
  } else {
    msLastMqttConnect = currentMillis;
  }

  for (unsigned i = 0; i < SensorDiscovery::Count; ++i)
    if (sensorValid[i] && currentMillis - sensorUpdated[i] >= sensorMaxAge)
      invalidateSensor(static_cast<SensorDiscovery::Id>(i));
  for (unsigned i = 0; i < Diagnostics::Count; ++i)
    if (diagnosticValid[i] && currentMillis - diagnosticUpdated[i] >= diagnosticMaxAge)
      invalidateDiagnostic(i);
  for (unsigned i = 0; i < TechMenu::Count; ++i)
    if (techValid[i] && currentMillis - techUpdated[i] >= sensorMaxAge)
      invalidateTech(i);
  if (chronoValid && currentMillis - chronoUpdated >= sensorMaxAge) invalidateChrono();
  retryChronoRead();
  if (diagnosticNext >= Diagnostics::Count && bleConnected &&
      currentMillis - diagnosticLastRefresh >= 5UL * 60 * 1000)
    refreshDiagnostics();
  if (operatingStateKnown && currentMillis - operatingStateUpdated >= sensorMaxAge) {
    operatingStateKnown = false;
    publishAlarmAvailability();
  }
  if (diagnosticDiscoveryDirty && mqttClient.connected())
    publishDiagnosticDiscovery();
  if (sensorDiscoveryDirty && mqttClient.connected())
    publishSensorDiscovery();

  if (fanDiscoveryDirty && mqttClient.connected())
    publishFanDiscovery();
  if (scanDiscoveryDirty && mqttClient.connected())
    publishScanDiscovery();
  if (alarmLogDiscoveryDirty && mqttClient.connected())
    publishLastAlarmDiscovery();
  if (otaDiscoveryDirty && mqttClient.connected())
    publishOtaDiscovery();
  // Look for a new version 2 min after boot, then every 6 h.
  if (mqttClient.connected() && !bleRequestPending &&
      ((!otaChecked && currentMillis > 120000UL) || (otaChecked && currentMillis - otaLastCheck >= 6UL * 3600 * 1000)))
    otaCheck();
  if (otaInstallRequested && mqttClient.connected() && !bleRequestPending)
    otaInstall();

  if (bleDoConnect == true) {
    if (connectToServer()) {
      debugln(F("We are now connected to the BLE Server."));
      mqttClient.publish("edilkamin/322707E4/bluetooth/state", "ON");
    } else
      debugln(F("Failed to connect to the MQTT-Server; there is nothing more "
                "we will do."));
    bleDoConnect = false;
  }

  if (!doBtConnect && bleConnected) {
    if (pClient->isConnected()) {
      pClient->disconnect();
      // mqttClient.publish("edilkamin/322707E4/availability/state",
      // "OFFLINE", true);
      mqttClient.publish("edilkamin/322707E4/bluetooth/state", "OFF", true);
    }
  } else if (!bleConnected && doBtConnect) {
    BLEDevice::getScan()->start(5, false);
    mqttClient.publish("edilkamin/322707E4/bluetooth/state", "ON", true);
    status = START;
  }

  switch (status) {
  case START:
    status = CHECK_BT_WRITE_QUEUE;
    break;
  case DO_NEXT_QUERY:
    if (writeQueueHasElements()) {
      status = CHECK_BT_WRITE_QUEUE;
    } else if (currentMillis - msLastQuery >= queryInterval) {
      msLastQuery = currentMillis;
      if (!queueScanSlot())
        nextQuery();
      status = CHECK_BT_WRITE_QUEUE;
    }
    break;
  case CHECK_BT_WRITE_QUEUE:
    if (writeQueueHasElements())
      status = BT_CONNECT_CHECK;
    else
      status = BT_CHECK_ON_OFF_TIMES;
    break;
  case BT_CHECK_ON_OFF_TIMES:
    if (writeQueueHasElements()) {
      status = BT_CONNECT_CHECK;
    } else if (bleConnected && currentMillis - bleLastConnect >= bleOnTime) {
      doBtConnect = false;
      bleLastSwitchOff = currentMillis;
      status = START;
    } else if (bleConnected) {
      status = DO_NEXT_QUERY;
    } else if (!bleConnected && currentMillis - bleLastSwitchOff >= bleOffTime) {
      debugln(F("Bluetooth wake up..."));
      status = DO_NEXT_QUERY;
    } else if (!bleConnected) {
      status = START;
    }
    break;
  case BT_CONNECT_CHECK:
    if (bleConnected)
      status = BT_WRITE_REQUEST;
    else {
      status = BT_CONNECT_CHECK;
      doBtConnect = true;
      bleLastConnect = currentMillis;
    }
    break;
  case BT_WRITE_REQUEST:
    btResponse = false;
    if (!writeBtData()) {
      status = START;
      break;
    }
    writeTimestamp = currentMillis;
    status = AWAIT_BT_RESPONSE;
    break;
  case AWAIT_BT_RESPONSE:
    if (btResponse) {
      status = PROCESSING_BT_RESPONSE;
    } else if (currentMillis - writeTimestamp >= responseTimeout) {
      debug(F("Bluetooth Response Timeout for cmd "));
      debugln(currentOp);
      handleBtFailure();
      bleRequestPending = false;
      // Read replies contain no register address. Reset the link before the
      // next request so a delayed reply cannot confirm a different shared read.
      // Writes are not blindly repeated after an uncertain acknowledgement.
      pClient->disconnect();
      status = START;
    }
    break;
  case PROCESSING_BT_RESPONSE: {
    byte response[BleFrame::MaxSize];
    portENTER_CRITICAL(&bleBufferMux);
    const size_t length = btDataLength;
    memcpy(response, btDataBuffer, length);
    btResponse = false;
    portEXIT_CRITICAL(&bleBufferMux);
    status = processBtResponseData(response, length) ? DONE_PROCESSING_BT_RESPONSE
                                          : AWAIT_BT_RESPONSE;
    break;
  }
  case DONE_PROCESSING_BT_RESPONSE:
    status = START;
    break;
  };
}
