#include "wifi_settings.h"
#include <Preferences.h>

namespace {
constexpr size_t payloadSize = 104, recordSize = payloadSize + 4;
uint32_t crc(const uint8_t *data, size_t n) {
  uint32_t result = 0xffffffffu;
  for (size_t i = 0; i < n; ++i) {
    result ^= data[i];
    for (unsigned bit = 0; bit < 8; ++bit)
      result = (result >> 1) ^ ((result & 1) ? 0xedb88320u : 0);
  }
  return ~result;
}
}
bool validWifiSettings(const WifiSettings &s) {
  if (!memchr(s.ssid, 0, sizeof(s.ssid)) || !memchr(s.password, 0, sizeof(s.password))) return false;
  const size_t n = strlen(s.password);
  if (s.enabled && !s.ssid[0]) return false;
  if (n && (n < 8 || n > 64)) return false;
  if (n == 64) for (const char *p = s.password; *p; ++p)
    if (!((*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'f') || (*p >= 'A' && *p <= 'F'))) return false;
  return true;
}
bool WifiNvsSettings::load(WifiSettings &out) {
  Preferences p;
  if (!p.begin("dmx_wifi", false)) return false;
  uint8_t data[recordSize] = {};
  const bool read = p.isKey("config") && p.getBytesLength("config") == sizeof(data) && p.getBytes("config", data, sizeof(data)) == sizeof(data);
  p.end();
  if (!read || memcmp(data, "WIFI", 4) || data[4] != 1 || data[5] > 1) return false;
  uint32_t stored = 0;
  for (unsigned i = 0; i < 4; ++i) stored |= uint32_t(data[payloadSize + i]) << (i * 8);
  if (stored != crc(data, payloadSize)) return false;
  WifiSettings value;
  value.enabled = data[5]; memcpy(value.ssid, data + 6, 33); memcpy(value.password, data + 39, 65);
  if (!validWifiSettings(value)) return false;
  out = value; return true;
}
bool WifiNvsSettings::save(const WifiSettings &value) {
  if (!validWifiSettings(value)) return false;
  uint8_t data[recordSize] = {};
  memcpy(data, "WIFI", 4); data[4] = 1; data[5] = value.enabled;
  memcpy(data + 6, value.ssid, 33); memcpy(data + 39, value.password, 65);
  const uint32_t checksum = crc(data, payloadSize);
  for (unsigned i = 0; i < 4; ++i) data[payloadSize + i] = uint8_t(checksum >> (i * 8));
  Preferences p;
  if (!p.begin("dmx_wifi", false)) return false;
  const bool saved = p.putBytes("config", data, sizeof(data)) == sizeof(data);
  p.end(); return saved;
}
