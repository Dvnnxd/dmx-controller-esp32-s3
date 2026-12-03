#include "lan_settings.h"
#include <Preferences.h>
#include <cstring>

namespace {
constexpr char kNamespace[] = "dmx_lan";
constexpr char kKey[] = "config";
constexpr uint8_t kMagic[] = {'L', 'A', 'N', 'C'};
constexpr uint8_t kVersion = 1;
constexpr size_t kPayloadBytes = 21;
constexpr size_t kRecordBytes = kPayloadBytes + 4;

// Format: magic[4], version[1], IP[4], mask[4], gateway[4], timeout[4],
// CRC-32[4]. Numeric fields are little-endian, IP octets are in dotted order.
void put32(uint8_t *out, uint32_t value) {
  for (unsigned i = 0; i < 4; ++i) out[i] = uint8_t(value >> (8 * i));
}
uint32_t get32(const uint8_t *in) {
  uint32_t value = 0;
  for (unsigned i = 0; i < 4; ++i) value |= uint32_t(in[i]) << (8 * i);
  return value;
}
uint32_t checksum(const uint8_t *data, size_t length) {
  uint32_t crc = 0xffffffffu;
  for (size_t i = 0; i < length; ++i) {
    crc ^= data[i];
    for (unsigned bit = 0; bit < 8; ++bit)
      crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0);
  }
  return ~crc;
}
uint32_t ipv4Value(const uint8_t octets[4]) {
  return (uint32_t(octets[0]) << 24) | (uint32_t(octets[1]) << 16) |
         (uint32_t(octets[2]) << 8) | uint32_t(octets[3]);
}
bool unicast(const uint8_t octets[4]) {
  // Exclude unspecified/this-network, loopback, multicast and reserved space.
  return octets[0] > 0 && octets[0] < 224 && octets[0] != 127;
}
}

bool parseIpv4(const char *text, uint8_t out[4]) {
  if (!text || !out) return false;
  uint8_t parsed[4];
  for (unsigned part = 0; part < 4; ++part) {
    const char *first = text;
    unsigned value = 0, digits = 0;
    while (*text >= '0' && *text <= '9') {
      if (++digits > 3) return false;
      value = value * 10 + unsigned(*text++ - '0');
    }
    if (!digits || value > 255 || (digits > 1 && *first == '0')) return false;
    parsed[part] = uint8_t(value);
    if (part < 3) {
      if (*text++ != '.') return false;
    } else if (*text != '\0') {
      return false;
    }
  }
  memcpy(out, parsed, sizeof(parsed));
  return true;
}

bool validateLanSettings(const LanConfig &config) {
  if (!unicast(config.ip) || config.lossTimeoutMs < 1000 ||
      config.lossTimeoutMs > 60000) return false;
  const uint32_t hostMask = ~ipv4Value(config.mask);
  // A contiguous mask's inverse consists only of trailing ones. /0, /31 and
  // /32 do not provide the ordinary routed LAN host range used by this device.
  if (hostMask < 3 || hostMask > 0x7fffffffu ||
      (hostMask & (hostMask + 1)) != 0) return false;
  const uint32_t ip = ipv4Value(config.ip);
  const uint32_t host = ip & hostMask;
  if (host == 0 || host == hostMask) return false;
  const uint32_t gateway = ipv4Value(config.gateway);
  if (gateway == 0) return true; // Direct local-subnet operation is supported.
  const uint32_t gatewayHost = gateway & hostMask;
  return unicast(config.gateway) && gateway != ip &&
         (gateway & ~hostMask) == (ip & ~hostMask) &&
         gatewayHost != 0 && gatewayHost != hostMask;
}

LanSettingsStore::LoadResult LanNvsSettings::load(LanConfig &out) {
  Preferences prefs;
  // Permit creation of a fresh namespace, but never write settings on load.
  // Preferences does not distinguish a missing read-only namespace from error.
  if (!prefs.begin(kNamespace, false)) return LoadResult::Unavailable;
  if (!prefs.isKey(kKey)) {
    prefs.end();
    return LoadResult::Missing;
  }
  if (prefs.getBytesLength(kKey) != kRecordBytes) {
    prefs.end();
    return LoadResult::Invalid;
  }
  uint8_t record[kRecordBytes];
  const size_t read = prefs.getBytes(kKey, record, sizeof(record));
  prefs.end();
  if (read != sizeof(record)) return LoadResult::Unavailable;
  if (memcmp(record, kMagic, sizeof(kMagic)) || record[4] != kVersion ||
      get32(record + kPayloadBytes) != checksum(record, kPayloadBytes))
    return LoadResult::Invalid;

  LanConfig candidate; // Keep all hardware and Art-Net routing defaults.
  memcpy(candidate.ip, record + 5, 4);
  memcpy(candidate.mask, record + 9, 4);
  memcpy(candidate.gateway, record + 13, 4);
  candidate.lossTimeoutMs = get32(record + 17);
  if (!validateLanSettings(candidate)) return LoadResult::Invalid;
  out = candidate;
  return LoadResult::Loaded;
}

bool LanNvsSettings::save(const LanConfig &config) {
  if (!validateLanSettings(config)) return false;
  uint8_t record[kRecordBytes] = {};
  memcpy(record, kMagic, sizeof(kMagic));
  record[4] = kVersion;
  memcpy(record + 5, config.ip, 4);
  memcpy(record + 9, config.mask, 4);
  memcpy(record + 13, config.gateway, 4);
  put32(record + 17, config.lossTimeoutMs);
  put32(record + kPayloadBytes, checksum(record, kPayloadBytes));

  Preferences prefs;
  if (!prefs.begin(kNamespace, false)) return false;
  const size_t written = prefs.putBytes(kKey, record, sizeof(record));
  prefs.end();
  return written == sizeof(record);
}
