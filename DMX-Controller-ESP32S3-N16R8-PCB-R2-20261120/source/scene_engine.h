#pragma once
#include "scene_store.h"

// Application arbitration only; the network receiver and DMX TX task stay
// intact.
class SceneFrameSink {
public:
  virtual ~SceneFrameSink() = default;
  virtual bool acceptArtNet(uint8_t, const uint8_t (&)[513], uint32_t) = 0;
  virtual bool blackoutOnExpiry(uint8_t) = 0;
};
class SceneEngine : public SceneFrameSink {
public:
  void begin(SceneStore &, const UniversalConfig &, uint32_t now);
  void update(uint32_t now, bool safetyBusy, bool externalLocal,
              uint32_t freeHeap);
  bool runSynchronized(uint8_t id, uint32_t now, uint32_t elapsed,
                       uint8_t brightness, uint8_t loop, uint32_t heap);
  void synchronizedElapsed(uint32_t value) {
    if (remoteClock_)
      remoteElapsed_ = value;
  }
  void masterBrightness(uint8_t value) { remoteBrightness_ = value; }
  void holdCurrent();
  void clearRemoteEmergency(uint32_t now) {
    emergency_ = false;
    hold_ = false;
    stop(now);
  }
  bool holding() const { return hold_; }
  const char* outputOwner(uint8_t output, uint32_t now) const;
  bool acceptArtNet(uint8_t, const uint8_t (&)[513], uint32_t) override;
  bool blackoutOnExpiry(uint8_t) override;
  bool preview(const Scene &, uint32_t now, uint32_t freeHeap);
  bool run(uint8_t id, uint32_t now, uint32_t freeHeap, bool playlist = false);
  void stop(uint32_t now);
  void emergencyOff();
  bool setSettings(const SceneSettings &);
  bool saveScene(Scene &, uint32_t freeHeap);
  bool loadScene(uint8_t, Scene &, uint32_t freeHeap);
  bool recoverPreviousScene(uint8_t, Scene &, uint32_t freeHeap);
  bool removeScene(uint8_t);
  bool savePlaylist(const ScenePlaylist &);
  bool runPlaylist(uint32_t now, uint32_t heap);
  bool saveGroup(const FixtureGroup &);
  bool initializeStorage(uint32_t now) {
    if (ready_ || !store_->initialize())
      return false;
    begin(*store_, *patch_, now);
    return ready_;
  }
  void publish(void (*callback)(uint8_t, const uint8_t (&)[513], void *),
               void *context);
  const SceneMeta *library() const { return metadata_; }
  const SceneSettings &settings() const { return settings_; }
  const ScenePlaylist &playlist() const { return playlist_; }
  const FixtureGroup *groups() const { return groups_; }
  const Scene &activeScene() const { return active_; }
  SceneRenderResult renderStatus() const { return renderStatus_; }
  const char *message() const { return message_; }
  bool storageReady() const { return ready_; }
  bool active() const { return activeValid_ && localMask_; }
  bool previewing() const { return preview_; }
  bool emergency() const { return emergency_; }
  bool playlistRunning() const { return playlistRunning_; }
  bool lowMemory() const { return lowMemory_; }
  uint8_t playlistIndex() const { return playlistIndex_; }
  uint8_t localMask() const { return localMask_; }
  uint32_t runtime(uint32_t now) const {
    return remoteClock_ ? remoteElapsed_ : uint32_t(now - started_);
  }
  uint64_t storageUsed() const { return store_ ? store_->occupiedBytes() : 0; }
  uint64_t storageTotal() const { return store_ ? store_->capacityBytes() : 0; }
  const char *storageBackend() const { return store_ ? store_->backend() : "Unavailable"; }
  const char *storageMessage() const { return store_ ? store_->storageMessage() : "Storage unavailable"; }
  bool canImportLegacy() const { return store_ && store_->canImportLegacy(); }
  bool importLegacy(uint32_t now) {
    if (!store_ || activeValid_ || playlistRunning_ || preview_) {
      message_="Stop scene/playlist before copying storage"; return false;
    }
    bool ok=store_->importLegacy();
    // Reload metadata after both complete and partial copies; preserve emergency OFF.
    bool wasEmergency=emergency_;
    begin(*store_,*patch_,now);
    if(wasEmergency) emergencyOff(); else stop(now);
    defaultAttempted_=true; // copying records must not start the default scene
    message_=store_->storageMessage(); return ok;
  }

private:
  bool remoteClock_ = false, restoreRemote_ = false, hold_ = false;
  uint32_t remoteElapsed_ = 0;
  uint8_t remoteBrightness_ = 255;
  SceneStore *store_ = nullptr;
  const UniversalConfig *patch_ = nullptr;
  SceneSettings settings_;
  Scene active_;
  SceneMeta metadata_[MAX_SCENES]{};
  ScenePlaylist playlist_;
  FixtureGroup groups_[MAX_SCENE_GROUPS]{};
  uint8_t frames_[2][513]{}, lastArtNet_[2][513]{};
  uint32_t lastPacket_[2]{}, started_ = 0, rendered_ = 0, boot_ = 0,
                             playlistAt_ = 0;
  bool legacyExpired_[2]{}, seen_[2]{},
      ready_ = false, activeValid_ = false, preview_ = false, override_ = false,
      emergency_ = false, safety_ = false, external_ = false,
      lowMemory_ = false, playlistRunning_ = false;
  uint8_t localMask_ = 0, publishMask_ = 0, playlistIndex_ = 0,
          restoreScene_ = 0;
  bool defaultAttempted_ = false;
  bool restoreOverride_ = false, restorePlaylist_ = false,
       restoreEmergency_ = false;
  uint32_t patchRevision_ = 0;
  SceneRenderResult renderStatus_;
  const char *message_ = "Ready";
  bool heapOkay(uint32_t heap) const {
    return heap >= uint32_t(settings_.lowHeapKB) * 1024;
  }
  bool recent(uint8_t output, uint32_t now) const;
  void cache(const Scene &);
};
