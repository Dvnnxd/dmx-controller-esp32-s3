#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace WebAccess {
constexpr const char *password = "SelvaLightsPro";
constexpr uint32_t lifetime = 8UL * 60 * 60 * 1000;
inline void ssid(const uint8_t *ip, char *out, size_t size) {
  snprintf(out, size, "NODES%u%u", ip[2], ip[3]);
}
inline uint8_t apHost(const uint8_t *lanIp) {
  return lanIp[3] > 0 && lanIp[3] < 255 ? lanIp[3] : 160;
}
inline void apAddress(const uint8_t *lanIp, char *out, size_t size) {
  snprintf(out, size, "192.168.99.%u", apHost(lanIp));
}
inline bool cookieToken(const char *cookies, char (&out)[33]) {
  out[0] = 0;
  bool found = false;
  while (*cookies) {
    while (*cookies == ' ' || *cookies == ';') ++cookies;
    const char *end = strchr(cookies, ';');
    if (!end) end = cookies + strlen(cookies);
    if (end - cookies >= 9 && !strncmp(cookies, "SelvaSID=", 9)) {
      if (found || end - cookies != 41) return false;
      for (int i = 0; i < 32; ++i) {
        const char c = cookies[9 + i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
        out[i] = c;
      }
      out[32] = 0; found = true;
    }
    cookies = end;
  }
  return found;
}
struct Sessions {
  struct Session { char token[33] = {}; uint32_t issued = 0; } entries[4];
  unsigned next = 0;
  int find(const char *cookies, uint32_t now) const {
    char token[33];
    if (!cookieToken(cookies, token)) return -1;
    for (unsigned i = 0; i < 4; ++i)
      if (entries[i].token[0] && now - entries[i].issued < lifetime &&
          !strcmp(entries[i].token, token)) return static_cast<int>(i);
    return -1;
  }
  void add(const char *token, uint32_t now) {
    auto &s = entries[next++ % 4];
    memcpy(s.token, token, 33); s.issued = now;
  }
};
}
