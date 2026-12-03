#include "sm18522ph_trial_transport.h"
#if SM18522_ENABLE_ADDRESS_WRITE
#include <driver/rmt.h>
#include <esp_heap_caps.h>

namespace {
constexpr dmx_port_t PORTS[] = {DMX_NUM_1, DMX_NUM_2};
constexpr int PINS[] = {DMX_TX_PIN, DMX2_TX_PIN};
constexpr rmt_channel_t CHANNEL = RMT_CHANNEL_0;
constexpr uint32_t STABILIZE_MS = Sm18522phProtocol::STABILIZE_MS;
constexpr uint32_t WAVEFORM_TIMEOUT_MS = Sm18522phProtocol::WAVEFORM_TIMEOUT_MS;
const uint8_t OFF[DMX_PACKET_SIZE] = {};
RTC_NOINIT_ATTR uint32_t retainedMagic;
RTC_NOINIT_ATTR uint32_t retainedStage;
constexpr uint32_t RETAINED_MAGIC = 0x534D1852;
void markStage(uint32_t stage) {
  retainedMagic = RETAINED_MAGIC;
  retainedStage = stage;
}
}

void Sm18522phTrialTransport::printRetainedDiagnostic() {
  if (retainedMagic == RETAINED_MAGIC && retainedStage)
    Serial.printf("Last WRITE ADDRESS stage before reset: %lu\n",
                  static_cast<unsigned long>(retainedStage));
  else
    Serial.println("Last WRITE ADDRESS stage before reset: none recorded");
  markStage(0);
}

bool Sm18522phTrialTransport::request(const Sm18522phTrialWaveform::Plan &plan, uint8_t output) {
  if (status() != Status::Idle || output > 1 || plan.channelsPerIC != 4 ||
      !plan.icCount || plan.icCount > 128 || plan.startAddress < 1 ||
      uint32_t(plan.startAddress) + plan.icCount * 4u - 1 > DMX_CHANNELS) return false;
  plan_ = plan;
  output_ = output;
  cancel_.store(false);
  releaseRequested_.store(false);
  status_.store(Status::Queued, std::memory_order_release);
  markStage(1); // request accepted
  return true;
}

void Sm18522phTrialTransport::release() {
  const Status s = status();
  if (s == Status::Complete || s == Status::Aborted || s == Status::Error)
    releaseRequested_.store(true);
}

bool Sm18522phTrialTransport::blackoutBoth() {
  // No loop-side caller can publish a nonzero frame while the trial owns TX.
  dmx_.clear();
  if (!dmx_.send()) return false;
  bool ok = true;
  for (dmx_port_t port : PORTS) ok = dmx_wait_sent(port, pdMS_TO_TICKS(Sm18522phProtocol::TX_DRAIN_MS)) && ok;
  return ok;
}

bool Sm18522phTrialTransport::blackoutOther() {
  const dmx_port_t other = PORTS[1 - output_];
  return dmx_wait_sent(other, pdMS_TO_TICKS(Sm18522phProtocol::OTHER_DRAIN_MS)) &&
         dmx_write(other, OFF, sizeof(OFF)) == sizeof(OFF) &&
         dmx_send(other) == sizeof(OFF);
}

bool Sm18522phTrialTransport::startWaveform() {
  // Eight memory blocks occupy the entire classic ESP32 RMT. Check before
  // rmt_config() changes any channel registers or GPIO routing. This transport
  // is the project's only RMT user, and the TX task serializes its lifetime.
  rmt_channel_status_result_t channels = {};
  if (rmt_get_channel_status(&channels) != ESP_OK) return false;
  for (unsigned i = 0; i < RMT_CHANNEL_MAX; ++i)
    if (channels.status[i] != RMT_CHANNEL_UNINIT) return false;
  const dmx_port_t port = PORTS[output_];
  if (!dmx_wait_sent(port, pdMS_TO_TICKS(Sm18522phProtocol::TX_DRAIN_MS)) || !dmx_driver_disable(port)) return false;
  disabled_ = true;
  rmt_config_t config = {};
  config.rmt_mode = RMT_MODE_TX;
  config.channel = CHANNEL;
  config.gpio_num = static_cast<gpio_num_t>(PINS[output_]);
  config.clk_div = Sm18522phProtocol::RMT_CLOCK_DIVIDER; // driver-reported counter must also be 1 MHz
  config.mem_block_num = Sm18522phProtocol::RMT_MEMORY_BLOCKS; // this trial exclusively owns the otherwise unused RMT
  config.tx_config.loop_en = false;
  config.tx_config.carrier_en = false;
  config.tx_config.idle_output_en = true;
  config.tx_config.idle_level = RMT_IDLE_LEVEL_HIGH;
  routeTouched_ = true; // config may reroute GPIO even when a later step fails
  if (rmt_config(&config) != ESP_OK) return false;
  const esp_err_t installResult = rmt_driver_install(CHANNEL, 0, ESP_INTR_FLAG_IRAM);
  // IDF 4.4 can retain its allocated channel object when ISR allocation fails.
  // uninstall() tolerates a null object, so retain a cleanup obligation even
  // after partial installation. Never uninstall a pre-existing driver.
  installed_ = installResult != ESP_ERR_INVALID_STATE;
  if (installResult != ESP_OK) return false;
  uint32_t counterHz = 0;
  if (rmt_get_counter_clock(CHANNEL, &counterHz) != ESP_OK || counterHz != Sm18522phProtocol::RMT_COUNTER_HZ) return false;
  // Keep the internal-RAM buffer alive until stop + driver uninstall complete.
  return rmt_write_items(CHANNEL, reinterpret_cast<const rmt_item32_t *>(items_),
                         itemCount_, false) == ESP_OK;
}

bool Sm18522phTrialTransport::restore() {
  if (installed_) {
    if (rmt_tx_stop(CHANNEL) != ESP_OK) return false;
    if (rmt_driver_uninstall(CHANNEL) != ESP_OK) return false;
    installed_ = false;
  }
  const dmx_port_t port = PORTS[output_];
  if (routeTouched_) {
    if (!dmx_set_pin(port, PINS[output_], DMX_PIN_NO_CHANGE, DMX_PIN_NO_CHANGE)) return false;
    routeTouched_ = false;
  }
  if (dmx_set_baud_rate(port, Sm18522phProtocol::DMX_BAUD) != Sm18522phProtocol::DMX_BAUD ||
      dmx_set_break_len(port, Sm18522phProtocol::DMX_BREAK_US) != Sm18522phProtocol::DMX_BREAK_US || dmx_set_mab_len(port, Sm18522phProtocol::DMX_MAB_US) != Sm18522phProtocol::DMX_MAB_US) return false;
  if (disabled_) {
    if (!dmx_driver_enable(port)) return false;
    disabled_ = false;
  }
  if (items_) { heap_caps_free(items_); items_ = nullptr; }
  return blackoutBoth(); // real TX completion is required, not just buffer clear
}

void Sm18522phTrialTransport::restoring(bool error) {
  failed_ = failed_ || error;
  status_.store(Status::Restoring, std::memory_order_release);
}

bool Sm18522phTrialTransport::service() {
  const Status s = status();
  if (s == Status::Idle) return false;
  if ((s == Status::Complete || s == Status::Aborted || s == Status::Error) && releaseRequested_.load()) {
    status_.store(Status::Idle, std::memory_order_release);
    return false; // no request fields touched after handing ownership back
  }
  const uint32_t now = millis();
  if (s == Status::Queued) {
    markStage(2); // allocate waveform + pre-blackout
    failed_ = aborted_ = false;
    disabled_ = routeTouched_ = installed_ = false;
    // A cancel arriving before ownership transfer must never touch programming TX.
    if (cancel_.load()) { aborted_ = true; restoring(false); return true; }
    const size_t required = Sm18522phTrialWaveform::requiredItems(plan_);
    if (!required) { restoring(true); return true; }
    items_ = static_cast<uint32_t *>(heap_caps_malloc(
        required * sizeof(uint32_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    if (!items_ || !Sm18522phTrialWaveform::build(plan_, items_, required, itemCount_) ||
        !blackoutBoth()) { restoring(true); return true; }
    since_ = lastOff_ = millis();
    status_.store(Status::Preparing, std::memory_order_release);
    return true;
  }
  if (cancel_.load() && (s == Status::Preparing || s == Status::Transmitting)) {
    aborted_ = true;
    restoring(false);
    return true;
  }
  if (s == Status::Preparing) {
    if (now - since_ >= STABILIZE_MS) {
      markStage(3); // disable UART and configure/start RMT
      if (!startWaveform()) { restoring(true); return true; }
      since_ = millis();
      status_.store(Status::Transmitting, std::memory_order_release);
    } else if (now - lastOff_ >= DMX_FRAME_INTERVAL_MS) {
      if (!dmx_.send()) restoring(true);
      lastOff_ = now;
    }
  } else if (s == Status::Transmitting) {
    markStage(4); // RMT waveform active
    if (now - lastOff_ >= DMX_FRAME_INTERVAL_MS) {
      if (!blackoutOther()) { restoring(true); return true; }
      lastOff_ = now;
    }
    const esp_err_t result = rmt_wait_tx_done(CHANNEL, 0);
    if (result == ESP_OK) {
      // The reference programmer waits after its last record before ordinary
      // DMX resumes. Keep this pin on the completed RMT's idle-HIGH output;
      // restoring the UART now would send normal blackout frames too early.
      since_ = millis();
      status_.store(Status::PostWriteIdle, std::memory_order_release);
      markStage(5); // waveform ended; post-write quiet time
    }
    else if (result != ESP_ERR_TIMEOUT || now - since_ > WAVEFORM_TIMEOUT_MS) restoring(true);
  } else if (s == Status::PostWriteIdle) {
    // Bytes already sent cannot be cancelled. Record the request but preserve
    // the remaining quiet interval before restoring OFF and reporting Aborted.
    if (cancel_.load()) aborted_ = true;
    if (now - lastOff_ >= DMX_FRAME_INTERVAL_MS) {
      if (!blackoutOther()) { restoring(true); return true; }
      lastOff_ = now;
    }
    if (now - since_ >= Sm18522phProtocol::RecoveredSequentialCandidate::POST_WRITE_IDLE_MS)
      restoring(false);
  } else if (s == Status::Restoring) {
    markStage(6); // restore UART routing and DMX
    if (!restore()) {
      status_.store(Status::RestoreFailed, std::memory_order_release);
    } else {
      since_ = lastOff_ = millis();
      status_.store(Status::Stabilizing, std::memory_order_release);
    }
  } else if (s == Status::Stabilizing || s == Status::Complete || s == Status::Aborted || s == Status::Error) {
    if (now - lastOff_ >= DMX_FRAME_INTERVAL_MS) {
      if (!dmx_.send()) {
        status_.store(Status::RestoreFailed, std::memory_order_release);
        return true;
      }
      lastOff_ = now;
    }
    if (s == Status::Stabilizing && now - since_ >= STABILIZE_MS)
      { status_.store(failed_ ? Status::Error : (aborted_ || cancel_.load()) ? Status::Aborted : Status::Complete,
                     std::memory_order_release); markStage(7); }
  } else if (s == Status::RestoreFailed && now - lastOff_ >= DMX_FRAME_INTERVAL_MS) {
    // Keep the unaffected output black. Never resume normal TX with uncertain
    // selected-pin ownership; reset is required after a restoration failure.
    blackoutOther();
    lastOff_ = now;
  }
  return true;
}
#endif
