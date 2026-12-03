#include "sm18522ph_settings.h"
#include <Preferences.h>
#include <cstring>

namespace {
constexpr char kNamespace[] = "sm18522ph";
constexpr char kKey[] = "config";
constexpr uint8_t kMagic[] = {'S', 'M', '2', '2'};
constexpr uint8_t kVersion = 1;
constexpr size_t kPayloadBytes = 14;
constexpr size_t kRecordBytes = kPayloadBytes + 4;

// Format: magic[4], version[1], fixtures/segments/channels/start[2 each],
// output[1], CRC-32[4]. All integers are little-endian, with no struct padding.
void put16(uint8_t *out, uint16_t value) {
  out[0] = uint8_t(value); out[1] = uint8_t(value >> 8);
}
uint16_t get16(const uint8_t *in) {
  return uint16_t(in[0]) | (uint16_t(in[1]) << 8);
}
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
}

Sm18522phSettingsStore::LoadResult Sm18522phNvsSettings::load(Sm18522phConfig &out) {
  Preferences prefs;
  // Read/write open permits a fresh namespace on first boot; load never writes
  // a configuration. Preferences cannot distinguish a missing read-only
  // namespace from an NVS open error.
  if (!prefs.begin(kNamespace, false)) return LoadResult::Unavailable;
  if (!prefs.isKey(kKey)) {
    prefs.end();
    return LoadResult::Missing;
  }
  const size_t recordSize = prefs.getBytesLength(kKey);
  if (recordSize != kRecordBytes && recordSize != kRecordBytes + 384) {
    prefs.end();
    return LoadResult::Invalid;
  }
  uint8_t record[kRecordBytes + 384];
  const size_t read = prefs.getBytes(kKey, record, recordSize);
  prefs.end();
  if (read != recordSize) return LoadResult::Unavailable;
  if (memcmp(record, kMagic, sizeof(kMagic)) || record[4] != (recordSize == kRecordBytes ? 1 : 2) ||
      get32(record + recordSize - 4) != checksum(record, recordSize - 4))
    return LoadResult::Invalid;

  Sm18522phConfig candidate;
  candidate.fixtureCount = get16(record + 5);
  candidate.segmentsPerFixture = get16(record + 7);
  candidate.channelsPerIC = get16(record + 9);
  candidate.startAddress = get16(record + 11);
  candidate.output = record[13];
  if (recordSize > kRecordBytes) {
    for (unsigned i = 0; i < 128; ++i) {
      candidate.lengths[i] = get16(record + 14 + i * 3);
      candidate.segmentCounts[i] = record[16 + i * 3];
    }
    if (!candidate.mixed()) return LoadResult::Invalid;
  }
  if (!candidate.valid()) return LoadResult::Invalid;
  out = candidate;
  return LoadResult::Loaded;
}

bool Sm18522phNvsSettings::save(const Sm18522phConfig &config) {
  if (!config.valid()) return false;
  uint8_t record[kRecordBytes + 384] = {};
  const size_t recordSize = config.mixed() ? sizeof(record) : kRecordBytes;
  memcpy(record, kMagic, sizeof(kMagic));
  record[4] = config.mixed() ? 2 : kVersion;
  put16(record + 5, config.fixtureCount);
  put16(record + 7, config.segmentsPerFixture);
  put16(record + 9, config.channelsPerIC);
  put16(record + 11, config.startAddress);
  record[13] = config.output;
  if (config.mixed()) for (unsigned i = 0; i < 128; ++i) {
    put16(record + 14 + i * 3, config.lengths[i]); record[16 + i * 3] = config.segmentCounts[i];
  }
  put32(record + recordSize - 4, checksum(record, recordSize - 4));

  Preferences prefs;
  if (!prefs.begin(kNamespace, false)) return false;
  const size_t written = prefs.putBytes(kKey, record, recordSize);
  prefs.end();
  return written == recordSize;
}
