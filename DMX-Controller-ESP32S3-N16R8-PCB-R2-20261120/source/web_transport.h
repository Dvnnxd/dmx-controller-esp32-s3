#pragma once
#include <Ethernet.h>
#if defined(ARDUINO_ARCH_ESP32)
#include <WiFi.h>
#include <lwip/sockets.h>
#endif

// One bounded HTTP dispatcher for both independent TCP stacks. Wi-Fi is for
// browser management only; W5500 still owns Art-Net and node UDP traffic.
class ControllerHttpClient {
 public:
  EthernetClient ethernet;
#if defined(ARDUINO_ARCH_ESP32)
  WiFiClient wifi;
  bool wireless = false;
#endif
  explicit operator bool() {
#if defined(ARDUINO_ARCH_ESP32)
    if (wireless) return bool(wifi);
#endif
    return bool(ethernet);
  }
  void setConnectionTimeout(int ms) {
#if defined(ARDUINO_ARCH_ESP32)
    if (wireless) { wifi.setNoDelay(true); return; }
#endif
    ethernet.setConnectionTimeout(ms);
  }
  bool connected() {
#if defined(ARDUINO_ARCH_ESP32)
    if (wireless) return wifi.connected();
#endif
    return ethernet.connected();
  }
  int available() {
#if defined(ARDUINO_ARCH_ESP32)
    if (wireless) return wifi.available();
#endif
    return ethernet.available();
  }
  int read() {
#if defined(ARDUINO_ARCH_ESP32)
    if (wireless) return wifi.read();
#endif
    return ethernet.read();
  }
  int availableForWrite() {
#if defined(ARDUINO_ARCH_ESP32)
    if (wireless) {
      const int fd = wifi.fd(); if (fd < 0) return 0;
      fd_set fds; FD_ZERO(&fds); FD_SET(fd, &fds); timeval wait = {};
      return select(fd + 1, nullptr, &fds, nullptr, &wait) > 0 ? 512 : 0;
    }
#endif
    return ethernet.availableForWrite();
  }
  size_t write(const uint8_t *data, size_t size) {
#if defined(ARDUINO_ARCH_ESP32)
    if (wireless) {
      // WiFiClient::write retries with waits; use a nonblocking send instead.
      const int sent = ::send(wifi.fd(), data, size, MSG_DONTWAIT);
      return sent > 0 ? static_cast<size_t>(sent) : 0;
    }
#endif
    return ethernet.write(data, size);
  }
  void stop() {
#if defined(ARDUINO_ARCH_ESP32)
    if (wireless) { wifi.stop(); return; }
#endif
    ethernet.stop();
  }
};
