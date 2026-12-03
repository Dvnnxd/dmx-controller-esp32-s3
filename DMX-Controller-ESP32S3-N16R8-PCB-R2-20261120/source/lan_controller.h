#pragma once

#include <Ethernet.h>
#include <EthernetUdp.h>
#if defined(ARDUINO_ARCH_ESP32) || defined(ARTNET_WIFI_HOST_TEST)
#include <WiFi.h>
#include <WiFiUdp.h>
#define ARTNET_HAS_WIFI 1
#endif
#include "dmx_controller.h"
#include "lan_config.h"
#include "scene_engine.h"

class LanController {
 public:
  explicit LanController(DmxController &dmx) : dmx_(dmx) {}
  void attachSceneSink(SceneFrameSink& sink){sceneSink_=&sink;}
  bool begin(const LanConfig &config);
  void update();
  void beginWifi();
  bool wifiReady() const { return wifiReady_; }
  const char* inputTransport(uint8_t output) const { return output >= 2 || !inputs_[output].receiving ? "None" : inputs_[output].transport == 0 ? "LAN" : inputs_[output].transport == 1 ? "Wi-Fi AP" : "Wi-Fi STA"; }
  bool setEnabled(bool enabled);
  void printStatus();
  bool ready() const { return ready_; }
  bool enabled() const { return enabled_; }
  bool linkUp() const { return linkUp_; }
  uint32_t lastPacket(uint8_t output) const { return output < 2 ? inputs_[output].lastData : 0; }
  bool receiving(uint8_t output) const { return output < 2 && inputs_[output].receiving; }
  uint16_t activeChannels(uint8_t output) { uint16_t count=0; for(uint16_t ch=1;ch<=512;++ch) if(dmx_.getChannel(ch,output)) ++count; return count; }
  uint32_t accepted(uint8_t output) const { return output < 2 ? inputs_[output].accepted : 0; }
  // Buffer replacement telemetry; UART transmission and lamp response are separate.
  uint32_t applied(uint8_t output) const { return output < 2 ? inputs_[output].applied : 0; }
  uint32_t lastApplied(uint8_t output) const { return output < 2 ? inputs_[output].lastApplied : 0; }
  uint16_t portAddress(uint8_t output) const { return output < 2 ? config_.universe + output : 0; }

 private:
  SceneFrameSink* sceneSink_=nullptr;
  DmxController &dmx_;
  LanConfig config_;
  EthernetUDP udp_;
  uint8_t mac_[6] = {};
  bool ready_ = false;
  bool enabled_ = false;
  bool linkUp_ = false;
  struct PollState { bool pending = false; IPAddress target; uint32_t replyAt = 0; uint8_t transport = 0; } polls_[2];
  bool wifiReady_ = false;
#ifdef ARTNET_HAS_WIFI
  WiFiUDP wifiUdp_;
  IPAddress apIp_, staIp_;
  uint32_t wifiCheckAt_ = 0;
  void updateWifi();
#endif
  struct InputState {
    bool receiving = false;
    IPAddress source;
    uint8_t sequence = 0;
    uint8_t transport = 0;
    uint32_t lastData = 0;
    uint32_t accepted = 0, applied = 0, lastApplied = 0;
  } inputs_[2];
  uint32_t lastLinkCheck_ = 0;
  uint32_t ignored_ = 0;
  void expireSource(uint8_t output);
  template<class Socket> void receive(Socket& socket, bool wireless);
  template<class Socket> void replyToPoll(Socket& socket, PollState& poll);
};
