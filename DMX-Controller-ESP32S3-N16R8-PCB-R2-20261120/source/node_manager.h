#pragma once
#include "node_protocol.h"
class NodeTransport {
public:
  virtual ~NodeTransport() = default;
  virtual bool send(const NodePacket &, const uint8_t ip[4]) = 0;
};
class NodeRuntime {
public:
  virtual ~NodeRuntime() = default;
  virtual void telemetry(NodeInfo &) = 0;
  virtual NodeError canRun(uint8_t) = 0;
  virtual NodeError run(uint8_t, uint32_t now, uint32_t elapsed,
                        uint8_t brightness, uint8_t loop) = 0;
  virtual bool busy() const = 0;
  virtual void stop(uint32_t) = 0;
  virtual void brightness(uint8_t) = 0;
  virtual void elapsed(uint32_t) = 0;
  virtual void emergency(bool) = 0;
  virtual void failover(MasterFailover, uint32_t) = 0;
};
struct NodeState {
  bool used = false, online = false, compatible = true, heartbeatSeen = false,
       pending = false;
  uint8_t mac[6]{};
  NodeInfo info;
  uint32_t session = 0, lastSeen = 0, lastHeartbeat = 0, lastSequence = 0,
           sendAt = 0;
  uint8_t retries = 0;
  NodeError result = NodeError::OK;
  NodePacket command;
};
struct NodeEvent {
  uint32_t at = 0;
  char node[16]{}, message[64]{};
};
class NodeManager {
public:
  void begin(const NodeConfig &, const uint8_t mac[6], const uint8_t ip[4],
             uint32_t session, NodeTransport &, NodeRuntime &, uint32_t now);
  void update(uint32_t now);
  void receive(const NodePacket &, const uint8_t remote[4], uint32_t now);
  void discover(uint32_t now);
  void syncTime(uint32_t now);
  NodeError command(const uint8_t target[6], NodeCommand, uint8_t scene,
                    uint8_t brightness, uint8_t loop, uint32_t now);
  unsigned commandAll(NodeCommand, uint8_t scene, uint8_t brightness,
                      uint8_t loop, uint32_t now);
  void clearLog() {
    logCount_ = 0;
    logHead_ = 0;
  }
  void autoScan(bool enabled) { autoScan_ = enabled; }
  bool autoScan() const { return autoScan_; }
  bool emergency() const { return emergency_; }
  bool masterLost() const { return masterLost_; }
  bool masterSeen() const { return masterSeen_; }
  bool synchronized() const { return clockSynced_; }
  bool identifying(uint32_t now) const {
    return identifyActive_ && int32_t(now - identifyUntil_) < 0;
  }
  const NodeConfig &config() const { return config_; }
  const NodeInfo &self() const { return self_; }
  const uint8_t *mac() const { return mac_; }
  const uint8_t *masterMac() const { return boundMaster_; }
  const uint8_t *masterIp() const { return masterIp_; }
  int32_t offset() const { return offset_; }
  const NodeState *nodes() const { return nodes_; }
  unsigned logCount() const { return logCount_; }
  const NodeEvent &event(unsigned i) const {
    return log_[(logHead_ + NODE_LOG_SIZE - logCount_ + i) % NODE_LOG_SIZE];
  }
  uint32_t clock(uint32_t now) const { return now + uint32_t(offset_); }
  const char *message() const { return message_; }

private:
  NodeConfig config_;
  NodeInfo self_;
  uint8_t mac_[6]{}, broadcast_[4]{255, 255, 255, 255}, boundMaster_[6]{},
      masterIp_[4]{};
  NodeTransport *transport_ = nullptr;
  NodeRuntime *runtime_ = nullptr;
  NodeState nodes_[MAX_NODES]{};
  NodeEvent log_[NODE_LOG_SIZE]{};
  unsigned logHead_ = 0, logCount_ = 0;
  uint32_t session_ = 0, sequence_ = 0, helloAt_ = 0, scanAt_ = 0, syncAt_ = 0,
           heartbeatAt_ = 0, lastMaster_ = 0, bootAt_ = 0, slewAt_ = 0,
           telemetryAt_ = 0, masterSession_ = 0, helloSequence_ = 0,
           timeSequence_ = 0, lastCommand_ = 0, identifyUntil_ = 0,
           startClock_ = 0, lastElapsed_ = 0, announceAt_ = 0;
  uint32_t retiredSessions_[4]{};
  uint8_t retiredAt_ = 0;
  int32_t offset_ = 0, targetOffset_ = 0;
  bool autoScan_ = true, masterSeen_ = false, masterLost_ = false,
       clockSynced_ = false, emergency_ = false, identifyActive_ = false,
       scheduled_ = false, remotePlaying_ = false, announcePending_ = false;
  NodeError lastResult_ = NodeError::OK;
  NodePacket scheduledCommand_;
  uint8_t announceIp_[4]{}, announceMac_[6]{};
  const char *message_ = "Ready";
  NodePacket packet(NodeCommand, uint32_t now, const uint8_t *target = nullptr);
  void announce(NodeCommand, const uint8_t *, uint32_t);
  void log(uint32_t, const char *, const char *);
  void reply(const NodePacket &, const uint8_t *, NodeError, uint32_t);
  NodeError apply(const NodePacket &, uint32_t);
  NodeState *find(const uint8_t *);
  void remember(const NodePacket &, const uint8_t *, uint32_t);
  bool fromMaster(const NodePacket &, const uint8_t *) const;
};
