#include "lan_controller.h"
#include "artnet_protocol.h"
#include <SPI.h>
#include <esp_system.h>
#include <cstring>
#include "diagnostics_runtime.h"

namespace {
IPAddress address(const uint8_t ip[4]) { return IPAddress(ip[0], ip[1], ip[2], ip[3]); }
bool validConfig(const LanConfig &c) {
  if (c.sck != SHARED_SPI_SCK || c.miso != SHARED_SPI_MISO ||
      c.mosi != SHARED_SPI_MOSI || c.cs != W5500_CS || c.reset == SCENE_SD_CS) return false;
  // The two ports advertised in one PollReply must share Net/Sub-Net.
  if (!c.confirmed || c.universe > 32766 || (c.universe & 15) == 15 ||
      c.lossTimeoutMs < 1000 || !c.ip[0]) return false;
  const int pins[] = {c.sck, c.miso, c.mosi, c.cs, c.reset};
  for (unsigned i = 0; i < 5; ++i) {
    if (i == 4 && pins[i] == -1) continue;
    if (pins[i] < 0 || pins[i] == DMX_TX_PIN || pins[i] == DMX_ENABLE_PIN ||
        pins[i] == DMX2_TX_PIN || pins[i] == DMX2_ENABLE_PIN) return false;
    for (unsigned j = 0; j < i; ++j) if (pins[i] == pins[j]) return false;
  }
  return true;
}
}

bool LanController::begin(const LanConfig &config) {
  if (!validConfig(config)) {
    Serial.println("LAN disabled: konfirmasi board, pin SPI, dan IP di lan_config.h/main.cpp.");
    return false;
  }
  config_ = config;
  // Read hardware-derived MAC without starting WiFi. Use a local unicast address.
  if (esp_read_mac(mac_, ESP_MAC_WIFI_STA) != ESP_OK) {
    Serial.println("ERROR: tidak dapat membaca MAC chip.");
    return false;
  }
  mac_[0] = (mac_[0] | 0x02) & 0xfe;
  pinMode(config_.cs, OUTPUT);
  digitalWrite(config_.cs, HIGH);
  if (config_.reset >= 0) {
    pinMode(config_.reset, OUTPUT);
    digitalWrite(config_.reset, LOW);
    delay(2);
    digitalWrite(config_.reset, HIGH);
    delay(150);
  }
  SPI.begin(config_.sck, config_.miso, config_.mosi, config_.cs);
  Ethernet.init(config_.cs);
  // Static addressing only; no DHCP request or lease maintenance.
  Ethernet.begin(mac_, address(config_.ip), address(config_.gateway),
                 address(config_.gateway), address(config_.mask));
  if (Ethernet.hardwareStatus() != EthernetW5500) {
    Serial.println("ERROR: W5500 tidak terdeteksi. Periksa power, pin SPI, CS, RESET.");
    return false;
  }
  Ethernet.setRetransmissionTimeout(50);
  Ethernet.setRetransmissionCount(1);
  if (!udp_.begin(ArtNetProtocol::PORT)) {
    Serial.println("ERROR: gagal membuka UDP Art-Net 6454.");
    return false;
  }
  ready_ = true;
  linkUp_ = Ethernet.linkStatus() == LinkON;
  setEnabled(true);
  printStatus();
  return true;
}

bool LanController::setEnabled(bool enabled) {
  if (enabled && !ready_ && !wifiReady_) {
    Serial.println("ERROR: LAN belum siap; output tetap dalam mode lokal.");
    return false;
  }
  enabled_ = enabled;
  for (unsigned i = 0; i < 2; ++i) expireSource(i);
  // Entering network mode starts from OFF and waits for a new valid frame.
  if (enabled) dmx_.clear();
  return true;
}

void LanController::expireSource(uint8_t output) {
  auto &input = inputs_[output];
  const bool allowBlackout = !sceneSink_ || sceneSink_->blackoutOnExpiry(output);
  if (input.receiving && enabled_ && allowBlackout) dmx_.clear(output);
  input.receiving = false;
  input.source = IPAddress();
  input.sequence = 0;
}

void LanController::beginWifi() {
#ifdef ARTNET_HAS_WIFI
  updateWifi();
  // Preserve local/test modes when Ethernet has already initialized.
  if (!ready_ && wifiReady_) setEnabled(true);
#endif
}

#ifdef ARTNET_HAS_WIFI
void LanController::updateWifi() {
  const IPAddress ap = WiFi.softAPIP();
  const IPAddress sta = WiFi.status() == WL_CONNECTED ? WiFi.localIP() : IPAddress();
  for (unsigned i = 0; i < 2; ++i) {
    if (inputs_[i].receiving && ((inputs_[i].transport == 1 && ap != apIp_) ||
        (inputs_[i].transport == 2 && sta != staIp_))) expireSource(i);
  }
  if (ap != apIp_ || sta != staIp_) polls_[1].pending = false;
  apIp_ = ap; staIp_ = sta;
  if (!ap[0] && !sta[0]) {
    if (wifiReady_) wifiUdp_.stop();
    wifiReady_ = false;
  } else if (!wifiReady_) {
    // Wildcard listener accepts both unicast and broadcast on AP and STA.
    wifiReady_ = wifiUdp_.begin(ArtNetProtocol::PORT) != 0;
  }
}
#endif

template<class Socket>
void LanController::replyToPoll(Socket& socket, PollState& poll) {
  uint8_t reply[ArtNetProtocol::POLL_REPLY_SIZE], ip[4], mac[6];
  memcpy(ip, config_.ip, 4); memcpy(mac, mac_, 6);
#ifdef ARTNET_HAS_WIFI
  if (poll.transport) {
    const IPAddress local = poll.transport == 1 ? apIp_ : staIp_;
    for (unsigned i = 0; i < 4; ++i) ip[i] = local[i];
    if (poll.transport == 1) WiFi.softAPmacAddress(mac); else WiFi.macAddress(mac);
  }
#endif
  ArtNetProtocol::makePollReply(reply, ip, mac, config_.universe, poll.transport == 2, true);
  if (poll.transport != 2) reply[212] = 0;
  if (socket.beginPacket(poll.target, ArtNetProtocol::PORT)) {
    socket.write(reply, sizeof(reply)); socket.endPacket();
  }
  poll.pending = false;
}

void LanController::update() {
  uint32_t now = millis();
#ifdef ARTNET_HAS_WIFI
  if (now - wifiCheckAt_ >= 500) { wifiCheckAt_ = now; updateWifi(); }
#endif
  if (ready_ && now - lastLinkCheck_ >= 500) {
    lastLinkCheck_ = now;
    bool up = Ethernet.linkStatus() == LinkON;
    if (up != linkUp_) {
      linkUp_ = up;
      Serial.println(up ? "LAN link UP" : "LAN link DOWN; sumber Wi-Fi tetap aktif.");
      if (!up) {
        for (unsigned i = 0; i < 2; ++i) if (inputs_[i].transport == 0) expireSource(i);
        polls_[0].pending = false;
      }
    }
  }
  for (unsigned i = 0; i < 2; ++i) {
    if (inputs_[i].receiving && now - inputs_[i].lastData >= config_.lossTimeoutMs) expireSource(i);
  }
  if (ready_ && linkUp_) receive(udp_, false);
#ifdef ARTNET_HAS_WIFI
  if (wifiReady_) receive(wifiUdp_, true);
#endif
}

template<class Socket>
void LanController::receive(Socket& socket, bool wireless) {
  auto& poll = polls_[wireless ? 1 : 0];
  if (poll.pending && static_cast<int32_t>(millis() - poll.replyAt) >= 0) replyToPoll(socket, poll);
  // Bounded processing keeps local commands responsive under network traffic.
  for (unsigned n = 0; n < 8; ++n) {
    int length = socket.parsePacket();
    if (!length) break;
    IPAddress remote = socket.remoteIP();
    uint8_t bytes[ArtNetProtocol::MAX_DMX_PACKET];
    if (length > static_cast<int>(sizeof(bytes))) { socket.flush(); ++ignored_; continue; }
    int read = socket.read(bytes, length);
    socket.flush();
    if (read != length) { ++ignored_; continue; }
    uint8_t transport = 0;
#ifdef ARTNET_HAS_WIFI
    if (wireless) {
      const bool fromAp = remote[0] == apIp_[0] && remote[1] == apIp_[1] && remote[2] == apIp_[2];
      transport = fromAp ? 1 : 2;
      if (!(fromAp ? apIp_[0] : staIp_[0])) { ++ignored_; continue; }
    }
#endif
    auto packet = ArtNetProtocol::parse(bytes, read);
    if (packet.kind == ArtNetProtocol::Kind::Poll) {
      // Targeted ArtPoll: honour the requested inclusive Port-Address range.
      if (bytes[12] & 0x20) {
        if (read < 18) { ++ignored_; continue; }
        uint16_t top = (static_cast<uint16_t>(bytes[14]) << 8) | bytes[15];
        uint16_t bottom = (static_cast<uint16_t>(bytes[16]) << 8) | bytes[17];
        if (config_.universe + 1 < bottom || config_.universe > top) continue;
      }
      if (!poll.pending) {
        poll.target = remote;
        poll.transport = transport;
        poll.replyAt = millis() + (esp_random() % 901);
        poll.pending = true;
      }
      continue;
    }
    if (packet.kind == ArtNetProtocol::Kind::Dmx) ++diagnostics.data.artnetPacketsTotal;
    if (packet.kind != ArtNetProtocol::Kind::Dmx || !enabled_ ||
        packet.universe < config_.universe ||
        packet.universe > config_.universe + 1) {
      if(packet.kind == ArtNetProtocol::Kind::Dmx) {
        ++diagnostics.data.artnetPacketsDropped;
        if(diagnostics.data.artnetPacketsDropped==1)diagnostics.event(millis(),DiagnosticLevel::WARNING,"ART-NET","ArtDmx rejected by existing receiver policy");
      }
      ++ignored_; continue;
    }
    uint8_t output = packet.universe - config_.universe;
    auto &input = inputs_[output];
    // One active sender. No HTP/LTP merging. Release after the loss timeout.
    if (input.receiving && (remote != input.source || transport != input.transport)) {
      ++diagnostics.data.artnetPacketsDropped;
      if(diagnostics.data.artnetPacketsDropped==1)diagnostics.event(millis(),DiagnosticLevel::WARNING,"ART-NET","ArtDmx sender/transport rejected");
      ++ignored_; continue;
    }
    if (input.receiving && packet.sequence && input.sequence) {
      uint8_t delta = packet.sequence - input.sequence;
      if (delta == 0 || delta > 127) {
        ++diagnostics.data.artnetPacketsDropped;
        if(diagnostics.data.artnetPacketsDropped==1)diagnostics.event(millis(),DiagnosticLevel::WARNING,"ART-NET","ArtDmx duplicate/stale sequence rejected");
        ++ignored_; continue;
      }
    }
    uint8_t frame[DMX_PACKET_SIZE] = {};
    memcpy(frame + 1, packet.channels, packet.length);
    if (!sceneSink_ || sceneSink_->acceptArtNet(output,frame,millis())) {
      dmx_.replaceFrame(frame, output);
      ++input.applied;
      input.lastApplied = millis();
    }
    input.source = remote;
    input.transport = transport;
    input.sequence = packet.sequence;
    input.lastData = millis();
    input.receiving = true;
    ++input.accepted;
    if(output)++diagnostics.data.artnetPacketsUniverse1;else ++diagnostics.data.artnetPacketsUniverse0;
    diagnostics.data.lastArtnetPacketMs=input.lastData;
  }
}

void LanController::printStatus() {
  Serial.printf("LAN: %s | sumber DMX: %s\n", ready_ ? "ready" : "not configured / failed",
                enabled_ ? "Art-Net" : "local test");
  if (!ready_) return;
  Serial.print("Static IP: "); Serial.println(Ethernet.localIP());
  Serial.print("Mask     : "); Serial.println(Ethernet.subnetMask());
  Serial.print("Gateway  : "); Serial.println(Ethernet.gatewayIP());
  Serial.printf("Link: %s | UDP: 6454 | Net %u Sub-Net %u Universe %u (Port-Address %u)\n",
                linkUp_ ? "UP" : "DOWN", config_.universe >> 8,
                (config_.universe >> 4) & 15, config_.universe & 15, config_.universe);
  Serial.printf("Ignored/invalid: %lu | loss blackout per output: %lu ms\n",
                static_cast<unsigned long>(ignored_),
                static_cast<unsigned long>(config_.lossTimeoutMs));
  for (unsigned i = 0; i < 2; ++i) {
    Serial.printf("DMX%u Port-Address %u accepted: %lu\n", i + 1, config_.universe + i,
                  static_cast<unsigned long>(inputs_[i].accepted));
    if (inputs_[i].receiving) { Serial.print("Sender: "); Serial.println(inputs_[i].source); }
  }
}
