#include "web_controller.h"
#include "diagnostics_runtime.h"
#include "web_ui.h"
#include "web_login.h"
#include "web_logo.h"
#include <esp_system.h>
#include <cstdio>
#include <cstring>
#include <new>

namespace {
void ipText(const uint8_t *ip, char *out) {
  snprintf(out, 16, "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
}
void escapeJson(const char *s, char *out, size_t capacity) {
  size_t n = 0;
  for (; *s && n + 2 < capacity; ++s) {
    if (*s == '"' || *s == '\\') out[n++] = '\\';
    if (static_cast<unsigned char>(*s) >= 32) out[n++] = *s;
  }
  out[n] = 0;
}
bool sameNetwork(const LanConfig &a, const LanConfig &b) {
  return !memcmp(a.ip, b.ip, 4) && !memcmp(a.mask, b.mask, 4) &&
         !memcmp(a.gateway, b.gateway, 4) && a.lossTimeoutMs == b.lossTimeoutMs;
}
bool samePlan(const Sm18522phConfig &a, const Sm18522phConfig &b) {
  return a.fixtureCount == b.fixtureCount && a.segmentsPerFixture == b.segmentsPerFixture &&
         a.startAddress == b.startAddress && a.channelsPerIC == b.channelsPerIC && a.output == b.output && a.sameLayout(b);
}
const char *jsonBool(bool value) { return value ? "true" : "false"; }
}

void WebController::rotateToken() {
  // Random boot token, additionally rotated on every accepted write request.
  // A stale/replayed request cannot write again after the first job finishes.
  for (unsigned i = 0; i < 4; ++i) snprintf(token_ + i * 8, 9, "%08lx", (unsigned long)esp_random());
}

void WebController::begin(const LanConfig &active, bool saved) {
  active_ = saved_ = active;
  networkSaved_ = saved;
  rotateToken();
  WebAccess::ssid(active_.ip, wifiName_, sizeof(wifiName_));
  WebAccess::apAddress(active_.ip, wifiApIp_, sizeof(wifiApIp_));
  if (wifiStore_) wifiStore_->load(wifiSaved_);
  wifiActive_ = wifiSaved_;
#if defined(ARDUINO_ARCH_ESP32)
  WiFi.persistent(false);
  WiFi.mode(WIFI_AP_STA);
  WiFi.setAutoReconnect(true);
  const IPAddress ap(192,168,99,WebAccess::apHost(active_.ip)), mask(255,255,255,0);
  wifiReady_ = WiFi.softAPConfig(ap, ap, mask) && WiFi.softAP(wifiName_, WebAccess::password, 1, false, 4);
  wifiServer_.begin(); wifiServerReady_ = true;
  if (wifiReady_) { Serial.printf("Wi-Fi AP: %s | Browser: http://%s\n", wifiName_, wifiApIp_); }
  else Serial.println("ERROR: Wi-Fi AP unavailable; use LAN browser.");
  if (wifiActive_.enabled) {
    WiFi.begin(wifiActive_.ssid, wifiActive_.password);
    staRetryAt_ = millis();
    Serial.println("Wi-Fi STA: connecting to configured router (DHCP).");
  }
#endif
  if (lan_.ready()) server_.begin();
  started_ = lan_.ready() || wifiServerReady_;
  Serial.print("Browser controller: http://"); Serial.println(Ethernet.localIP());
  Serial.println("Address write: browser only; Serial write and boot write disabled.");
}

bool WebController::networkPending() const { return !sameNetwork(active_, saved_); }

void WebController::wifiUpdate() {
#if defined(ARDUINO_ARCH_ESP32)
  if (!wifiActive_.enabled || staConflict_) return;
  const uint32_t now = millis();
  if (now - staCheckAt_ < 500) return;
  staCheckAt_ = now;
  const bool connected = WiFi.status() == WL_CONNECTED;
  if (connected) {
    const IPAddress ip = WiFi.localIP(), mask = WiFi.subnetMask(), ap = WiFi.softAPIP();
    if (!ip[0] || !mask[0]) return; // DHCP has not supplied a usable address yet.
    bool overlaps = true, duplicate = true;
    for (unsigned i = 0; i < 4; ++i) {
      overlaps = overlaps && ((ip[i] & mask[i]) == (ap[i] & mask[i]));
      duplicate = duplicate && ip[i] == active_.ip[i];
    }
    if (overlaps || duplicate) {
      staConflict_ = true; staConnected_ = false; staIp_[0] = 0;
      WiFi.setAutoReconnect(false); WiFi.disconnect(false, false);
      Serial.println("Wi-Fi STA address conflict: AP subnet overlap or duplicate W5500 IP. AP retained.");
      return;
    }
    snprintf(staIp_, sizeof(staIp_), "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
    staRssi_ = WiFi.RSSI();
    if (!staConnected_) Serial.printf("Wi-Fi STA connected | Browser: http://%s\n", staIp_);
    staConnected_ = true; staRetryAt_ = now;
  } else {
    staConnected_ = false; staIp_[0] = 0; staRssi_ = 0;
    if (now - staRetryAt_ >= 15000) { staRetryAt_ = now; WiFi.reconnect(); }
  }
#endif
}

void WebController::wifiStatus() {
  const bool pending = wifiActive_.enabled != wifiSaved_.enabled || strcmp(wifiActive_.ssid, wifiSaved_.ssid) || strcmp(wifiActive_.password, wifiSaved_.password);
  char savedAp[16]; WebAccess::apAddress(saved_.ip, savedAp, sizeof(savedAp));
  jsonResponse_ = "{\"mode\":\"AP+STA\",\"apReady\":" + std::string(jsonBool(wifiReady_)) +
    ",\"apSsid\":" + jsonQuote(wifiName_) + ",\"apIp\":" + jsonQuote(wifiApIp_) + ",\"savedApIp\":" + jsonQuote(savedAp) +
    ",\"enabled\":" + jsonBool(wifiSaved_.enabled) + ",\"ssid\":" + jsonQuote(wifiSaved_.ssid) +
    ",\"passwordSet\":" + jsonBool(wifiSaved_.password[0] != 0) + ",\"pending\":" + jsonBool(pending) +
    ",\"connected\":" + jsonBool(staConnected_) + ",\"conflict\":" + jsonBool(staConflict_) +
    ",\"activeSsid\":" + jsonQuote(wifiActive_.ssid) + ",\"staIp\":" + jsonQuote(staIp_) +
    ",\"rssi\":" + std::to_string(staRssi_) + "}";
  respond(200, "application/json; charset=utf-8", jsonResponse_.c_str());
}

bool WebController::wifiDispatch(const WebForm &form) {
  if (strcmp(request_.path, "/api/wifi")) return false;
  if (!wifiStore_) { message(503, "Wi-Fi storage unavailable."); return true; }
  const char *ssid = form.get("ssid"), *password = form.get("password"), *mode = form.get("passwordMode");
  uint32_t enabled;
  if (form.count() != 4 || !WebForm::number(form.get("enabled"), 0, 1, enabled) || !ssid || strlen(ssid) > 32 || !password || strlen(password) > 64 || !mode) {
    message(400, "Pengaturan Wi-Fi tidak valid."); return true;
  }
  WifiSettings candidate = wifiSaved_;
  candidate.enabled = enabled;
  if (!strcmp(mode, "replace")) { memset(candidate.password, 0, sizeof(candidate.password)); strcpy(candidate.password, password); }
  else if (!strcmp(mode, "open")) memset(candidate.password, 0, sizeof(candidate.password));
  else if (strcmp(mode, "keep") || *password || strcmp(ssid, wifiSaved_.ssid)) {
    message(400, "Untuk SSID baru, pilih password baru atau jaringan terbuka."); return true;
  }
  if (!strcmp(mode, "replace") && !*password) { message(400, "Isi password router, atau pilih jaringan terbuka."); return true; }
  memset(candidate.ssid, 0, sizeof(candidate.ssid)); strcpy(candidate.ssid, ssid);
  if (!validWifiSettings(candidate)) { message(400, "SSID wajib diisi saat STA aktif. Password 8-63 karakter atau 64 digit hex."); return true; }
  if (!wifiStore_->save(candidate)) { message(503, "Wi-Fi gagal disimpan; konfigurasi sebelumnya tetap aktif."); return true; }
  wifiSaved_ = candidate;
  message(200, "Wi-Fi router tersimpan. Restart controller untuk menerapkan AP + STA."); return true;
}

bool WebController::authenticated() const { return sessions_.find(request_.cookie, millis()) >= 0; }

bool WebController::accessDispatch() {
  if (!request_.post && !strcmp(request_.path, "/logo.png")) {
    respond(200, "image/png", reinterpret_cast<const char *>(WEB_LOGO), sizeof(WEB_LOGO)); return true;
  }
  if (request_.post && !strcmp(request_.path, "/api/login")) {
    const uint32_t now = millis();
    if (loginBlocked_ && now - loginBlockedAt_ < 30000) {
      message(429, "Terlalu banyak percobaan. Tunggu 30 detik."); return true;
    }
    if (loginBlocked_) { loginBlocked_ = false; failedLogins_ = 0; }
    if (!form_.parse(request_.body) || form_.count() != 1 || !form_.get("password")) {
      message(400, "Masukkan password."); return true;
    }
    if (strcmp(form_.get("password"), WebAccess::password)) {
      if (++failedLogins_ >= 5) { loginBlocked_ = true; loginBlockedAt_ = now; }
      message(401, "Password salah."); return true;
    }
    failedLogins_ = 0;
    char session[33];
    for (unsigned i = 0; i < 4; ++i) snprintf(session + i * 8, 9, "%08lx", (unsigned long)esp_random());
    sessions_.add(session, now);
    snprintf(responseCookie_, sizeof(responseCookie_), "Set-Cookie: SelvaSID=%s; Path=/; HttpOnly; SameSite=Strict; Max-Age=28800\r\n", session);
    respond(200, "application/json", "{\"ok\":true}"); return true;
  }
  if (!authenticated()) {
    if (!request_.post && (!strcmp(request_.path, "/") || !strcmp(request_.path, "/login")))
      respond(200, "text/html; charset=utf-8", WEB_LOGIN);
    else message(401, "Silakan login untuk mengakses controller.");
    return true;
  }
  if (!request_.post && !strcmp(request_.path, "/login")) {
    respond(200, "text/html; charset=utf-8", WEB_LOGIN); return true;
  }
  if (request_.post && !strcmp(request_.path, "/api/logout")) {
    if (strcmp(request_.token, token_)) message(403, "Muat ulang halaman sebelum keluar.");
    else {
      const int index = sessions_.find(request_.cookie, millis());
      if (index >= 0) sessions_.entries[index].token[0] = 0;
      strcpy(responseCookie_, "Set-Cookie: SelvaSID=; Path=/; HttpOnly; SameSite=Strict; Max-Age=0\r\n");
      respond(200, "application/json", "{\"ok\":true}");
    }
    return true;
  }
  return false;
}

bool WebController::validHost() {
  char ip[16], withPort[20], origin[32], originPort[36];
  ipText(active_.ip, ip);
#if defined(ARDUINO_ARCH_ESP32)
  if (client_.wireless) {
    const IPAddress local = client_.wifi.localIP();
    snprintf(ip, sizeof(ip), "%u.%u.%u.%u", local[0], local[1], local[2], local[3]);
  }
#endif
  snprintf(withPort, sizeof(withPort), "%s:80", ip);
  snprintf(origin, sizeof(origin), "http://%s", ip);
  snprintf(originPort, sizeof(originPort), "http://%s:80", ip);
  if (strcmp(request_.host, ip) && strcmp(request_.host, withPort)) return false;
  // No CORS support. Host validation also avoids DNS-rebinding via another name.
  return !*request_.origin || !strcmp(request_.origin, origin) || !strcmp(request_.origin, originPort);
}

void WebController::close() {
  client_.stop(); // connection timeout is bounded to 5 ms on accept
  client_ = ControllerHttpClient();
  writing_ = false;
  response_ = nullptr;
  responseLength_ = responseSent_ = 0;
  // Large /api/universal responses must not retain their heap allocation after
  // the socket closes.  Retaining it while constructing the next response can
  // require two large contiguous blocks and makes libstdc++ abort on ESP32.
  std::string().swap(jsonResponse_);
}

void WebController::update() {
  updateAddressRecord();
  wifiUpdate();
  if (!started_) return;
  if (rebootPending_ && static_cast<int32_t>(millis() - rebootAt_) >= 0) {
    // Serial may have started verification after the HTTP response. Wait until
    // it finishes; never restart while the TX task owns the addressing wire.
    if (!addressing_.busy()) { rebootPending_ = false; close(); tests_.cancelTimedTest(); addressing_.stopFromWeb(); ESP.restart(); return; }
  }
  if (!client_) {
    // Alternate first choice so either transport can progress under load.
#if defined(ARDUINO_ARCH_ESP32)
    if (wifiServerReady_ && preferWifi_) { client_.wifi = wifiServer_.available(); client_.wireless = bool(client_.wifi); }
#endif
    if (!client_ && lan_.ready()) client_.ethernet = server_.accept();
#if defined(ARDUINO_ARCH_ESP32)
    if (!client_ && wifiServerReady_) { client_.wifi = wifiServer_.available(); client_.wireless = bool(client_.wifi); }
#endif
    preferWifi_ = !preferWifi_;
    if (!client_) return;
    client_.setConnectionTimeout(5);
    connectedAt_ = millis();
    new (&request_) WebRequest();
    responseCookie_[0] = 0;
    writing_ = false;
  }
  if (millis() - connectedAt_ > 5000) { close(); return; }
  if (!writing_) {
    // Bound work so the existing UDP receiver/DMX state machine is serviced.
    for (unsigned i = 0; i < 256 && client_.available(); ++i) {
      const auto result = request_.feed(static_cast<char>(client_.read()));
      if (result == WebRequest::Ready) { dispatch(); break; }
      if (result != WebRequest::More) { message(400, "Permintaan browser tidak valid atau terlalu besar."); break; }
    }
    if (!writing_ && !client_.connected()) close();
    return;
  }
  const char *data;
  size_t left;
  if (headerSent_ < headerLength_) { data = header_ + headerSent_; left = headerLength_ - headerSent_; }
  else { data = response_ + responseSent_; left = responseLength_ - responseSent_; }
  if (!left) { close(); return; }
  const size_t chunk = left < 512 ? left : 512;
  if (client_.availableForWrite() < static_cast<int>(chunk)) {
    if (!client_.connected()) close();
    return;
  }
  const size_t sent = client_.write(reinterpret_cast<const uint8_t *>(data), chunk);
  if (!sent) { close(); return; }
  if (headerSent_ < headerLength_) headerSent_ += sent;
  else responseSent_ += sent;
}

void WebController::respond(int code, const char *type, const char *body, size_t length) {
  response_ = body;
  responseLength_ = length ? length : strlen(body);
  headerSent_ = responseSent_ = 0;
  const char *reason = code == 200 ? "OK" : code == 400 ? "Bad Request" :
      code == 401 ? "Unauthorized" : code == 429 ? "Too Many Requests" : code == 403 ? "Forbidden" : code == 404 ? "Not Found" : code == 409 ? "Conflict" : "Service Unavailable";
  headerLength_ = snprintf(header_, sizeof(header_),
      "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %u\r\nConnection: close\r\n"
      "Cache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nX-Frame-Options: DENY\r\n"
      "Content-Security-Policy: default-src 'self'; script-src 'self' 'unsafe-inline'; "
      "style-src 'self' 'unsafe-inline'; frame-ancestors 'none'; base-uri 'none'; form-action 'self'\r\n%s\r\n",
      code, reason, type, static_cast<unsigned>(responseLength_), responseCookie_);
  writing_ = true;
}

void WebController::message(int code, const char *text) {
  char escaped[512], pending[16];
  escapeJson(text, escaped, sizeof(escaped)); ipText(saved_.ip, pending);
#if defined(ARDUINO_ARCH_ESP32)
  if (client_.wireless) {
    const IPAddress local = client_.wifi.localIP();
    if (local == WiFi.softAPIP()) WebAccess::apAddress(saved_.ip, pending, sizeof(pending));
    else snprintf(pending, sizeof(pending), "%u.%u.%u.%u", local[0], local[1], local[2], local[3]);
  }
#endif
  snprintf(payload_, sizeof(payload_), "{\"message\":\"%s\",\"token\":\"%s\",\"pendingIp\":\"%s\"}", escaped, authenticated() ? token_ : "", pending);
  respond(code, "application/json; charset=utf-8", payload_);
}

void WebController::status() {
  char layout[1536]; addressing_.config().layoutText(layout, sizeof(layout));
  char ip[16], mask[16], gateway[16], savedIp[16], savedMask[16], savedGateway[16], text[512];
  const IPAddress actual = Ethernet.localIP();
  snprintf(ip, sizeof(ip), "%u.%u.%u.%u", actual[0], actual[1], actual[2], actual[3]);
  ipText(active_.mask, mask); ipText(active_.gateway, gateway);
  ipText(saved_.ip, savedIp); ipText(saved_.mask, savedMask); ipText(saved_.gateway, savedGateway);
  escapeJson(tests_.patchTestActive() ? "Tes Universe Patch aktif; alamat tidak diubah. Tekan OFF untuk berhenti." : addressing_.message(), text, sizeof(text));
  const auto &c = addressing_.config();
  const char *mode = tests_.patchTestActive() ? "UNIVERSAL_VERIFY" : addressing_.mode() == NORMAL_ARTNET ? "NORMAL_ARTNET" :
                    addressing_.mode() == SM18522_VERIFY ? "SM18522_VERIFY" : "SM18522_ADDRESSING";
  snprintf(payload_, sizeof(payload_),
      "{\"wifiArtNetReady\":%s,\"inputTransport1\":\"%s\",\"inputTransport2\":\"%s\",\"wifiReady\":%s,\"wifiSsid\":\"%s\",\"wifiIp\":\"%s\",\"sceneV2Active\":%s,\"sceneV2Source\":%u,\"sceneV2Off\":%s,\"layout\":\"%s\",\"sceneActive\":%s,\"sceneEffect\":%u,\"rebootPending\":%s,\"token\":\"%s\",\"ip\":\"%s\",\"mask\":\"%s\",\"gateway\":\"%s\",\"lossTimeoutMs\":%lu,"
      "\"savedIp\":\"%s\",\"savedMask\":\"%s\",\"savedGateway\":\"%s\",\"savedLossTimeoutMs\":%lu,"
      "\"networkSaved\":%s,\"networkPending\":%s,\"pendingIp\":\"%s\",\"link\":%s,\"artnet\":%s,"
      "\"busy\":%s,\"mode\":\"%s\",\"state\":\"%s\",\"message\":\"%s\",\"configSaved\":%s,"
      "\"fixtures\":%u,\"segments\":%u,\"channels\":%u,\"start\":%u,\"output\":%u,\"totalIC\":%lu,\"totalChannels\":%lu,"
      "\"accepted1\":%lu,\"accepted2\":%lu,\"uptimeMs\":%lu,\"lastPacket1\":%lu,\"lastPacket2\":%lu,"
      "\"receiving1\":%s,\"receiving2\":%s,\"activeChannels1\":%u,\"activeChannels2\":%u,\"testOutput\":%u,\"testMode\":%u,\"testFixture\":%u,\"testSegment\":%u,\"universalRevision\":%lu}",
      jsonBool(lan_.wifiReady()), lan_.inputTransport(0), lan_.inputTransport(1), jsonBool(wifiReady_), wifiName_, wifiApIp_, jsonBool(scenes_&&scenes_->active()), scenes_?unsigned(scenes_->settings().source):0, jsonBool(scenes_&&scenes_->emergency()), layout, jsonBool(tests_.sceneActive()), tests_.sceneEffect(), jsonBool(rebootPending_), token_, ip, mask, gateway, (unsigned long)active_.lossTimeoutMs,
      savedIp, savedMask, savedGateway, (unsigned long)saved_.lossTimeoutMs,
      jsonBool(networkSaved_), jsonBool(networkPending()), savedIp, jsonBool(lan_.linkUp()), jsonBool(lan_.enabled()),
      jsonBool(addressing_.busy() || tests_.patchTestActive()), mode, addressing_.stateText(), text, jsonBool(addressing_.configSaved()),
      c.fixtureCount, c.segmentsPerFixture, c.channelsPerIC, c.startAddress, c.output + 1,
      (unsigned long)c.totalIC(), (unsigned long)c.totalChannels(),
      (unsigned long)lan_.accepted(0), (unsigned long)lan_.accepted(1), (unsigned long)millis(),
      (unsigned long)lan_.lastPacket(0), (unsigned long)lan_.lastPacket(1), jsonBool(lan_.receiving(0)), jsonBool(lan_.receiving(1)),
      lan_.activeChannels(0), lan_.activeChannels(1), tests_.testingOutput(), tests_.testingMode(), tests_.testingFixture(), tests_.testingSegment(),
      (unsigned long)(universal_?universal_->config().revision:0));
  respond(200, "application/json; charset=utf-8", payload_);
}

void WebController::nativeStatus() {
  const uint32_t now = millis();
  // Kept separate from the legacy 4 KiB status buffer and layout text.
  jsonResponse_ = "{\"format\":\"DMXNativeStatusV1\",\"schemaVersion\":1,\"physicalFeedback\":false,"
    "\"capabilities\":{\"artDmx\":true,\"outputs\":2,\"channelsPerOutput\":512,\"universalSchema\":3,"
    "\"sceneWireVersion\":2,\"ownershipTelemetry\":true,\"appliedArtDmxTelemetry\":true,"
    "\"artSync\":false,\"sacn\":false,\"rdm\":false,\"addressWriteByDefault\":false},\"outputs\":[";
  for (uint8_t o = 0; o < 2; ++o) {
    if (o) jsonResponse_ += ',';
    const char* owner = addressing_.busy() ? "commissioning" : tests_.localActive() ? "local-test" :
      !lan_.enabled() ? "local-output" : scenes_ ? scenes_->outputOwner(o, now) :
      lan_.receiving(o) ? "artnet" : "waiting-artnet";
    jsonResponse_ += "{\"outputIndex\":" + std::to_string(o) +
      ",\"portAddress\":" + std::to_string(lan_.portAddress(o)) +
      ",\"owner\":" + jsonQuote(owner) + ",\"ownerEvidence\":\"controller-arbiter\"" +
      ",\"acceptedArtDmx\":" + std::to_string(lan_.accepted(o)) +
      ",\"appliedArtDmx\":" + std::to_string(lan_.applied(o)) +
      ",\"lastArtDmxAppliedMs\":" + std::to_string(lan_.lastApplied(o)) +
      ",\"receiving\":" + std::string(lan_.receiving(o) ? "true" : "false") +
      ",\"appliedMeaning\":\"DMX-buffer-replacement\"}";
  }
  jsonResponse_ += "],\"uptimeMs\":" + std::to_string(now) + "}";
  respond(200, "application/json; charset=utf-8", jsonResponse_.c_str());
}

bool WebController::readPlan(const WebForm &form, Sm18522phConfig &plan) const {
  uint32_t fixtures, segments, start, output;
  if (!WebForm::number(form.get("fixtures"), 1, 128, fixtures) ||
      !WebForm::number(form.get("segments"), 1, 128, segments) ||
      !WebForm::number(form.get("start"), 1, 512, start) ||
      !WebForm::number(form.get("output"), 1, 2, output)) return false;
  plan.fixtureCount = fixtures; plan.segmentsPerFixture = segments;
  plan.startAddress = start; plan.channelsPerIC = 4; plan.output = output - 1;
  return plan.parseLayout(form.get("layout")) && plan.valid();
}

void WebController::dispatch() {
  if (!validHost()) { message(403, "Buka halaman melalui IP controller pada jaringan lokal."); return; }
  if (accessDispatch()) return;
  if (!request_.post) {
    if (diagnosticsGet()) return;
    if (!strcmp(request_.path, "/api/wifi")) { wifiStatus(); return; }
    if(nodes_ && nodeGet())return;
    if(scenes_ && sceneGet())return;
    if (!strcmp(request_.path, "/")) respond(200, "text/html; charset=utf-8", WEB_UI);
    else if (!strcmp(request_.path, "/api/status")) status();
    else if (!strcmp(request_.path, "/api/native/status")) nativeStatus();
    else if (universal_ && !strcmp(request_.path,"/api/address/session")) {
      jsonResponse_=addressSessionJson();respond(200,"application/json; charset=utf-8",jsonResponse_.c_str());
    }
    else if (universal_ && !strcmp(request_.path,"/api/config/export")) {
      char ip[16],mask[16],gateway[16];ipText(saved_.ip,ip);ipText(saved_.mask,mask);ipText(saved_.gateway,gateway);
      char activeIp[16],activeMask[16],activeGateway[16];ipText(active_.ip,activeIp);ipText(active_.mask,activeMask);ipText(active_.gateway,activeGateway);
      jsonResponse_="{\"format\":\"UniversalDMXExport\",\"config\":"+universalJson(universal_->config(),universal_->saved(),universal_->message())+
        ",\"network\":{\"saved\":{\"ip\":"+jsonQuote(ip)+",\"mask\":"+jsonQuote(mask)+",\"gateway\":"+jsonQuote(gateway)+",\"lossTimeoutMs\":"+std::to_string(saved_.lossTimeoutMs)+"},\"active\":{\"ip\":"+jsonQuote(activeIp)+",\"mask\":"+jsonQuote(activeMask)+",\"gateway\":"+jsonQuote(activeGateway)+",\"lossTimeoutMs\":"+std::to_string(active_.lossTimeoutMs)+"}},\"artnetMapping\":[{\"outputIndex\":0,\"universe\":0},{\"outputIndex\":1,\"universe\":1}]}";
      respond(200,"application/json; charset=utf-8",jsonResponse_.c_str());
    }
    else if (universal_ && !strcmp(request_.path, "/api/universal")) {
      // Building this response can temporarily require a large contiguous
      // std::string allocation.  Do not compete with the time-critical writer
      // buffer; the browser already has the configuration and will retry.
      if (addressing_.busy()) {
        message(503, "Konfigurasi ditahan sementara selama WRITE ADDRESS.");
        return;
      }
      jsonResponse_=universalJson(universal_->config(),universal_->saved(),universal_->message());
      respond(200,"application/json; charset=utf-8",jsonResponse_.c_str());
    }
    else message(404, "Halaman tidak ditemukan.");
    return;
  }
  if (strcmp(request_.token, token_)) { message(403, "Sesi berubah. Muat ulang status sebelum menjalankan perintah."); return; }
  WebForm &form = form_;
  if (!form.parse(request_.body)) { message(400, "Format pengaturan tidak valid."); return; }
  if (diagnosticsDispatch(form)) return;
  if(nodes_ && nodeDispatch(form))return;
  if(nodes_ && nodes_->emergency() && strcmp(request_.path,"/api/off") && strcmp(request_.path,"/api/reboot") && strcmp(request_.path,"/api/address/abort")){message(409,"EMERGENCY OFF ACTIVE: CLEAR_EMERGENCY required from Master");return;}
  if (!strcmp(request_.path,"/api/address/abort") && !form.count()) {
    tests_.cancelTimedTest();verifyHash_.clear();addressing_.abortToNormal();
    message(200,"ABORT diterima. Tunggu pemulihan UART dan blackout sebelum Art-Net kembali.");return;
  }
  if (!strcmp(request_.path, "/api/off") && !form.count()) {
    if(scenes_)scenes_->emergencyOff();
    tests_.cancelTimedTest(); addressing_.stopFromWeb();
    message(200, "Perintah OFF diterima. Jika addressing aktif, tunggu pemulihan DMX selesai."); return;
  }
  // Stop verification before restart; do not interrupt an address write.
  if (!strcmp(request_.path, "/api/reboot") && !form.count() && addressing_.mode() != SM18522_ADDRESSING) {
    tests_.cancelTimedTest(); addressing_.stopFromWeb();
    if (!rebootPending_) { rebootPending_ = true; rebootAt_ = millis() + 1500; }
    message(200, "Controller akan restart. Tunggu koneksi kembali pada IP tersimpan."); return;
  }
  if (addressing_.busy() || rebootPending_) { message(409, "Proses sedang berjalan; tunggu selesai atau tekan OFF."); return; }
  if (wifiDispatch(form)) return;
  if(scenes_ && sceneDispatch(form))return;
  if (universal_ && universalDispatch(form)) return;
  if (!strcmp(request_.path, "/api/lamps")) {
    Sm18522phConfig plan;
    if ((form.count() != 4 && !(form.count() == 5 && form.get("layout"))) || !readPlan(form, plan)) { message(400, "Jumlah lampu, segmen, dan alamat harus muat CH1-512."); return; }
    if (universal_ && !universal_->migrateLegacy(plan)) { message(503, universal_->message().c_str()); return; }
    if (!(universal_ ? addressing_.usePersistedPatch(plan) : addressing_.setConfig(plan))) { message(503, "Konfigurasi gagal disimpan; pengaturan sebelumnya tetap digunakan."); return; }
    tests_.cancelTimedTest(); addressing_.stopFromWeb();
    message(200, "Pengaturan lampu tersimpan. Alamat lampu belum ditulis."); return;
  }
  if (!strcmp(request_.path, "/api/network")) {
    LanConfig candidate = active_;
    uint32_t timeout;
    if (form.count() != 4 || !parseIpv4(form.get("ip"), candidate.ip) ||
        !parseIpv4(form.get("mask"), candidate.mask) || !parseIpv4(form.get("gateway"), candidate.gateway) ||
        !WebForm::number(form.get("lossTimeoutMs"), 1000, 60000, timeout)) {
      message(400, "Masukkan IPv4 lengkap dan waktu blackout 1000-60000 ms."); return;
    }
    candidate.lossTimeoutMs = timeout;
    if (!validateLanSettings(candidate)) { message(400, "IP, subnet, atau gateway tidak sesuai. Gunakan alamat host dan gateway dalam subnet yang sama."); return; }
    if (!candidate.ip[3] || candidate.ip[3] == 255) { message(400, "Oktet terakhir IP W5500 harus 1-254 agar alamat hotspot 192.168.99.x valid."); return; }
    if (!(networkSaved_ && sameNetwork(candidate, saved_)) && !settings_.save(candidate)) {
      message(503, "Gagal menyimpan jaringan; pengaturan sebelumnya tetap digunakan."); return;
    }
    saved_ = candidate; networkSaved_ = true;
    message(200, networkPending() ? "Pengaturan jaringan tersimpan. Tekan Restart untuk menerapkan, lalu buka IP tersimpan." : "Pengaturan jaringan tersimpan; tidak perlu restart."); return;
  }
  if (!strcmp(request_.path, "/api/write")) {
    Sm18522phConfig plan;
    const char *confirm = form.get("confirm");
    if ((form.count() != 5 && !(form.count() == 6 && form.get("layout"))) || !confirm || strcmp(confirm, "YES") || !readPlan(form, plan)) {
      message(400, "Konfirmasi rencana addressing melalui tombol pada browser."); return;
    }
    if (networkPending() || !addressing_.configSaved() || !samePlan(plan, addressing_.config())) {
      message(409, "Konfigurasi berubah atau jaringan menunggu restart. Periksa dan konfirmasi ulang rencana tersimpan."); return;
    }
    if (universal_) {
      const auto jobs=buildAddressJobs(universal_->config(),plan.output);
      Sm18522phConfig canonical;
      if (!universal_->saved() || jobs.size()!=1 || !legacyJobConfig(jobs[0],canonical) || canonical.startAddress!=plan.startAddress || canonical.totalIC()!=plan.totalIC()) {
        message(409,"Legacy write tidak sesuai Universe Patch aktif. Gunakan halaman Addressing."); return;
      }
    }
    // Consume authorization before starting: a network retry must never repeat
    // a completed EEPROM write. Browser must fetch a fresh token/confirmation.
    rotateToken();
    tests_.cancelTimedTest();
    if (universal_) {
      const auto jobs=buildAddressJobs(universal_->config(),plan.output);
      if(jobs.size()!=1 || !beginUniversalWrite(jobs[0],0)) { message(503,"Tidak dapat memulai job patch / menyimpan status.");return; }
    } else if (!addressing_.writeFromWeb()) { message(503, addressing_.message()); return; }
    message(200, "Addressing dimulai satu kali. Tunggu status selesai, lalu jalankan tes segmen."); return;
  }
  if (!strcmp(request_.path, "/api/scene")) {
    const char *keys[] = {"effect", "r", "g", "b", "w", "brightness", "period"};
    uint32_t v[7];
    if (form.count() != 7) { message(400, "Pengaturan scene tidak lengkap."); return; }
    for (unsigned i = 0; i < 7; ++i) {
      if (!WebForm::number(form.get(keys[i]), i == 6 ? 100 : 0,
                           i == 0 ? 3 : i == 6 ? 60000 : 255, v[i])) {
        message(400, "Nilai scene tidak valid."); return;
      }
    }
    if (!tests_.startScene(v[0], v[1], v[2], v[3], v[4], v[5], v[6])) {
      message(409, "Scene memerlukan rencana RGBW yang valid."); return;
    }
    message(200, "Scene mandiri aktif pada output dan rentang rencana lampu."); return;
  }
  if (form.count()) { message(400, "Argumen perintah tidak valid."); return; }
  if (!strcmp(request_.path, "/api/verify")) {
    tests_.cancelTimedTest();
    if (universal_) {
      if (!tests_.startPatchTest(2,universal_->config().activeOutput,1,1,500)) { message(409,"Patch kosong atau overflow."); return; }
      message(200,"Verifikasi segmen dari Universe Patch dimulai."); return;
    }
    if (!addressing_.verifyFromWeb()) { message(503, addressing_.message()); return; }
    message(200, "Tes segmen dimulai dengan DMX normal; alamat tidak diubah."); return;
  }
  if (!strcmp(request_.path, "/api/net")) {
    if(scenes_){auto settings=scenes_->settings();settings.source=SceneSource::ART_NET;if(!scenes_->setSettings(settings)){message(503,"Source settings save failed");return;}}
    tests_.cancelTimedTest();
    if (!lan_.setEnabled(true)) { message(503, "LAN belum siap."); return; }
    message(200, "Art-Net aktif; menunggu frame baru dari Resolume."); return;
  }
  message(404, "Perintah tidak ditemukan.");
}
