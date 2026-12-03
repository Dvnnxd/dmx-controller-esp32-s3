#include "dmx_controller.h"
#include <cstring>
#include "diagnostics_runtime.h"

static_assert(DMX_PACKET_SIZE == 513, "DMX start code + 512 slots required");
namespace {
constexpr dmx_port_t PORTS[] = {DMX_NUM_1, DMX_NUM_2};
constexpr int TX_PINS[] = {DMX_TX_PIN, DMX2_TX_PIN};
constexpr int ENABLE_PINS[] = {DMX_ENABLE_PIN, DMX2_ENABLE_PIN};
}

bool DmxController::begin() {
  if (ready_) return true;
  for (int pin : ENABLE_PINS) {
    pinMode(pin, OUTPUT);
    digitalWrite(pin, LOW);
  }
  unsigned installed = 0;
  for (unsigned i = 0; i < 2; ++i) {
    dmx_config_t config = DMX_CONFIG_DEFAULT;
    bool ok = dmx_driver_install(PORTS[i], &config, nullptr, 0);
    if (ok) {
      ++installed;
      // TX only: no RX or RTS routing. Each DE+/RE stays HIGH between frames.
      ok = dmx_set_pin(PORTS[i], TX_PINS[i], DMX_PIN_NO_CHANGE, DMX_PIN_NO_CHANGE) &&
           dmx_set_baud_rate(PORTS[i], 250000) == 250000 &&
           dmx_set_break_len(PORTS[i], 176) == 176 &&
           dmx_set_mab_len(PORTS[i], 12) == 12;
    }
    if (!ok) {
      Serial.printf("ERROR: DMX output %u driver/pin/timing initialization failed.\n", i + 1);
      for (unsigned j = 0; j < installed; ++j) dmx_driver_delete(PORTS[j]);
      return false; // both transceivers remain disabled
    }
  }
  // esp_dmx configures UART as 8 data bits, no parity, 2 stop bits.
  clear();
  for (int pin : ENABLE_PINS) digitalWrite(pin, HIGH);
  ready_ = true;
  return true;
}

bool DmxController::setChannel(uint16_t channel, uint8_t value) {
  return setRange(channel, channel, value);
}

bool DmxController::setRange(uint16_t start, uint16_t end, uint8_t value) {
  if (start < 1 || end > DMX_CHANNELS || start > end) return false;
  portENTER_CRITICAL(&lock_);
  for (auto &frame : data_) memset(frame + start, value, end - start + 1);
  portEXIT_CRITICAL(&lock_);
  return true;
}

uint8_t DmxController::getChannel(uint16_t channel, uint8_t output) {
  if (channel < 1 || channel > DMX_CHANNELS || output > 1) return 0;
  portENTER_CRITICAL(&lock_);
  uint8_t value = data_[output][channel];
  portEXIT_CRITICAL(&lock_);
  return value;
}

void DmxController::clear(uint8_t output) {
  if (output > 2) return;
  portENTER_CRITICAL(&lock_);
  for (unsigned i = 0; i < 2; ++i)
    if (output == 2 || output == i) memset(data_[i], 0, DMX_PACKET_SIZE);
  portEXIT_CRITICAL(&lock_);
}

void DmxController::replaceFrame(const uint8_t (&frame)[DMX_PACKET_SIZE], uint8_t output) {
  if (output > 2) return;
  portENTER_CRITICAL(&lock_);
  for (unsigned i = 0; i < 2; ++i) {
    if (output == 2 || output == i) {
      memcpy(data_[i], frame, DMX_PACKET_SIZE);
      data_[i][0] = 0;
    }
  }
  portEXIT_CRITICAL(&lock_);
}

bool DmxController::send() {
  if (!ready_) return false;
  uint8_t snapshot[2][DMX_PACKET_SIZE];
  portENTER_CRITICAL(&lock_);
  memcpy(snapshot, data_, sizeof(snapshot));
  portEXIT_CRITICAL(&lock_);
  bool success = true;
  for (unsigned i = 0; i < 2; ++i) {
    const dmx_port_t port = PORTS[i];
    // Always attempt both outputs, even when one UART reports a failure.
    bool sent = dmx_wait_sent(port, pdMS_TO_TICKS(50)) &&
                dmx_write(port, snapshot[i], DMX_PACKET_SIZE) == DMX_PACKET_SIZE &&
                dmx_send(port) == DMX_PACKET_SIZE;
    diagnostics.dmxFrame(i, sent, millis());
    success = sent && success;
  }
  return success;
}
