#include "web_controller.h"
#include <cstdio>
#include <cstring>
#ifndef SCENE_HOST_TEST
#include <esp_heap_caps.h>
#endif
namespace {
uint32_t freeHeap() {
#ifdef SCENE_HOST_TEST
  return 200 * 1024;
#else
  return ESP.getFreeHeap();
#endif
}
uint32_t minimumHeap() {
#ifdef SCENE_HOST_TEST
  return 180 * 1024;
#else
  return ESP.getMinFreeHeap();
#endif
}
uint32_t largestBlock() {
#ifdef SCENE_HOST_TEST
  return 160 * 1024;
#else
  return heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
#endif
}
uint32_t flashUsed() {
#ifdef SCENE_HOST_TEST
  return 600000;
#else
  return ESP.getSketchSize();
#endif
}
const char *flag(bool v) { return v ? "true" : "false"; }
} // namespace
std::string WebController::sceneStatusJson() {
  const auto &active = scenes_->activeScene();
  const auto status = scenes_->renderStatus();
  return "{\"active\":" + std::string(flag(scenes_->active())) +
         ",\"holding\":" + flag(scenes_->holding()) +
         ",\"preview\":" + flag(scenes_->previewing()) +
         ",\"emergency\":" + flag(scenes_->emergency()) +
         ",\"name\":" + jsonQuote(scenes_->active() ? active.name : "") +
         ",\"id\":" + std::to_string(active.id) +
         ",\"layers\":" + std::to_string(active.layerCount) +
         ",\"loop\":" + flag(active.loop) +
         ",\"runtimeMs\":" + std::to_string(scenes_->runtime(millis())) +
         ",\"localMask\":" + std::to_string(scenes_->localMask()) +
         ",\"missingLayers\":" + std::to_string(status.missingLayers) +
         ",\"overflowMask\":" + std::to_string(status.overflowMask) +
         ",\"message\":" + jsonQuote(scenes_->message()) +
         ",\"playlistRunning\":" + flag(scenes_->playlistRunning()) +
         ",\"playlistIndex\":" + std::to_string(scenes_->playlistIndex()) +
         ",\"ready\":" + flag(scenes_->storageReady()) +
         ",\"storageBackend\":" + jsonQuote(scenes_->storageBackend()) +
         ",\"storageMessage\":" + jsonQuote(scenes_->storageMessage()) +
         ",\"canImportLegacy\":" + flag(scenes_->canImportLegacy()) +
         ",\"freeHeap\":" + std::to_string(freeHeap()) +
         ",\"minHeap\":" + std::to_string(minimumHeap()) +
         ",\"largestBlock\":" + std::to_string(largestBlock()) +
         ",\"flashUsed\":" + std::to_string(flashUsed()) +
         ",\"storageUsed\":" + std::to_string(scenes_->storageUsed()) +
         ",\"storageTotal\":" + std::to_string(scenes_->storageTotal()) +
         ",\"lowMemory\":" +
         flag(freeHeap() < uint32_t(scenes_->settings().lowHeapKB) * 1024) +
         "}";
}
bool WebController::sceneGet() {
  const auto path = request_.path;
  if (!strncmp(path, "/api/scenes", 11) && strcmp(path, "/api/scenes/status") &&
      freeHeap() < uint32_t(scenes_->settings().lowHeapKB) * 1024) {
    message(503, "LOW MEMORY: library/detail allocation rejected; status "
                 "remains available");
    return true;
  }
  if (!strcmp(path, "/api/scenes/status")) {
    jsonResponse_ = sceneStatusJson();
  } else if (!strcmp(path, "/api/scenes")) {
    jsonResponse_ =
        "{\"wireVersion\":2,\"settings\":" +
        jsonQuote(sceneHex(&scenes_->settings(), sizeof(SceneSettings))) +
        ",\"playlist\":" +
        jsonQuote(sceneHex(&scenes_->playlist(), sizeof(ScenePlaylist))) +
        ",\"library\":[";
    bool comma = false;
    for (unsigned i = 0; i < 64; ++i) {
      const auto &m = scenes_->library()[i];
      if (!m.layers)
        continue;
      if (comma)
        jsonResponse_ += ',';
      comma = true;
      jsonResponse_ += "{\"id\":" + std::to_string(i + 1) +
                       ",\"name\":" + jsonQuote(m.name) +
                       ",\"layers\":" + std::to_string(m.layers) +
                       ",\"effect\":" + std::to_string(m.effect) +
                       ",\"target\":" + std::to_string(m.target) +
                       ",\"revision\":" + std::to_string(m.revision) +
                       ",\"modified\":" + std::to_string(m.modified) + "}";
    }
    jsonResponse_ += "],\"groups\":[";
    comma = false;
    for (unsigned i = 0; i < 8; ++i) {
      const auto &g = scenes_->groups()[i];
      if (!g.id)
        continue;
      if (comma)
        jsonResponse_ += ',';
      comma = true;
      jsonResponse_ += jsonQuote(sceneHex(&g, sizeof(g)));
    }
    jsonResponse_ += "],\"status\":" + sceneStatusJson() + "}";
  } else if (!strncmp(path, "/api/scenes/item/", 17)) {
    uint32_t id;
    if (!WebForm::number(path + 17, 1, 64, id) ||
        !scenes_->loadScene(id, sceneIo_, freeHeap())) {
      message(404, scenes_->message());
      return true;
    }
    jsonResponse_ =
        "{\"data\":" + jsonQuote(sceneHex(&sceneIo_, sizeof(sceneIo_))) + "}";
  } else
    return false;
  respond(200, "application/json; charset=utf-8", jsonResponse_.c_str());
  return true;
}
bool WebController::sceneDispatch(const WebForm &form) {
  const auto path = request_.path;
  if (strncmp(path, "/api/scenes/", 12))
    return false;
  auto done = [&](bool okay) {
    message(okay ? 200 : 409,
            okay ? "Scene Engine V2: OK" : scenes_->message());
    return true;
  };
  if (freeHeap() < uint32_t(scenes_->settings().lowHeapKB) * 1024 &&
      (!strcmp(path, "/api/scenes/group") ||
       !strcmp(path, "/api/scenes/playlist") ||
       !strcmp(path, "/api/scenes/initialize") ||
       !strcmp(path, "/api/scenes/import-internal"))) {
    message(503, "LOW MEMORY: storage edit rejected");
    return true;
  }
  if (tests_.localActive()) {
    message(409, "Stop Verify/Test before changing Scene Engine");
    return true;
  }
  if (!strcmp(path, "/api/scenes/import-internal")) {
    if (form.count()!=1 || !form.get("confirm") || strcmp(form.get("confirm"),"COPY_INTERNAL"))
      return done(false);
    if (!scenes_->canImportLegacy()) { message(409,"microSD and internal source must be available"); return true; }
    return done(scenes_->importLegacy(millis()));
  }
  if (!strcmp(path, "/api/scenes/save") ||
      !strcmp(path, "/api/scenes/preview")) {
    if (form.count() != 1 ||
        !sceneDecodeSceneHex(form.get("data"), sceneIo_) ||
        !validScene(sceneIo_)) {
      message(400, "Scene definition invalid (wire v1/v2 / fixed limits)");
      return true;
    }
    if (!strcmp(path, "/api/scenes/save")) {
      if (!scenes_->saveScene(sceneIo_, freeHeap())) return done(false);
      // Return the committed identity directly; a library refresh can fail independently.
      jsonResponse_ = "{\"ok\":true,\"message\":\"Scene saved\",\"id\":" +
          std::to_string(sceneIo_.id) + ",\"revision\":" + std::to_string(sceneIo_.revision) +
          ",\"storageBackend\":" + jsonQuote(scenes_->storageBackend()) + "}";
      respond(200, "application/json; charset=utf-8", jsonResponse_.c_str());
      return true;
    }
    if (!lan_.enabled())
      lan_.setEnabled(true);
    return done(scenes_->preview(sceneIo_, millis(), freeHeap()));
  }
  if (!strcmp(path, "/api/scenes/run") || !strcmp(path, "/api/scenes/delete") ||
      !strcmp(path, "/api/scenes/duplicate") ||
      !strcmp(path, "/api/scenes/recover-previous")) {
    uint32_t id, revision;
    if (form.count() != 2 || !WebForm::number(form.get("id"), 1, 64, id) ||
        !WebForm::number(form.get("revision"), 1, 0xffffffffu, revision) ||
        scenes_->library()[id - 1].revision != revision) {
      message(409, "Scene revision changed; reload library");
      return true;
    }
    if (!strcmp(path, "/api/scenes/delete"))
      return done(scenes_->removeScene(id));
    if (!strcmp(path, "/api/scenes/recover-previous"))
      return done(scenes_->recoverPreviousScene(id, sceneIo_, freeHeap()));
    if (!strcmp(path, "/api/scenes/duplicate")) {
      if (!scenes_->loadScene(id, sceneIo_, freeHeap()))
        return done(false);
      sceneIo_.id = 0;
      sceneIo_.revision = 0;
      sceneIo_.name[24] = 0;
      std::strcat(sceneIo_.name, " copy");
      return done(scenes_->saveScene(sceneIo_, freeHeap()));
    }
    if (!lan_.enabled())
      lan_.setEnabled(true);
    return done(scenes_->run(id, millis(), freeHeap()));
  }
  if (!strcmp(path, "/api/scenes/stop")) {
    if (form.count())
      return done(false);
    scenes_->stop(millis());
    if (!lan_.enabled())
      lan_.setEnabled(true);
    return done(true);
  }
  if (!strcmp(path, "/api/scenes/settings")) {
    SceneSettings s;
    if (form.count() != 1 || !sceneDecodeHex(form.get("data"), &s, sizeof(s)))
      return done(false);
    bool okay = scenes_->setSettings(s);
    if (okay && !lan_.enabled())
      lan_.setEnabled(true);
    return done(okay);
  }
  if (!strcmp(path, "/api/scenes/playlist")) {
    ScenePlaylist p;
    if (form.count() != 1 || !sceneDecodeHex(form.get("data"), &p, sizeof(p)))
      return done(false);
    return done(scenes_->savePlaylist(p));
  }
  if (!strcmp(path, "/api/scenes/playlist-run")) {
    if (form.count())
      return done(false);
    if (!lan_.enabled())
      lan_.setEnabled(true);
    return done(scenes_->runPlaylist(millis(), freeHeap()));
  }
  if (!strcmp(path, "/api/scenes/group")) {
    FixtureGroup g;
    if (form.count() != 1 || !sceneDecodeHex(form.get("data"), &g, sizeof(g)))
      return done(false);
    return done(scenes_->saveGroup(g));
  }
  if (!strcmp(path, "/api/scenes/initialize")) {
    if (form.count() != 1 || !form.get("confirm") ||
        strcmp(form.get("confirm"), "INITIALIZE"))
      return done(false);
    return done(scenes_->initializeStorage(millis()));
  }
  message(404, "Scene operation not found");
  return true;
}
