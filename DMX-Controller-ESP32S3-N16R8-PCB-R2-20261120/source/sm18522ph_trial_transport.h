#pragma once
#include "pcb_pinout.h"
#ifndef SM18522_ENABLE_ADDRESS_WRITE
#ifdef SM18522_ENABLE_EXPERIMENTAL_WRITE
// Compatibility with the former opt-in build and its host tests.
#define SM18522_ENABLE_ADDRESS_WRITE SM18522_ENABLE_EXPERIMENTAL_WRITE
#else
#define SM18522_ENABLE_ADDRESS_WRITE 0
#endif
#endif

#if SM18522_ENABLE_ADDRESS_WRITE && defined(CONFIG_IDF_TARGET_ESP32S3) && CONFIG_IDF_TARGET_ESP32S3
#error "Experimental SM18522 writer uses classic ESP32 RMT memory; leave disabled on PCB S3 until ported and validated"
#endif

#if SM18522_ENABLE_ADDRESS_WRITE
#include <atomic>
#include "dmx_controller.h"
#include "sm18522ph_trial_waveform.h"

// The loop task publishes a request; ONLY the existing DMX TX task touches
// UART/RMT hardware and acknowledges completion after restoration + blackout.
class Sm18522phTrialTransport {
 public:
  enum class Status { Idle, Queued, Preparing, Transmitting, PostWriteIdle, Restoring,
                      Stabilizing, Complete, Aborted, Error, RestoreFailed };
  explicit Sm18522phTrialTransport(DmxController &dmx) : dmx_(dmx) {}
  bool request(const Sm18522phTrialWaveform::Plan &plan, uint8_t output);
  void cancel() { cancel_.store(true); }
  Status status() const { return status_.load(std::memory_order_acquire); }
  void release(); // loop task, terminal acknowledged states only
  bool service(); // TX task: true means it owns both outputs; skip dmx.send()
  static void printRetainedDiagnostic();

 private:
  DmxController &dmx_;
  std::atomic<Status> status_{Status::Idle};
  std::atomic<bool> cancel_{false};
  std::atomic<bool> releaseRequested_{false};
  Sm18522phTrialWaveform::Plan plan_;
  uint8_t output_ = 0;
  uint32_t *items_ = nullptr;
  size_t itemCount_ = 0;
  uint32_t since_ = 0, lastOff_ = 0;
  bool disabled_ = false, routeTouched_ = false, installed_ = false;
  bool failed_ = false, aborted_ = false;
  bool blackoutBoth();
  bool blackoutOther();
  bool startWaveform();
  bool restore();
  void restoring(bool error);
};
#endif
