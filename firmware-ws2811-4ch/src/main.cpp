#include <Arduino.h>
#include <algorithm>
#include <Ethernet.h>
#include <EthernetUdp.h>
#include <SPI.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <driver/rmt.h>
#include <esp_system.h>
#include <new>

#include "artnet_protocol.h"
#include "pcb_pinout.h"
#include "dashboard_page.h"
#include "web_access.h"
#include "web_request.h"
#include "web_transport.h"

namespace {
constexpr gpio_num_t DATA_PINS[] = {GPIO_NUM_4, GPIO_NUM_5, GPIO_NUM_6, GPIO_NUM_7};
constexpr size_t OUTPUTS = sizeof(DATA_PINS) / sizeof(DATA_PINS[0]);
constexpr size_t PIXELS = 170;
constexpr uint16_t FIRST_UNIVERSE = 0;
constexpr uint32_t LOSS_TIMEOUT_MS = 3000;
constexpr uint32_t REFRESH_MS = 25;
const IPAddress LAN_IP(192, 168, 88, 160);
const IPAddress LAN_GATEWAY(192, 168, 88, 88);
const IPAddress AP_IP(192, 168, 99, 160);
const IPAddress MASK(255, 255, 255, 0);
constexpr char AP_NAME[] = "NODES88160";
constexpr uint32_t TEST_MS = 5000;
// Maps the logical RGB slots to the order required by the strip.
constexpr uint8_t WIRE_ORDER[] = {0, 1, 2};

struct Output {
  uint8_t rgb[PIXELS * 3] = {};
  uint32_t lastPacket = 0;
  uint32_t accepted = 0;
  uint32_t sent = 0;
  uint32_t txErrors = 0;
  bool receiving = false;
  bool dirty = true;
  bool testing = false;
  uint32_t testStarted = 0;
  size_t testPixels = 0;
  uint8_t testRgb[3] = {};
};

Output outputs[OUTPUTS];
rmt_item32_t waveform[PIXELS * 24 + 1];
uint8_t udpBuffer[ArtNetProtocol::MAX_DMX_PACKET];
EthernetUDP lanUdp;
WiFiUDP apUdp;
uint8_t lanMac[6];
uint8_t apMac[6];
bool lanReady = false;
bool apReady = false;
bool pixelsReady = false;

bool sendPixels(size_t index) {
  auto &output = outputs[index];
  size_t pulse = 0;
  // 20 MHz RMT clock. WS2811 800 kbit/s, 1.25 us per bit.
  for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
    for (uint8_t component : WIRE_ORDER) {
      uint8_t value = output.rgb[pixel * 3 + component];
      if (output.testing) value = pixel < output.testPixels ? output.testRgb[component] : 0;
      for (uint8_t mask = 0x80; mask; mask >>= 1) {
        const uint16_t high = (value & mask) ? 12 : 5;
        auto &item = waveform[pulse++];
        item.level0 = 1;
        item.duration0 = high;
        item.level1 = 0;
        item.duration1 = 25 - high;
      }
    }
  }
  // Hold low for 300 us to latch the frame.
  waveform[pulse].val = 0;
  waveform[pulse].duration0 = 3000;
  waveform[pulse++].duration1 = 3000;
  const bool sent = rmt_write_items(static_cast<rmt_channel_t>(index), waveform, pulse, true) == ESP_OK;
  if (sent) ++output.sent;
  else ++output.txErrors;
  return sent;
}

bool beginPixels() {
  for (gpio_num_t pin : DATA_PINS) {
    pinMode(pin, OUTPUT);
    digitalWrite(pin, LOW);
  }
  size_t installed = 0;
  for (; installed < OUTPUTS; ++installed) {
    const auto channel = static_cast<rmt_channel_t>(installed);
    rmt_config_t config = RMT_DEFAULT_CONFIG_TX(DATA_PINS[installed], channel);
    config.clk_div = 4;
    config.mem_block_num = 1;
    if (rmt_config(&config) != ESP_OK ||
        rmt_driver_install(channel, 0, ESP_INTR_FLAG_IRAM) != ESP_OK) {
      break;
    }
  }
  if (installed == OUTPUTS) return true;
  while (installed) rmt_driver_uninstall(static_cast<rmt_channel_t>(--installed));
  return false;
}

bool beginLan() {
  if (esp_read_mac(lanMac, ESP_MAC_WIFI_STA) != ESP_OK) return false;
  lanMac[0] = (lanMac[0] | 0x02) & 0xfe;
  pinMode(PcbPins::LAN_CS, OUTPUT);
  digitalWrite(PcbPins::LAN_CS, HIGH);
  pinMode(PcbPins::SD_CS, OUTPUT);
  digitalWrite(PcbPins::SD_CS, HIGH);
  pinMode(PcbPins::LAN_RESET, OUTPUT);
  digitalWrite(PcbPins::LAN_RESET, LOW);
  delay(2);
  digitalWrite(PcbPins::LAN_RESET, HIGH);
  delay(150);
  SPI.begin(PcbPins::LAN_SCK, PcbPins::LAN_MISO, PcbPins::LAN_MOSI, PcbPins::LAN_CS);
  Ethernet.init(PcbPins::LAN_CS);
  Ethernet.begin(lanMac, LAN_IP, LAN_GATEWAY, LAN_GATEWAY, MASK);
  Ethernet.setRetransmissionTimeout(50);
  Ethernet.setRetransmissionCount(1);
  return Ethernet.hardwareStatus() == EthernetW5500 && lanUdp.begin(ArtNetProtocol::PORT);
}

template <typename Udp>
void receiveArtNet(Udp &udp, const IPAddress &address, const uint8_t (&mac)[6]) {
  // Bound UDP work so sustained traffic still leaves time for LED refreshes.
  for (unsigned count = 0; count < 12; ++count) {
    const int size = udp.parsePacket();
    if (size <= 0) return;
    if (size > static_cast<int>(sizeof(udpBuffer))) {
      while (udp.available() > 0) {
        if (udp.read(udpBuffer, sizeof(udpBuffer)) <= 0) break;
      }
      continue;
    }
    if (udp.read(udpBuffer, size) != size) continue;
    const auto packet = ArtNetProtocol::parse(udpBuffer, size);
    if (packet.kind == ArtNetProtocol::Kind::Poll) {
      uint8_t ip[4] = {address[0], address[1], address[2], address[3]};
      uint8_t reply[ArtNetProtocol::POLL_REPLY_SIZE];
      ArtNetProtocol::makePollReply(reply, ip, mac, FIRST_UNIVERSE, false, true);
      if (udp.beginPacket(udp.remoteIP(), ArtNetProtocol::PORT)) {
        udp.write(reply, sizeof(reply));
        udp.endPacket();
      }
    } else if (packet.kind == ArtNetProtocol::Kind::Dmx &&
               packet.universe >= FIRST_UNIVERSE && packet.universe < FIRST_UNIVERSE + OUTPUTS) {
      auto &output = outputs[packet.universe - FIRST_UNIVERSE];
      // Apply complete RGB triplets and black out pixels outside this packet.
      const size_t bytes = min(sizeof(output.rgb), static_cast<size_t>(packet.length / 3 * 3));
      const bool changed = memcmp(output.rgb, packet.channels, bytes) != 0 ||
          std::any_of(output.rgb + bytes, output.rgb + sizeof(output.rgb),
                      [](uint8_t value) { return value != 0; });
      if (changed) {
        memcpy(output.rgb, packet.channels, bytes);
        memset(output.rgb + bytes, 0, sizeof(output.rgb) - bytes);
        if (!output.testing) output.dirty = true;
      }
      output.lastPacket = millis();
      output.receiving = true;
      ++output.accepted;
    }
  }
}

void printStatus() {
  Serial.printf("Uptime: %lu ms | reset reason: %d\n",
                static_cast<unsigned long>(millis()), static_cast<int>(esp_reset_reason()));
  Serial.printf("LAN: %s | %s\n", lanReady && Ethernet.linkStatus() == LinkON ? "UP" : "DOWN",
                LAN_IP.toString().c_str());
  Serial.printf("Hotspot: %s | %s\n", apReady ? AP_NAME : "gagal", AP_IP.toString().c_str());
  for (size_t i = 0; i < OUTPUTS; ++i) {
    const auto &output = outputs[i];
    Serial.printf("GPIO %d | Universe %u | ArtDmx: %lu | WS2811 TX: %lu | TX errors: %lu | %s\n",
                  DATA_PINS[i], unsigned(FIRST_UNIVERSE + i),
                  static_cast<unsigned long>(output.accepted), static_cast<unsigned long>(output.sent),
                  static_cast<unsigned long>(output.txErrors), output.receiving ? "receiving" : "idle");
  }
}

// Ethernet 2.0.2 uses begin() while the ESP32 Server base takes a port.
class ControllerEthernetServer : public EthernetServer {
 public:
  using EthernetServer::EthernetServer;
  void begin(uint16_t = 0) override { EthernetServer::begin(); }
};

class Dashboard {
 public:
  void begin() {
    if (lanReady) lanServer_.begin();
    if (apReady) apServer_.begin();
    makeToken(token_);
    Serial.println("Dashboard HTTP: port 80");
  }

  void update(bool link) {
    if (!active_) {
      if (link && !preferWifi_) client_.ethernet = lanServer_.accept();
      if (!client_ && apReady) {
        client_.wifi = apServer_.available();
        client_.wireless = bool(client_.wifi);
      }
      if (!client_ && link && preferWifi_) client_.ethernet = lanServer_.accept();
      if (!client_) return;
      preferWifi_ = !client_.wireless;
      client_.setConnectionTimeout(5);
      new (&request_) WebRequest();
      active_ = true;
      started_ = millis();
    }
    if (millis() - started_ >= 2500) {
      close();
      return;
    }
    if (response_) {
      sendChunk();
      return;
    }
    for (unsigned i = 0; i < 256 && client_.available() > 0; ++i) {
      const auto result = request_.feed(static_cast<char>(client_.read()));
      if (result == WebRequest::Ready) {
        dispatch(link);
        return;
      }
      if (result != WebRequest::More) {
        reply("400 Bad Request", "Permintaan tidak valid.");
        return;
      }
    }
    if (!client_.connected()) close();
  }

 private:
  ControllerEthernetServer lanServer_{80};
  WiFiServer apServer_{80};
  ControllerHttpClient client_;
  WebRequest request_;
  WebForm form_;
  WebAccess::Sessions sessions_;
  bool preferWifi_ = true;
  bool active_ = false;
  uint32_t started_ = 0;
  unsigned loginFailures_ = 0;
  uint32_t blockedAt_ = 0;
  char token_[33] = {};
  char cookie_[112] = {};
  char status_[850] = {};
  char header_[540] = {};
  const char *response_ = nullptr;
  size_t headerSize_ = 0, responseSize_ = 0, sent_ = 0;

  static void makeToken(char (&token)[33]) {
    for (unsigned i = 0; i < 4; ++i)
      snprintf(token + i * 8, 9, "%08lx", static_cast<unsigned long>(esp_random()));
  }

  void close() {
    client_.stop();
    client_ = ControllerHttpClient{};
    active_ = false;
    cookie_[0] = 0;
    response_ = nullptr;
  }

  void reply(const char *code, const char *body,
             const char *type = "text/plain; charset=utf-8") {
    response_ = body;
    responseSize_ = strlen(body);
    sent_ = 0;
    headerSize_ = snprintf(header_, sizeof(header_),
        "HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %u\r\n"
        "Connection: close\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\n"
        "Content-Security-Policy: default-src 'self'; script-src 'self' 'unsafe-inline'; "
        "style-src 'self' 'unsafe-inline'; frame-ancestors 'none'; base-uri 'none'; form-action 'self'\r\n%s\r\n",
        code, type, static_cast<unsigned>(responseSize_), cookie_);
  }

  void sendChunk() {
    if (sent_ >= headerSize_ + responseSize_) {
      close();
      return;
    }
    const bool header = sent_ < headerSize_;
    const size_t offset = header ? sent_ : sent_ - headerSize_;
    const size_t size = min(size_t(512), (header ? headerSize_ : responseSize_) - offset);
    if (client_.availableForWrite() < static_cast<int>(size)) return;
    sent_ += client_.write(reinterpret_cast<const uint8_t *>((header ? header_ : response_) + offset), size);
  }

  void login() {
    const auto now = millis();
    if (loginFailures_ >= 5) {
      if (now - blockedAt_ < 30000) {
        reply("429 Too Many Requests", "Tunggu 30 detik sebelum mencoba lagi.");
        return;
      }
      loginFailures_ = 0;
    }
    const char *password = form_.get("password");
    if (form_.count() != 1 || !password || strcmp(password, WebAccess::password)) {
      if (++loginFailures_ == 5) blockedAt_ = now;
      reply("401 Unauthorized", "Password salah.");
      return;
    }
    loginFailures_ = 0;
    char session[33];
    makeToken(session);
    sessions_.add(session, now);
    snprintf(cookie_, sizeof(cookie_), "Set-Cookie: SelvaSID=%s; Path=/; HttpOnly; SameSite=Strict\r\n", session);
    reply("200 OK", "{}", "application/json");
  }

  void sendStatus(bool link) {
    size_t used = snprintf(status_, sizeof(status_),
        "{\"ready\":%s,\"link\":%s,\"lanIp\":\"%s\",\"apSsid\":\"%s\","
        "\"apIp\":\"%s\",\"token\":\"%s\",\"outputs\":[",
        jsonBool(pixelsReady), jsonBool(link), LAN_IP.toString().c_str(),
        apReady ? AP_NAME : "Tidak aktif", AP_IP.toString().c_str(), token_);
    for (size_t i = 0; i < OUTPUTS; ++i) {
      const auto &output = outputs[i];
      used += snprintf(status_ + used, sizeof(status_) - used,
          "%s{\"gpio\":%d,\"universe\":%u,\"packets\":%lu,\"testing\":%s,\"receiving\":%s}",
          i ? "," : "", DATA_PINS[i], unsigned(FIRST_UNIVERSE + i),
          static_cast<unsigned long>(output.accepted), jsonBool(output.testing), jsonBool(output.receiving));
    }
    snprintf(status_ + used, sizeof(status_) - used, "]}");
    reply("200 OK", status_, "application/json");
  }

  static const char *jsonBool(bool value) { return value ? "true" : "false"; }

  void dispatch(bool link) {
    const String host = (client_.wireless ? AP_IP : LAN_IP).toString();
    if (host != request_.host && (host + ":80") != request_.host) {
      reply("403 Forbidden", "Alamat controller tidak sesuai.");
      return;
    }
    if (request_.post && ((String("http://") + request_.host) != request_.origin ||
                          !form_.parse(request_.body))) {
      reply("403 Forbidden", "Permintaan harus berasal dari dashboard controller.");
      return;
    }
    const String path = request_.path;
    if (!request_.post && (path == "/" || path == "/login")) {
      reply("200 OK", DASHBOARD_PAGE, "text/html; charset=utf-8");
      return;
    }
    if (request_.post && path == "/api/login") {
      login();
      return;
    }
    if (sessions_.find(request_.cookie, millis()) < 0) {
      reply("401 Unauthorized", "Login diperlukan.");
      return;
    }
    if (!request_.post && path == "/api/status") {
      sendStatus(link);
      return;
    }
    if (!request_.post || (path != "/api/test" && path != "/api/stop")) {
      reply("404 Not Found", "Halaman tidak ditemukan.");
      return;
    }
    if (strcmp(request_.token, token_)) {
      reply("403 Forbidden", "Muat ulang halaman.");
      return;
    }
    const bool testing = path == "/api/test";
    uint32_t index, rgb = 0, count = 0;
    if (!pixelsReady || !WebForm::number(form_.get("output"), 1, OUTPUTS, index) ||
        form_.count() != (testing ? 3 : 1) ||
        (testing && (!WebForm::number(form_.get("rgb"), 0, 0xffffff, rgb) ||
                     !WebForm::number(form_.get("pixels"), 1, PIXELS, count)))) {
      reply("400 Bad Request", "Output, warna, atau jumlah piksel tidak valid.");
      return;
    }
    auto &output = outputs[index - 1];
    output.testing = testing;
    output.testStarted = millis();
    output.testPixels = count;
    output.testRgb[0] = rgb >> 16;
    output.testRgb[1] = rgb >> 8;
    output.testRgb[2] = rgb;
    output.dirty = true;
    reply("200 OK", "{}", "application/json");
  }
};

Dashboard dashboard;
}  // namespace

void setup() {
  Serial.begin(115200);
  pixelsReady = beginPixels();
  if (!pixelsReady) {
    Serial.println("ERROR: gagal menyiapkan empat output RMT.");
  } else {
    for (size_t i = 0; i < OUTPUTS; ++i) outputs[i].dirty = !sendPixels(i);
  }
  lanReady = beginLan();
  WiFi.persistent(false);
  WiFi.mode(WIFI_AP);
  apReady = WiFi.softAPConfig(AP_IP, AP_IP, MASK) &&
            WiFi.softAP(AP_NAME, WebAccess::password) && apUdp.begin(ArtNetProtocol::PORT);
  if (apReady) WiFi.softAPmacAddress(apMac);
  dashboard.begin();
  printStatus();
}

void loop() {
  const bool link = lanReady && Ethernet.linkStatus() == LinkON;
  if (pixelsReady && link) receiveArtNet(lanUdp, LAN_IP, lanMac);
  if (pixelsReady && apReady) receiveArtNet(apUdp, AP_IP, apMac);
  const uint32_t now = millis();
  static uint32_t lastRefresh = 0;
  if (pixelsReady && now - lastRefresh >= REFRESH_MS) {
    lastRefresh = now;
    for (size_t i = 0; i < OUTPUTS; ++i) {
      auto &output = outputs[i];
      if (output.receiving && now - output.lastPacket >= LOSS_TIMEOUT_MS) {
        const bool lit = std::any_of(output.rgb, output.rgb + sizeof(output.rgb),
                                     [](uint8_t value) { return value != 0; });
        memset(output.rgb, 0, sizeof(output.rgb));
        output.receiving = false;
        if (lit && !output.testing) output.dirty = true;
      }
      if (output.testing && now - output.testStarted >= TEST_MS) {
        output.testing = false;
        output.dirty = true;
      }
      if (output.dirty) output.dirty = !sendPixels(i);
    }
  }
  dashboard.update(link);
  while (Serial.available()) {
    if (Serial.read() == 'i') printStatus();
  }
  delay(1);
}
