#pragma once
#include <Arduino.h>
#ifndef USE_SM18522_ADDRESS_LINE
#define USE_SM18522_ADDRESS_LINE false
#endif
#ifndef SM18522_ADDRESS_LINE_GPIO
#define SM18522_ADDRESS_LINE_GPIO -1
#endif

// Optional BC547 base control. No existing pin is repurposed. Select and review
// a separate output-capable GPIO before enabling the circuit in a future build.
class AddressLineController {
 public:
  bool begin() {
#if USE_SM18522_ADDRESS_LINE
    static_assert(
        SM18522_ADDRESS_LINE_GPIO == 21 ||
            SM18522_ADDRESS_LINE_GPIO == 47,
        "Choose a free GPIO, excluding DMX/W5500/flash/boot pins");
    digitalWrite(SM18522_ADDRESS_LINE_GPIO, LOW);
    pinMode(SM18522_ADDRESS_LINE_GPIO, OUTPUT);
    available_ = true;
#endif
    release();
    return available_;
  }
  bool isAvailable() const { return available_; }
  void release() {
    pulsing_ = false;
    if (available_) digitalWrite(SM18522_ADDRESS_LINE_GPIO, LOW);
  }
  void pullLow() {
    pulsing_ = false;
    if (available_) digitalWrite(SM18522_ADDRESS_LINE_GPIO, HIGH);
  }
  bool pulseLow(uint32_t milliseconds) {
    if (!available_ || !milliseconds || milliseconds > 60000) return false;
    pullLow();
    started_ = millis();
    duration_ = milliseconds;
    pulsing_ = true;
    return true;
  }
  void update(uint32_t now) {
    if (pulsing_ && uint32_t(now - started_) >= duration_) release();
  }

 private:
  bool available_ = false, pulsing_ = false;
  uint32_t started_ = 0, duration_ = 0;
};
