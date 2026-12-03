#include "node_manager.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include "diagnostics_runtime.h"
void NodeManager::begin(const NodeConfig &c, const uint8_t mac[6],
                        const uint8_t ip[4], uint32_t session, NodeTransport &t,
                        NodeRuntime &r, uint32_t now) {
  config_ = c;
  std::memcpy(mac_, mac, 6);
  std::memcpy(boundMaster_, c.masterMac, 6);
  std::memcpy(self_.ip, ip, 4);
  std::memcpy(self_.id, c.id, 16);
  std::memcpy(self_.name, c.name, 32);
  std::strcpy(self_.firmware, "2.1.0-node-v1");
  self_.role = c.role;
  session_ = session ? session : 1;
  transport_ = &t;
  runtime_ = &r;
  bootAt_ = lastMaster_ = slewAt_ = now;
  helloAt_ = now - 2000;
  scanAt_ = syncAt_ = now - 5000;
  heartbeatAt_ = now - 2000;
  telemetryAt_ = now - 500;
  log(now, c.id, "Controller role ready");
}
void NodeManager::log(uint32_t now, const char *id, const char *message) {
  diagnostics.nodeEvent(now, message);
  auto &e = log_[logHead_];
  e.at = now;
  std::snprintf(e.node, sizeof(e.node), "%s", id);
  std::snprintf(e.message, sizeof(e.message), "%s", message);
  logHead_ = (logHead_ + 1) % NODE_LOG_SIZE;
  logCount_ = std::min(logCount_ + 1, NODE_LOG_SIZE);
  message_ = message;
}
NodePacket NodeManager::packet(NodeCommand type, uint32_t now,
                               const uint8_t *target) {
  NodePacket p;
  p.type = type;
  p.sequence = ++sequence_;
  if (!p.sequence)
    p.sequence = ++sequence_;
  p.session = session_;
  std::memcpy(p.source, mac_, 6);
  if (target)
    std::memcpy(p.target, target, 6);
  p.timestamp = clock(now);
  p.info = self_;
  return p;
}
void NodeManager::announce(NodeCommand type, const uint8_t *ip, uint32_t now) {
  const uint8_t *target = type == NodeCommand::HEARTBEAT       ? boundMaster_
                          : type == NodeCommand::NODE_ANNOUNCE ? announceMac_
                                                               : nullptr;
  const bool diagnosticSent = transport_->send(packet(type, now, target), ip);
  if (type == NodeCommand::HEARTBEAT || type == NodeCommand::MASTER_HELLO)
    diagnostics.heartbeatSent(diagnosticSent);
}
NodeState *NodeManager::find(const uint8_t *mac) {
  for (auto &n : nodes_)
    if (n.used && nodeMacEqual(n.mac, mac))
      return &n;
  return nullptr;
}
void NodeManager::remember(const NodePacket &p, const uint8_t *ip,
                           uint32_t now) {
  auto *n = find(p.source);
  if (!n) {
    for (auto &candidate : nodes_)
      if (!candidate.used) {
        n = &candidate;
        break;
      }
    if (!n) {
      log(now, self_.id, "Node registry full (16)");
      return;
    }
    n->used = true;
    std::memcpy(n->mac, p.source, 6);
    log(now, p.info.id, "Node discovered");
  }
  if (n->session == p.session && n->lastSequence &&
      int32_t(p.sequence - n->lastSequence) <= 0)
    return;
  if (n->session && n->session != p.session) {
    n->pending = false;
    n->heartbeatSeen = false;
    log(now, p.info.id, "Node restarted; session changed");
  }
  n->session = p.session;
  n->lastSequence = p.sequence;
  n->lastSeen = now;
  n->info = p.info;
  std::memcpy(n->info.ip, ip, 4);
  n->compatible = p.version == MASTER_SLAVE_PROTOCOL_VERSION;
  if (p.type == NodeCommand::HEARTBEAT) {
    diagnostics.heartbeatReceived();
    n->heartbeatSeen = true;
    n->lastHeartbeat = now;
  }
  if (!n->online &&
      (!n->heartbeatSeen || uint32_t(now - n->lastHeartbeat) < 6000)) {
    n->online = true;
    log(now, p.info.id,
        n->compatible ? "Node online" : "INCOMPATIBLE PROTOCOL");
  }
}
bool NodeManager::fromMaster(const NodePacket &p, const uint8_t *ip) const {
  return masterSeen_ && nodeMacEqual(p.source, boundMaster_) &&
         !std::memcmp(ip, masterIp_, 4) && p.session == masterSession_ &&
         p.info.role == ControllerRole::MASTER;
}
void NodeManager::reply(const NodePacket &request, const uint8_t *ip,
                        NodeError error, uint32_t now) {
  NodePacket p =
      packet(error == NodeError::OK
                 ? (request.type == NodeCommand::PING ? NodeCommand::PONG
                                                      : NodeCommand::ACK)
                 : NodeCommand::ERROR,
             now, request.source);
  p.reference = request.sequence;
  p.timestamp = request.session;
  p.error = error;
  transport_->send(p, ip);
}
NodeError NodeManager::apply(const NodePacket &p, uint32_t now) {
  if (p.type == NodeCommand::EMERGENCY_OFF) {
    scheduled_ = remotePlaying_ = false;
    emergency_ = true;
    runtime_->emergency(true);
    log(now, self_.id, "Emergency ON");
    return NodeError::OK;
  }
  if (p.type == NodeCommand::CLEAR_EMERGENCY) {
    if (emergency_) {
      emergency_ = false;
      runtime_->emergency(false);
      log(now, self_.id, "Emergency cleared; local source restored");
    }
    return NodeError::OK;
  }
  if (p.type == NodeCommand::IDENTIFY_NODE) {
    identifyActive_ = true;
    identifyUntil_ = now + 4000;
    log(now, self_.id, "IDENTIFY NODE: web indicator (no DMX flash)");
    return NodeError::OK;
  }
  if (p.type == NodeCommand::PING)
    return NodeError::OK;
  if (emergency_)
    return NodeError::EMERGENCY;
  if (runtime_->busy())
    return NodeError::BUSY;
  if (p.type == NodeCommand::RUN_SCENE) {
    if (config_.role == ControllerRole::SLAVE && !clockSynced_)
      return NodeError::NOT_SYNCED;
    int32_t ahead = int32_t(p.timestamp - clock(now));
    if (ahead > 10000 || ahead < -2000)
      return NodeError::INVALID_TIME;
    auto error = runtime_->canRun(p.scene);
    if (error != NodeError::OK)
      return error;
    scheduledCommand_ = p;
    scheduled_ = true;
    log(now, self_.id, "Scene start scheduled");
    return NodeError::OK;
  }
  if (p.type == NodeCommand::STOP_SCENE) {
    scheduled_ = remotePlaying_ = false;
    runtime_->stop(now);
    log(now, self_.id, "Scene stopped; local source restored");
    return NodeError::OK;
  }
  if (p.type == NodeCommand::SET_MASTER_BRIGHTNESS) {
    runtime_->brightness(p.brightness);
    if (scheduled_)
      scheduledCommand_.brightness = p.brightness;
    return NodeError::OK;
  }
  return NodeError::UNSUPPORTED;
}
void NodeManager::receive(const NodePacket &p, const uint8_t *ip,
                          uint32_t now) {
  if (nodeMacEqual(p.source, mac_) ||
      (!nodeMacEmpty(p.target) && !nodeMacEqual(p.target, mac_)))
    return;
  if (p.type == NodeCommand::DISCOVER) {
    announcePending_ = true;
    announceAt_ = now + (mac_[5] * 7u) % 151;
    std::memcpy(announceIp_, ip, 4);
    std::memcpy(announceMac_, p.source, 6);
    return;
  }
  if (config_.role == ControllerRole::MASTER &&
      (p.type == NodeCommand::NODE_ANNOUNCE ||
       p.type == NodeCommand::HEARTBEAT)) {
    remember(p, ip, now);
    return;
  }
  if (p.version != MASTER_SLAVE_PROTOCOL_VERSION)
    return;
  if (config_.role == ControllerRole::MASTER &&
      (p.type == NodeCommand::ACK || p.type == NodeCommand::ERROR ||
       p.type == NodeCommand::PONG)) {
    auto *n = find(p.source);
    if (!n || n->session != p.session || std::memcmp(n->info.ip, ip, 4) ||
        p.timestamp != session_ || p.reference != n->command.sequence)
      return;
    if (n->pending || p.type == NodeCommand::ERROR) {
      n->pending = false;
      n->result = p.error;
      log(now, n->info.id, nodeErrorText(p.error));
    }
    return;
  }
  if (config_.role != ControllerRole::SLAVE)
    return;
  if (p.type == NodeCommand::MASTER_HELLO) {
    if (p.info.role != ControllerRole::MASTER ||
        (!nodeMacEmpty(boundMaster_) && !nodeMacEqual(boundMaster_, p.source)))
      return;
    bool newSession = !masterSeen_ || masterSession_ != p.session;
    if (!newSession && int32_t(p.sequence - helloSequence_) <= 0)
      return;
    if (newSession) {
      for (auto old : retiredSessions_)
        if (old && old == p.session)
          return;
      if (masterSession_)
        retiredSessions_[retiredAt_++ % 4] = masterSession_;
      lastCommand_ = helloSequence_ = timeSequence_ = 0;
      clockSynced_ = false;
      masterSession_ = p.session;
    }
    std::memcpy(boundMaster_, p.source, 6);
    std::memcpy(masterIp_, ip, 4);
    helloSequence_ = p.sequence;
    lastMaster_ = now;
    diagnostics.masterHello(now);
    if (!masterSeen_ || masterLost_)
      log(now, p.info.id,
          masterLost_ ? "Master restored; awaiting explicit command"
                      : "Master connected");
    masterSeen_ = true;
    masterLost_ = false;
    return;
  }
  if (!fromMaster(p, ip))
    return;
  if (p.type == NodeCommand::TIME_SYNC) {
    if (timeSequence_ && int32_t(p.sequence - timeSequence_) <= 0)
      return;
    timeSequence_ = p.sequence;
    int32_t next = int32_t(p.timestamp - now);
    if (!clockSynced_) {
      uint32_t delta = p.timestamp - clock(now);
      if (remotePlaying_)
        startClock_ += delta;
      if (scheduled_)
        scheduledCommand_.timestamp += delta;
      offset_ = next;
    }
    targetOffset_ = next;
    clockSynced_ = true;
    return;
  }
  if (nodeMacEmpty(p.target))
    return; // Commands are logically unicast by target MAC; discovery/clock are
            // broadcast.
  if (lastCommand_ && int32_t(p.sequence - lastCommand_) <= 0) {
    reply(p, ip,
          p.sequence == lastCommand_ ? lastResult_ : NodeError::STALE_SEQUENCE,
          now);
    return;
  }
  lastCommand_ = p.sequence;
  lastResult_ = apply(p, now);
  reply(p, ip, lastResult_, now);
}
void NodeManager::discover(uint32_t now) {
  if (config_.role != ControllerRole::MASTER)
    return;
  announce(NodeCommand::MASTER_HELLO, broadcast_, now);
  announce(NodeCommand::DISCOVER, broadcast_, now);
  announce(NodeCommand::TIME_SYNC, broadcast_, now);
  scanAt_ = now;
  log(now, self_.id, "Network discovery requested");
}
void NodeManager::syncTime(uint32_t now) {
  if (config_.role != ControllerRole::MASTER)
    return;
  announce(NodeCommand::TIME_SYNC, broadcast_, now);
  syncAt_ = now;
  log(now, self_.id, "Time sync sent");
}
NodeError NodeManager::command(const uint8_t *target, NodeCommand type,
                               uint8_t scene, uint8_t brightness, uint8_t loop,
                               uint32_t now) {
  if (config_.role != ControllerRole::MASTER || loop > 2 || scene > 64 ||
      uint8_t(type) < 5 || uint8_t(type) > 13 || type == NodeCommand::PONG ||
      type == NodeCommand::TIME_SYNC)
    return NodeError::UNSUPPORTED;
  if (emergency_ && type != NodeCommand::CLEAR_EMERGENCY &&
      type != NodeCommand::EMERGENCY_OFF &&
      type != NodeCommand::IDENTIFY_NODE && type != NodeCommand::PING)
    return NodeError::EMERGENCY;
  NodePacket p = packet(type, now, target);
  p.scene = scene;
  p.brightness = brightness;
  p.loop = loop;
  p.timestamp = clock(now) + 500;
  if (nodeMacEqual(target, mac_))
    return apply(p, now);
  auto *n = find(target);
  if (!n || !n->online || !n->compatible ||
      n->info.role != ControllerRole::SLAVE)
    return NodeError::UNSUPPORTED;
  if (n->pending && type != NodeCommand::EMERGENCY_OFF &&
      type != NodeCommand::CLEAR_EMERGENCY)
    return NodeError::BUSY;
  n->command = p;
  n->pending = true;
  n->retries = 0;
  n->sendAt = now;
  n->result = NodeError::OK;
  transport_->send(p, n->info.ip);
  log(now, n->info.id, "Command sent; awaiting ACK");
  return NodeError::OK;
}
unsigned NodeManager::commandAll(NodeCommand type, uint8_t scene,
                                 uint8_t brightness, uint8_t loop,
                                 uint32_t now) {
  unsigned count = 0;
  for (auto &n : nodes_)
    if (n.used && n.online && n.compatible &&
        n.info.role == ControllerRole::SLAVE)
      if (command(n.mac, type, scene, brightness, loop, now) == NodeError::OK)
        ++count;
  if (command(mac_, type, scene, brightness, loop, now) == NodeError::OK)
    ++count;
  return count;
}
void NodeManager::update(uint32_t now) {
  if (emergency_)
    runtime_->emergency(true);
  if (uint32_t(now - telemetryAt_) >= 500) {
    telemetryAt_ = now;
    runtime_->telemetry(self_);
    self_.uptime = now;
    self_.clockOffset = offset_;
    self_.failover = uint8_t(config_.failover);
    self_.flags =
        (self_.flags & ~(NODE_EMERGENCY | NODE_MASTER_LOST | NODE_IDENTIFY)) |
        (emergency_ ? NODE_EMERGENCY : 0) |
        (masterLost_ ? NODE_MASTER_LOST : 0) |
        (identifying(now) ? NODE_IDENTIFY : 0);
  }
  if (announcePending_ && int32_t(now - announceAt_) >= 0) {
    announcePending_ = false;
    announce(NodeCommand::NODE_ANNOUNCE, announceIp_, now);
  }
  if (config_.role == ControllerRole::MASTER) {
    if (uint32_t(now - helloAt_) >= 2000) {
      helloAt_ = now;
      announce(NodeCommand::MASTER_HELLO, broadcast_, now);
    }
    if (autoScan_ && uint32_t(now - scanAt_) >= 5000)
      discover(now);
    if (uint32_t(now - syncAt_) >= 5000)
      syncTime(now);
    for (auto &n : nodes_)
      if (n.used) {
        if (n.online &&
            uint32_t(now - (n.heartbeatSeen ? n.lastHeartbeat : n.lastSeen)) >=
                6000) {
          n.online = false;
          log(now, n.info.id, "Node offline (heartbeat timeout)");
        }
        if (n.pending && uint32_t(now - n.sendAt) >= 300) {
          if (n.retries >= 3) {
            n.pending = false;
            n.result = NodeError::TIMEOUT;
            log(now, n.info.id, nodeErrorText(n.result));
          } else {
            ++n.retries;
            n.sendAt = now;
            transport_->send(n.command, n.info.ip);
          }
        }
      }
  }
  if (config_.role == ControllerRole::SLAVE) {
    if (uint32_t(now - slewAt_) >= 100) {
      slewAt_ = now;
      int32_t d = int32_t(uint32_t(targetOffset_) - uint32_t(offset_));
      offset_ = int32_t(uint32_t(offset_) +
                        uint32_t(std::max(-2, std::min(2, int(d)))));
    }
    if (masterSeen_ && uint32_t(now - heartbeatAt_) >= 2000) {
      heartbeatAt_ = now;
      announce(NodeCommand::HEARTBEAT, masterIp_, now);
    }
    if (!masterLost_ && uint32_t(now - (masterSeen_ ? lastMaster_ : bootAt_)) >=
                            uint32_t(config_.masterTimeoutSec) * 1000) {
      masterLost_ = true;
      if (config_.failover != MasterFailover::CONTINUE_CURRENT_SCENE) {
        scheduled_ = remotePlaying_ = false;
        if (!emergency_)
          runtime_->failover(config_.failover, now);
      }
      log(now, self_.id, "MASTER LOST: configured failover applied");
    }
  }
  if (scheduled_ && int32_t(clock(now) - scheduledCommand_.timestamp) >= 0) {
    scheduled_ = false;
    auto error = runtime_->run(
        scheduledCommand_.scene, now, clock(now) - scheduledCommand_.timestamp,
        scheduledCommand_.brightness, scheduledCommand_.loop);
    if (error == NodeError::OK) {
      remotePlaying_ = true;
      startClock_ = scheduledCommand_.timestamp;
      lastElapsed_ = clock(now) - startClock_;
      log(now, self_.id, "Synchronized scene started");
    } else {
      if (config_.role == ControllerRole::SLAVE)
        reply(scheduledCommand_, masterIp_, error, now);
      log(now, self_.id, nodeErrorText(error));
    }
  }
  if (remotePlaying_) {
    uint32_t elapsed = clock(now) - startClock_;
    if (int32_t(elapsed - lastElapsed_) >= 0)
      lastElapsed_ = elapsed;
    runtime_->elapsed(lastElapsed_);
  }
}
