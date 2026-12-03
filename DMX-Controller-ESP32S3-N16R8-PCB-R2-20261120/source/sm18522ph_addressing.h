#pragma once

#include "dmx_controller.h"
#include "address_line_controller.h"
#include "address_runtime.h"
#include "sm18522ph_config.h"
#include "sm18522ph_settings.h"
#include "sm18522ph_trial_transport.h"
class LanController;

enum ControllerMode { NORMAL_ARTNET, SM18522_ADDRESSING, SM18522_VERIFY };
enum AddressingState {
  ADDR_IDLE, ADDR_PREPARE, ADDR_SEND_INIT, ADDR_SET_CHANNEL_STEP,
  ADDR_ENABLE_AUTO_ADDRESS, ADDR_RUN, ADDR_VERIFY, ADDR_COMPLETE, ADDR_ERROR
};

class Sm18522phAddressing {
 public:
  Sm18522phAddressing(DmxController &dmx, LanController &lan) : dmx_(dmx), lan_(lan) {}
  // Load the plan only. Never program lamps, enable a timed test, or alter LAN.
  void begin(Sm18522phSettingsStore &settings);
  // Does not modify the caller's line; returns true when consumed/blocked.
  bool handleCommand(const char *line);
  void update(uint32_t now);
  bool busy() const { return mode_ != NORMAL_ARTNET; }
  ControllerMode mode() const { return mode_; }
  AddressingState state() const { return state_; }
  const Sm18522phConfig &config() const { return config_; }
  bool configSaved() const { return configSaved_; }
  // Web actions run in the controller loop, alongside update()/Serial handling.
  // Persist the entire validated plan before replacing the active RAM plan.
  bool setConfig(const Sm18522phConfig &candidate);
  // Caller must have committed this plan through the versioned universal store.
  // Adapt the runtime job without overwriting the original legacy NVS record.
  bool usePersistedPatch(const Sm18522phConfig &candidate);
  void attachPatch(const UniversalConfig& c) { patch_ = &c; }
  bool useAddressJob(const AddressJob& job);
  const AddressJob& addressJob() const { return job_; }
  AddressRuntime& runtime() { return runtime_; }
  bool addressLineAvailable() const { return line_.isAvailable(); }
  void abortToNormal();
  bool writeFromWeb();
  bool verifyFromWeb();
  void stopFromWeb();
  const char *message() const { return message_; }
  const char *stateText() const;
  void printStatus();
#if SM18522_ENABLE_ADDRESS_WRITE
  void attachTrial(Sm18522phTrialTransport &trial) { trial_ = &trial; }
#endif

 private:
  AddressLineController line_;
  AddressRuntime runtime_;
  const UniversalConfig* patch_ = nullptr;
  AddressJob job_;
  bool jobReady_ = false, resumeAfterAbort_ = false;
#if SM18522_ENABLE_ADDRESS_WRITE
  uint32_t txObservedAt_ = 0;
  bool txObserved_ = false;
#endif
  static constexpr uint32_t VERIFY_PHASE_MS = 500;
  static constexpr uint32_t STABILIZE_MS = 500;
  DmxController &dmx_;
  LanController &lan_;
  Sm18522phConfig config_;
  Sm18522phSettingsStore *settings_ = nullptr;
  bool configSaved_ = false;
  ControllerMode mode_ = NORMAL_ARTNET;
  AddressingState state_ = ADDR_IDLE;
  uint32_t since_ = 0;
  uint32_t ic_ = 0;
  bool on_ = false;
  const char *message_ = "Siap. Penulisan alamat hanya melalui browser.";
  bool startVerify();
  void showIC(uint32_t now);
  void complete(uint32_t now);
  void abort();
  bool saveConfig();
#if SM18522_ENABLE_ADDRESS_WRITE
  Sm18522phTrialTransport *trial_ = nullptr;
  bool trialFinishing_ = false;
  bool trialFaultReported_ = false;
  bool trialAbortRequested_ = false;
  Sm18522phTrialTransport::Status trialResult_ = Sm18522phTrialTransport::Status::Idle;
  bool startTrial();
  void updateTrial();
#endif
};
