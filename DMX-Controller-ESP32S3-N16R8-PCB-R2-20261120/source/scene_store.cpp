#include "scene_store.h"
#include <cstring>
bool sceneDecodeSceneHex(const char *hex, Scene &s) {
  if (!hex) return false;
  const size_t n = std::strlen(hex) / 2;
  if (n != sizeof(s) && n != LEGACY_SCENE_BYTES) return false;
  s = Scene{};
  return sceneDecodeHex(hex, &s, n);
}
uint32_t sceneCrc(const void *data, size_t n) {
  auto p = static_cast<const uint8_t *>(data);
  uint32_t c = ~0u;
  while (n--) {
    c ^= *p++;
    for (unsigned b = 0; b < 8; ++b)
      c = (c >> 1) ^ ((c & 1) ? 0xedb88320u : 0);
  }
  return ~c;
}
bool sceneDecodeHex(const char *s, void *out, size_t n) {
  if (!s || std::strlen(s) != n * 2)
    return false;
  auto hex = [](char c) -> int {
    return c >= '0' && c <= '9'   ? c - '0'
           : c >= 'a' && c <= 'f' ? c - 'a' + 10
           : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                  : -1;
  };
  for (size_t i = 0; i < n * 2; ++i)
    if (hex(s[i]) < 0)
      return false;
  auto p = static_cast<uint8_t *>(out);
  for (size_t i = 0; i < n; ++i)
    p[i] = hex(s[i * 2]) * 16 + hex(s[i * 2 + 1]);
  return true;
}
std::string sceneHex(const void *data, size_t n) {
  const char *h = "0123456789abcdef";
  auto p = static_cast<const uint8_t *>(data);
  std::string s(n * 2, '0');
  for (size_t i = 0; i < n; ++i) {
    s[i * 2] = h[p[i] >> 4];
    s[i * 2 + 1] = h[p[i] & 15];
  }
  return s;
}
#ifndef SCENE_HOST_TEST
#include <LittleFS.h>
#include <Preferences.h>
namespace {
struct Header {
  uint32_t magic = 0x32564353, version = 1, bytes = 0, crc = 0;
};
bool read(const char *path, void *data, size_t n) {
  auto f = LittleFS.open(path, "r");
  if (!f)
    return false;
  Header h;
  if (f.read(reinterpret_cast<uint8_t *>(&h), sizeof(h)) != sizeof(h) ||
      h.magic != 0x32564353 || !sceneRecordCompatible(h.version, h.bytes, n) ||
      f.size() != sizeof(Header) + h.bytes)
    return false;
  if (f.read(static_cast<uint8_t *>(data), h.bytes) != h.bytes)
    return false;
  if (sceneCrc(data, h.bytes) != h.crc) return false;
  if (h.bytes < n) std::memset(static_cast<uint8_t *>(data) + h.bytes, 0, n - h.bytes);
  return true;
}
bool write(const char *path, const void *data, size_t n) {
  char temp[48];
  snprintf(temp, sizeof(temp), "%s.tmp", path);
  auto f = LittleFS.open(temp, "w");
  if (!f)
    return false;
  Header h;
  h.version = n == sizeof(Scene) ? 2 : 1;
  h.bytes = n;
  h.crc = sceneCrc(data, n);
  bool ok =
      f.write(reinterpret_cast<const uint8_t *>(&h), sizeof(h)) == sizeof(h) &&
      f.write(static_cast<const uint8_t *>(data), n) == n;
  f.flush();
  f.close();
  if (!ok) {
    LittleFS.remove(temp);
    return false;
  }
  return LittleFS.rename(temp, path);
}
void path(char *p, size_t n, const char *dir, unsigned id) {
  snprintf(p, n, "/%s/%02u.bin", dir, id);
}
} // namespace
bool LittleFsSceneStore::begin() {
  ready_ = LittleFS.begin(false, "/littlefs", 4, "littlefs");
  if (ready_) {
    LittleFS.mkdir("/scenes");
    LittleFS.mkdir("/playlists");
    LittleFS.mkdir("/groups");
  }
  return ready_;
}
bool LittleFsSceneStore::initialize() {
  if (ready_)
    return false;
  if (!LittleFS.format())
    return false;
  return begin();
}
bool LittleFsSceneStore::loadScene(uint8_t id, Scene &s) {
  char p[40];
  path(p, sizeof(p), "scenes", id);
  return ready_ && id >= 1 && id <= 64 && read(p, &s, sizeof(s)) &&
         s.id == id && validScene(s);
}
bool LittleFsSceneStore::saveScene(const Scene &s) {
  char p[40];
  path(p, sizeof(p), "scenes", s.id);
  return ready_ && s.id && validScene(s) && write(p, &s, sizeof(s));
}
bool LittleFsSceneStore::deleteScene(uint8_t id) {
  char p[40];
  path(p, sizeof(p), "scenes", id);
  return ready_ && id >= 1 && id <= 64 && LittleFS.remove(p);
}
bool LittleFsSceneStore::loadPlaylist(ScenePlaylist &p) {
  return ready_ && read("/playlists/main.bin", &p, sizeof(p)) &&
         validPlaylist(p);
}
bool LittleFsSceneStore::savePlaylist(const ScenePlaylist &p) {
  return ready_ && validPlaylist(p) &&
         write("/playlists/main.bin", &p, sizeof(p));
}
bool LittleFsSceneStore::loadGroup(uint8_t id, FixtureGroup &g) {
  char p[40];
  path(p, sizeof(p), "groups", id);
  return ready_ && id >= 1 && id <= 8 && read(p, &g, sizeof(g)) && g.id == id &&
         validGroup(g);
}
bool LittleFsSceneStore::saveGroup(const FixtureGroup &g) {
  char p[40];
  path(p, sizeof(p), "groups", g.id);
  return ready_ && validGroup(g) && write(p, &g, sizeof(g));
}
bool LittleFsSceneStore::loadSettings(SceneSettings &s) {
  Preferences p;
  if (!p.begin("scenev2", true))
    return false;
  uint8_t bytes[sizeof(SceneSettings) + 4];
  bool ok = p.getBytesLength("settings") == sizeof(bytes) &&
            p.getBytes("settings", bytes, sizeof(bytes)) == sizeof(bytes);
  p.end();
  if (!ok)
    return false;
  uint32_t sum;
  memcpy(&sum, bytes + sizeof(s), 4);
  if (sum != sceneCrc(bytes, sizeof(s)))
    return false;
  memcpy(&s, bytes, sizeof(s));
  return validSceneSettings(s);
}
bool LittleFsSceneStore::saveSettings(const SceneSettings &s) {
  if (!validSceneSettings(s))
    return false;
  uint8_t bytes[sizeof(s) + 4];
  memcpy(bytes, &s, sizeof(s));
  uint32_t sum = sceneCrc(&s, sizeof(s));
  memcpy(bytes + sizeof(s), &sum, 4);
  Preferences p;
  if (!p.begin("scenev2", false))
    return false;
  bool ok = p.putBytes("settings", bytes, sizeof(bytes)) == sizeof(bytes);
  p.end();
  return ok;
}
size_t LittleFsSceneStore::usedBytes() const {
  return ready_ ? LittleFS.usedBytes() : 0;
}
size_t LittleFsSceneStore::totalBytes() const {
  return ready_ ? LittleFS.totalBytes() : 0;
}
#endif
