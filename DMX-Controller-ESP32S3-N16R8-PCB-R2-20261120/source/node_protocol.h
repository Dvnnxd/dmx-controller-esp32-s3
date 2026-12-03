#pragma once
#include <cstddef>
#include <cstdint>
constexpr uint8_t MASTER_SLAVE_PROTOCOL_VERSION = 1;
constexpr uint16_t NODE_UDP_PORT = 49000;
constexpr unsigned MAX_NODES = 16, NODE_LOG_SIZE = 24;
enum class ControllerRole : uint8_t { STANDALONE, MASTER, SLAVE };
enum class MasterFailover : uint8_t {
  CONTINUE_CURRENT_SCENE,
  RUN_DEFAULT_SCENE,
  HOLD_LAST_FRAME,
  ALL_OFF
};
enum class NodeCommand : uint8_t {
  DISCOVER = 1,
  NODE_ANNOUNCE,
  HEARTBEAT,
  MASTER_HELLO,
  PING,
  PONG,
  RUN_SCENE,
  STOP_SCENE,
  SET_MASTER_BRIGHTNESS,
  TIME_SYNC,
  EMERGENCY_OFF,
  CLEAR_EMERGENCY,
  IDENTIFY_NODE,
  ACK,
  ERROR
};
enum class NodeError : uint8_t {
  OK,
  SCENE_NOT_FOUND,
  BUSY,
  LOW_MEMORY,
  EMERGENCY,
  NOT_SYNCED,
  INVALID_TIME,
  STALE_SEQUENCE,
  UNSUPPORTED,
  LOAD_FAILED,
  TIMEOUT
};
enum NodeFlags : uint8_t {
  NODE_SCENE = 1,
  NODE_ARTNET = 2,
  NODE_DMX1 = 4,
  NODE_DMX2 = 8,
  NODE_EMERGENCY = 16,
  NODE_MASTER_LOST = 32,
  NODE_IDENTIFY = 64,
  NODE_HOLD = 128
};
#pragma pack(push, 1)
struct NodeConfig {
  uint8_t version = 1;
  ControllerRole role = ControllerRole::STANDALONE;
  MasterFailover failover = MasterFailover::CONTINUE_CURRENT_SCENE;
  uint16_t masterTimeoutSec = 10;
  char id[16]{}, name[32]{};
  uint8_t masterMac[6]{};
};
struct NodeInfo {
  ControllerRole role = ControllerRole::STANDALONE;
  char id[16]{}, name[32]{}, firmware[16]{}, sceneName[32]{};
  uint8_t ip[4]{};
  uint32_t uptime = 0, freeHeap = 0, minHeap = 0;
  int32_t clockOffset = 0;
  uint8_t scene = 0, flags = 0, outputs = 2, failover = 0;
  uint16_t capabilities = 7;
};
struct NodePacket {
  uint32_t magic = 0x31584d44;
  uint8_t version = 1;
  NodeCommand type = NodeCommand::PING;
  uint16_t bytes = 167;
  uint32_t sequence = 0, session = 0;
  uint8_t source[6]{}, target[6]{};
  uint32_t timestamp = 0, reference = 0;
  uint8_t scene = 0, brightness = 255;
  NodeError error = NodeError::OK;
  uint8_t loop = 2;
  NodeInfo info;
  uint32_t crc = 0;
};
#pragma pack(pop)
static_assert(sizeof(NodePacket) == 167, "Node wire V1 size");
static_assert(sizeof(NodeConfig) == 59, "Node settings schema V1");
bool nodeMacEqual(const uint8_t *, const uint8_t *);
bool nodeMacEmpty(const uint8_t *);
bool validNodeConfig(const NodeConfig &);
NodeConfig defaultNodeConfig(const uint8_t *mac);
bool encodeNodePacket(const NodePacket &, uint8_t *, size_t);
bool decodeNodePacket(const uint8_t *, size_t, NodePacket &);
uint32_t nodeCrc(const void *, size_t);
const char *nodeErrorText(NodeError);
class NodeSettingsStore {
public:
  virtual ~NodeSettingsStore() = default;
  virtual bool load(NodeConfig &) = 0;
  virtual bool save(const NodeConfig &) = 0;
};
class NodeNvsStore : public NodeSettingsStore {
public:
  bool load(NodeConfig &) override;
  bool save(const NodeConfig &) override;
};
