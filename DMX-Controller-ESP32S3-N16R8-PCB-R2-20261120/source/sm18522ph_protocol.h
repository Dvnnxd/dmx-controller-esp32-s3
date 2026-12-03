#pragma once
#include <stdint.h>

// Serial-triggered regular sequential addressing has been exercised on the
// user's three-fixture chain, including power-cycle and nine-segment checks.
// The complete vendor command suite (parameter/current gain/auto-on-power-up)
// remains unimplemented. Bytes/timing below retain their recovered provenance.
namespace Sm18522phProtocol {
constexpr bool SEQUENTIAL_WRITE_IMPLEMENTED = true;
constexpr bool PROTOCOL_IMPLEMENTED = false;
constexpr const char *NOT_IMPLEMENTED =
    "SM18522PH addressing protocol not implemented yet.";
// This flag describes the complete proprietary command suite, not the separate
// supported regular sequential write. Never enable placeholder stages alone.
static_assert(!PROTOCOL_IMPLEMENTED,
              "Implement and validate the remaining vendor command suite first.");

constexpr uint32_t DMX_BAUD = 250000, DMX_BREAK_US = 176, DMX_MAB_US = 12;
constexpr uint32_t STABILIZE_MS = 500, WAVEFORM_TIMEOUT_MS = 5000;
constexpr uint32_t TX_DRAIN_MS = 50, OTHER_DRAIN_MS = 5;
constexpr uint8_t RMT_CLOCK_DIVIDER = 80, RMT_MEMORY_BLOCKS = 8;
constexpr uint32_t RMT_COUNTER_HZ = 1000000;
namespace RecoveredSequentialCandidate {
constexpr uint32_t BIT_US = 4;
// Provenance and instruction addresses: SM18522PH_PROTOCOL_RESEARCH.md.
// CD-MT512 1.1.17 image SHA-256:
// d9cd337e6398563d07990cb4eea4b9dc6f649e156b2b019d85143a0429e80623
constexpr bool HARDWARE_VALIDATED = false; // general compatibility, not the tested chain

// Regular sequential write (mode 0); NOT the persistent auto-address-enable
// command described separately in the SM18522PH datasheet.
constexpr uint8_t HEADER[] = {0x00, 0xA5, 0x5A, 0xD2, 0x5A};
constexpr uint8_t ADDRESS_SUFFIX[] = {0xD2, 0x5A};

// Callback/driver arguments recovered from the reference binary. MAB alone is
// NOT the total inter-record interval; the reference also gates on prior EOP.
constexpr uint32_t HEADER_BREAK_ARGUMENT_US = 1510000;
constexpr uint32_t HEADER_MAB_ARGUMENT_US = 66;
constexpr uint32_t RECORD_MAB_ARGUMENT_US = 44;
constexpr uint32_t NON_RDM_MIN_EOP_GAP_US = 176;
constexpr bool RECORD_USES_BREAK = false;
// Native wrapper waits 1000 scheduler ticks after writing. Its systick period
// is 1000 us (1 ms): see research/sm18522ph/native-post-write-delay.md.
// Hold TX idle before restoring ordinary frames; physical equivalence remains
// unverified (other vendor tasks/auxiliary GPIO are not fully reproduced).
constexpr uint32_t POST_WRITE_IDLE_MS = 1000;

// Pure encoder used by offline tests and Serial-triggered writing. CH1..512 only,
// even though the source binary's low-level encoder represents 12-bit values.
// Invalid input leaves the caller's buffer unchanged. No GPIO/UART side effects.
inline bool encodeAddress(uint16_t address, uint8_t (&out)[4]) {
  if (address < 1 || address > 512) return false;
  const uint8_t high = uint8_t((address >> 8) & 0x0F);
  out[0] = uint8_t(((high ^ 0x0F) << 4) | high);
  out[1] = uint8_t(address);
  out[2] = ADDRESS_SUFFIX[0];
  out[3] = ADDRESS_SUFFIX[1];
  return true;
}
} // namespace RecoveredSequentialCandidate
}
