#include "diagnostics_runtime.h"
#include "lan_controller.h"
#include "scene_engine.h"
#include "node_manager.h"
#include <Preferences.h>
#include <esp_system.h>
#include <esp_heap_caps.h>
#include <cstdio>
#include <cstring>

ControllerDiagnostics diagnostics;
namespace {
struct Persisted { uint32_t version=1,bootCount=0,resetReason=0; BurnInSession session; };
const char* resetName(esp_reset_reason_t r) {
  switch(r) {
    case ESP_RST_POWERON:return "Power On";
    case ESP_RST_SW:return "Software Restart";
    case ESP_RST_INT_WDT:case ESP_RST_TASK_WDT:case ESP_RST_WDT:return "Watchdog";
    case ESP_RST_BROWNOUT:return "Brownout";
    case ESP_RST_PANIC:return "Panic";
    default:return "Unknown";
  }
}
}
bool ControllerDiagnostics::saveSession() {
  Preferences p;if(!p.begin("dmxdiag",false))return false;
  Persisted value;value.bootCount=data.bootCount;value.resetReason=esp_reset_reason();value.session=session;
  bool okay=p.putBytes("state",&value,sizeof(value))==sizeof(value);p.end();return okay;
}
void ControllerDiagnostics::begin(uint32_t now) {
  Preferences p;Persisted value;bool loaded=false;
  if(p.begin("dmxdiag",true)) {loaded=p.getBytesLength("state")==sizeof(value) && p.getBytes("state",&value,sizeof(value))==sizeof(value) && value.version==1;p.end();}
  data.bootCount=loaded?value.bootCount+1:1;
  std::snprintf(data.resetReason,sizeof(data.resetReason),"%s",resetName(esp_reset_reason()));
  data.freeHeap=ESP.getFreeHeap();data.minFreeHeap=ESP.getMinFreeHeap();
  data.largestFreeBlock=heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
  data.flashUsed=ESP.getSketchSize();data.flashTotal=ESP.getFlashChipSize();
  if(loaded && value.session.running)interrupted(value.session,now);
  else if(loaded && value.session.valid)session=value.session;
  event(now,DiagnosticLevel::INFO,"SYSTEM",data.resetReason);
  const auto reason=esp_reset_reason();
  if(reason==ESP_RST_PANIC || reason==ESP_RST_BROWNOUT || reason==ESP_RST_INT_WDT || reason==ESP_RST_TASK_WDT || reason==ESP_RST_WDT)
    event(now,DiagnosticLevel::WARNING,"SYSTEM","Abnormal reset reason; inspect previous run");
  if(!saveSession())event(now,DiagnosticLevel::WARNING,"NVS","Boot/session persistence unavailable");
}
void ControllerDiagnostics::dmxFrame(unsigned output,bool okay,uint32_t now) {
  if(output>1)return;
  if(okay) {tx_[output].frames.fetch_add(1,std::memory_order_relaxed);tx_[output].last.store(now,std::memory_order_relaxed);}
  else tx_[output].errors.fetch_add(1,std::memory_order_relaxed);
}
bool ControllerDiagnostics::startSession(uint32_t now,uint32_t hours) {
  // Serial can issue reset and start in the same poll; capture a fresh baseline.
  data.freeHeap=ESP.getFreeHeap();data.minFreeHeap=ESP.getMinFreeHeap();
  data.largestFreeBlock=heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
  auto previous=session;
  if(!start(now,hours))return false;
  if(saveSession())return true;
  session=previous;event(now,DiagnosticLevel::ERROR,"NVS","Cannot persist burn-in start; start rejected");return false;
}
bool ControllerDiagnostics::stopSession(uint32_t now) {
  if(!session.running)return false;
  stop(now);bool okay=saveSession();
  if(!okay)event(now,DiagnosticLevel::ERROR,"NVS","Session stopped; persistence failed");return okay;
}
bool ControllerDiagnostics::clearCounters(uint32_t now) {
  if(!resetCounters(now))return false;
  for(unsigned o=0;o<2;++o) {txBaseFrames_[o]=tx_[o].frames.load(std::memory_order_relaxed);txBaseErrors_[o]=tx_[o].errors.load(std::memory_order_relaxed);lastTxErrors_[o]=0;ratePackets_[o]=0;}
  rateAt_=now;sampled_=false;
  bool okay=saveSession();if(!okay)event(now,DiagnosticLevel::ERROR,"NVS","Counters reset; persistence failed");return okay;
}
void ControllerDiagnostics::update(uint32_t now,const LanController& lan,const SceneEngine& scene,const NodeManager& nodes,bool dmxReady,bool safetyBusy,bool externalLocal) {
  // Housekeeping is bounded to 10 Hz. No JSON, storage reads or network probes here.
  if(sampled_ && uint32_t(now-sampledAt_)<100)return;
  sampled_=true;sampledAt_=now;
  data.freeHeap=ESP.getFreeHeap();data.minFreeHeap=ESP.getMinFreeHeap();data.largestFreeBlock=heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
  for(unsigned o=0;o<2;++o) {
    const uint32_t frames=tx_[o].frames.load(std::memory_order_relaxed)-txBaseFrames_[o],errors=tx_[o].errors.load(std::memory_order_relaxed)-txBaseErrors_[o],last=tx_[o].last.load(std::memory_order_relaxed);
    if(o) {data.dmx2FramesSent=frames;data.dmx2ErrorCount=errors;data.dmx2LastFrameMs=last;}
    else {data.dmx1FramesSent=frames;data.dmx1ErrorCount=errors;data.dmx1LastFrameMs=last;}
    if(errors!=lastTxErrors_[o])event(now,DiagnosticLevel::ERROR,o?"DMX2":"DMX1","DMX transport reported frame errors");
    lastTxErrors_[o]=errors;
    data.artnetLastPacketMs[o]=lan.lastPacket(o);
    bool active=lan.receiving(o);
    data.artnetReceiving[o]=active;
    if(active!=artnetWasActive_[o])event(now,DiagnosticLevel::INFO,o?"ART-NET U1":"ART-NET U0",active?"Art-Net receiving":"Art-Net idle / source expired");
    artnetWasActive_[o]=active;
  }
  data.artnetActive=lan.receiving(0)||lan.receiving(1);
  if(uint32_t(now-rateAt_)>=1000) {
    uint32_t packets[]={data.artnetPacketsUniverse0,data.artnetPacketsUniverse1};
    for(unsigned o=0;o<2;++o) {data.artnetPacketsPerSecond[o]=uint64_t(packets[o]-ratePackets_[o])*1000/(now-rateAt_);ratePackets_[o]=packets[o];}rateAt_=now;
  }
  data.lanConnected=lan.ready()&&lan.linkUp();data.wifiConnected=WiFi.status()==WL_CONNECTED;
  const bool up[]={data.lanConnected,data.wifiConnected},was[]={lanWasUp_,wifiWasUp_},ever[]={lanEverUp_,wifiEverUp_};
  for(unsigned i=0;i<2;++i)if(up[i]!=was[i]) {
    if(up[i]) {if(ever[i]) {++data.reconnectCount;event(now,DiagnosticLevel::WARNING,i?"WIFI":"LAN","Network recovered after disconnect");}else event(now,DiagnosticLevel::INFO,i?"WIFI":"LAN","Network connected");}
    else {std::snprintf(data.lastNetworkError,sizeof(data.lastNetworkError),"%s disconnected",i?"Wi-Fi STA":"LAN");event(now,DiagnosticLevel::WARNING,i?"WIFI":"LAN",data.lastNetworkError);}
  }
  lanWasUp_=up[0];wifiWasUp_=up[1];lanEverUp_|=up[0];wifiEverUp_|=up[1];
  IPAddress ip=data.lanConnected?Ethernet.localIP():data.wifiConnected?WiFi.localIP():WiFi.softAPIP();
  std::snprintf(data.currentIP,sizeof(data.currentIP),"%u.%u.%u.%u",ip[0],ip[1],ip[2],ip[3]);
  data.activeSceneId=scene.active()?scene.activeScene().id:0;data.activeSceneRuntimeMs=scene.active()?scene.runtime(now):0;
  data.sdAvailable=scene.storageReady()&&!std::strcmp(scene.storageBackend(),"microSD");data.littleFsFallbackActive=scene.storageReady()&&!data.sdAvailable;
  data.sceneStorageUsedBytes=scene.storageUsed();data.sceneFileCount=0;
  for(unsigned i=0;i<64;++i)if(scene.library()[i].layers)++data.sceneFileCount;
  data.controllerRole=uint32_t(nodes.config().role);data.masterOnline=nodes.masterSeen()&&!nodes.masterLost();data.failoverActive=nodes.masterLost();
  data.nodeCountOnline=data.nodeCountOffline=0;
  for(unsigned i=0;i<MAX_NODES;++i)if(nodes.nodes()[i].used) {if(nodes.nodes()[i].online)++data.nodeCountOnline;else ++data.nodeCountOffline;}
  bool wasRunning=session.running;
  tick(now,dmxReady,safetyBusy,scene.active()&&!scene.holding()&&!scene.emergency()&&!safetyBusy&&!externalLocal,lanEverUp_);
  if(wasRunning&&!session.running && !saveSession())event(now,DiagnosticLevel::ERROR,"NVS","Completed result persistence failed");
}
bool ControllerDiagnostics::serialCommand(const char* line,bool controlsBlocked) {
  if(!std::strcmp(line,"diag status")||!std::strcmp(line,"burnin status")) {
    Serial.printf("Diagnostics %s | uptime %lu ms | heap %lu | largest %lu | burn-in %s %lu/%lu ms | errors %lu\n",resultName(result()),(unsigned long)data.uptimeMs,(unsigned long)data.freeHeap,(unsigned long)data.largestFreeBlock,session.running?"ACTIVE":"STOPPED",(unsigned long)session.duration,(unsigned long)(session.plannedDurationHours*3600000UL),(unsigned long)data.errorCount);return true;
  }
  if(controlsBlocked && (!std::strcmp(line,"diag reset") || !std::strcmp(line,"burnin stop") || !std::strncmp(line,"burnin start",12))) {
    Serial.println("Wait for addressing to finish before diagnostics controls");return true;
  }
  if(!std::strcmp(line,"diag reset")) {Serial.println(clearCounters(millis())?"Diagnostic counters reset":"Reset rejected / persistence failed (stop burn-in first)");return true;}
  if(!std::strcmp(line,"burnin stop")) {Serial.println(stopSession(millis())?"Burn-in stopped":"No active burn-in / persistence failed");return true;}
  if(!std::strncmp(line,"burnin start",12)) {
    unsigned hours=0;char extra=0;bool okay=std::sscanf(line,"burnin start %u %c",&hours,&extra)==1 && startSession(millis(),hours);
    Serial.println(okay?"Burn-in started":"Use burnin start <1-168>; stop current session first");return true;
  }
  return false;
}
