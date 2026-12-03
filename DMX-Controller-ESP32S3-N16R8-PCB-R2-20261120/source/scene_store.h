#pragma once
// Scene records grow by appending channel controls; old RGB scenes stay readable.
#include "scene_model.h"
inline bool sceneRecordCompatible(uint32_t version, size_t bytes, size_t expected) {
  if (expected == sizeof(Scene))
    return (version == 1 && bytes == LEGACY_SCENE_BYTES) ||
           (version == 2 && bytes == sizeof(Scene));
  return version == 1 && bytes == expected;
}
bool sceneDecodeSceneHex(const char *, Scene &);

class SceneStore {
public:
  virtual ~SceneStore() = default;
  virtual bool begin() = 0;
  virtual bool initialize() { return false; }
  virtual bool loadScene(uint8_t id, Scene &) = 0;
  virtual bool loadPreviousScene(uint8_t, Scene &) { return false; }
  virtual bool saveScene(const Scene &) = 0;
  virtual bool deleteScene(uint8_t id) = 0;
  virtual bool loadPlaylist(ScenePlaylist &) = 0;
  virtual bool savePlaylist(const ScenePlaylist &) = 0;
  virtual bool loadGroup(uint8_t id, FixtureGroup &) = 0;
  virtual bool saveGroup(const FixtureGroup &) = 0;
  virtual bool loadSettings(SceneSettings &) = 0;
  virtual bool saveSettings(const SceneSettings &) = 0;
  virtual size_t usedBytes() const = 0;
  virtual size_t totalBytes() const = 0;
  virtual uint64_t capacityBytes() const { return totalBytes(); }
  virtual uint64_t occupiedBytes() const { return usedBytes(); }
  virtual const char *backend() const { return "LittleFS"; }
  virtual const char *storageMessage() const { return "Internal scene storage"; }
  virtual bool canImportLegacy() const { return false; }
  virtual bool importLegacy() { return false; }
};
class LittleFsSceneStore : public SceneStore {
public:
  bool begin() override;
  bool initialize() override;
  bool loadScene(uint8_t, Scene &) override;
  bool saveScene(const Scene &) override;
  bool deleteScene(uint8_t) override;
  bool loadPlaylist(ScenePlaylist &) override;
  bool savePlaylist(const ScenePlaylist &) override;
  bool loadGroup(uint8_t, FixtureGroup &) override;
  bool saveGroup(const FixtureGroup &) override;
  bool loadSettings(SceneSettings &) override;
  bool saveSettings(const SceneSettings &) override;
  size_t usedBytes() const override;
  size_t totalBytes() const override;

private:
  bool ready_ = false;
};
uint32_t sceneCrc(const void *, size_t);
bool sceneDecodeHex(const char *, void *, size_t);
std::string sceneHex(const void *, size_t);
