#pragma once
#include <Arduino.h>

#include <array>

#include "universal_model.h"

enum class DriverState {
  IDLE,
  PREPARE,
  STOP_ARTNET,
  CLEAR_DMX,
  ENTER_PROGRAM_MODE,
  SEND_HEADER,
  WRITE_TARGET,
  FINISH_PROGRAM,
  RESTORE_DMX,
  VERIFY,
  COMPLETE,
  ERROR,
  ABORTED
};
inline const char* driverStateName(DriverState s) {
  static const char* names[] = {"IDLE",
                                "PREPARE",
                                "STOP_ARTNET",
                                "CLEAR_DMX",
                                "ENTER_PROGRAM_MODE",
                                "SEND_HEADER",
                                "WRITE_TARGET",
                                "FINISH_PROGRAM",
                                "RESTORE_DMX",
                                "VERIFY",
                                "COMPLETE",
                                "ERROR",
                                "ABORTED"};
  return names[unsigned(s)];
}
struct AddressLogEntry {
  uint32_t timestamp = 0;
  DriverState state = DriverState::IDLE;
  uint16_t targetIC = 0, channel = 0;
  const char* result = "";
};
class AddressRuntime {
 public:
  static constexpr unsigned CAPACITY = 48;
  DriverState state = DriverState::IDLE;
  unsigned target = 0;
  bool estimated = false;
  void record(DriverState next, const char* result,
              const AddressTarget* t = nullptr) {
    state = next;
    target = t ? t->logicalICIndex : 0;
    AddressLogEntry entry;
    entry.timestamp = millis();
    entry.state = next;
    entry.result = result;
    entry.targetIC = target;
    entry.channel = t ? t->startChannel : 0;
    entries_[head_] = entry;
    head_ = (head_ + 1) % CAPACITY;
    if (count_ < CAPACITY) ++count_;
  }
  std::string json() const {
    std::string out = "{\"state\":" + jsonQuote(driverStateName(state)) +
                      ",\"targetIC\":" + std::to_string(target) +
                      ",\"estimated\":" + (estimated ? "true" : "false") +
                      ",\"log\":[";
    for (unsigned i = 0; i < count_; ++i) {
      const auto& e = entries_[(head_ + CAPACITY - count_ + i) % CAPACITY];
      if (i) out += ',';
      out += "{\"timestamp\":" + std::to_string(e.timestamp) +
             ",\"state\":" + jsonQuote(driverStateName(e.state)) +
             ",\"targetIC\":" + std::to_string(e.targetIC) +
             ",\"channel\":" + std::to_string(e.channel) +
             ",\"result\":" + jsonQuote(e.result) + "}";
    }
    return out + "]}";
  }

 private:
  std::array<AddressLogEntry, CAPACITY> entries_{};
  unsigned head_ = 0, count_ = 0;
};
