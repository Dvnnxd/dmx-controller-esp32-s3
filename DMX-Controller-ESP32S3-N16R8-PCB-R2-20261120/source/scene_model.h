#pragma once
#include "universal_model.h"
#include <cstddef>
#include <cstdint>

constexpr unsigned MAX_SCENES = 64, MAX_LAYERS_PER_SCENE = 4,
                   MAX_PALETTE_COLORS = 8;
constexpr unsigned MAX_PLAYLIST_ITEMS = 32, MAX_ACTIVE_UNIVERSES = 2;
constexpr unsigned MAX_SCENE_GROUPS = 8, MAX_GROUP_MEMBERS = 16;
constexpr uint32_t LOW_HEAP_WARNING = 60 * 1024;
enum class SceneEffect : uint8_t {
  STATIC,
  COLOR_FADE,
  COLOR_CYCLE,
  CHASE,
  SWEEP,
  WAVE,
  COMET,
  PULSE,
  RAINBOW,
  GRADIENT,
  ALTERNATE,
  FILL,
  SCANNER,
  CUSTOM_CHANNELS
};
enum class SceneDirection : uint8_t {
  FORWARD,
  REVERSE,
  BOUNCE,
  CENTER_OUT,
  OUTSIDE_IN
};
enum class BlendMode : uint8_t { REPLACE, MAXIMUM, ADD };
enum class SceneTarget : uint8_t { ALL, PORT, GROUP, PROFILE, FIXTURE };
enum class SceneSource : uint8_t { ART_NET, STANDALONE, AUTO };
enum class SceneFailover : uint8_t { ALL_OFF, HOLD_LAST_FRAME, DEFAULT_SCENE };
#pragma pack(push, 1)
struct SceneColor {
  uint8_t r, g, b, w;
  constexpr SceneColor(uint8_t R = 0, uint8_t G = 0, uint8_t B = 0,
                       uint8_t W = 0)
      : r(R), g(G), b(B), w(W) {}
};
// Relative channel slots in each fixture segment; format bit 7 opts into dimming.
// mode: 0 untouched, 1 fixed, 2 triangle, 3 ramp. format: 0 byte, 1 coarse, 2 fine.
constexpr unsigned MAX_CUSTOM_CHANNELS = 32;
struct SceneChannel {
  uint8_t mode = 0, format = 0;
  uint16_t from = 0, to = 0;
};
struct SceneLayer {
  char name[24] = {};
  SceneTarget target = SceneTarget::ALL;
  uint8_t output = 0;
  char reference[33] = {};
  uint8_t instance = 0;
  SceneEffect effect = SceneEffect::STATIC;
  SceneDirection direction = SceneDirection::FORWARD;
  BlendMode blend = BlendMode::REPLACE;
  uint8_t enabled = 1, brightness = 255;
  uint16_t speedMs = 1200, transitionMs = 500, holdMs = 0, width = 1,
           spacing = 0, tail = 3, phase = 0;
  uint8_t smoothness = 80, minBrightness = 0, maxBrightness = 255,
          rgbLimit = 255, whiteLimit = 255, paletteCount = 1;
  SceneColor palette[MAX_PALETTE_COLORS]{};
};
struct Scene {
  uint8_t id = 0;
  char name[32] = {}, notes[96] = {};
  uint8_t layerCount = 1, loop = 1, brightness = 255;
  uint32_t modified = 0, revision = 0;
  SceneLayer layers[MAX_LAYERS_PER_SCENE]{};
  SceneChannel channels[MAX_LAYERS_PER_SCENE][MAX_CUSTOM_CHANNELS]{};
};
struct SceneMeta {
  char name[32] = {};
  uint8_t layers = 0, effect = 0, target = 0, loop = 0;
  uint32_t modified = 0, revision = 0;
};
struct PlaylistItem {
  uint8_t sceneId = 0;
  uint16_t durationSec = 30;
};
struct ScenePlaylist {
  char name[32] = {};
  uint8_t count = 0, loop = 1;
  uint32_t revision = 0;
  PlaylistItem items[MAX_PLAYLIST_ITEMS]{};
};
struct FixtureRef {
  char patchId[33] = {};
  uint8_t output = 0, instance = 0;
};
struct FixtureGroup {
  uint8_t id = 0;
  char name[32] = {};
  uint8_t count = 0;
  FixtureRef members[MAX_GROUP_MEMBERS]{};
};
struct SceneSettings {
  SceneSource source = SceneSource::ART_NET;
  SceneFailover failover = SceneFailover::ALL_OFF;
  uint8_t defaultScene = 0, activeScene = 0;
  uint16_t timeoutSec = 5, lowHeapKB = 60;
};
#pragma pack(pop)
static_assert(sizeof(SceneLayer) == 117, "Scene wire layout version 1");
constexpr size_t LEGACY_SCENE_BYTES = 608;
static_assert(offsetof(Scene, channels) == LEGACY_SCENE_BYTES, "Preserve legacy scene prefix");
static_assert(sizeof(SceneChannel) == 6 && sizeof(Scene) == 1376, "Scene wire layout version 2");
static_assert(sizeof(ScenePlaylist) == 134, "Playlist wire layout version 1");
static_assert(sizeof(FixtureGroup) == 594, "Group wire layout version 1");
bool validScene(const Scene &);
bool validPlaylist(const ScenePlaylist &);
bool validGroup(const FixtureGroup &);
bool validSceneSettings(const SceneSettings &);
SceneColor sceneEffectColor(const SceneLayer &, uint32_t elapsed,
                            uint16_t position, uint16_t count, bool loop);
// No allocation. Traverse existing patch in physical order on each render.
struct SceneRenderResult {
  uint8_t outputMask = 0, missingLayers = 0, overflowMask = 0;
  uint16_t segments = 0;
};
SceneRenderResult renderScene(const Scene &, const UniversalConfig &,
                              const FixtureGroup *, size_t groupCount,
                              uint32_t elapsed, uint8_t (&frames)[2][513],
                              uint8_t masterBrightness = 255);
