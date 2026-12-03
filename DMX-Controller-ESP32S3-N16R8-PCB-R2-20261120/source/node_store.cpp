#include "node_protocol.h"
#include <Preferences.h>
#include <cstring>
bool NodeNvsStore::load(NodeConfig &c) {
  Preferences p;
  if (!p.begin("nodev1", true))
    return false;
  uint8_t b[sizeof(c) + 4];
  bool ok = p.getBytesLength("settings") == sizeof(b) &&
            p.getBytes("settings", b, sizeof(b)) == sizeof(b);
  p.end();
  if (!ok)
    return false;
  uint32_t crc;
  std::memcpy(&crc, b + sizeof(c), 4);
  if (nodeCrc(b, sizeof(c)) != crc)
    return false;
  NodeConfig candidate;
  std::memcpy(&candidate, b, sizeof(c));
  if (!validNodeConfig(candidate))
    return false;
  c = candidate;
  return true;
}
bool NodeNvsStore::save(const NodeConfig &c) {
  if (!validNodeConfig(c))
    return false;
  uint8_t b[sizeof(c) + 4];
  std::memcpy(b, &c, sizeof(c));
  uint32_t crc = nodeCrc(&c, sizeof(c));
  std::memcpy(b + sizeof(c), &crc, 4);
  Preferences p;
  if (!p.begin("nodev1", false))
    return false;
  bool ok = p.putBytes("settings", b, sizeof(b)) == sizeof(b);
  p.end();
  return ok;
}
