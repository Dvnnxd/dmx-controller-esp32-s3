#include "node_network.h"
#include <cstring>
bool NodeNetwork::begin(const LanConfig &c) {
  config_ = c;
  ready_ = udp_.begin(NODE_UDP_PORT);
  return ready_;
}
// Small LAN broadcasts avoid blocking ARP retries when a peer disappears.
// Commands/ACK/heartbeat carry a target MAC; only that peer accepts them.
// This uses the separate coordination socket; Art-Net remains unchanged.
bool NodeNetwork::send(const NodePacket &p,
                       const uint8_t /* logical destination */[4]) {
  if (!ready_ || Ethernet.linkStatus() != LinkON)
    return false;
  if (!encodeNodePacket(p, bytes_, sizeof(bytes_)) ||
      !udp_.beginPacket(IPAddress(255, 255, 255, 255), NODE_UDP_PORT))
    return false;
  size_t n = udp_.write(bytes_, sizeof(bytes_));
  return udp_.endPacket() && n == sizeof(bytes_);
}
void NodeNetwork::update(NodeManager &manager, uint32_t now) {
  if (!ready_)
    return;
  for (unsigned n = 0; n < 4; ++n) {
    int length = udp_.parsePacket();
    if (!length)
      break;
    auto remote = udp_.remoteIP();
    uint8_t ip[4];
    bool local = true;
    for (unsigned i = 0; i < 4; ++i) {
      ip[i] = remote[i];
      if ((ip[i] & config_.mask[i]) != (config_.ip[i] & config_.mask[i]))
        local = false;
    }
    if (!local || length != sizeof(NodePacket)) {
      udp_.flush();
      continue;
    }
    int read = udp_.read(bytes_, sizeof(bytes_));
    udp_.flush();
    NodePacket p;
    if (read == sizeof(bytes_) && decodeNodePacket(bytes_, read, p))
      manager.receive(p, ip, now);
  }
}
void ControllerNodeRuntime::telemetry(NodeInfo &i) {
  i.freeHeap = ESP.getFreeHeap();
  i.minHeap = ESP.getMinFreeHeap();
  i.scene = scene_.active() ? scene_.activeScene().id : 0;
  std::snprintf(i.sceneName, sizeof(i.sceneName), "%s",
                scene_.active() ? scene_.activeScene().name : "");
  i.flags = (scene_.active() ? NODE_SCENE : 0) |
            ((lan_.receiving(0) || lan_.receiving(1)) ? NODE_ARTNET : 0) |
            NODE_DMX1 | NODE_DMX2 | (scene_.holding() ? NODE_HOLD : 0);
}
bool ControllerNodeRuntime::busy() const {
  return address_.busy() || tests_.localActive() || scene_.previewing();
}
NodeError ControllerNodeRuntime::canRun(uint8_t id) {
  if (busy())
    return NodeError::BUSY;
  if (!id || id > 64 || !scene_.library()[id - 1].layers)
    return NodeError::SCENE_NOT_FOUND;
  if (ESP.getFreeHeap() < uint32_t(scene_.settings().lowHeapKB) * 1024)
    return NodeError::LOW_MEMORY;
  return NodeError::OK;
}
NodeError ControllerNodeRuntime::run(uint8_t id, uint32_t now, uint32_t elapsed,
                                     uint8_t brightness, uint8_t loop) {
  auto e = canRun(id);
  if (e != NodeError::OK)
    return e;
  if (scene_.emergency())
    scene_.clearRemoteEmergency(now);
  if (!lan_.enabled())
    lan_.setEnabled(true);
  return scene_.runSynchronized(id, now, elapsed, brightness, loop,
                                ESP.getFreeHeap())
             ? NodeError::OK
             : NodeError::LOAD_FAILED;
}
void ControllerNodeRuntime::stop(uint32_t now) {
  scene_.stop(now);
  if (!lan_.enabled())
    lan_.setEnabled(true);
}
void ControllerNodeRuntime::brightness(uint8_t value) {
  scene_.masterBrightness(value);
}
void ControllerNodeRuntime::elapsed(uint32_t value) {
  scene_.synchronizedElapsed(value);
}
void ControllerNodeRuntime::emergency(bool enabled) {
  tests_.setEmergencyLock(enabled);
  if (enabled) {
    tests_.cancelTimedTest();
    if (address_.busy())
      address_.stopFromWeb();
    scene_.emergencyOff();
    dmx_.clear();
  } else {
    scene_.clearRemoteEmergency(millis());
    if (!lan_.enabled())
      lan_.setEnabled(true);
  }
}
void ControllerNodeRuntime::failover(MasterFailover mode, uint32_t now) {
  if (mode == MasterFailover::HOLD_LAST_FRAME)
    scene_.holdCurrent();
  else if (mode == MasterFailover::ALL_OFF)
    scene_.emergencyOff();
  else if (mode == MasterFailover::RUN_DEFAULT_SCENE) {
    scene_.clearRemoteEmergency(now);
    const auto id = scene_.settings().defaultScene;
    if (!id || !scene_.run(id, now, ESP.getFreeHeap()))
      scene_.emergencyOff();
  }
}
