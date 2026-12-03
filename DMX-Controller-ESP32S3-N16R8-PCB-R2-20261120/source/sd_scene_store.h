#pragma once
#include "scene_store.h"

#include "shared_spi_pins.h"

class SdSceneStore : public SceneStore {
public:
  bool begin() override;
  bool initialize() override;
  bool loadScene(uint8_t, Scene &) override;
  bool loadPreviousScene(uint8_t, Scene &) override;
  bool saveScene(const Scene &) override;
  bool deleteScene(uint8_t) override;
  bool loadPlaylist(ScenePlaylist &) override;
  bool savePlaylist(const ScenePlaylist &) override;
  bool loadGroup(uint8_t, FixtureGroup &) override;
  bool saveGroup(const FixtureGroup &) override;
  bool loadSettings(SceneSettings &s) override { return legacy_.loadSettings(s); }
  bool saveSettings(const SceneSettings &s) override;
  size_t usedBytes() const override;
  size_t totalBytes() const override;
  uint64_t capacityBytes() const override { return sd_ ? total_ : legacy_.totalBytes(); }
  uint64_t occupiedBytes() const override { return sd_ ? used_ : legacy_.usedBytes(); }
  const char *backend() const override { return sd_ ? "microSD" : "LittleFS"; }
  const char *storageMessage() const override { return message_; }
  bool canImportLegacy() const override { return sd_ && legacyReady_; }
  bool importLegacy() override;
private:
  LittleFsSceneStore legacy_;
  bool sd_ = false, legacyReady_ = false;
  uint64_t knownSceneMask_ = 0; // observation only: detect disappearance of known records
  uint8_t knownGroupMask_ = 0;
  bool knownPlaylist_ = false;
  uint64_t total_ = 0, used_ = 0;
  const char *message_ = "Storage not mounted";
  bool mountCard();
  bool remountCard();
  void stats();
  bool result(bool ok, const char *failure = nullptr);
};
