#include "universal_store.h"

#include <Preferences.h>

#include <utility>
namespace {
constexpr size_t MAX_RECORD = 8192;  // Existing 20 KiB NVS partition; fail
                                     // instead of erasing other settings.
uint32_t crc(const uint8_t* p, size_t n) {
  uint32_t c = ~0u;
  while (n--) {
    c ^= *p++;
    for (int b = 0; b < 8; ++b) c = (c >> 1) ^ ((c & 1) ? 0xedb88320u : 0);
  }
  return ~c;
}
struct Encoder {
  std::vector<uint8_t> bytes;
  void n(uint32_t v) {
    for (int i = 0; i < 4; ++i) bytes.push_back(v >> (i * 8));
  }
  void s(const std::string& v) {
    n(v.size());
    bytes.insert(bytes.end(), v.begin(), v.end());
  }
};
struct Decoder {
  const std::vector<uint8_t>& bytes;
  size_t pos = 0;
  bool ok = true;
  explicit Decoder(const std::vector<uint8_t>& v) : bytes(v) {}
  uint32_t n() {
    if (pos + 4 > bytes.size() - 4) {
      ok = false;
      return 0;
    }
    uint32_t v = 0;
    for (int i = 0; i < 4; ++i) v |= uint32_t(bytes[pos++]) << (i * 8);
    return v;
  }
  std::string s(size_t max) {
    size_t len = n();
    if (!ok || len > max || pos + len > bytes.size() - 4) {
      ok = false;
      return "";
    }
    std::string v(bytes.begin() + pos, bytes.begin() + pos + len);
    pos += len;
    return v;
  }
  uint16_t u16() {
    auto v = n();
    if (v > 65535) ok = false;
    return v;
  }
  uint8_t u8() {
    auto v = n();
    if (v > 255) ok = false;
    return v;
  }
  bool boolean() {
    auto v = n();
    if (v > 1) ok = false;
    return v != 0;
  }
};
void encode(Encoder& e, const UniversalConfig& c) {
  e.n(0x584d4455);
  e.n(CONFIG_SCHEMA_VERSION);
  e.n(c.revision);
  e.n(c.activeOutput);
  e.n(c.startChannel[0]);
  e.n(c.startChannel[1]);
  e.n(c.customICs.size());
  for (const auto& p : c.customICs) {
    e.s(p.id);
    e.s(p.manufacturer);
    e.s(p.model);
    e.s(p.protocol);
    e.s(p.driverId);
    e.n(p.defaultBaud);
    e.n(p.maxAddressChannels);
    e.n(p.supportsRGB);
    e.n(p.supportsRGBW);
    e.n(p.supportsRGBWW);
    e.n(p.supportsRGBCCT);
    e.n(unsigned(p.addressMethod));
    e.n(unsigned(p.playbackStatus));
    e.n(unsigned(p.verifyStatus));
  }
  e.n(c.fixtures.size());
  for (const auto& f : c.fixtures) {
    e.s(f.id);
    e.s(f.name);
    e.s(f.icProfileId);
    e.s(f.notes);
    e.s(f.lightType);
    e.n(unsigned(f.colorMode));
    e.n(f.channelsPerSegment);
    e.n(f.segmentCount);
    e.n(f.lengthMm);
    e.n(f.enabled);
    e.n(f.channelOrder.size());
    for (const auto& s : f.channelOrder) e.s(s);
  }
  e.n(c.patch.size());
  for (const auto& p : c.patch) {
    e.s(p.id);
    e.s(p.fixtureProfileId);
    e.s(p.location);
    e.s(p.notes);
    e.n(p.outputIndex);
    e.n(p.universe);
    e.n(p.quantity);
    e.n(p.sequence);
    e.n(p.enabled);
  }
  for (const auto& r : c.addressRecords) {
    e.n(unsigned(r.status));
    e.s(r.icProfileId);
    e.s(r.patchHash);
    e.n(r.lastAddressTime);
    e.n(r.lastVerifyTime);
    e.n(r.writeCompleted);
  }
  e.n(crc(e.bytes.data(), e.bytes.size()));
}
bool decode(const std::vector<uint8_t>& bytes, UniversalConfig& out) {
  if (bytes.size() < 32) return false;
  uint32_t sum = 0;
  for (int i = 0; i < 4; ++i)
    sum |= uint32_t(bytes[bytes.size() - 4 + i]) << (8 * i);
  if (sum != crc(bytes.data(), bytes.size() - 4)) return false;
  Decoder d(bytes);
  if (d.n() != 0x584d4455) return false;
  const auto version = d.n();
  if (version < 1 || version > CONFIG_SCHEMA_VERSION) return false;
  UniversalConfig c;
  c.revision = d.n();
  c.activeOutput = d.u8();
  c.startChannel[0] = d.u16();
  c.startChannel[1] = d.u16();
  auto count = d.n();
  if (count > MAX_CUSTOM_ICS) return false;
  for (unsigned i = 0; i < count && d.ok; ++i) {
    ICProfile p;
    p.id = d.s(32);
    p.manufacturer = d.s(48);
    p.model = d.s(48);
    p.protocol = d.s(48);
    p.driverId = d.s(32);
    p.defaultBaud = d.n();
    p.maxAddressChannels = d.n();
    p.supportsRGB = d.boolean();
    p.supportsRGBW = d.boolean();
    p.supportsRGBWW = d.boolean();
    p.supportsRGBCCT = d.boolean();
    p.addressMethod = AddressMethod(d.n());
    p.playbackStatus = SupportStatus(d.n());
    p.verifyStatus = SupportStatus(d.n());
    c.customICs.push_back(p);
  }
  count = d.n();
  if (count > MAX_FIXTURE_PROFILES) return false;
  for (unsigned i = 0; i < count && d.ok; ++i) {
    FixtureProfile f;
    f.id = d.s(32);
    f.name = d.s(64);
    f.icProfileId = d.s(32);
    f.notes = d.s(160);
    if (version >= 2) f.lightType = d.s(32);
    f.colorMode = ColorMode(d.n());
    f.channelsPerSegment = d.u16();
    f.segmentCount = d.u16();
    f.lengthMm = d.u16();
    f.enabled = d.boolean();
    auto channels = d.n();
    if (channels > 32) return false;
    f.channelOrder.clear();
    for (unsigned ch = 0; ch < channels; ++ch)
      f.channelOrder.push_back(d.s(16));
    c.fixtures.push_back(f);
  }
  count = d.n();
  if (count > MAX_PATCH_ITEMS) return false;
  for (unsigned i = 0; i < count && d.ok; ++i) {
    PatchItem p;
    p.id = d.s(32);
    p.fixtureProfileId = d.s(32);
    if (version >= 2) {
      p.location = d.s(64);
      p.notes = d.s(160);
    }
    p.outputIndex = d.u8();
    p.universe = d.u8();
    p.quantity = d.u16();
    p.sequence = d.u16();
    p.enabled = d.boolean();
    c.patch.push_back(p);
  }
  if (version >= 3)
    for (auto& r : c.addressRecords) {
      r.status = AddressStatus(d.n());
      r.icProfileId = d.s(32);
      r.patchHash = d.s(16);
      r.lastAddressTime = d.n();
      r.lastVerifyTime = d.n();
      r.writeCompleted = d.boolean();
    }
  std::string error;
  if (!d.ok || d.pos != bytes.size() - 4 || !validateAndPatch(c, error))
    return false;
  out = std::move(c);
  return true;
}
}  // namespace
UniversalStore::Result UniversalNvsStore::load(UniversalConfig& out) {
  Preferences p;
  if (!p.begin("udmx", false)) return Result::Unavailable;
  if (!p.isKey("config")) {
    p.end();
    return Result::Missing;
  }
  size_t len = p.getBytesLength("config");
  if (len < 32 || len > MAX_RECORD) {
    p.end();
    return Result::Invalid;
  }
  std::vector<uint8_t> b(len);
  size_t got = p.getBytes("config", b.data(), len);
  p.end();
  if (got != len) return Result::Unavailable;
  return decode(b, out) ? Result::Loaded : Result::Invalid;
}
bool UniversalNvsStore::save(const UniversalConfig& c) {
  UniversalConfig copy = c;
  std::string error;
  if (!validateAndPatch(copy, error)) return false;
  Encoder e;
  encode(e, copy);
  if (e.bytes.size() > MAX_RECORD) return false;
  Preferences p;
  if (!p.begin("udmx", false)) return false;
  size_t n = p.putBytes("config", e.bytes.data(), e.bytes.size());
  p.end();
  return n == e.bytes.size();
}
void UniversalManager::begin(UniversalStore& store,
                             const Sm18522phConfig& legacy) {
  store_ = &store;
  UniversalConfig loaded;
  auto result = store.load(loaded);
  std::string error;
  if (result == UniversalStore::Result::Loaded &&
      validateAndPatch(loaded, error)) {
    config_ = std::move(loaded);
    saved_ = true;
    message_ = "Universal config loaded; no address write at boot.";
    return;
  }
  config_ = defaultUniversalConfig();
  if (result == UniversalStore::Result::Missing) {
    UniversalConfig migrated = config_;
    if (importLegacy(migrated, legacy, error)) {
      config_ = std::move(migrated);
      saved_ = store.save(config_);
      message_ = saved_
                     ? "Legacy plan migrated; original NVS preserved. No "
                       "address write."
                     : "Migration in RAM; NVS save failed. Save before WRITE.";
    } else {
      message_ = error;
    }
  } else
    message_ =
        "Universal storage unavailable/invalid/newer schema. Safe empty patch; "
        "original records preserved. Save explicitly to replace.";
}
bool UniversalManager::commit(UniversalConfig c) {
  if (!validateAndPatch(c, message_)) return false;
  c.revision = config_.revision + 1;
  if (!c.revision) c.revision = 1;
  if (!store_ || !store_->save(c)) {
    message_ =
        "Save failed (NVS full/unavailable or config exceeds 8 KiB). Previous "
        "configuration retained.";
    return false;
  }
  config_ = std::move(c);
  saved_ = true;
  message_ = "Saved. Physical lamp addresses have not changed.";
  return true;
}
bool UniversalManager::migrateLegacy(const Sm18522phConfig& legacy) {
  auto c = config_;
  if (!importLegacy(c, legacy, message_)) return false;
  return commit(std::move(c));
}
