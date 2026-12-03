#include "universal_model.h"
namespace {
std::string b(bool v) { return v ? "true" : "false"; }
std::string icJson(const ICProfile& p, bool custom) {
  return "{\"id\":" + jsonQuote(p.id) +
         ",\"manufacturer\":" + jsonQuote(p.manufacturer) +
         ",\"model\":" + jsonQuote(p.model) +
         ",\"protocol\":" + jsonQuote(p.protocol) +
         ",\"defaultBaud\":" + std::to_string(p.defaultBaud) +
         ",\"maxAddressChannels\":" + std::to_string(p.maxAddressChannels) +
         ",\"supportsRGB\":" + b(p.supportsRGB) +
         ",\"supportsRGBW\":" + b(p.supportsRGBW) +
         ",\"supportsRGBWW\":" + b(p.supportsRGBWW) +
         ",\"supportsRGBCCT\":" + b(p.supportsRGBCCT) +
         ",\"addressMethod\":" + jsonQuote(methodName(p.addressMethod)) +
         ",\"driverId\":" + jsonQuote(p.driverId) +
         ",\"playbackStatus\":" + jsonQuote(statusName(p.playbackStatus)) +
         ",\"addressPreviewStatus\":" +
         jsonQuote(statusName(p.addressPreviewStatus)) +
         ",\"verifyStatus\":" + jsonQuote(statusName(p.verifyStatus)) +
         ",\"writeAddressStatus\":" +
         jsonQuote(statusName(p.writeAddressStatus)) +
         ",\"autoAddressStatus\":" +
         jsonQuote(statusName(p.autoAddressStatus)) +
         ",\"parameterWriteStatus\":" +
         jsonQuote(statusName(p.parameterWriteStatus)) +
         ",\"custom\":" + b(custom) + "}";
}
}  // namespace
std::string universalJson(const UniversalConfig& c, bool saved,
                          const std::string& message) {
  std::string out;
  out.reserve(32768);
  out = "{\"schemaVersion\":" + std::to_string(CONFIG_SCHEMA_VERSION) +
        ",\"revision\":" + std::to_string(c.revision) +
        ",\"saved\":" + b(saved) + ",\"message\":" + jsonQuote(message) +
        ",\"activeOutput\":" + std::to_string(c.activeOutput) +
        ",\"startChannels\":[" + std::to_string(c.startChannel[0]) + "," +
        std::to_string(c.startChannel[1]) + "],\"ics\":[";
  bool comma = false;
  for (const auto& p : builtInICs()) {
    if (comma) out += ',';
    comma = true;
    out += icJson(p, false);
  }
  for (const auto& p : c.customICs) {
    out += ',';
    out += icJson(p, true);
  }
  out += "],\"fixtures\":[";
  comma = false;
  for (const auto& f : c.fixtures) {
    if (comma) out += ',';
    comma = true;
    out += "{\"id\":" + jsonQuote(f.id) + ",\"name\":" + jsonQuote(f.name) +
           ",\"icProfileId\":" + jsonQuote(f.icProfileId) +
           ",\"colorMode\":" + jsonQuote(colorName(f.colorMode)) +
           ",\"channelsPerSegment\":" + std::to_string(f.channelsPerSegment) +
           ",\"segmentCount\":" + std::to_string(f.segmentCount) +
           ",\"lengthMm\":" + std::to_string(f.lengthMm) +
           ",\"totalChannels\":" + std::to_string(f.totalChannels) +
           ",\"enabled\":" + b(f.enabled) +
           ",\"used\":" + b(fixtureUsed(c, f.id)) +
           ",\"lightType\":" + jsonQuote(f.lightType) +
           ",\"notes\":" + jsonQuote(f.notes) + ",\"channelOrder\":[";
    bool sep = false;
    for (const auto& label : f.channelOrder) {
      if (sep) out += ',';
      sep = true;
      out += jsonQuote(label);
    }
    out += "]}";
  }
  out += "],\"patch\":[";
  comma = false;
  for (const auto& p : c.patch) {
    if (comma) out += ',';
    comma = true;
    out += "{\"id\":" + jsonQuote(p.id) +
           ",\"fixtureProfileId\":" + jsonQuote(p.fixtureProfileId) +
           ",\"outputIndex\":" + std::to_string(p.outputIndex) +
           ",\"universe\":" + std::to_string(p.universe) +
           ",\"location\":" + jsonQuote(p.location) +
           ",\"notes\":" + jsonQuote(p.notes) +
           ",\"firstFixture\":" + std::to_string(p.firstFixture) +
           ",\"lastFixture\":" + std::to_string(p.lastFixture) +
           ",\"quantity\":" + std::to_string(p.quantity) +
           ",\"sequence\":" + std::to_string(p.sequence) +
           ",\"startChannel\":" + std::to_string(p.startChannel) +
           ",\"endChannel\":" + std::to_string(p.endChannel) +
           ",\"enabled\":" + b(p.enabled) + "}";
  }
  out += "],\"outputs\":[";
  for (unsigned o = 0; o < 2; ++o) {
    if (o) out += ',';
    uint32_t used = usedChannels(c, o),
             end = used ? c.startChannel[o] + used - 1 : 0;
    const auto& record = c.addressRecords[o];
    out += "{\"writeCompleted\":" + b(record.writeCompleted) +
           ",\"addressStatus\":" +
           jsonQuote(addressStatusName(effectiveAddressStatus(c, o))) +
           ",\"addressIC\":" + jsonQuote(record.icProfileId) +
           ",\"patchHash\":" + jsonQuote(patchHash(c, o)) +
           ",\"addressPatchHash\":" + jsonQuote(record.patchHash) +
           ",\"lastAddressTime\":" + std::to_string(record.lastAddressTime) +
           ",\"lastVerifyTime\":" + std::to_string(record.lastVerifyTime) +
           ",\"outputIndex\":" + std::to_string(o) +
           ",\"universe\":" + std::to_string(o) +
           ",\"used\":" + std::to_string(used) +
           ",\"end\":" + std::to_string(end) +
           ",\"remaining\":" + std::to_string(512 - int(used)) +
           ",\"availableAfterStart\":" +
           std::to_string(int(513 - c.startChannel[o]) - int(used)) +
           ",\"fits\":" + b(outputFits(c, o)) + ",\"jobs\":[";
    bool sep = false;
    for (const auto& j : buildAddressJobs(c, o)) {
      if (sep) out += ',';
      sep = true;
      unsigned channels = 0;
      for (const auto& t : j.targets)
        channels += t.endChannel - t.startChannel + 1;
      out += "{\"icProfileId\":" + jsonQuote(j.icProfileId) +
             ",\"fixtures\":" + std::to_string(j.fixtureCount) +
             ",\"segments\":" + std::to_string(j.targets.size()) +
             ",\"channelsPerIC\":" + std::to_string(j.channelsPerIC) +
             ",\"startAddress\":" + std::to_string(j.startAddress) +
             ",\"totalChannels\":" + std::to_string(channels) +
             ",\"writable\":" + b(j.writable) +
             ",\"reason\":" + jsonQuote(j.reason) + "}";
    }
    out += "],\"targets\":[";
    bool targetComma = false;
    for (const auto& t : patchTargets(c, o)) {
      if (targetComma) out += ',';
      targetComma = true;
      out += "{\"fixture\":" + std::to_string(t.fixtureIndex) +
             ",\"segment\":" + std::to_string(t.segmentIndex) +
             ",\"ic\":" + std::to_string(t.logicalICIndex) +
             ",\"start\":" + std::to_string(t.startChannel) +
             ",\"end\":" + std::to_string(t.endChannel) +
             ",\"fixtureProfileId\":" + jsonQuote(t.fixtureProfileId) +
             ",\"patchItemId\":" + jsonQuote(t.patchItemId) + "}";
    }
    out += "]}";
  }
  out += "]}";
  return out;
}
