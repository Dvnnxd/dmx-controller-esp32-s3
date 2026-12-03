#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "sm18522ph_config.h"

constexpr uint16_t CONFIG_SCHEMA_VERSION = 3;
constexpr size_t MAX_FIXTURE_PROFILES = 32, MAX_PATCH_ITEMS = 128,
                 MAX_CUSTOM_ICS = 12;
enum class SupportStatus { SUPPORTED, EXPERIMENTAL, PLANNED, UNSUPPORTED };
enum class AddressMethod {
  NONE,
  SEQUENTIAL_WRITE,
  AUTO_ADDRESS,
  MANUAL_START_ADDRESS,
  RDM,
  EXTERNAL_PROGRAMMER,
  UNKNOWN
};
enum class ColorMode { SINGLE, DUAL, RGB, RGBW, RGBWW, RGBCCT, CUSTOM };
const char* statusName(SupportStatus value);
const char* methodName(AddressMethod value);
const char* colorName(ColorMode value);
struct ICProfile {
  std::string id, manufacturer, model, protocol = "DMX512 (unverified model)",
                                       driverId;
  int defaultBaud = 250000,
      maxAddressChannels = 0;  // 0 = not verified; universe is always 512.
  bool supportsRGB = false, supportsRGBW = false, supportsRGBWW = false,
       supportsRGBCCT = false;
  AddressMethod addressMethod = AddressMethod::UNKNOWN;
  SupportStatus playbackStatus = SupportStatus::PLANNED,
                addressPreviewStatus = SupportStatus::SUPPORTED,
                verifyStatus = SupportStatus::PLANNED,
                writeAddressStatus = SupportStatus::PLANNED,
                autoAddressStatus = SupportStatus::PLANNED,
                parameterWriteStatus = SupportStatus::PLANNED;
};
struct FixtureProfile {
  std::string id, name, icProfileId = "SM18522PH", notes;
  std::string lightType = "Other";
  ColorMode colorMode = ColorMode::RGBW;
  std::vector<std::string> channelOrder = {"R", "G", "B", "W"};
  uint16_t channelsPerSegment = 4, segmentCount = 3, lengthMm = 1000;
  uint32_t totalChannels = 12;
  bool enabled = true;
};
struct PatchItem {
  std::string id, fixtureProfileId, location, notes;
  uint8_t outputIndex = 0, universe = 0;
  uint16_t quantity = 1, sequence = 0;
  uint32_t startChannel = 0, endChannel = 0;
  uint32_t firstFixture = 0, lastFixture = 0;
  bool enabled = true;
};
enum class AddressStatus {
  NOT_ADDRESSED,
  ADDRESSED,
  VERIFIED,
  FAILED,
  PATCH_CHANGED
};
struct AddressRecord {
  AddressStatus status = AddressStatus::NOT_ADDRESSED;
  std::string icProfileId, patchHash;
  bool writeCompleted = false;
  // Unix seconds provided by the confirming browser. 0 means time unavailable.
  uint32_t lastAddressTime = 0, lastVerifyTime = 0;
};
struct UniversalConfig {
  AddressRecord addressRecords[2];
  std::vector<ICProfile> customICs;
  std::vector<FixtureProfile> fixtures;
  std::vector<PatchItem> patch;
  uint8_t activeOutput = 0;
  uint16_t startChannel[2] = {
      1, 1};  // Explicit patch base; migration preserves existing CH13, etc.
  uint32_t revision = 1;
};
struct AddressTarget {
  uint16_t fixtureIndex = 0, segmentIndex = 0, logicalICIndex = 0;
  uint16_t startChannel = 0, endChannel = 0;
  std::string fixtureProfileId, patchItemId;
};
struct AddressJob {
  uint8_t outputIndex = 0, universe = 0;
  std::string icProfileId;
  uint16_t startAddress = 1, channelsPerIC = 0, fixtureCount = 0;
  std::vector<AddressTarget> targets;
  bool writable = false;
  std::string reason;
};
const std::vector<ICProfile>& builtInICs();
const ICProfile* findIC(const UniversalConfig&, const std::string& id);
const FixtureProfile* findFixture(const UniversalConfig&,
                                  const std::string& id);
std::vector<std::string> defaultOrder(ColorMode);
bool validateAndPatch(UniversalConfig&, std::string& error);
uint32_t usedChannels(const UniversalConfig&, uint8_t output);
bool outputFits(const UniversalConfig&, uint8_t output);
bool fixtureUsed(const UniversalConfig&, const std::string& id);
UniversalConfig defaultUniversalConfig();
bool importLegacy(UniversalConfig&, const Sm18522phConfig&, std::string& error);
std::vector<AddressJob> buildAddressJobs(const UniversalConfig&,
                                         uint8_t output);
std::vector<AddressTarget> patchTargets(const UniversalConfig&, uint8_t output);
std::string patchHash(const UniversalConfig&, uint8_t output);
AddressStatus effectiveAddressStatus(const UniversalConfig&, uint8_t output);
const char* addressStatusName(AddressStatus);
bool validAddressJob(const AddressJob&);
bool legacyJobConfig(const AddressJob&, Sm18522phConfig&);
std::string jsonQuote(const std::string&);
std::string universalJson(const UniversalConfig&, bool saved,
                          const std::string& message);
