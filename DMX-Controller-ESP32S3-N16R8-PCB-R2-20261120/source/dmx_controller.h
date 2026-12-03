#pragma once

#include <Arduino.h>
#include <esp_dmx.h>
#include "pcb_pinout.h"

constexpr int DMX_TX_PIN = PcbPins::DMX1_TX;
constexpr int DMX_ENABLE_PIN = PcbPins::DMX1_ENABLE;
constexpr int DMX2_TX_PIN = PcbPins::DMX2_TX;
constexpr int DMX2_ENABLE_PIN = PcbPins::DMX2_ENABLE;
constexpr uint16_t DMX_CHANNELS = 512;
constexpr uint32_t DMX_FRAME_INTERVAL_MS = 30;

class DmxController {
 public:
  bool begin();
  bool setChannel(uint16_t channel, uint8_t value);
  bool setRange(uint16_t startChannel, uint16_t endChannel, uint8_t value);
  uint8_t getChannel(uint16_t channel, uint8_t output = 0);
  void clear(uint8_t output = 2); // 0/1 = individual output, 2 = both
  // Atomically publish a complete frame so transitions never transmit partial edits.
  void replaceFrame(const uint8_t (&frame)[DMX_PACKET_SIZE], uint8_t output = 2);
  // Call from one dedicated TX task only; waits for the previous packet to finish.
  bool send();

 private:
  // Separate universes. Local setChannel/setRange tests apply to both outputs.
  uint8_t data_[2][DMX_PACKET_SIZE] = {};
  portMUX_TYPE lock_ = portMUX_INITIALIZER_UNLOCKED;
  bool ready_ = false;
};
