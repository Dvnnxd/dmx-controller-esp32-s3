#include "node_protocol.h"
#include <cstdio>
#include <cstring>
namespace {
template <size_t N> bool label(const char (&s)[N], bool empty = false) {
  size_t i = 0;
  for (; i < N && s[i]; ++i)
    if (uint8_t(s[i]) < 32 || uint8_t(s[i]) > 126)
      return false;
  return i < N && (i || empty);
}
} // namespace
uint32_t nodeCrc(const void *data, size_t n) {
  auto p = static_cast<const uint8_t *>(data);
  uint32_t c = ~0u;
  while (n--) {
    c ^= *p++;
    for (unsigned i = 0; i < 8; ++i)
      c = (c >> 1) ^ ((c & 1) ? 0xedb88320u : 0);
  }
  return ~c;
}
bool nodeMacEqual(const uint8_t *a, const uint8_t *b) {
  return !std::memcmp(a, b, 6);
}
bool nodeMacEmpty(const uint8_t *a) {
  const uint8_t zero[6]{};
  return nodeMacEqual(a, zero);
}
bool validNodeConfig(const NodeConfig &c) {
  return c.version == 1 && unsigned(c.role) <= 2 && unsigned(c.failover) <= 3 &&
         c.masterTimeoutSec >= 6 && c.masterTimeoutSec <= 120 && label(c.id) &&
         label(c.name) && (nodeMacEmpty(c.masterMac) || !(c.masterMac[0] & 1));
}
NodeConfig defaultNodeConfig(const uint8_t *mac) {
  NodeConfig c;
  std::snprintf(c.id, sizeof(c.id), "NODE-%02X%02X%02X", mac[3], mac[4],
                mac[5]);
  std::strcpy(c.name, "DMX Controller");
  return c;
}
bool encodeNodePacket(const NodePacket &p, uint8_t *out, size_t n) {
  if (n < sizeof(p))
    return false;
  NodePacket wire = p;
  wire.magic = 0x31584d44;
  wire.bytes = sizeof(wire);
  wire.crc = nodeCrc(&wire, sizeof(wire) - 4);
  std::memcpy(out, &wire, sizeof(wire));
  return true;
}
bool decodeNodePacket(const uint8_t *in, size_t n, NodePacket &p) {
  if (n != sizeof(p))
    return false;
  NodePacket wire;
  std::memcpy(&wire, in, n);
  if (wire.magic != 0x31584d44 || wire.bytes != n || !wire.sequence ||
      !wire.session || wire.info.scene > 64 || wire.crc != nodeCrc(in, n - 4) ||
      nodeMacEmpty(wire.source) || (wire.source[0] & 1) ||
      unsigned(wire.type) < 1 || unsigned(wire.type) > 15 ||
      unsigned(wire.info.role) > 2 || !label(wire.info.id) ||
      !label(wire.info.name) || !label(wire.info.firmware) ||
      !label(wire.info.sceneName, true) || wire.info.outputs > 2 ||
      wire.scene > 64 || wire.loop > 2 || unsigned(wire.error) > 10)
    return false;
  p = wire;
  return true;
}
const char *nodeErrorText(NodeError e) {
  switch (e) {
  case NodeError::OK:
    return "ACK / accepted";
  case NodeError::SCENE_NOT_FOUND:
    return "ERROR_SCENE_NOT_FOUND";
  case NodeError::BUSY:
    return "BUSY: addressing/test/preview";
  case NodeError::LOW_MEMORY:
    return "LOW MEMORY";
  case NodeError::EMERGENCY:
    return "EMERGENCY OFF ACTIVE";
  case NodeError::NOT_SYNCED:
    return "Clock not synchronized";
  case NodeError::INVALID_TIME:
    return "Start timestamp outside allowed window";
  case NodeError::STALE_SEQUENCE:
    return "Stale command sequence";
  case NodeError::UNSUPPORTED:
    return "Unsupported command";
  case NodeError::LOAD_FAILED:
    return "Scene load failed";
  case NodeError::TIMEOUT:
    return "ACK timeout (delivery unknown)";
  }
  return "Unknown error";
}
