#pragma once
#include <Ethernet.h>
#include "lan_controller.h"
#include "lan_settings.h"
#include "sm18522ph_addressing.h"
#include "test_modes.h"
#include "web_request.h"
#include "universal_store.h"
#include "address_driver.h"
#include "scene_engine.h"
#include "node_manager.h"
#include "web_transport.h"
#include "web_access.h"
#include "wifi_settings.h"

// Ethernet 2.0.2 exposes begin(), while ESP32 Arduino 2.x Server requires
// begin(uint16_t). Keep this compatibility adapter local to the HTTP server.
class ControllerEthernetServer : public EthernetServer {
 public:
  explicit ControllerEthernetServer(uint16_t port) : EthernetServer(port) {}
  void begin(uint16_t = 0) { EthernetServer::begin(); }
};

// Runs on the same loop as Art-Net and command handling. The DMX TX task keeps
// its existing transport ownership; HTTP never accesses UART/RMT directly.
class WebController {
 public:
  WebController(LanController &lan, Sm18522phAddressing &addressing, TestModes &tests,
                LanSettingsStore &settings)
      : lan_(lan), addressing_(addressing), tests_(tests), settings_(settings), server_(80) {}
  void attachNodes(NodeManager& manager,NodeSettingsStore& store){nodes_=&manager;nodeSettings_=&store;}
  void attachScenes(SceneEngine& engine){scenes_=&engine;}
  void attachWifi(WifiSettingsStore &store) { wifiStore_ = &store; }
  void begin(const LanConfig &active, bool saved);
  void update();
  void attachUniversal(UniversalManager &manager) { universal_ = &manager; addressing_.attachPatch(manager.config()); }
 private:
  NodeManager* nodes_=nullptr;NodeSettingsStore* nodeSettings_=nullptr;
  bool nodeGet();bool nodeDispatch(const WebForm&);
  bool diagnosticsGet();
  bool diagnosticsDispatch(const WebForm&);
  char diagnosticsResponse_[16384]{}; // one bounded response, reused per request
  SceneEngine* scenes_=nullptr;
  Scene sceneIo_;
  bool sceneDispatch(const WebForm&);
  bool sceneGet();
  std::string sceneStatusJson();
  void nativeStatus();
  UniversalManager *universal_ = nullptr;
  std::string jsonResponse_;
  bool universalDispatch(const WebForm &);
  bool beginUniversalWrite(const AddressJob&, uint32_t unixTime);
  void updateAddressRecord();
  std::string addressSessionJson() const;
  bool addressPending_ = false;
  uint8_t addressOutput_ = 0, verifyOutput_ = 0;
  uint32_t addressEpoch_ = 0, addressStarted_ = 0;
  std::string addressHash_, verifyHash_, verifyIC_, addressStorageError_;
  uint16_t verifyLoggedIC_ = 0;
  LanController &lan_;
  Sm18522phAddressing &addressing_;
  TestModes &tests_;
  LanSettingsStore &settings_;
  LanConfig active_, saved_;
  bool networkSaved_ = false, started_ = false, writing_ = false, rebootPending_ = false;
  uint32_t connectedAt_ = 0, rebootAt_ = 0;
  ControllerEthernetServer server_;
  ControllerHttpClient client_;
#if defined(ARDUINO_ARCH_ESP32)
  WiFiServer wifiServer_{80};
#endif
  bool wifiReady_ = false, preferWifi_ = false;
  char wifiName_[24] = {};
  char wifiApIp_[16] = {}, staIp_[16] = {};
  bool wifiServerReady_ = false, staConnected_ = false, staConflict_ = false;
  uint32_t staRetryAt_ = 0;
  uint32_t staCheckAt_ = 0;
  int staRssi_ = 0;
  WifiSettingsStore *wifiStore_ = nullptr;
  WifiSettings wifiActive_, wifiSaved_;
  void wifiUpdate();
  bool wifiDispatch(const WebForm &form);
  void wifiStatus();
  WebAccess::Sessions sessions_;
  unsigned failedLogins_ = 0;
  uint32_t loginBlockedAt_ = 0;
  bool loginBlocked_ = false;
  char responseCookie_[128] = {};
  bool authenticated() const;
  bool accessDispatch();
  WebRequest request_;
  WebForm form_; // Keep variable-size HTTP form buffers off the ESP32 loop stack.
  char token_[33] = {};
  char header_[896] = {}, payload_[4096] = {};
  const char *response_ = nullptr;
  size_t headerLength_ = 0, headerSent_ = 0, responseLength_ = 0, responseSent_ = 0;
  void rotateToken();
  bool networkPending() const;
  bool validHost();
  void close();
  void dispatch();
  void status();
  void message(int code, const char *text);
  void respond(int code, const char *type, const char *body, size_t length = 0);
  bool readPlan(const WebForm &form, Sm18522phConfig &plan) const;
};
