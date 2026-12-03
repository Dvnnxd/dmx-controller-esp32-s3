#pragma once
#include <stddef.h>
#include <stdint.h>
#include "sm18522ph_protocol.h"

// Pure waveform generator. RMT halfwords are duration[14:0], level[15].
// One tick = 1 us; UART data is 250 kbaud, LSB first, 8N2.
namespace Sm18522phTrialWaveform {
struct Plan {
  uint16_t startAddress;
  uint16_t icCount;
  uint16_t channelsPerIC;
  Plan(uint16_t start = 1, uint16_t count = 3, uint16_t channels = 4)
      : startAddress(start), icCount(count), channelsPerIC(channels) {}
};
constexpr size_t MAX_ITEMS = 3000;

inline size_t requiredItems(const Plan &plan) {
  if (plan.channelsPerIC != 4 || !plan.icCount || plan.icCount > 128 ||
      plan.startAddress < 1 ||
      uint32_t(plan.startAddress) + plan.icCount * 4u - 1 > 512)
    return 0;
  using namespace Sm18522phProtocol::RecoveredSequentialCandidate;
  const size_t breakHalves = (HEADER_BREAK_ARGUMENT_US + 32766) / 32767;
  const size_t halves =
      breakHalves + 1 + sizeof(HEADER) * 11 + plan.icCount * (1 + 4 * 11);
  return halves / 2 + 1;
}

inline bool build(const Plan &plan, uint32_t *items, size_t capacity, size_t &used) {
  used = 0;
  using namespace Sm18522phProtocol::RecoveredSequentialCandidate;
  const size_t required = requiredItems(plan);
  if (!items || !required) return false;
  if (capacity < required) return false; // no partial buffer on invalid input
  for (size_t i = 0; i < required; ++i) items[i] = 0;
  size_t half = 0;
  auto pulse = [&](bool high, uint32_t us) {
    while (us) {
      const uint32_t n = us > 32767 ? 32767 : us;
      items[half / 2] |= (n | (high ? 0x8000u : 0u)) << ((half % 2) * 16);
      ++half;
      us -= n;
    }
  };
  auto byte = [&](uint8_t value) {
    pulse(false, BIT_US);
    for (unsigned bit = 0; bit < 8; ++bit) pulse((value >> bit) & 1, BIT_US);
    pulse(true, BIT_US);
    pulse(true, BIT_US);
  };
  pulse(false, HEADER_BREAK_ARGUMENT_US);
  pulse(true, HEADER_MAB_ARGUMENT_US);
  for (uint8_t value : HEADER) byte(value);
  for (unsigned ic = 0; ic < plan.icCount; ++ic) {
    pulse(true, NON_RDM_MIN_EOP_GAP_US + RECORD_MAB_ARGUMENT_US);
    uint8_t record[4];
    encodeAddress(plan.startAddress + ic * plan.channelsPerIC, record);
    for (uint8_t value : record) byte(value);
  }
  used = required;
  return true;
}
} // namespace Sm18522phTrialWaveform
