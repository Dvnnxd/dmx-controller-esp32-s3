#include "universal_model.h"

#include <algorithm>
#include <cstdio>
#include <set>

const char* statusName(SupportStatus v) {
  static const char* n[] = {"SUPPORTED", "EXPERIMENTAL", "PLANNED",
                            "UNSUPPORTED"};
  return unsigned(v) < 4 ? n[unsigned(v)] : "UNSUPPORTED";
}
const char* methodName(AddressMethod v) {
  static const char* n[] = {
      "NONE", "SEQUENTIAL_WRITE",    "AUTO_ADDRESS", "MANUAL_START_ADDRESS",
      "RDM",  "EXTERNAL_PROGRAMMER", "UNKNOWN"};
  return unsigned(v) < 7 ? n[unsigned(v)] : "UNKNOWN";
}
const char* colorName(ColorMode v) {
  static const char* n[] = {"SINGLE", "DUAL",   "RGB",   "RGBW",
                            "RGBWW",  "RGBCCT", "CUSTOM"};
  return unsigned(v) < 7 ? n[unsigned(v)] : "CUSTOM";
}
const std::vector<ICProfile>& builtInICs() {
  static const std::vector<ICProfile> profiles = [] {
    std::vector<ICProfile> out;
    ICProfile generic;
    generic.id = generic.model = "GENERIC_DMX";
    generic.manufacturer = "Generic fixture";
    generic.protocol = "DMX512 differential";
    generic.driverId = "manual-dmx";
    generic.addressMethod = AddressMethod::MANUAL_START_ADDRESS;
    generic.playbackStatus = SupportStatus::SUPPORTED;
    generic.writeAddressStatus = SupportStatus::UNSUPPORTED;
    generic.autoAddressStatus = SupportStatus::UNSUPPORTED;
    generic.maxAddressChannels = 512;
    out.push_back(generic);
    const char* families[] = {
        "SM16511,SM16512,SM16520,SM17500,SM17512,SM17522,SM18512P,SM18512PK,"
        "SM18522P,SM18522PH,SM18522PS",
        "UCS512A,UCS512B,UCS512C,UCS512C4,UCS512CN,UCS512D,UCS512E,UCS512G4,"
        "UCS512G6,UCS512H,UCS512KH,UCS512KL",
        "TM512AB3,TM512AL1,TM512AC,TM512AD",
        "Hi512A0,Hi512A4,Hi512A6,Hi512D,Hi512E",
        "QED512P,GS8511,GS8512,GS8513,GS8515,DMX512AP"};
    const char* vendors[] = {"SM series (verify vendor)", "UCS series",
                             "TM series", "Hi series", "Other"};
    const char* drivers[] = {"sm-family-planned", "ucs512", "tm512", "hi512",
                             "other-planned"};
    for (unsigned f = 0; f < 5; ++f) {
      std::string list = families[f];
      size_t start = 0;
      while (start < list.size()) {
        size_t end = list.find(',', start);
        if (end == std::string::npos) end = list.size();
        ICProfile p;
        p.id = p.model = list.substr(start, end - start);
        p.manufacturer = vendors[f];
        p.driverId = drivers[f];
        if (p.id.find("GS851") == 0) p.driverId = "gs851x";
        if (p.id == "QED512P") p.driverId = "qed512";
        if (p.id == "SM18522PH") {
          p.protocol = "DMX512 differential";
          p.supportsRGBW = true;
          p.addressMethod = AddressMethod::SEQUENTIAL_WRITE;
          p.playbackStatus = p.verifyStatus = SupportStatus::SUPPORTED;
          p.writeAddressStatus = SupportStatus::EXPERIMENTAL;
          p.driverId = "sm18522ph";
          p.maxAddressChannels = 512;
        }
        out.push_back(p);
        start = end + 1;
      }
    }
    return out;
  }();
  return profiles;
}
const ICProfile* findIC(const UniversalConfig& c, const std::string& id) {
  for (const auto& p : builtInICs())
    if (p.id == id) return &p;
  for (const auto& p : c.customICs)
    if (p.id == id) return &p;
  return nullptr;
}
const FixtureProfile* findFixture(const UniversalConfig& c,
                                  const std::string& id) {
  for (const auto& p : c.fixtures)
    if (p.id == id) return &p;
  return nullptr;
}
std::vector<std::string> defaultOrder(ColorMode m) {
  switch (m) {
    case ColorMode::SINGLE:
      return {"W"};
    case ColorMode::DUAL:
      return {"WW", "CW"};
    case ColorMode::RGB:
      return {"R", "G", "B"};
    case ColorMode::RGBW:
      return {"R", "G", "B", "W"};
    case ColorMode::RGBWW:
      return {"R", "G", "B", "W", "WW"};
    case ColorMode::RGBCCT:
      return {"R", "G", "B", "WW", "CW"};
    default:
      return {};
  }
}
namespace {
bool textValid(const std::string& s, size_t max, bool empty = false) {
  if ((s.empty() && !empty) || s.size() > max) return false;
  for (unsigned char ch : s)
    if (ch < 32 || ch > 126) return false;
  return true;
}
bool idValid(const std::string& s) {
  if (!textValid(s, 32)) return false;
  for (char ch : s)
    if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
          (ch >= '0' && ch <= '9') || ch == '-' || ch == '_'))
      return false;
  return true;
}
}  // namespace
bool fixtureUsed(const UniversalConfig& c, const std::string& id) {
  for (const auto& p : c.patch)
    if (p.fixtureProfileId == id) return true;
  return false;
}
bool validateAndPatch(UniversalConfig& c, std::string& error) {
  auto bad = [&](const char* e) {
    error = e;
    return false;
  };
  if (!c.revision || c.activeOutput > 1 || c.startChannel[0] < 1 ||
      c.startChannel[0] > 512 || c.startChannel[1] < 1 ||
      c.startChannel[1] > 512)
    return bad("Output / kanal awal tidak valid.");
  if (c.fixtures.size() > MAX_FIXTURE_PROFILES ||
      c.patch.size() > MAX_PATCH_ITEMS || c.customICs.size() > MAX_CUSTOM_ICS)
    return bad("Batas library: 32 fixture, 128 patch item, 12 IC custom.");
  std::set<std::string> ids;
  for (const auto& ic : builtInICs()) ids.insert(ic.id);
  for (const auto& ic : c.customICs) {
    if (!idValid(ic.id) || !ids.insert(ic.id).second ||
        !textValid(ic.model, 48) || !textValid(ic.manufacturer, 48) ||
        !textValid(ic.protocol, 48) || !textValid(ic.driverId, 32) ||
        ic.defaultBaud != 250000 || ic.maxAddressChannels < 0 ||
        ic.maxAddressChannels > 65535 || unsigned(ic.addressMethod) > 6)
      return bad("IC custom tidak valid.");
    if (ic.driverId != "external" ||
        ic.writeAddressStatus != SupportStatus::PLANNED ||
        ic.autoAddressStatus != SupportStatus::PLANNED ||
        ic.parameterWriteStatus != SupportStatus::PLANNED ||
        ic.addressPreviewStatus != SupportStatus::SUPPORTED ||
        unsigned(ic.playbackStatus) > 3 || unsigned(ic.verifyStatus) > 3)
      return bad("IC custom tidak boleh mengaktifkan driver writer.");
  }
  for (const auto& r : c.addressRecords) {
    if (unsigned(r.status) > unsigned(AddressStatus::PATCH_CHANGED) ||
        !textValid(r.icProfileId, 32, true) ||
        !textValid(r.patchHash, 16, true) ||
        (!r.patchHash.empty() && r.patchHash.size() != 16))
      return bad("Invalid address record.");
  }
  ids.clear();
  for (auto& f : c.fixtures) {
    if (!idValid(f.id) || !ids.insert(f.id).second || !textValid(f.name, 64) ||
        !textValid(f.lightType, 32) || !textValid(f.notes, 160, true) ||
        !findIC(c, f.icProfileId) || unsigned(f.colorMode) > 6 ||
        f.channelsPerSegment < 1 || f.channelsPerSegment > 32 ||
        f.segmentCount < 1 || f.segmentCount > 512 ||
        f.channelOrder.size() != f.channelsPerSegment)
      return bad("Fixture tidak valid: profile, segmen, atau channel order.");
    std::set<std::string> labels;
    for (const auto& ch : f.channelOrder)
      if (!textValid(ch, 16) || !labels.insert(ch).second)
        return bad("Label channel harus unik, 1-16 karakter.");
    auto order = defaultOrder(f.colorMode);
    if (!order.empty()) {
      auto actual = f.channelOrder;
      std::sort(order.begin(), order.end());
      std::sort(actual.begin(), actual.end());
      if (order != actual)
        return bad(
            "Mode standar harus memakai fungsi channel yang sesuai; gunakan "
            "CUSTOM untuk fungsi lainnya.");
    }
    f.totalChannels = uint32_t(f.channelsPerSegment) * f.segmentCount;
    if (f.totalChannels > 512) return bad("Satu fixture melebihi 512 channel.");
  }
  ids.clear();
  for (const auto& p : c.patch) {
    const auto* f = findFixture(c, p.fixtureProfileId);
    if (!idValid(p.id) || !ids.insert(p.id).second || p.outputIndex > 1 ||
        !textValid(p.location, 64, true) || !textValid(p.notes, 160, true) ||
        p.universe != p.outputIndex || !f || p.quantity < 1 || p.quantity > 128)
      return bad("Patch tidak valid atau fixture tidak ditemukan.");
    if (p.enabled && !f->enabled)
      return bad(
          "Fixture disabled masih dipakai patch aktif. Nonaktifkan patch "
          "dahulu.");
  }
  std::stable_sort(c.patch.begin(), c.patch.end(),
                   [](const PatchItem& a, const PatchItem& b) {
                     return a.outputIndex != b.outputIndex
                                ? a.outputIndex < b.outputIndex
                                : a.sequence < b.sequence;
                   });
  uint32_t cursor[2] = {c.startChannel[0], c.startChannel[1]};
  uint16_t sequence[2] = {0, 0};
  uint32_t fixtureNumber[2] = {1, 1};
  for (auto& p : c.patch) {
    p.sequence = sequence[p.outputIndex]++;
    p.startChannel = p.endChannel = 0;
    p.firstFixture = p.lastFixture = 0;
    if (!p.enabled) continue;
    const auto* f = findFixture(c, p.fixtureProfileId);
    p.firstFixture = fixtureNumber[p.outputIndex];
    p.lastFixture = p.firstFixture + p.quantity - 1;
    fixtureNumber[p.outputIndex] = p.lastFixture + 1;
    p.startChannel = cursor[p.outputIndex];
    p.endChannel = p.startChannel + f->totalChannels * p.quantity - 1;
    cursor[p.outputIndex] = p.endChannel + 1;
  }
  error.clear();
  return true;  // Overflow is a valid draft, but cannot run tests/write/scenes.
}
uint32_t usedChannels(const UniversalConfig& c, uint8_t o) {
  uint32_t n = 0;
  for (const auto& p : c.patch)
    if (p.outputIndex == o && p.enabled)
      n += findFixture(c, p.fixtureProfileId)->totalChannels * p.quantity;
  return n;
}
bool outputFits(const UniversalConfig& c, uint8_t o) {
  return o < 2 && uint64_t(c.startChannel[o]) + usedChannels(c, o) - 1 <= 512;
}
UniversalConfig defaultUniversalConfig() {
  UniversalConfig c;
  FixtureProfile f;
  f.id = "ww1000";
  f.name = "Wall Washer RGBW 1000";
  f.lightType = "Wall Washer";
  c.fixtures.push_back(f);
  f.id = "ww500";
  f.name = "Wall Washer RGBW 500";
  f.lengthMm = 500;
  f.segmentCount = 2;
  f.totalChannels = 8;
  c.fixtures.push_back(f);
  f.id = "spot";
  f.name = "Spot RGBW";
  f.lightType = "Spot";
  f.lengthMm = 0;
  f.segmentCount = 1;
  f.totalChannels = 4;
  c.fixtures.push_back(f);
  return c;
}
bool importLegacy(UniversalConfig& c, const Sm18522phConfig& old,
                  std::string& error) {
  if (!old.valid() || old.fixtureCount > 128 || old.channelsPerIC > 32) {
    error = "Legacy plan tidak dapat dimigrasi; original NVS dipertahankan.";
    return false;
  }
  c.patch.erase(std::remove_if(c.patch.begin(), c.patch.end(),
                               [&](const PatchItem& p) {
                                 return p.outputIndex == old.output;
                               }),
                c.patch.end());
  c.activeOutput = old.output;
  c.startChannel[old.output] = old.startAddress;
  for (unsigned i = 0; i < old.fixtureCount; ++i) {
    unsigned seg = old.segmentsAt(i), len = old.mixed() ? old.lengths[i] : 0;
    std::string id;
    for (const auto& f : c.fixtures)
      if (f.icProfileId == "SM18522PH" && f.segmentCount == seg &&
          f.channelsPerSegment == old.channelsPerIC && f.lengthMm == len &&
          f.enabled &&
          f.channelOrder ==
              defaultOrder(old.channelsPerIC == 4   ? ColorMode::RGBW
                           : old.channelsPerIC == 3 ? ColorMode::RGB
                                                    : ColorMode::CUSTOM)) {
        id = f.id;
        break;
      }
    if (id.empty()) {
      FixtureProfile f;
      f.id = "legacy-" + std::to_string(old.output) + "-" + std::to_string(i);
      while (findFixture(c, f.id)) f.id += "x";
      f.name = "Migrated fixture " + std::to_string(seg) + " segments";
      f.segmentCount = seg;
      f.channelsPerSegment = old.channelsPerIC;
      f.lengthMm = len;
      f.colorMode = old.channelsPerIC == 4   ? ColorMode::RGBW
                    : old.channelsPerIC == 3 ? ColorMode::RGB
                                             : ColorMode::CUSTOM;
      f.channelOrder = defaultOrder(f.colorMode);
      if (f.channelOrder.empty())
        for (unsigned ch = 0; ch < old.channelsPerIC; ++ch)
          f.channelOrder.push_back("CH" + std::to_string(ch + 1));
      id = f.id;
      c.fixtures.push_back(f);
    }
    // Compress adjacent identical fixtures; physical ordering is retained.
    if (!c.patch.empty() && c.patch.back().outputIndex == old.output &&
        c.patch.back().fixtureProfileId == id) {
      ++c.patch.back().quantity;
      continue;
    }
    PatchItem p;
    p.id = "legacy-p" + std::to_string(old.output) + "-" + std::to_string(i);
    p.fixtureProfileId = id;
    p.outputIndex = p.universe = old.output;
    p.sequence = i;
    c.patch.push_back(p);
  }
  return validateAndPatch(c, error);
}
std::vector<AddressTarget> patchTargets(const UniversalConfig& c, uint8_t o) {
  std::vector<AddressTarget> out;
  if (!outputFits(c, o)) return out;
  unsigned fixture = 0, ic = 0;
  for (const auto& p : c.patch) {
    if (p.outputIndex != o || !p.enabled) continue;
    const auto& f = *findFixture(c, p.fixtureProfileId);
    unsigned channel = p.startChannel;
    for (unsigned q = 0; q < p.quantity; ++q) {
      ++fixture;
      for (unsigned s = 0; s < f.segmentCount; ++s) {
        AddressTarget t;
        t.fixtureIndex = fixture;
        t.segmentIndex = s + 1;
        t.logicalICIndex = ++ic;
        t.startChannel = channel;
        t.endChannel = channel + f.channelsPerSegment - 1;
        t.fixtureProfileId = f.id;
        t.patchItemId = p.id;
        out.push_back(t);
        channel += f.channelsPerSegment;
      }
    }
  }
  return out;
}
std::vector<AddressJob> buildAddressJobs(const UniversalConfig& c, uint8_t o) {
  std::vector<AddressJob> jobs;
  auto targets = patchTargets(c, o);
  for (const auto& t : targets) {
    const auto& f = *findFixture(c, t.fixtureProfileId);
    auto it = std::find_if(jobs.begin(), jobs.end(), [&](const AddressJob& j) {
      return j.icProfileId == f.icProfileId;
    });
    if (it == jobs.end()) {
      AddressJob j;
      j.outputIndex = j.universe = o;
      j.icProfileId = f.icProfileId;
      j.startAddress = t.startChannel;
      j.channelsPerIC = f.channelsPerSegment;
      jobs.push_back(j);
      it = jobs.end() - 1;
    }
    if (it->channelsPerIC != f.channelsPerSegment) it->channelsPerIC = 0;
    it->targets.push_back(t);
  }
  for (auto& j : jobs) {
    std::set<unsigned> fixtures;
    for (const auto& t : j.targets) fixtures.insert(t.fixtureIndex);
    j.fixtureCount = fixtures.size();
    const auto& ic = *findIC(c, j.icProfileId);
    j.reason = "Writer belum diimplementasikan untuk IC ini.";
    if (j.icProfileId == "SM18522PH" && ic.driverId == "sm18522ph") {
      j.writable = true;
      j.reason = "Experimental: hanya sequential RGBW 4 channel per IC.";
      unsigned next = j.startAddress;
      for (const auto& t : j.targets) {
        const auto& f = *findFixture(c, t.fixtureProfileId);
        if (t.startChannel != next || f.channelsPerSegment != 4 ||
            f.channelOrder != defaultOrder(ColorMode::RGBW) ||
            f.colorMode != ColorMode::RGBW)
          j.writable = false;
        next = t.endChannel + 1;
      }
      if (j.targets.size() > 128) j.writable = false;
    }
    if (jobs.size() > 1) {
      j.writable = false;
      j.reason =
          "Mixed IC families require separate addressing passes. Isolasi "
          "rangkaian dan buat patch homogen sebelum WRITE; sinyal programming "
          "tidak dapat ditargetkan per IC pada bus bersama.";
    }
  }
  return jobs;
}
bool legacyJobConfig(const AddressJob& j, Sm18522phConfig& p) {
  if (!j.writable || j.targets.empty() || j.icProfileId != "SM18522PH" ||
      j.outputIndex > 1 || j.universe != j.outputIndex)
    return false;
  p = Sm18522phConfig();
  p.fixtureCount = 1;
  p.segmentsPerFixture = j.targets.size();
  p.channelsPerIC = 4;
  p.startAddress = j.startAddress;
  p.output = j.outputIndex;
  unsigned next = j.startAddress;
  for (const auto& t : j.targets) {
    if (t.startChannel != next || t.endChannel != next + 3) return false;
    next += 4;
  }
  return p.valid();
}
std::string jsonQuote(const std::string& s) {
  std::string out = "\"";
  for (unsigned char ch : s) {
    if (ch == '"' || ch == '\\') {
      out += '\\';
      out += ch;
    } else if (ch >= 32)
      out += ch;
  }
  return out + '"';
}

const char* addressStatusName(AddressStatus s) {
  static const char* names[] = {"NOT_ADDRESSED", "ADDRESSED", "VERIFIED",
                                "FAILED", "PATCH_CHANGED"};
  return names[unsigned(s)];
}
std::string patchHash(const UniversalConfig& c, uint8_t output) {
  // FNV-1a 64, length-delimited strings and explicit little-endian numbers.
  // A geometry fingerprint, not a security primitive or physical readback.
  if (output > 1) return "";
  uint64_t h = 14695981039346656037ull;
  auto byte = [&](uint8_t v) { h = (h ^ v) * 1099511628211ull; };
  auto number = [&](uint32_t v) {
    for (int i = 0; i < 4; ++i) byte(v >> (8 * i));
  };
  auto text = [&](const std::string& v) {
    number(v.size());
    for (unsigned char ch : v) byte(ch);
  };
  number(output);
  number(output);
  number(c.startChannel[output]);
  // Expand quantity: split/merge identical groups does not change addressing.
  for (const auto& p : c.patch) {
    if (p.outputIndex != output || !p.enabled) continue;
    const auto* f = findFixture(c, p.fixtureProfileId);
    if (!f) continue;
    for (unsigned q = 0; q < p.quantity; ++q) {
      text(f->id);
      text(f->icProfileId);
      number(f->segmentCount);
      number(f->channelsPerSegment);
      number(unsigned(f->colorMode));
      for (const auto& ch : f->channelOrder) text(ch);
      number(p.startChannel + q * f->totalChannels);
      number(p.startChannel + (q + 1) * f->totalChannels - 1);
    }
  }
  const char* hex = "0123456789abcdef";
  std::string out(16, '0');
  for (unsigned i = 0; i < 16; ++i) out[15 - i] = hex[(h >> (i * 4)) & 15];
  return out;
}
AddressStatus effectiveAddressStatus(const UniversalConfig& c, uint8_t output) {
  const auto& r = c.addressRecords[output];
  if (!r.patchHash.empty() && r.patchHash != patchHash(c, output))
    return AddressStatus::PATCH_CHANGED;
  return r.status;
}
bool validAddressJob(const AddressJob& j) {
  if (!j.writable || j.icProfileId != "SM18522PH" || j.outputIndex > 1 ||
      j.universe != j.outputIndex || j.channelsPerIC != 4 ||
      j.targets.empty() || j.targets.size() > 128)
    return false;
  unsigned next = j.targets.front().startChannel, ic = 1;
  if (!next || j.startAddress != next) return false;
  for (const auto& t : j.targets) {
    if (!t.fixtureIndex || !t.segmentIndex || t.logicalICIndex != ic++ ||
        t.startChannel != next || t.endChannel != next + 3 ||
        t.endChannel > 512)
      return false;
    next = t.endChannel + 1;
  }
  return true;
}
