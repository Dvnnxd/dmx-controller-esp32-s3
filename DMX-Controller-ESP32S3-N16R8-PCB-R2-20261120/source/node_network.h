#pragma once
#include "lan_controller.h"
#include "node_manager.h"
#include "sm18522ph_addressing.h"
#include "test_modes.h"
class NodeNetwork : public NodeTransport {
public:
  bool begin(const LanConfig &);
  void update(NodeManager &, uint32_t);
  bool send(const NodePacket &, const uint8_t ip[4]) override;
  bool ready() const { return ready_; }

private:
  EthernetUDP udp_;
  bool ready_ = false;
  LanConfig config_;
  uint8_t bytes_[sizeof(NodePacket)]{};
};
class ControllerNodeRuntime : public NodeRuntime {
public:
  ControllerNodeRuntime(SceneEngine &s, LanController &l, DmxController &d,
                        TestModes &t, Sm18522phAddressing &a)
      : scene_(s), lan_(l), dmx_(d), tests_(t), address_(a) {}
  void telemetry(NodeInfo &) override;
  NodeError canRun(uint8_t) override;
  NodeError run(uint8_t, uint32_t, uint32_t, uint8_t, uint8_t) override;
  bool busy() const override;
  void stop(uint32_t) override;
  void brightness(uint8_t) override;
  void elapsed(uint32_t) override;
  void emergency(bool) override;
  void failover(MasterFailover, uint32_t) override;

private:
  SceneEngine &scene_;
  LanController &lan_;
  DmxController &dmx_;
  TestModes &tests_;
  Sm18522phAddressing &address_;
};
