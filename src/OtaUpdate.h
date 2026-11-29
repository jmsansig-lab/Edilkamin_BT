#pragma once

// v3.4.1: firmware update from GitHub Pages, started from Home Assistant.
//   https://jmsansig-lab.github.io/Edilkamin_BT/ota.json
//     {"version":"3.4.1","size":1282048,"sha256":"<64 hex>"}
//   https://jmsansig-lab.github.io/Edilkamin_BT/firmware.bin
// TLS is verified against pinned root CAs (OtaCerts.h); the image is also
// checked against the SHA-256 of ota.json before it is committed. A failed or
// interrupted download leaves the running firmware untouched.

#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace OtaVersion {
// "3.4.1" -> {3,4,1}; at most three numeric parts.
inline bool parse(const char *text, unsigned out[3]) {
  if (!text || !*text) return false;
  out[0] = out[1] = out[2] = 0;
  unsigned part = 0, digits = 0;
  for (const char *p = text; *p; ++p) {
    if (*p >= '0' && *p <= '9') {
      if (++digits > 4) return false;
      out[part] = out[part] * 10 + (*p - '0');
    } else if (*p == '.' && digits && part < 2) {
      ++part;
      digits = 0;
    } else {
      return false;
    }
  }
  return digits > 0;
}
// <0 when a is older than b, 0 when equal, >0 when newer. Unparsable = oldest.
inline int compare(const char *a, const char *b) {
  unsigned x[3], y[3];
  const bool okA = parse(a, x), okB = parse(b, y);
  if (!okA || !okB) return okA ? 1 : okB ? -1 : 0;
  for (int i = 0; i < 3; ++i)
    if (x[i] != y[i]) return x[i] < y[i] ? -1 : 1;
  return 0;
}
inline bool hexDigest(const char *hex, uint8_t out[32]) {
  if (!hex || strlen(hex) != 64) return false;
  for (int i = 0; i < 32; ++i) {
    unsigned v = 0;
    for (int k = 0; k < 2; ++k) {
      const char c = hex[2 * i + k];
      v <<= 4;
      if (c >= '0' && c <= '9') v |= c - '0';
      else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10;
      else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10;
      else return false;
    }
    out[i] = static_cast<uint8_t>(v);
  }
  return true;
}
// MQTT update entity state.
inline bool stateJson(char *out, size_t size, const char *installed, const char *latest,
                      bool inProgress, int percent) {
  const char *l = latest && *latest ? latest : installed;
  int n;
  if (inProgress && percent >= 0)
    n = snprintf(out, size,
                 "{\"installed_version\":\"%s\",\"latest_version\":\"%s\",\"in_progress\":true,"
                 "\"update_percentage\":%d}", installed, l, percent);
  else
    n = snprintf(out, size,
                 "{\"installed_version\":\"%s\",\"latest_version\":\"%s\",\"in_progress\":%s,"
                 "\"update_percentage\":null}", installed, l, inProgress ? "true" : "false");
  return n > 0 && static_cast<size_t>(n) < size;
}
} // namespace OtaVersion

#ifdef ARDUINO
#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <Update.h>
#include <WiFiClientSecure.h>
#include <mbedtls/sha256.h>
#include "OtaCerts.h"

namespace OtaUpdate {
static const char *const InfoUrl = "https://jmsansig-lab.github.io/Edilkamin_BT/ota.json";
static const char *const ImageUrl = "https://jmsansig-lab.github.io/Edilkamin_BT/firmware.bin";

struct Info {
  char version[16] = "";
  uint32_t size = 0;
  uint8_t sha[32] = {};
};

inline bool fetchInfo(Info &info, String &error) {
  WiFiClientSecure client;
  client.setCACert(OtaRootCAs);
  HTTPClient http;
  http.setTimeout(15000);
  if (!http.begin(client, InfoUrl)) { error = "connexion"; return false; }
  const int code = http.GET();
  if (code != 200) { error = "ota.json HTTP " + String(code); http.end(); return false; }
  JsonDocument doc;
  const DeserializationError parsed = deserializeJson(doc, http.getString());
  http.end();
  if (parsed) { error = "ota.json illisible"; return false; }
  const char *version = doc["version"] | "";
  const char *sha = doc["sha256"] | "";
  const uint32_t size = doc["size"] | 0u;
  unsigned dummy[3];
  if (!OtaVersion::parse(version, dummy) || strlen(version) >= sizeof(info.version) ||
      !OtaVersion::hexDigest(sha, info.sha) || size < 100000 || size > 0x1E0000) {
    error = "ota.json invalide";
    return false;
  }
  strlcpy(info.version, version, sizeof(info.version));
  info.size = size;
  return true;
}

// progress(percent) is called while downloading. Returns true when the new
// image is written and verified; the caller then restarts.
inline bool install(const Info &info, String &error, void (*progress)(int)) {
  WiFiClientSecure client;
  client.setCACert(OtaRootCAs);
  HTTPClient http;
  http.setTimeout(20000);
  if (!http.begin(client, ImageUrl)) { error = "connexion"; return false; }
  const int code = http.GET();
  if (code != 200) { error = "firmware HTTP " + String(code); http.end(); return false; }
  const int length = http.getSize();
  if (length != static_cast<int>(info.size)) { error = "taille inattendue"; http.end(); return false; }
  if (!Update.begin(info.size, U_FLASH)) { error = "partition"; http.end(); return false; }
  mbedtls_sha256_context sha;
  mbedtls_sha256_init(&sha);
  mbedtls_sha256_starts_ret(&sha, 0);
  WiFiClient *stream = http.getStreamPtr();
  static uint8_t buffer[1024];
  uint32_t written = 0;
  int lastPercent = -1;
  unsigned long lastData = millis();
  while (written < info.size) {
    const size_t available = stream->available();
    if (!available) {
      if (!http.connected() || millis() - lastData > 20000) break;
      delay(5);
      continue;
    }
    const size_t want = available < sizeof(buffer) ? available : sizeof(buffer);
    const int got = stream->readBytes(buffer, want);
    if (got <= 0) break;
    lastData = millis();
    mbedtls_sha256_update_ret(&sha, buffer, got);
    if (Update.write(buffer, got) != static_cast<size_t>(got)) break;
    written += got;
    const int percent = static_cast<int>(written * 100ULL / info.size);
    if (progress && percent / 5 != lastPercent / 5) { lastPercent = percent; progress(percent); }
  }
  http.end();
  uint8_t digest[32];
  mbedtls_sha256_finish_ret(&sha, digest);
  mbedtls_sha256_free(&sha);
  if (written != info.size) { Update.abort(); error = "téléchargement interrompu"; return false; }
  if (memcmp(digest, info.sha, sizeof(digest)) != 0) { Update.abort(); error = "empreinte SHA-256 différente"; return false; }
  if (!Update.end(true) || Update.hasError()) { error = "écriture"; return false; }
  return true;
}
} // namespace OtaUpdate
#endif
