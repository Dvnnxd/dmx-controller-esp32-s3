#pragma once
#include "diagnostics_core.h"
#include <atomic>
class LanController;
class SceneEngine;
class NodeManager;
class ControllerDiagnostics : public DiagnosticsCore {
public:
  void begin(uint32_t now);
  void update(uint32_t now, const LanController&, const SceneEngine&, const NodeManager&, bool dmxReady, bool safetyBusy, bool externalLocal);
  void dmxFrame(unsigned output, bool ok, uint32_t now); // TX task: atomics only
  bool startSession(uint32_t now,uint32_t hours);
  bool stopSession(uint32_t now);
  bool clearCounters(uint32_t now);
  bool serialCommand(const char* line, bool controlsBlocked=false);
private:
  struct Tx { std::atomic<uint32_t> frames{0},errors{0},last{0}; } tx_[2];
  uint32_t txBaseFrames_[2]{},txBaseErrors_[2]{}, sampledAt_=0, rateAt_=0,
    ratePackets_[2]{}, lastTxErrors_[2]{};
  bool sampled_=false, lanWasUp_=false, wifiWasUp_=false,
       lanEverUp_=false, wifiEverUp_=false, artnetWasActive_[2]{};
  bool saveSession();
};
extern ControllerDiagnostics diagnostics;
