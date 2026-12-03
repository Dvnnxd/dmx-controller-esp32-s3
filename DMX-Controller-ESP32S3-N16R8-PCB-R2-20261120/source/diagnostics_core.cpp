#include "diagnostics_core.h"
#include <cstdio>
#include <cstring>
#include <cstdarg>
#include <algorithm>

namespace {
void copy(char* out, size_t n, const char* s) { std::snprintf(out,n,"%s",s?s:""); }
class Json {
  char* p_; size_t cap_, n_=0; bool ok_=true;
public:
  Json(char* p,size_t cap):p_(p),cap_(cap) { if(cap) *p=0; }
  void add(const char* fmt,...) {
    if(!ok_ || n_>=cap_) {ok_=false;return;}
    va_list args;va_start(args,fmt);int n=vsnprintf(p_+n_,cap_-n_,fmt,args);va_end(args);
    if(n<0 || size_t(n)>=cap_-n_) {ok_=false;return;} n_+=n;
  }
  void quote(const char* s) {
    add("\"");for(;*s;++s) {unsigned char c=*s;if(c=='"'||c=='\\')add("\\%c",c);else if(c<32)add("\\u%04x",c);else add("%c",c);}add("\"");
  }
  void number(const char* key,uint64_t value) {add(",\"%s\":%llu",key,(unsigned long long)value);}
  void boolean(const char* key,bool value) {add(",\"%s\":%s",key,value?"true":"false");}
  void string(const char* key,const char* value) {add(",\"%s\":",key);quote(value);}
  size_t size() {if(!ok_) {if(cap_) *p_=0;return 0;}return n_;}
};
}
const char* DiagnosticsCore::resultName(DiagnosticResult r) {return r==DiagnosticResult::FAIL?"FAIL":r==DiagnosticResult::WARNING?"WARNING":"PASS";}
void DiagnosticsCore::event(uint32_t now, DiagnosticLevel level,const char* module,const char* message) {
  auto& e=events_[eventHead_];e.timestamp=now;e.level=level;copy(e.module,sizeof(e.module),module);copy(e.message,sizeof(e.message),message);
  eventHead_=(eventHead_+1)%EVENT_ENTRIES;eventCount_=std::min(eventCount_+1,EVENT_ENTRIES);
  if(level==DiagnosticLevel::WARNING) {++data.warningCount;copy(data.lastWarning,sizeof(data.lastWarning),message);}
  if(level==DiagnosticLevel::ERROR) {++data.errorCount;data.lastErrorTime=now;copy(data.lastError,sizeof(data.lastError),message);}
  if(level!=DiagnosticLevel::INFO)health_=std::max(health_,DiagnosticResult::WARNING);
  if(session.running && level!=DiagnosticLevel::INFO && session.result==DiagnosticResult::PASS) session.result=DiagnosticResult::WARNING;
}
void DiagnosticsCore::issue(uint32_t now,bool fail,const char* module,const char* message) {
  event(now,fail?DiagnosticLevel::ERROR:DiagnosticLevel::WARNING,module,message);
  health_=fail?DiagnosticResult::FAIL:std::max(health_,DiagnosticResult::WARNING);
  if(session.running) session.result=std::max(session.result,health_);
}
bool DiagnosticsCore::start(uint32_t now,uint32_t hours) {
  if(session.running || hours<1 || hours>168)return false;
  session=BurnInSession{};session.running=session.valid=true;session.startTime=now;session.plannedDurationHours=hours;
  session.initialFreeHeap=session.currentFreeHeap=session.minimumFreeHeapDuringTest=data.freeHeap;
  session.initialLargestBlock=session.minimumLargestBlockDuringTest=data.largestFreeBlock;
  session.errorCountAtStart=session.currentErrorCount=data.errorCount;
  health_=DiagnosticResult::PASS;heapWarn_=heapCritical_=blockWarn_=dropWarn_=false;
  dmxStalled_[0]=dmxStalled_[1]=sceneStalled_=false;checked_=false;
  dmxExpected_=sceneExpected_=networkWatching_=false;
  networkFailed_=false;sdBaseline_=data.sdErrorCount;droppedBaseline_=data.artnetPacketsDropped;
  sampleHead_=sampleCount_=0;sampledAt_=now-rules.sampleIntervalMs;
  event(now,DiagnosticLevel::INFO,"BURN-IN","Session started; observation only");return true;
}
void DiagnosticsCore::stop(uint32_t now,bool completed) {
  if(!session.running)return;
  session.duration=now-session.startTime;session.running=false;session.completed=completed;
  session.currentFreeHeap=data.freeHeap;session.currentErrorCount=data.errorCount;
  event(now,DiagnosticLevel::INFO,"BURN-IN",completed?"Target duration completed":"Session stopped manually");
}
void DiagnosticsCore::interrupted(const BurnInSession& previous,uint32_t now) {
  session=previous;session.valid=true;session.running=false;session.completed=false;
  session.resetDetected=true;session.durationKnown=false;session.result=DiagnosticResult::FAIL;
  event(now,DiagnosticLevel::ERROR,"SYSTEM","Reset interrupted burn-in; elapsed unavailable");
}
bool DiagnosticsCore::resetCounters(uint32_t now) {
  if(session.running)return false;
  const auto old=data; data=RuntimeDiagnostics{};
  data.bootCount=old.bootCount;copy(data.resetReason,sizeof(data.resetReason),old.resetReason);
  data.freeHeap=old.freeHeap;data.minFreeHeap=old.minFreeHeap;data.largestFreeBlock=old.largestFreeBlock;
  data.flashUsed=old.flashUsed;data.flashTotal=old.flashTotal;
  data.dmx1LastFrameMs=old.dmx1LastFrameMs;data.dmx2LastFrameMs=old.dmx2LastFrameMs;
  data.sceneLastRenderMs=old.sceneLastRenderMs;
  eventHead_=eventCount_=sampleHead_=sampleCount_=0;session=BurnInSession{};
  health_=DiagnosticResult::PASS;checked_=false;heapWarn_=heapCritical_=blockWarn_=dropWarn_=false;
  dmxStalled_[0]=dmxStalled_[1]=sceneStalled_=false;
  dmxExpected_=sceneExpected_=networkWatching_=false;
  networkFailed_=false;sdBaseline_=droppedBaseline_=0;
  event(now,DiagnosticLevel::INFO,"SYSTEM","Diagnostic counters reset");return true;
}
void DiagnosticsCore::rendered(uint32_t now) {++data.sceneFramesRendered;data.sceneLastRenderMs=now;}
void DiagnosticsCore::nodeEvent(uint32_t now,const char* message) {
  copy(data.lastNodeEvent,sizeof(data.lastNodeEvent),message);
  if(std::strstr(message,"MASTER LOST")) {++data.masterLostCount;++data.heartbeatMissCount;event(now,DiagnosticLevel::WARNING,"NODE",message);}
  else if(std::strstr(message,"Master restored")) {++data.masterRestoreCount;event(now,DiagnosticLevel::INFO,"NODE",message);}
  else if(std::strstr(message,"heartbeat timeout")) {++data.heartbeatMissCount;event(now,DiagnosticLevel::WARNING,"NODE",message);}
  else event(now,DiagnosticLevel::INFO,"NODE",message);
}
void DiagnosticsCore::storage(bool sd,bool write,bool ok,bool expected,const char* message,uint32_t now) {
  if(sd) {if(write)++data.sdWriteCount;else ++data.sdReadCount;}
  if(ok || !expected)return;
  ++data.sceneStorageErrors;if(sd)++data.sdErrorCount;
  if(write)++data.storageWriteErrors;else ++data.storageReadErrors;
  copy(data.lastSdError,sizeof(data.lastSdError),message);
  event(now,DiagnosticLevel::ERROR,sd?"SD":"STORAGE",message);
  if(sd && uint32_t(data.sdErrorCount-sdBaseline_)==rules.sdErrorThreshold)issue(now,true,"SD","Repeated SD errors exceed threshold");
}
void DiagnosticsCore::tick(uint32_t now,bool dmxExpected,bool suspended,bool sceneExpected,bool lanExpected) {
  data.uptimeMs=now;
  if(!data.heapLowWatermark || data.freeHeap<data.heapLowWatermark)data.heapLowWatermark=data.freeHeap;
  if(session.running) {
    session.duration=now-session.startTime;session.currentFreeHeap=data.freeHeap;session.currentErrorCount=data.errorCount;
    session.minimumFreeHeapDuringTest=std::min(session.minimumFreeHeapDuringTest,data.freeHeap);
    session.minimumLargestBlockDuringTest=std::min(session.minimumLargestBlockDuringTest,data.largestFreeBlock);
  }
  if(!sampleCount_ || uint32_t(now-sampledAt_)>=rules.sampleIntervalMs) {
    sampledAt_=now;samples_[sampleHead_]={now,data.freeHeap,data.minFreeHeap,data.largestFreeBlock};
    sampleHead_=(sampleHead_+1)%MEMORY_SAMPLES;sampleCount_=std::min(sampleCount_+1,MEMORY_SAMPLES);
  }
  if(!checked_ || uint32_t(now-checkedAt_)>=100) {
    checked_=true;checkedAt_=now;
    bool critical=data.freeHeap<rules.heapCritical, warning=data.freeHeap<rules.heapWarning;
    bool block=data.largestFreeBlock<rules.largestBlockWarning;
    if(critical && !heapCritical_)issue(now,true,"MEMORY","Free heap below critical threshold");
    else if(warning && !heapWarn_)issue(now,false,"MEMORY","Free heap below warning threshold");
    if(block && !blockWarn_)issue(now,false,"MEMORY","Largest free block below warning threshold");
    heapCritical_=critical;heapWarn_=warning;blockWarn_=block;
    if(data.artnetPacketsDropped!=droppedBaseline_) {
      issue(now,false,"ART-NET","Additional ArtDmx packets rejected");
      droppedBaseline_=data.artnetPacketsDropped;
    }
    if(session.running && !dropWarn_ &&
       (uint64_t(data.freeHeap)*100<uint64_t(session.initialFreeHeap)*(100-rules.memoryDropPercent) ||
        uint64_t(data.largestFreeBlock)*100<uint64_t(session.initialLargestBlock)*(100-rules.memoryDropPercent))) {
      dropWarn_=true;issue(now,false,"MEMORY","Memory decreased significantly since start");
    }
    bool expect=dmxExpected && !suspended;
    if(expect && !dmxExpected_)dmxWatchAt_=now;
    dmxExpected_=expect;
    const uint32_t last[]={data.dmx1LastFrameMs,data.dmx2LastFrameMs};
    for(unsigned o=0;o<2;++o) {
      bool stalled=expect && uint32_t(now-dmxWatchAt_)>rules.dmxTimeoutMs && uint32_t(now-last[o])>rules.dmxTimeoutMs;
      if(stalled && !dmxStalled_[o]) {++data.dmxStalls[o];issue(now,true,o?"DMX2":"DMX1","No successful DMX frame within timeout");}
      dmxStalled_[o]=stalled;
    }
    if(sceneExpected && !sceneExpected_)sceneWatchAt_=now;
    sceneExpected_=sceneExpected;
    bool stalled=sceneExpected && uint32_t(now-sceneWatchAt_)>rules.sceneTimeoutMs && uint32_t(now-data.sceneLastRenderMs)>rules.sceneTimeoutMs;
    if(stalled && !sceneStalled_) {++data.sceneStalls;issue(now,true,"SCENE","Active scene renderer stalled");}
    sceneStalled_=stalled;
    if(lanExpected && !data.lanConnected) {
      if(!networkWatching_) {networkDownAt_=now;networkWatching_=true;networkFailed_=false;}
      else if(uint32_t(now-networkDownAt_)>rules.networkTimeoutMs && !networkFailed_) {
        networkFailed_=true;issue(now,true,"LAN","LAN did not recover within timeout");
      }
    } else {networkWatching_=false;networkFailed_=false;}
  }
  if(session.running && session.duration>=session.plannedDurationHours*3600000UL)stop(now,true);
}
size_t DiagnosticsCore::serialize(char* output,size_t capacity,bool history) const {
  Json j(output,capacity);j.add("{\"format\":\"DMXDiagnosticsV1\",\"firmware\":\"2.1.0-node-v1+diagnostics\",\"result\":");j.quote(resultName(result()));j.add(",\"metrics\":{\"schema\":1");
#define NUM(x) j.number(#x,data.x)
#define BOOL(x) j.boolean(#x,data.x)
#define STR(x) j.string(#x,data.x)
  NUM(uptimeMs);NUM(bootCount);STR(resetReason);NUM(freeHeap);NUM(minFreeHeap);NUM(largestFreeBlock);NUM(heapLowWatermark);NUM(flashUsed);NUM(flashTotal);
  BOOL(lanConnected);BOOL(wifiConnected);STR(currentIP);NUM(reconnectCount);STR(lastNetworkError);
  NUM(artnetPacketsTotal);NUM(artnetPacketsUniverse0);NUM(artnetPacketsUniverse1);NUM(artnetPacketsDropped);NUM(lastArtnetPacketMs);BOOL(artnetActive);
  NUM(dmx1FramesSent);NUM(dmx2FramesSent);NUM(dmx1LastFrameMs);NUM(dmx2LastFrameMs);NUM(dmx1ErrorCount);NUM(dmx2ErrorCount);
  NUM(sceneFramesRendered);NUM(activeSceneId);NUM(activeSceneRuntimeMs);NUM(sceneStartCount);NUM(sceneStopCount);NUM(sceneLoadErrors);NUM(sceneStorageErrors);NUM(sceneLastRenderMs);NUM(sceneStalls);
  BOOL(sdAvailable);BOOL(littleFsFallbackActive);NUM(sdReadCount);NUM(sdWriteCount);NUM(sdErrorCount);STR(lastSdError);NUM(storageReadErrors);NUM(storageWriteErrors);NUM(sceneFileCount);NUM(sceneStorageUsedBytes);
  NUM(controllerRole);NUM(heartbeatTxCount);NUM(heartbeatRxCount);NUM(heartbeatMissCount);NUM(masterLostCount);NUM(masterRestoreCount);NUM(nodeCountOnline);NUM(nodeCountOffline);NUM(lastMasterHeartbeatMs);BOOL(masterOnline);BOOL(failoverActive);STR(lastNodeEvent);
  NUM(warningCount);NUM(errorCount);STR(lastWarning);STR(lastError);NUM(lastErrorTime);
#undef NUM
#undef BOOL
#undef STR
  j.add(",\"dmxStalls\":[%lu,%lu],\"artnetLastPacketMs\":[%lu,%lu],\"artnetPacketsPerSecond\":[%lu,%lu],\"artnetReceiving\":[%s,%s]}",(unsigned long)data.dmxStalls[0],(unsigned long)data.dmxStalls[1],(unsigned long)data.artnetLastPacketMs[0],(unsigned long)data.artnetLastPacketMs[1],(unsigned long)data.artnetPacketsPerSecond[0],(unsigned long)data.artnetPacketsPerSecond[1],data.artnetReceiving[0]?"true":"false",data.artnetReceiving[1]?"true":"false");
  j.add(",\"session\":{\"schema\":1");
#define NUM(x) j.number(#x,session.x)
#define BOOL(x) j.boolean(#x,session.x)
  BOOL(running);BOOL(valid);BOOL(completed);BOOL(resetDetected);BOOL(durationKnown);NUM(startTime);NUM(duration);NUM(plannedDurationHours);NUM(initialFreeHeap);NUM(currentFreeHeap);NUM(minimumFreeHeapDuringTest);NUM(initialLargestBlock);NUM(minimumLargestBlockDuringTest);NUM(errorCountAtStart);NUM(currentErrorCount);
#undef NUM
#undef BOOL
  j.string("result",resultName(session.result));j.add("},\"rules\":{\"schema\":1");
#define NUM(x) j.number(#x,rules.x)
  NUM(heapWarning);NUM(heapCritical);NUM(largestBlockWarning);NUM(memoryDropPercent);NUM(dmxTimeoutMs);NUM(sceneTimeoutMs);NUM(networkTimeoutMs);NUM(sdErrorThreshold);NUM(sampleIntervalMs);
#undef NUM
  j.add("},\"history\":[");
  if(history)for(unsigned i=0;i<sampleCount_;++i) {const auto& s=sample(i);j.add("%s[%lu,%lu,%lu,%lu]",i?",":"",(unsigned long)s.timestamp,(unsigned long)s.freeHeap,(unsigned long)s.minFreeHeap,(unsigned long)s.largestFreeBlock);}
  j.add("],\"events\":[");
  if(history)for(unsigned i=0;i<eventCount_;++i) {const auto& e=log(i);j.add("%s{\"timestamp\":%lu,\"level\":",i?",":"",(unsigned long)e.timestamp);j.quote(e.level==DiagnosticLevel::ERROR?"ERROR":e.level==DiagnosticLevel::WARNING?"WARNING":"INFO");j.string("module",e.module);j.string("message",e.message);j.add("}");}
  j.add("]}");return j.size();
}
