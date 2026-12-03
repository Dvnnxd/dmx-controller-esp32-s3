#include "scene_engine.h"
#include <algorithm>
#include <cstring>
#include "diagnostics_runtime.h"

void SceneEngine::cache(const Scene &s) {
  auto &m = metadata_[s.id - 1];
  std::memcpy(m.name, s.name, sizeof(m.name));
  m.layers = s.layerCount;
  m.effect = uint8_t(s.layers[0].effect);
  m.target = uint8_t(s.layers[0].target);
  m.loop = s.loop;
  m.modified = s.modified;
  m.revision = s.revision;
}
void SceneEngine::begin(SceneStore &store, const UniversalConfig &patch,
                        uint32_t now) {
  activeValid_ = preview_ = override_ = emergency_ = safety_ = external_ =
      playlistRunning_ = defaultAttempted_ = false;
  remoteClock_ = restoreRemote_ = hold_ = false;
  remoteElapsed_ = 0;
  remoteBrightness_ = 255;
  localMask_ = 0;
  publishMask_ = 3;
  std::memset(frames_, 0, sizeof(frames_));
  std::memset(lastArtNet_, 0, sizeof(lastArtNet_));
  seen_[0] = seen_[1] = false;
  for (auto &m : metadata_)
    m = SceneMeta{};
  for (auto &g : groups_)
    g = FixtureGroup{};
  settings_ = SceneSettings{};
  store_ = &store;
  patch_ = &patch;
  boot_ = started_ = rendered_ = now;
  ready_ = store.begin();
  if (!store.loadSettings(settings_) || !validSceneSettings(settings_))
    settings_ = SceneSettings{};
  std::strcpy(playlist_.name, "Main playlist");
  if (!ready_) {
    message_ =
        "Scene storage unavailable; not formatted automatically";
    return;
  }
  for (unsigned id = 1; id <= 64; ++id)
    if (store.loadScene(id, active_))
      cache(active_);
  active_ = Scene{};
  if (!store.loadPlaylist(playlist_)) {
    playlist_ = ScenePlaylist{};
    std::strcpy(playlist_.name, "Main playlist");
  }
  for (unsigned id = 1; id <= 8; ++id)
    if (!store.loadGroup(id, groups_[id - 1]))
      groups_[id - 1] = FixtureGroup{};
  if (settings_.source == SceneSource::STANDALONE) {
    uint8_t id =
        settings_.activeScene ? settings_.activeScene : settings_.defaultScene;
    if (id && store.loadScene(id, active_)) {
      activeValid_ = true;
      ++diagnostics.data.sceneStartCount;
    }
  }
  message_ = "Scene Engine V2 ready";
}
bool SceneEngine::recent(uint8_t output, uint32_t now) const {
  if (settings_.source == SceneSource::ART_NET)
    return seen_[output] && !legacyExpired_[output];
  return seen_[output] && uint32_t(now - lastPacket_[output]) <
                              uint32_t(settings_.timeoutSec) * 1000;
}
// Current arbiter ownership, not proof of UART emission or fixture reception.
const char* SceneEngine::outputOwner(uint8_t output, uint32_t now) const {
  if (output > 1) return "unknown";
  if (safety_) return "safety";
  if (external_) return "local-output";
  if (emergency_) return "emergency-off";
  if (hold_) return "hold";
  if ((preview_ || override_) && (renderStatus_.outputMask & (1 << output)))
    return preview_ ? "preview" : "scene-override";
  if (settings_.source == SceneSource::STANDALONE) return "standalone";
  if (settings_.source == SceneSource::AUTO && (localMask_ & (1 << output))) {
    if (settings_.failover == SceneFailover::HOLD_LAST_FRAME) return "auto-hold";
    if (settings_.failover == SceneFailover::ALL_OFF) return "auto-off";
    return "auto-scene";
  }
  return recent(output, now) ? "artnet" : "waiting-artnet";
}
bool SceneEngine::acceptArtNet(uint8_t output, const uint8_t (&frame)[513],
                               uint32_t now) {
  if (output > 1)
    return false;
  std::memcpy(lastArtNet_[output], frame, 513);
  lastPacket_[output] = now;
  seen_[output] = true;
  legacyExpired_[output] = false;
  if (safety_ || emergency_ || hold_)
    return false;
  if (preview_ || override_) {
    if (settings_.source == SceneSource::STANDALONE ||
        (renderStatus_.outputMask & (1 << output)))
      return false;
    localMask_ &= ~(1 << output);
    publishMask_ &= ~(1 << output);
    return true;
  }
  if (settings_.source == SceneSource::STANDALONE)
    return false;
  localMask_ &= ~(1 << output);
  publishMask_ &= ~(1 << output);
  return true;
}
bool SceneEngine::blackoutOnExpiry(uint8_t output) {
  if (output > 1)
    return false;
  legacyExpired_[output] = true;
  return settings_.source == SceneSource::ART_NET && !emergency_ &&
         !((preview_ || override_) &&
           (renderStatus_.outputMask & (1 << output)));
}
void SceneEngine::emergencyOff() {
  if (activeValid_) ++diagnostics.data.sceneStopCount;
  remoteClock_ = false;
  hold_ = false;
  emergency_ = true;
  preview_ = override_ = playlistRunning_ = false;
  activeValid_ = false;
  localMask_ = publishMask_ = 3;
  std::memset(frames_, 0, sizeof(frames_));
  message_ = "EMERGENCY OFF";
}
bool SceneEngine::loadScene(uint8_t id, Scene &s, uint32_t heap) {
  if (!ready_ || !heapOkay(heap)) {
    message_ = "Storage unavailable / LOW MEMORY";
    return false;
  }
  if (!store_->loadScene(id, s)) {
    ++diagnostics.data.sceneLoadErrors;
    diagnostics.event(diagnostics.data.uptimeMs, DiagnosticLevel::ERROR, "SCENE", "Requested scene load failed");
    message_ = "Scene missing or corrupt";
    return false;
  }
  return true;
}
bool SceneEngine::saveScene(Scene &s, uint32_t heap) {
  if (!ready_ || !heapOkay(heap) || !validScene(s)) {
    message_ = "Invalid scene / storage unavailable / LOW MEMORY";
    return false;
  }
  if (!s.id) {
    for (unsigned i = 0; i < 64; ++i)
      if (!metadata_[i].layers) {
        s.id = i + 1;
        break;
      }
  }
  if (!s.id) {
    message_ = "Scene library full (64)";
    return false;
  }
  if (s.revision != metadata_[s.id - 1].revision) {
    message_ = "Scene changed; reload before saving";
    return false;
  }
  s.revision++;
  if (!s.revision)
    s.revision = 1;
  if (!store_->saveScene(s)) {
    --s.revision;
    message_ = store_->storageMessage();
    return false;
  }
  cache(s);
  defaultAttempted_ = false;
  message_ = "Scene saved";
  return true;
}
bool SceneEngine::recoverPreviousScene(uint8_t id, Scene &recovered,
                                       uint32_t heap) {
  if (!ready_ || !heapOkay(heap) || id < 1 || id > 64 ||
      !store_->loadPreviousScene(id, recovered)) {
    message_ = "Previous scene version is not available";
    return false;
  }
  recovered.id = 0;
  recovered.revision = 0;
  recovered.name[20] = 0;
  std::strcat(recovered.name, " recovered");
  if (!saveScene(recovered, heap))
    return false;
  message_ = "Previous version recovered as a new scene";
  return true;
}
bool SceneEngine::removeScene(uint8_t id) {
  if (!ready_ || id < 1 || id > 64)
    return false;
  if ((activeValid_ && active_.id == id) || (preview_ && restoreScene_ == id) ||
      settings_.defaultScene == id || settings_.activeScene == id) {
    message_ = "Scene active/default; select another scene first";
    return false;
  }
  for (unsigned i = 0; i < playlist_.count; ++i)
    if (playlist_.items[i].sceneId == id) {
      message_ = "Remove scene from playlist first";
      return false;
    }
  if (!store_->deleteScene(id))
    return false;
  metadata_[id - 1] = SceneMeta{};
  return true;
}
bool SceneEngine::setSettings(const SceneSettings &s) {
  if (!validSceneSettings(s) ||
      (s.source != SceneSource::ART_NET && s.defaultScene &&
       !metadata_[s.defaultScene - 1].layers) ||
      (s.source != SceneSource::ART_NET && s.activeScene &&
       !metadata_[s.activeScene - 1].layers) ||
      !store_->saveSettings(s)) {
    message_ = "Settings invalid or save failed";
    return false;
  }
  remoteClock_ = false;
  hold_ = false;
  settings_ = s;
  if (activeValid_) ++diagnostics.data.sceneStopCount;
  defaultAttempted_ = false;
  preview_ = override_ = playlistRunning_ = false;
  emergency_ = false;
  activeValid_ = false;
  localMask_ = 0;
  publishMask_ = 3;
  std::memset(frames_, 0, sizeof(frames_));
  message_ = "Source settings saved";
  return true;
}
bool SceneEngine::preview(const Scene &s, uint32_t now, uint32_t heap) {
  if (!heapOkay(heap) || !validScene(s) || safety_) {
    message_ = "Preview rejected: invalid scene, safety mode or LOW MEMORY";
    return false;
  }
  if (!preview_) {
    restoreRemote_ = remoteClock_;
    restoreEmergency_ = emergency_;
    restoreScene_ = activeValid_ ? active_.id : 0;
    restoreOverride_ = override_;
    restorePlaylist_ = playlistRunning_;
  }
  remoteClock_ = false;
  hold_ = false;
  active_ = s;
  activeValid_ = true;
  preview_ = true;
  override_ = true;
  emergency_ = false;
  playlistRunning_ = false;
  started_ = now;
  rendered_ = now - 33;
  renderStatus_ = renderScene(active_, *patch_, groups_, 8, 0, frames_);
  diagnostics.rendered(now);
  ++diagnostics.data.sceneStartCount;
  message_ = "PREVIEW active; STOP restores previous source";
  return true;
}
bool SceneEngine::run(uint8_t id, uint32_t now, uint32_t heap, bool playlist) {
  Scene candidate;
  if (safety_ || !loadScene(id, candidate, heap))
    return false;
  remoteClock_ = false;
  hold_ = false;
  remoteBrightness_ = 255;
  active_ = candidate;
  activeValid_ = true;
  preview_ = false;
  override_ = true;
  emergency_ = false;
  playlistRunning_ = playlist;
  started_ = now;
  rendered_ = now - 33;
  renderStatus_ = renderScene(active_, *patch_, groups_, 8, 0, frames_);
  diagnostics.rendered(now);
  ++diagnostics.data.sceneStartCount;
  message_ = "STANDALONE ACTIVE (temporary override; source setting unchanged)";
  return true;
}
void SceneEngine::stop(uint32_t now) {
  remoteClock_ = false;
  hold_ = false;
  defaultAttempted_ = false;
  bool wasPreview = preview_;
  if ((wasPreview && restoreEmergency_) || (!wasPreview && emergency_)) {
    emergencyOff();
    return;
  }
  if (activeValid_) ++diagnostics.data.sceneStopCount;
  preview_ = override_ = playlistRunning_ = false;
  activeValid_ = false;
  emergency_ = false;
  localMask_ = 0;
  publishMask_ = 3;
  for (unsigned o = 0; o < 2; ++o) {
    if (recent(o, now) && settings_.source != SceneSource::STANDALONE)
      std::memcpy(frames_[o], lastArtNet_[o], 513);
    else
      std::memset(frames_[o], 0, 513);
  }
  if (wasPreview && restoreScene_ &&
      store_->loadScene(restoreScene_, active_)) {
    activeValid_ = true;
    remoteClock_ = restoreRemote_;
    ++diagnostics.data.sceneStartCount;
    override_ = restoreOverride_;
    playlistRunning_ = restorePlaylist_;
    started_ = playlistAt_ = now;
  }
  message_ = "Stopped; previous source restored";
}
bool SceneEngine::savePlaylist(const ScenePlaylist &p) {
  if (playlistRunning_) {
    message_ = "Stop playlist before editing";
    return false;
  }
  if (!ready_ || !validPlaylist(p) || p.revision != playlist_.revision) {
    message_ = "Invalid playlist or revision conflict";
    return false;
  }
  for (unsigned i = 0; i < p.count; ++i)
    if (!metadata_[p.items[i].sceneId - 1].layers) {
      message_ = "Playlist references a missing scene";
      return false;
    }
  auto copy = p;
  copy.revision++;
  if (!store_->savePlaylist(copy)) {
    message_ = store_->storageMessage();
    return false;
  }
  playlist_ = copy;
  message_ = "Playlist saved";
  return true;
}
bool SceneEngine::runPlaylist(uint32_t now, uint32_t heap) {
  if (!playlist_.count) {
    message_ = "Playlist is empty";
    return false;
  }
  if (!run(playlist_.items[0].sceneId, now, heap, true))
    return false;
  playlistIndex_ = 0;
  playlistAt_ = now;
  return true;
}
bool SceneEngine::saveGroup(const FixtureGroup &g) {
  if (!ready_ || !validGroup(g)) {
    message_ = "Storage unavailable or invalid group (name, references, max 16 "
               "fixtures)";
    return false;
  }
  if (!store_->saveGroup(g)) {
    message_ = store_->storageMessage();
    return false;
  }
  groups_[g.id - 1] = g;
  message_ = "Group saved";
  return true;
}
void SceneEngine::update(uint32_t now, bool safetyBusy, bool externalLocal,
                         uint32_t heap) {
  safety_ = safetyBusy;
  external_ = externalLocal;
  lowMemory_ = !heapOkay(heap);
  if (safety_ || external_)
    return;
  // Render faster than the 30 ms DMX transmitter.  At the former 33 ms rate,
  // the independent 30 ms TX clock periodically repeated an old frame and the
  // animation appeared to pause briefly even though the effect clock advanced.
  if (uint32_t(now - rendered_) < 16)
    return;
  rendered_ = now;
  if (emergency_) {
    std::memset(frames_, 0, sizeof(frames_));
    publishMask_ = localMask_ = 3;
    return;
  }
  if (hold_) {
    publishMask_ = localMask_ = 3;
    return;
  }
  if (playlistRunning_ &&
      uint32_t(now - playlistAt_) >=
          uint32_t(playlist_.items[playlistIndex_].durationSec) * 1000) {
    unsigned next = playlistIndex_ + 1;
    if (next >= playlist_.count) {
      if (playlist_.loop)
        next = 0;
      else {
        stop(now);
        return;
      }
    }
    if (!run(playlist_.items[next].sceneId, now, heap, true)) {
      emergencyOff();
      message_ = "Playlist load failed / LOW MEMORY; output OFF";
      return;
    }
    playlistIndex_ = next;
    playlistAt_ = now;
  }
  bool needScene =
      preview_ || override_ || settings_.source == SceneSource::STANDALONE;
  if (settings_.source == SceneSource::AUTO &&
      settings_.failover == SceneFailover::DEFAULT_SCENE &&
      (!recent(0, now) || !recent(1, now)) &&
      uint32_t(now - boot_) >= uint32_t(settings_.timeoutSec) * 1000)
    needScene = true;
  if (needScene && !activeValid_) {
    uint8_t id =
        settings_.source == SceneSource::STANDALONE && settings_.activeScene
            ? settings_.activeScene
            : settings_.defaultScene;
    if (id && heapOkay(heap) && !defaultAttempted_) {
      defaultAttempted_ = true;
      activeValid_ = store_->loadScene(id, active_);
      if (!activeValid_) ++diagnostics.data.sceneLoadErrors;
      else ++diagnostics.data.sceneStartCount;
    }
    if (activeValid_) {
      activeValid_ = true;
      started_ = now;
    } else
      message_ = "Default scene missing / LOW MEMORY; fallback OFF";
  }
  const uint8_t previousMask = localMask_;
  if (activeValid_ && needScene) {
    renderStatus_ = renderScene(
        active_, *patch_, groups_, 8,
        remoteClock_ ? remoteElapsed_ : uint32_t(now - started_), frames_,
        remoteClock_ ? remoteBrightness_ : 255);
    diagnostics.rendered(now);
  }
  else {
    renderStatus_ = SceneRenderResult{};
    std::memset(frames_, 0, sizeof(frames_));
  }
  localMask_ = 0;
  for (unsigned o = 0; o < 2; ++o) {
    bool local = false;
    if ((preview_ || override_) && (renderStatus_.outputMask & (1 << o)))
      local = true;
    else if (settings_.source == SceneSource::STANDALONE)
      local = true;
    else if (settings_.source == SceneSource::AUTO) {
      if (!recent(o, now) &&
          uint32_t(now - boot_) >= uint32_t(settings_.timeoutSec) * 1000) {
        local = true;
        if (settings_.failover == SceneFailover::HOLD_LAST_FRAME)
          std::memcpy(frames_[o], lastArtNet_[o], 513);
        else if (settings_.failover == SceneFailover::ALL_OFF)
          std::memset(frames_[o], 0, 513);
      }
    }
    if (local) {
      localMask_ |= 1 << o;
      publishMask_ |= 1 << o;
    } else if ((previousMask | publishMask_) & (1 << o)) {
      if (recent(o, now))
        std::memcpy(frames_[o], lastArtNet_[o], 513);
      else
        std::memset(frames_[o], 0, 513);
      publishMask_ |= 1 << o;
    }
  }
  if (renderStatus_.missingLayers)
    message_ = "Target Missing: affected layer skipped";
  else if (renderStatus_.overflowMask)
    message_ = "Patch overflow: affected output skipped";
}
void SceneEngine::publish(void (*callback)(uint8_t, const uint8_t (&)[513],
                                           void *),
                          void *context) {
  if (safety_ || external_)
    return;
  for (unsigned o = 0; o < 2; ++o)
    if (publishMask_ & (1 << o))
      callback(o, frames_[o], context);
  publishMask_ = 0;
}

bool SceneEngine::runSynchronized(uint8_t id, uint32_t now, uint32_t elapsed,
                                  uint8_t brightness, uint8_t loop,
                                  uint32_t heap) {
  if (preview_ || emergency_ || !run(id, now, heap))
    return false;
  remoteClock_ = true;
  remoteElapsed_ = elapsed;
  remoteBrightness_ = brightness;
  if (loop <= 1)
    active_.loop = loop;
  return true;
}
void SceneEngine::holdCurrent() {
  if (activeValid_) ++diagnostics.data.sceneStopCount;
  for (unsigned o = 0; o < 2; ++o)
    if (!(localMask_ & (1 << o)))
      std::memcpy(frames_[o], lastArtNet_[o], 513);
  hold_ = true;
  activeValid_ = preview_ = override_ = playlistRunning_ = remoteClock_ = false;
  localMask_ = publishMask_ = 3;
  message_ = "HOLD LAST FRAME (master lost)";
}
