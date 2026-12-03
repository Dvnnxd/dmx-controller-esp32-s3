#pragma once
#include <cstdint>
#include <cstddef>

enum class DiagnosticResult : uint8_t { PASS, WARNING, FAIL };
enum class DiagnosticLevel : uint8_t { INFO, WARNING, ERROR };
struct DiagnosticRules {
  uint32_t heapWarning = 80*1024, heapCritical = 50*1024,
           largestBlockWarning = 24*1024, memoryDropPercent = 20,
           dmxTimeoutMs = 500, sceneTimeoutMs = 1000,
           networkTimeoutMs = 30000, sdErrorThreshold = 3,
           sampleIntervalMs = 60000;
};
struct RuntimeDiagnostics {
  uint32_t uptimeMs=0, bootCount=0, freeHeap=0, minFreeHeap=0,
    largestFreeBlock=0, heapLowWatermark=0, flashUsed=0, flashTotal=0;
  char resetReason[24]{}, currentIP[16]{}, lastNetworkError[64]{};
  bool lanConnected=false, wifiConnected=false, artnetActive=false;
  bool artnetReceiving[2]{};
  uint32_t reconnectCount=0, artnetPacketsTotal=0, artnetPacketsUniverse0=0,
    artnetPacketsUniverse1=0, artnetPacketsDropped=0, lastArtnetPacketMs=0,
    artnetLastPacketMs[2]{}, artnetPacketsPerSecond[2]{};
  uint32_t dmx1FramesSent=0, dmx2FramesSent=0, dmx1LastFrameMs=0,
    dmx2LastFrameMs=0, dmx1ErrorCount=0, dmx2ErrorCount=0, dmxStalls[2]{};
  uint32_t sceneFramesRendered=0, activeSceneId=0, activeSceneRuntimeMs=0,
    sceneStartCount=0, sceneStopCount=0, sceneLoadErrors=0,
    sceneStorageErrors=0, sceneLastRenderMs=0, sceneStalls=0;
  bool sdAvailable=false, littleFsFallbackActive=false;
  uint32_t sdReadCount=0, sdWriteCount=0, sdErrorCount=0,
    storageReadErrors=0, storageWriteErrors=0, sceneFileCount=0;
  char lastSdError[64]{};
  uint64_t sceneStorageUsedBytes=0;
  uint32_t controllerRole=0, heartbeatTxCount=0, heartbeatRxCount=0,
    heartbeatMissCount=0, masterLostCount=0, masterRestoreCount=0,
    nodeCountOnline=0, nodeCountOffline=0, lastMasterHeartbeatMs=0;
  bool masterOnline=false, failoverActive=false;
  char lastNodeEvent[64]{};
  uint32_t warningCount=0, errorCount=0, lastErrorTime=0;
  char lastWarning[64]{}, lastError[64]{};
};
struct BurnInSession {
  bool running=false, valid=false, completed=false, resetDetected=false,
       durationKnown=true;
  uint32_t startTime=0, duration=0, plannedDurationHours=24,
    initialFreeHeap=0, currentFreeHeap=0, minimumFreeHeapDuringTest=0,
    initialLargestBlock=0, minimumLargestBlockDuringTest=0,
    errorCountAtStart=0, currentErrorCount=0;
  DiagnosticResult result=DiagnosticResult::PASS;
};
struct MemorySample { uint32_t timestamp, freeHeap, minFreeHeap, largestFreeBlock; };
struct DiagnosticEvent {
  uint32_t timestamp=0;
  DiagnosticLevel level=DiagnosticLevel::INFO;
  char module[12]{}, message[64]{};
};
class DiagnosticsCore {
public:
  RuntimeDiagnostics data;
  DiagnosticRules rules;
  BurnInSession session;
  static constexpr unsigned MEMORY_SAMPLES=60, EVENT_ENTRIES=50;
  void event(uint32_t, DiagnosticLevel, const char*, const char*);
  bool start(uint32_t now, uint32_t hours);
  void stop(uint32_t now, bool completed=false);
  bool resetCounters(uint32_t now); // blocked during an active session
  void interrupted(const BurnInSession&, uint32_t now);
  void tick(uint32_t now, bool dmxExpected, bool dmxSuspended,
            bool sceneExpected, bool lanExpected);
  void rendered(uint32_t now);
  void heartbeatSent(bool okay) { if(okay)++data.heartbeatTxCount; }
  void heartbeatReceived() { ++data.heartbeatRxCount; }
  void masterHello(uint32_t now) { data.lastMasterHeartbeatMs=now; }
  void nodeEvent(uint32_t now,const char* message);
  void storage(bool sd, bool write, bool ok, bool expected, const char* message, uint32_t now);
  unsigned sampleCount() const { return sampleCount_; }
  unsigned eventCount() const { return eventCount_; }
  const MemorySample& sample(unsigned i) const { return samples_[(sampleHead_+MEMORY_SAMPLES-sampleCount_+i)%MEMORY_SAMPLES]; }
  const DiagnosticEvent& log(unsigned i) const { return events_[(eventHead_+EVENT_ENTRIES-eventCount_+i)%EVENT_ENTRIES]; }
  DiagnosticResult result() const { return session.valid ? session.result : health_; }
  static const char* resultName(DiagnosticResult);
  // Bounded fixed-buffer JSON, returns 0 on overflow. No partial JSON is served.
  size_t serialize(char* output, size_t capacity, bool history) const;
private:
  MemorySample samples_[MEMORY_SAMPLES]{};
  DiagnosticEvent events_[EVENT_ENTRIES]{};
  unsigned sampleHead_=0, sampleCount_=0, eventHead_=0, eventCount_=0;
  uint32_t sampledAt_=0, checkedAt_=0, networkDownAt_=0,
    dmxWatchAt_=0, sceneWatchAt_=0, sdBaseline_=0, droppedBaseline_=0;
  bool checked_=false, dmxExpected_=false, sceneExpected_=false,
    networkWatching_=false, networkFailed_=false, dmxStalled_[2]{}, sceneStalled_=false,
    heapWarn_=false, heapCritical_=false, blockWarn_=false, dropWarn_=false;
  DiagnosticResult health_=DiagnosticResult::PASS;
  void issue(uint32_t, bool fail, const char*, const char*);
};
