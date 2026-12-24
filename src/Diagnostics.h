#pragma once

#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

// Read-only map from The Mind 1.3.6 SoftwareSettingsViewModel and official
// Edilkamin Service 2.4.260529 DWARF (shared_data.h/eepromData.h).
// Shared-memory byte offsets map to Modbus register = byte offset / 2.
// See .local/research/service-diagnostics-map.txt for evidence and limits.
namespace Diagnostics {
enum Kind { Text, U8High, U8Low, U16, U8LowTenths, SumU16, U16Tenths, PelletLevel, ClockTime,
            OnOffHigh, OnOffLow, S16, S16Tenths,
            Bit, FlagHigh, FlagLow, ChoiceHigh, ChoiceLow, FlameType, ScreenText };
enum Id {
  MotherboardSerial, MotherboardName, MotherboardBootloader,
  MotherboardBootloaderVersion, MotherboardApplication,
  MotherboardApplicationVersion, ConnectionModuleName,
  ConnectionModuleVersion, LocalInterfaceName, LocalInterfaceVersion,
  RadioModuleName, RadioModuleVersion, CommandPanelName,
  CommandPanelVersion, MotherboardHardwareRevision, DatabaseCode,
  OperationalPhase, OperationalSubphase, OperationalDetail,
  OperatingState, OperatingSubstate, AlarmRaw, LoggedAlarmCount,
  IgnitionCount, WorkingHoursP1, WorkingHoursP2, WorkingHoursP3,
  WorkingHoursP4, WorkingHoursP5, WorkingHoursTotal, AlarmLogIndex,
  ActualPower, StandbyDelay, FumesTarget, ExtractorSpeedTarget,
  ExtractorSpeed, PelletQuantity, ScrewSpeedTarget, ScrewSpeed,
  LeonardoTarget, Leonardo, StoveClock,
  DstAuto, WebTime, RemoteSound, RemoteBrightness, RemoteBrightnessIdle,
  RemoteScreenTime, RemoteScreenTimeIdle, RemoteProbeOffset, RoomHysteresis,
  RemoteBattery, RemoteSignal, RemoteTemperature, StoveProbe, ServiceHours,
  HeatDemand, BrazierCleaning, Fan1Live, Fan2Live, DomoticContact,
  RoomInput, PelletSensorOff, EasyTimer,
  // v3.6.0: the rest of the remote.
  ScreenLine1, ScreenLine2, ScreenSetpoint, ScreenStandbyOn, ScreenStandbyCrossed,
  IgnitionIcon, EasyTimerActive, RelaxActive, AirKareActive, BrazierCleaningNow,
  FumesHigh, BoardHot, CheckFuses, LeonardoFault, RoomTemperatureMissing,
  CleaningShutdown, StandbyEntry, CycleTime, PelletAutonomy,
  RemotePresent, AppPresent, WirelessProbe1, EmergencyPanel,
  IgnitionPlug, ExtractorOutput, ScrewOutput, BoardTemperature, AirPressure,
  MainsFrequency, PelletThermostat, FumesPressureSwitch,
  ChronoMode, Language, TemperatureUnit, ClockFormat, StoveProbeOffset,
  RoomSetpoint2, RoomSetpoint3,
  Flame, PelletSensorFitted, AirKareSize, FanCount, RoomInput2, RoomInput3,
  Ducting2, Ducting3, Antifreeze, AntifreezeSetpoint, ChronoSync,
  LeonardoEnabled, RelaxPower, RelaxDuration, ServiceInterval,
  BlackoutCount, AirKareHours,
  Count
};
// arg: bit number (Bit) or number of labels (Choice*).
struct Field {
  const char *key;
  const char *name;
  uint16_t reg;
  uint8_t count;
  Kind kind;
  const char *unit;
  uint8_t arg;
  const char *const *labels;
  constexpr Field(const char *k, const char *n, uint16_t r, uint8_t c, Kind d,
                  const char *u, uint8_t a = 0, const char *const *l = nullptr)
      : key(k), name(n), reg(r), count(c), kind(d), unit(u), arg(a), labels(l) {}
};

// Option lists in the order of the Edilkamin Service drop-down menus.
static const char *const RoomInputs[] = {
  "Aucune", "Sonde", "Thermostat", "Sonde ballon", "Thermostat ballon"};
static const char *const RoomInputs3[] = {
  "Aucune", "Sonde", "Thermostat", "Sonde ext\u00e9rieure", "Sonde ballon 2", "Sonde tampon 2"};
static const char *const Languages[] = {
  "Italien", "Fran\u00e7ais", "Espagnol", "Anglais", "Portugais",
  "Danois", "N\u00e9erlandais", "Allemand", "Hongrois", "Polonais"};
static const char *const AirKareSizes[] = {"Petit", "Grand", "Sans"};
static const char *const Units[] = {"\u00b0C", "\u00b0F"};
static const char *const ClockFormats[] = {"24 h", "12 h"};
static const char *const ChronoModes[] = {"Temp\u00e9rature", "Puissance"};

// componentsInfo starts at byte 0x14; each board record is 0x64 bytes.
// char[16] fields: serial +0, name +0x10, boot name/version +0x20/+0x30,
// application name/version +0x40/+0x50. Device role names follow the DWARF.
static const Field fields[Count] = {
  {"motherboard_serial", "Motherboard serial", 0x000a, 8, Text, nullptr},
  {"motherboard_name", "Motherboard name", 0x0012, 8, Text, nullptr},
  {"motherboard_bootloader", "Motherboard bootloader", 0x001a, 8, Text, nullptr},
  {"motherboard_bootloader_version", "Motherboard bootloader version", 0x0022, 8, Text, nullptr},
  {"motherboard_application", "Motherboard application", 0x002a, 8, Text, nullptr},
  {"motherboard_application_version", "Motherboard application version", 0x0032, 8, Text, nullptr},
  {"connection_module_name", "Connection module name", 0x0044, 8, Text, nullptr},
  {"connection_module_version", "Connection module version", 0x0064, 8, Text, nullptr},
  {"local_interface_name", "Local interface name", 0x0076, 8, Text, nullptr},
  {"local_interface_version", "Local interface version", 0x0096, 8, Text, nullptr},
  {"radio_module_name", "Radio module name", 0x0206, 8, Text, nullptr},
  {"radio_module_version", "Radio module version", 0x0226, 8, Text, nullptr},
  {"command_panel_name", "Command panel name", 0x0238, 8, Text, nullptr},
  {"command_panel_version", "Command panel version", 0x0258, 8, Text, nullptr},
  // status.machine starts at byte 0x5c8. Revision is uint8_t x10 at +0x34.
  {"motherboard_hardware_revision", "Motherboard hardware revision", 0x02fe, 1, U8LowTenths, nullptr},
  // nvm starts at 0x668; codiceBancaDati uint16_t at +0x5d6.
  {"database_code", "Database code", 0x061f, 1, U16, nullptr},
  // uint8_t fields at machine offsets +0,+1,+2,+3,+4,+5 respectively.
  {"operational_phase", "Operational phase", 0x02e4, 1, U8Low, nullptr},
  {"operational_subphase", "Operational subphase", 0x02e4, 1, U8High, nullptr},
  {"operational_detail", "Operational detail", 0x02e5, 1, U8Low, nullptr},
  {"operating_state", "Operating state", 0x02e5, 1, U8High, nullptr},
  {"operating_substate", "Operating substate", 0x02e6, 1, U8Low, nullptr},
  {"alarm_raw", "Alarm raw", 0x02e6, 1, U16, nullptr},
  // nvm.logAllarmi at +0xc: count uint8_t +0, ring index uint8_t +1.
  {"logged_alarm_count", "Logged alarm count", 0x033a, 1, U8Low, nullptr},
  // nvm.contatoriTot: starts uint16_t +0; work hours uint16_t[5] +2.
  {"ignition_count", "Ignition count", 0x0334, 1, U16, nullptr},
  {"working_hours_p1", "Working hours P1", 0x0335, 1, U16, "h"},
  {"working_hours_p2", "Working hours P2", 0x0336, 1, U16, "h"},
  {"working_hours_p3", "Working hours P3", 0x0337, 1, U16, "h"},
  {"working_hours_p4", "Working hours P4", 0x0338, 1, U16, "h"},
  {"working_hours_p5", "Working hours P5", 0x0339, 1, U16, "h"},
  {"working_hours_total", "Working hours total", 0x0335, 5, SumU16, "h"},
  // Ring index of the next free alarm slot (high byte of 0x033A).
  {"alarm_log_index", "Alarm log index", 0x033a, 1, U8High, nullptr},
  // Current combustion power 1..5 (0 when off); followed P3/P2/P1 on a Celia
  // exactly as shown by the remote. Helper.h: readFireplaceCurrentPower.
  {"actual_power", "Actual power", 0x02e7, 1, U8Low, nullptr},
  // Standby delay before switching off (Helper.h readStandbyTimer); 300 s
  // matched the remote countdown.
  {"standby_delay", "Standby delay", 0x052d, 1, U16, "s"},
  // Fumes temperature the regulation aims for, tenths of a degree. Celia:
  // P1 150.0, P2 172.5, P3 195.0, P5 240.0; 0 when not burning.
  {"fumes_target", "Fumes temperature target", 0x02bc, 1, U16Tenths, "\u00b0C"},
  // Exhaust fan speed set point / measurement (rpm). Celia: ~1450 P1,
  // ~1780 P2, ~1970 P3, ~2090 ignition, 1000 extinction; 0 when off.
  {"extractor_speed_target", "Extractor speed target", 0x02c6, 1, U16, "rpm"},
  {"extractor_speed", "Extractor speed", 0x02c7, 1, U16, "rpm"},
  // Remote menu "Q.te granule": signed percent in the high byte of 0x0546.
  // Celia: BAS -15 (0xF1), MOYEN 0 (verified both ways). Writable through
  // PelletQuantity.h (high byte only; the low byte is preserved).
  {"pellet_quantity", "Pellet quantity", 0x0546, 1, PelletLevel, nullptr},
  // Feed screw gear motor. Remote INFO "MOTOREDUCTEUR 2288(1000)RPM" =
  // measured(target). The motor runs in pulses: the measurement jumps between
  // ~0 and ~2800 rpm (video 23/11 18:14), so a sample is instantaneous.
  {"screw_speed_target", "Motor\u00e9ducteur consigne", 0x02c3, 1, U16, "rpm"},
  {"screw_speed", "Motor\u00e9ducteur", 0x02c4, 1, U16, "rpm"},
  // Leonardo combustion sensor (dimensionless). Remote INFO "LEONARDO
  // 115(117)ADIM": target 0x02BF, measured 0x02D9 (both confirmed).
  {"leonardo_target", "Leonardo target", 0x02bf, 1, U16, "adim"},
  {"leonardo", "Leonardo", 0x02d9, 1, U16, "adim"},
  // v3.4.4 stove clock (confirmed 23/12/2026 by moving the remote clock +10 min):
  // 0x0316 month/day, 0x0317 year, 0x0318 minutes/hours, 0x0319 weekday
  // (Monday = 0)/seconds, high byte first. Published as "DD/MM/YYYY HH:MM:SS".
  {"stove_clock", "Heure du po\u00eale", 0x0316, 4, ClockTime, nullptr},
  // v3.4.8, names from the service app DWARF. Even byte offset = low byte.
  // 0x052B shares its register with Relax (low byte).
  {"dst_auto", "Heure d'\u00e9t\u00e9 automatique", 0x052b, 1, OnOffHigh, nullptr},
  {"web_time", "Synchro web de l'heure", 0x0538, 1, OnOffLow, nullptr},
  {"remote_sound", "Son t\u00e9l\u00e9commande", 0x0524, 1, OnOffHigh, nullptr},
  {"remote_brightness", "Luminosit\u00e9 t\u00e9l\u00e9commande", 0x052f, 1, U8Low, "%"},
  {"remote_brightness_idle", "Luminosit\u00e9 t\u00e9l\u00e9commande en veille", 0x052f, 1, U8High, "%"},
  {"remote_screen_time", "Dur\u00e9e \u00e9cran t\u00e9l\u00e9commande", 0x0530, 1, U8Low, "s"},
  {"remote_screen_time_idle", "Dur\u00e9e \u00e9cran t\u00e9l\u00e9commande en veille", 0x0530, 1, U8High, "s"},
  {"remote_probe_offset", "Correction sonde t\u00e9l\u00e9commande", 0x0537, 1, S16Tenths, "\u00b0C"},
  {"room_hysteresis", "Hyst\u00e9r\u00e9sis ambiante", 0x0579, 1, S16Tenths, "\u00b0C"},
  {"remote_battery", "Batterie t\u00e9l\u00e9commande", 0x0267, 1, U16Tenths, "V"},
  {"remote_signal", "Signal t\u00e9l\u00e9commande", 0x0297, 1, S16, "dBm"},
  {"remote_temperature", "Temp\u00e9rature t\u00e9l\u00e9commande", 0x0269, 1, S16Tenths, "\u00b0C"},
  {"stove_probe", "Sonde interne du po\u00eale", 0x02b2, 1, S16Tenths, "\u00b0C"},
  {"service_hours", "Heures avant entretien", 0x02ed, 1, U16, "h"},
  // v3.5.0, read only. Checked against ten days of exploration dumps (Celia):
  // 0x02F2 = 0x03D0 while heating, 0x00C0 or 0x0040 otherwise.
  {"heat_demand", "Demande de chaleur", 0x02f2, 1, Bit, nullptr, 4},
  // Counts down from at most 25 min while burning, 0 otherwise.
  {"brazier_cleaning", "Temps avant nettoyage du brasier", 0x02fd, 1, U16, "s"},
  // Matches the V1..V5 percentages of the technical menu (25/20, 45/45...).
  {"fan1_live", "Ventilateur 1 en direct", 0x02c9, 1, U16, "%"},
  {"fan2_live", "Ventilateur 2 en direct", 0x02ca, 1, U16, "%"},
  {"domotic_contact", "Contact domotique", 0x02c2, 1, Bit, nullptr, 3},
  {"room_input", "Entr\u00e9e ambiante", 0x0549, 1, ChoiceLow, nullptr, 3, RoomInputs},
  // The stove stores "level sensor disabled", hence the wording.
  {"pellet_sensor_off", "Capteur de pellets d\u00e9sactiv\u00e9", 0x052e, 1, FlagLow, nullptr},
  // Minutes (tempoEasyCrono_min); 0 when unused.
  {"easy_timer", "Easy Timer", 0x031b, 1, U16, "min"},
  // v3.6.0, read only. Names, bytes and bits from the shared_data_t DWARF of
  // Edilkamin Service 2.4.260529, checked against full dumps of a Celia
  // (docs/registers.md). First what the remote displays right now: the stove
  // composes the text itself, in the language of the remote.
  {"screen_line1", "\u00c9cran ligne 1", 0x027e, 8, ScreenText, nullptr},
  {"screen_line2", "\u00c9cran ligne 2", 0x0286, 8, ScreenText, nullptr},
  {"screen_setpoint", "\u00c9cran consigne", 0x0295, 1, S16Tenths, "\u00b0C"},
  {"screen_standby_on", "\u00c9cran standby allum\u00e9", 0x0293, 1, Bit, nullptr, 3},
  {"screen_standby_crossed", "\u00c9cran standby barr\u00e9", 0x0293, 1, Bit, nullptr, 2},
  {"ignition_icon", "Allumage en cours", 0x0272, 1, Bit, nullptr, 6},
  // Machine flags (0x02F2, 0x02F4, 0x02F5) and timers.
  {"easy_timer_active", "Easy Timer actif", 0x02f4, 1, Bit, nullptr, 8},
  {"relax_active", "Relax actif", 0x02f4, 1, Bit, nullptr, 5},
  {"airkare_active", "Airkare actif", 0x02f4, 1, Bit, nullptr, 6},
  {"brazier_cleaning_now", "Nettoyage en cours", 0x02f4, 1, Bit, nullptr, 11},
  {"fumes_high", "Fum\u00e9es trop chaudes", 0x02f4, 1, Bit, nullptr, 10},
  {"board_hot", "Carte trop chaude", 0x02f4, 1, Bit, nullptr, 12},
  {"check_fuses", "Fusibles \u00e0 contr\u00f4ler", 0x02f4, 1, Bit, nullptr, 13},
  {"leonardo_fault", "D\u00e9faut Leonardo", 0x02f5, 1, Bit, nullptr, 3},
  {"room_temperature_missing", "Temp\u00e9rature ambiante manquante", 0x02f5, 1, Bit, nullptr, 4},
  {"cleaning_shutdown", "Extinction pour nettoyage", 0x02f2, 1, Bit, nullptr, 12},
  {"standby_entry", "Temps d'entr\u00e9e en standby", 0x02fc, 1, U16, "s"},
  {"cycle_time", "Dur\u00e9e du cycle", 0x02f6, 1, U16, "s"},
  {"pellet_autonomy", "Autonomie pellets", 0x02ec, 1, U16, "s"},
  // Devices the stove currently hears (0x02F7).
  {"remote_present", "T\u00e9l\u00e9commande d\u00e9tect\u00e9e", 0x02f7, 1, Bit, nullptr, 0},
  {"app_present", "Application d\u00e9tect\u00e9e", 0x02f7, 1, Bit, nullptr, 1},
  {"wireless_probe1", "Sonde sans fil d\u00e9tect\u00e9e", 0x02f7, 1, Bit, nullptr, 3},
  {"emergency_panel", "Panneau de secours d\u00e9tect\u00e9", 0x02f7, 1, Bit, nullptr, 6},
  // Remote INFO page: outputs, inputs and board measurements.
  {"ignition_plug", "Bougie d'allumage", 0x02cd, 1, Bit, nullptr, 1},
  {"extractor_output", "Extracteur commande", 0x02c8, 1, U16Tenths, "%"},
  {"screw_output", "Motor\u00e9ducteur commande", 0x02c5, 1, U16Tenths, "%"},
  {"board_temperature", "Temp\u00e9rature carte", 0x02b7, 1, S16Tenths, "\u00b0C"},
  {"air_pressure", "Pression d'air", 0x02d8, 1, S16, "Pa"},
  {"mains_frequency", "Fr\u00e9quence secteur", 0x02dd, 1, U16Tenths, "Hz"},
  // Raw contacts: open/closed convention not verified, so no alarm wording.
  {"pellet_thermostat", "Contact thermostat pellets", 0x02c2, 1, Bit, nullptr, 0},
  {"fumes_pressure_switch", "Contact pressostat fum\u00e9es", 0x02c2, 1, Bit, nullptr, 1},
  // User menu.
  // "chrono_mode" is already the topic of the chrono ON/OFF switch.
  {"chrono_type", "Mode du chrono", 0x0522, 1, ChoiceHigh, nullptr, 2, ChronoModes},
  {"language", "Langue", 0x0523, 1, ChoiceLow, nullptr, 10, Languages},
  {"temperature_unit", "Unit\u00e9 de temp\u00e9rature", 0x0524, 1, ChoiceLow, nullptr, 2, Units},
  {"clock_format", "Format de l'heure", 0x0531, 1, ChoiceLow, nullptr, 2, ClockFormats},
  {"stove_probe_offset", "Correction sonde du po\u00eale", 0x0534, 1, S16Tenths, "\u00b0C"},
  {"room_setpoint2", "Consigne zone 2", 0x0526, 1, S16Tenths, "\u00b0C"},
  {"room_setpoint3", "Consigne zone 3", 0x0527, 1, S16Tenths, "\u00b0C"},
  // Installer menu. Flame type is the low byte of the pellet quantity register.
  {"flame_type", "Type de flamme", 0x0546, 1, FlameType, nullptr},
  {"pellet_sensor_fitted", "Capteur de pellets install\u00e9", 0x0547, 1, FlagLow, nullptr},
  {"airkare_size", "Taille Airkare", 0x0547, 1, ChoiceHigh, nullptr, 3, AirKareSizes},
  {"fan_count", "Nombre de ventilateurs", 0x0548, 1, U8Low, nullptr},
  {"room_input2", "Entr\u00e9e ambiante 2", 0x0549, 1, ChoiceHigh, nullptr, 5, RoomInputs},
  {"room_input3", "Entr\u00e9e ambiante 3", 0x054a, 1, ChoiceLow, nullptr, 6, RoomInputs3},
  {"ducting2", "Canalisation 2", 0x054b, 1, FlagLow, nullptr},
  {"ducting3", "Canalisation 3", 0x054b, 1, FlagHigh, nullptr},
  {"antifreeze", "Antigel", 0x054c, 1, FlagHigh, nullptr},
  {"antifreeze_setpoint", "Consigne antigel", 0x054d, 1, S16Tenths, "\u00b0C"},
  {"chrono_sync", "Synchro chrono des zones", 0x0552, 1, FlagHigh, nullptr},
  // Technical menu and maintenance.
  {"leonardo_enabled", "Leonardo activ\u00e9", 0x0578, 1, FlagLow, nullptr},
  {"relax_power", "Puissance Relax", 0x05ef, 1, U8High, nullptr},
  {"relax_duration", "Dur\u00e9e Relax", 0x05f0, 1, U16, "s"},
  {"service_interval", "Intervalle d'entretien", 0x05ee, 1, U16, "h"},
  {"blackout_count", "Coupures de courant", 0x063d, 1, U16, nullptr},
  {"airkare_hours", "Heures Airkare", 0x063e, 1, U16, "h"}
};

// Every value except the board texts is read in blocks: one FC03 request per
// block instead of one per value keeps the BLE window short. 16 registers is
// the largest reply that fits BleFrame::MaxSize.
struct Block {
  uint16_t reg;
  uint8_t count;
};
static const Block blocks[] = {
  {0x0267, 12}, {0x027e, 16}, {0x0293, 5},                // remote and its screen
  {0x02b2, 14}, {0x02c2, 12}, {0x02d8, 6},                // measurements, inputs, outputs
  {0x02e4, 16}, {0x02f4, 11}, {0x0316, 6},                // machine state, clock
  {0x0334, 7}, {0x0522, 16}, {0x0532, 7}, {0x0546, 13},   // counters, user, installer
  {0x0578, 2}, {0x05ee, 3}, {0x061f, 1}, {0x063d, 2}      // technical, maintenance
};
static const unsigned BlockCount = sizeof(blocks) / sizeof(blocks[0]);

inline bool covers(uint16_t reg, unsigned count, unsigned index) {
  return index < Count && fields[index].reg >= reg &&
         fields[index].reg + fields[index].count <= reg + count;
}
// Block holding a field, or -1 for a board text (read on its own).
inline int blockOf(unsigned index) {
  if (index >= Count || fields[index].kind == Text) return -1;
  for (unsigned b = 0; b < BlockCount; ++b)
    if (covers(blocks[b].reg, blocks[b].count, index)) return static_cast<int>(b);
  return -1;
}

// Published as ON/OFF without being a writable setting.
inline bool binary(unsigned index) {
  return index < Count && (fields[index].kind == Bit || fields[index].kind == FlagHigh ||
                           fields[index].kind == FlagLow);
}

// A pass reads each block once, when it reaches the first field it holds.
inline bool duplicateRead(unsigned index) {
  const int block = blockOf(index);
  if (block < 0) return false;
  for (unsigned i = 0; i < index; ++i)
    if (blockOf(i) == block) return true;
  return false;
}

inline void request(uint8_t out[6], unsigned index) {
  memset(out, 0, 6);
  if (index >= Count) return;
  const int block = blockOf(index);
  const uint16_t reg = block < 0 ? fields[index].reg : blocks[block].reg;
  out[0] = 1;
  out[1] = 3;
  out[2] = static_cast<uint8_t>(reg >> 8);
  out[3] = static_cast<uint8_t>(reg);
  out[4] = 0;
  out[5] = block < 0 ? fields[index].count : blocks[block].count;
}

// data is only the field's part of the validated FC03 payload (wire order).
// Text reverses bytes within each register to restore the device char array.
inline bool decode(unsigned index, const uint8_t *data, size_t size,
                   char *out, size_t outsize) {
  if (!out || !outsize) return false;
  out[0] = '\0';
  if (index >= Count || !data) return false;
  const Field &f = fields[index];
  if (size != static_cast<size_t>(f.count) * 2) return false;
  if (f.kind == Text) {
    char text[17];
    if (size > sizeof(text) - 1) return false;
    size_t length = 0;
    for (size_t i = 0; i < size; ++i) {
      const uint8_t c = data[i ^ 1u];
      if (!c) break;
      if (c < 0x20 || c > 0x7e) return false;
      text[length++] = static_cast<char>(c);
    }
    while (length && text[length - 1] == ' ') --length;
    if (!length || length >= outsize) return false;
    text[length] = '\0';
    memcpy(out, text, length + 1);
    return true;
  }
  if (f.kind == ClockTime) {
    const unsigned month = data[0], day = data[1];
    const unsigned year = (static_cast<unsigned>(data[2]) << 8) | data[3];
    const unsigned minute = data[4], hour = data[5], second = data[7];
    if (month < 1 || month > 12 || day < 1 || day > 31 || year < 2000 || year > 2099 ||
        hour > 23 || minute > 59 || second > 59)
      return false;
    const int written = snprintf(out, outsize, "%02u/%02u/%04u %02u:%02u:%02u", day, month,
                                 year, hour, minute, second);
    if (written < 0 || static_cast<size_t>(written) >= outsize) {
      out[0] = '\0';
      return false;
    }
    return true;
  }
  if (f.kind == PelletLevel) {
    const int level = static_cast<int8_t>(data[0]);
    const char *name = level == -15 ? "Bas" : level == 0 ? "Moyen" : level == 15 ? "Haut" : nullptr;
    const int written = name ? snprintf(out, outsize, "%s", name)
                             : snprintf(out, outsize, "%d %%", level);
    if (written < 0 || static_cast<size_t>(written) >= outsize) {
      out[0] = '\0';
      return false;
    }
    return true;
  }
  if (f.kind == ScreenText) {
    // Fixed-width char array, not always terminated; "-" stands for an empty line.
    if (size >= outsize) return false;
    size_t length = 0;
    for (size_t i = 0; i < size; ++i) {
      const uint8_t c = data[i ^ 1u];
      if (!c) break;
      out[length++] = c < 0x20 || c > 0x7e ? '?' : static_cast<char>(c);
    }
    while (length && out[length - 1] == ' ') --length;
    if (!length) out[length++] = '-';
    out[length] = '\0';
    return true;
  }
  if (f.kind == OnOffHigh || f.kind == OnOffLow || f.kind == FlagHigh || f.kind == FlagLow) {
    const uint8_t flag = f.kind == OnOffHigh || f.kind == FlagHigh ? data[0] : data[1];
    if (flag > 1 || outsize < 4) return false;
    strcpy(out, flag ? "ON" : "OFF");
    return true;
  }
  if (f.kind == Bit) {
    if (outsize < 4) return false;
    const uint8_t byte = f.arg < 8 ? data[1] : data[0];
    strcpy(out, byte >> (f.arg % 8) & 1 ? "ON" : "OFF");
    return true;
  }
  if (f.kind == ChoiceHigh || f.kind == ChoiceLow) {
    const uint8_t choice = f.kind == ChoiceHigh ? data[0] : data[1];
    if (choice >= f.arg || strlen(f.labels[choice]) >= outsize) return false;
    strcpy(out, f.labels[choice]);
    return true;
  }
  if (f.kind == FlameType) {
    const int level = static_cast<int8_t>(data[1]);
    const char *name = level == -15 ? "Eco" : level == 0 ? "Standard" : level == 15 ? "Plus" :
                       level == 30 ? "Plus 1" : level == 40 ? "Plus 2" :
                       level == 50 ? "Plus 3" : level == 60 ? "Plus 4" : nullptr;
    const int written = name ? snprintf(out, outsize, "%s", name)
                             : snprintf(out, outsize, "%d %%", level);
    if (written < 0 || static_cast<size_t>(written) >= outsize) {
      out[0] = '\0';
      return false;
    }
    return true;
  }
  if (f.kind == S16 || f.kind == S16Tenths) {
    const int number = static_cast<int16_t>((static_cast<uint16_t>(data[0]) << 8) | data[1]);
    const unsigned size10 = static_cast<unsigned>(number < 0 ? -number : number);
    const int length = f.kind == S16
        ? snprintf(out, outsize, "%d", number)
        : snprintf(out, outsize, "%s%u.%u", number < 0 ? "-" : "", size10 / 10, size10 % 10);
    if (length < 0 || static_cast<size_t>(length) >= outsize) {
      out[0] = '\0';
      return false;
    }
    return true;
  }
  uint32_t value = (static_cast<uint16_t>(data[0]) << 8) | data[1];
  if (f.kind == U8High) value = data[0];
  else if (f.kind == U8Low || f.kind == U8LowTenths) value = data[1];
  else if (f.kind == SumU16) {
    value = 0;
    for (size_t i = 0; i < size; i += 2)
      value += (static_cast<uint16_t>(data[i]) << 8) | data[i + 1];
  }
  int written;
  if (f.kind == U8LowTenths || f.kind == U16Tenths)
    written = snprintf(out, outsize, "%lu.%lu",
                       static_cast<unsigned long>(value / 10),
                       static_cast<unsigned long>(value % 10));
  else
    written = snprintf(out, outsize, "%lu", static_cast<unsigned long>(value));
  if (written < 0 || static_cast<size_t>(written) >= outsize) {
    out[0] = '\0';
    return false;
  }
  return true;
}
// Same, from the payload of an FC03 reply that starts at reg.
inline bool decodeReply(unsigned index, uint16_t reg, const uint8_t *data, size_t size,
                        char *out, size_t outsize) {
  if (!data || !covers(reg, size / 2, index)) return false;
  return decode(index, data + (fields[index].reg - reg) * 2, fields[index].count * 2u, out, outsize);
}
} // namespace Diagnostics
