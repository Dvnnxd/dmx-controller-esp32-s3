#include "web_controller.h"
#include <cstdio>
#include <cstring>
namespace {
std::string macText(const uint8_t *m) {
  char b[18];
  snprintf(b, sizeof(b), "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2],
           m[3], m[4], m[5]);
  return b;
}
std::string ipTextNode(const uint8_t *i) {
  char b[16];
  snprintf(b, sizeof(b), "%u.%u.%u.%u", i[0], i[1], i[2], i[3]);
  return b;
}
bool parseNodeMac(const char *s, uint8_t *m) {
  if (!s)
    return false;
  if (!*s) {
    memset(m, 0, 6);
    return true;
  }
  unsigned at = 0;
  for (unsigned i = 0; i < 6; ++i) {
    unsigned v = 0;
    for (unsigned j = 0; j < 2; ++j) {
      char c = s[at++];
      int h = c >= '0' && c <= '9'   ? c - '0'
              : c >= 'a' && c <= 'f' ? c - 'a' + 10
              : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                     : -1;
      if (h < 0)
        return false;
      v = v * 16 + h;
    }
    m[i] = v;
    if (i < 5 && s[at] == ':')
      ++at;
  }
  return !s[at] && !(m[0] & 1);
}
std::string infoJson(const NodeInfo &i, const uint8_t *m) {
  return "{\"mac\":" + jsonQuote(macText(m)) +
         ",\"ip\":" + jsonQuote(ipTextNode(i.ip)) +
         ",\"id\":" + jsonQuote(i.id) + ",\"name\":" + jsonQuote(i.name) +
         ",\"role\":" + std::to_string(unsigned(i.role)) +
         ",\"firmware\":" + jsonQuote(i.firmware) +
         ",\"sceneName\":" + jsonQuote(i.sceneName) +
         ",\"scene\":" + std::to_string(i.scene) +
         ",\"flags\":" + std::to_string(i.flags) +
         ",\"outputs\":" + std::to_string(i.outputs) +
         ",\"uptime\":" + std::to_string(i.uptime) +
         ",\"freeHeap\":" + std::to_string(i.freeHeap) +
         ",\"minHeap\":" + std::to_string(i.minHeap) +
         ",\"capabilities\":" + std::to_string(i.capabilities) +
         ",\"failover\":" + std::to_string(i.failover) +
         ",\"offset\":" + std::to_string(i.clockOffset) + "}";
}
const char *nodeBool(bool v) { return v ? "true" : "false"; }
} // namespace
bool WebController::nodeGet() {
  if (strcmp(request_.path, "/api/nodes"))
    return false;
  const auto &c = nodes_->config();
  jsonResponse_ =
      "{\"protocol\":1,\"port\":" + std::to_string(NODE_UDP_PORT) +
      ",\"self\":" + infoJson(nodes_->self(), nodes_->mac()) +
      ",\"autoScan\":" + nodeBool(nodes_->autoScan()) +
      ",\"masterSeen\":" + nodeBool(nodes_->masterSeen()) +
      ",\"masterLost\":" + nodeBool(nodes_->masterLost()) +
      ",\"synchronized\":" + nodeBool(nodes_->synchronized()) +
      ",\"emergency\":" + nodeBool(nodes_->emergency()) +
      ",\"identifying\":" + nodeBool(nodes_->identifying(millis())) +
      ",\"masterIp\":" + jsonQuote(ipTextNode(nodes_->masterIp())) +
      ",\"boundMasterMac\":" + jsonQuote(macText(nodes_->masterMac())) +
      ",\"configuredMasterMac\":" + jsonQuote(macText(c.masterMac)) +
      ",\"masterTimeout\":" + std::to_string(c.masterTimeoutSec) +
      ",\"failover\":" + std::to_string(unsigned(c.failover)) +
      ",\"message\":" + jsonQuote(nodes_->message()) + ",\"nodes\":[";
  bool comma = false;
  for (unsigned i = 0; i < MAX_NODES; ++i) {
    const auto &n = nodes_->nodes()[i];
    if (!n.used)
      continue;
    if (comma)
      jsonResponse_ += ',';
    comma = true;
    auto data = infoJson(n.info, n.mac);
    data.pop_back();
    jsonResponse_ +=
        data + ",\"online\":" + nodeBool(n.online) +
        ",\"compatible\":" + nodeBool(n.compatible) +
        ",\"pending\":" + nodeBool(n.pending) +
        ",\"retries\":" + std::to_string(n.retries) +
        ",\"result\":" + jsonQuote(nodeErrorText(n.result)) +
        ",\"lastHeartbeatAge\":" +
        std::to_string(uint32_t(
            millis() - (n.heartbeatSeen ? n.lastHeartbeat : n.lastSeen))) +
        "}";
  }
  jsonResponse_ += "],\"events\":[";
  for (unsigned i = 0; i < nodes_->logCount(); ++i) {
    if (i)
      jsonResponse_ += ',';
    const auto &e = nodes_->event(i);
    jsonResponse_ += "{\"at\":" + std::to_string(e.at) +
                     ",\"node\":" + jsonQuote(e.node) +
                     ",\"message\":" + jsonQuote(e.message) + "}";
  }
  jsonResponse_ += "]}";
  respond(200, "application/json; charset=utf-8", jsonResponse_.c_str());
  return true;
}
bool WebController::nodeDispatch(const WebForm &f) {
  const char *path = request_.path;
  if (strncmp(path, "/api/nodes/", 11))
    return false;
  auto answer = [&](int code, const char *m) {
    message(code, m);
    return true;
  };
  if (!strcmp(path, "/api/nodes/settings")) {
    uint32_t role, timeout, failover;
    const char *id = f.get("id"), *name = f.get("name");
    NodeConfig c = nodes_->config();
    if (f.count() != 7 || !id || !name || strlen(id) >= sizeof(c.id) ||
        strlen(name) >= sizeof(c.name) || !f.get("confirm") ||
        strcmp(f.get("confirm"), "RESTART") ||
        !WebForm::number(f.get("role"), 0, 2, role) ||
        !WebForm::number(f.get("timeout"), 6, 120, timeout) ||
        !WebForm::number(f.get("failover"), 0, 3, failover) ||
        !parseNodeMac(f.get("masterMac"), c.masterMac))
      return answer(400,
                    "Invalid role/identity/settings or restart confirmation");
    if (addressing_.busy() || tests_.localActive() || rebootPending_)
      return answer(409,
                    "Stop addressing/test before applying controller role");
    c.role = ControllerRole(role);
    c.failover = MasterFailover(failover);
    c.masterTimeoutSec = timeout;
    strcpy(c.id, id);
    strcpy(c.name, name);
    if (!validNodeConfig(c) || !nodeSettings_->save(c))
      return answer(409, "Node settings invalid or NVS save failed");
    if (scenes_)
      scenes_->emergencyOff();
    tests_.cancelTimedTest();
    addressing_.stopFromWeb();
    rebootPending_ = true;
    rebootAt_ = millis() + 1500;
    return answer(
        200,
        "Role/identity saved. Controller restarting; network IP unchanged.");
  }
  if (nodes_->config().role != ControllerRole::MASTER)
    return answer(409, "Node Manager commands require MASTER role");
  if (!strcmp(path, "/api/nodes/scan") && !f.count()) {
    nodes_->discover(millis());
    return answer(200, "Discovery requested; wait for node announcements");
  }
  if (!strcmp(path, "/api/nodes/sync") && !f.count()) {
    nodes_->syncTime(millis());
    return answer(200, "LAN time sync sent; no internet NTP");
  }
  if (!strcmp(path, "/api/nodes/log-clear") && !f.count()) {
    nodes_->clearLog();
    return answer(200, "Local event log cleared");
  }
  if (!strcmp(path, "/api/nodes/auto")) {
    uint32_t enabled;
    if (f.count() != 1 || !WebForm::number(f.get("enabled"), 0, 1, enabled))
      return answer(400, "Invalid auto scan option");
    nodes_->autoScan(enabled);
    return answer(200, "Auto discovery updated (RAM)");
  }
  if (!strcmp(path, "/api/nodes/command")) {
    uint32_t cmd, scene, brightness, loop;
    uint8_t target[6];
    if (f.count() != 5 || !f.get("target") ||
        !WebForm::number(f.get("cmd"), 5, 13, cmd) || cmd == 6 || cmd == 10 ||
        !WebForm::number(f.get("scene"), 0, 64, scene) ||
        !WebForm::number(f.get("brightness"), 0, 255, brightness) ||
        !WebForm::number(f.get("loop"), 0, 2, loop))
      return answer(400, "Invalid node command");
    if (!strcmp(f.get("target"), "all")) {
      unsigned sent = nodes_->commandAll(NodeCommand(cmd), scene, brightness,
                                         loop, millis());
      char result[96];
      snprintf(
          result, sizeof(result),
          "Command accepted for %u controller(s). Check ACK/result per node.",
          sent);
      return answer(sent ? 200 : 409, result);
    }
    if (!parseNodeMac(f.get("target"), target) || nodeMacEmpty(target))
      return answer(400, "Target must be a MAC address");
    NodeError result = nodes_->command(target, NodeCommand(cmd), scene,
                                       brightness, loop, millis());
    return answer(result == NodeError::OK ? 200 : 409,
                  result == NodeError::OK
                      ? "Command accepted/sent; check ACK and heartbeat"
                      : nodeErrorText(result));
  }
  return answer(400, "Unknown node operation or invalid fields");
}
