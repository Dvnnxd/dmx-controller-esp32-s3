#pragma once

#include "dmx_controller.h"
#include <cstring>
#include <cstdio>

// One active addressing plan. Art-Net universe routing is independent of this
// plan: startAddress is the lamp address, never a payload offset.
struct Sm18522phConfig {
  uint16_t fixtureCount = 1;
  uint16_t segmentsPerFixture = 3;
  uint16_t channelsPerIC = 4;
  uint16_t startAddress = 1;
  uint8_t output = 0;
  // Optional physical-order layout: length in mm and segment count per fixture.
  uint16_t lengths[128] = {};
  uint8_t segmentCounts[128] = {};
  bool mixed() const { return segmentCounts[0] != 0; }
  uint16_t segmentsAt(unsigned i) const { return mixed() ? segmentCounts[i] : segmentsPerFixture; }
  bool sameLayout(const Sm18522phConfig &b) const {
    return !memcmp(lengths, b.lengths, sizeof(lengths)) &&
           !memcmp(segmentCounts, b.segmentCounts, sizeof(segmentCounts));
  }
  uint32_t totalIC() const {
    if (!mixed()) return uint32_t(fixtureCount) * segmentsPerFixture;
    if (fixtureCount > 128) return 0xffffffffu;
    uint32_t n = 0;
    for (unsigned i = 0; i < fixtureCount; ++i) n += segmentCounts[i];
    return n;
  }
  bool parseLayout(const char *text) {
    memset(lengths, 0, sizeof(lengths)); memset(segmentCounts, 0, sizeof(segmentCounts));
    if (!text || !*text) return true;
    unsigned count = 0;
    while (*text) {
      if (count >= 128) return false;
      unsigned length = 0, segments = 0;
      if (*text < '0' || *text > '9') return false;
      while (*text >= '0' && *text <= '9') { length = length * 10 + *text++ - '0'; if (length > 65535) return false; }
      if (*text++ != ':' || !length) return false;
      if (*text < '0' || *text > '9') return false;
      while (*text >= '0' && *text <= '9') { segments = segments * 10 + *text++ - '0'; if (segments > 128) return false; }
      if (!segments) return false;
      lengths[count] = length; segmentCounts[count++] = segments;
      if (!*text) break;
      if (*text++ != ',' || !*text) return false;
    }
    return count == fixtureCount;
  }
  void layoutText(char *out, size_t size) const {
    out[0] = 0;
    if (!mixed()) return;
    size_t used = 0;
    for (unsigned i = 0; i < fixtureCount && i < 128; ++i) {
      int n = snprintf(out + used, size - used, "%s%u:%u", i ? "," : "", lengths[i], segmentCounts[i]);
      if (n < 0 || size_t(n) >= size - used) return;
      used += n;
    }
  }
  uint64_t totalChannels() const { return uint64_t(totalIC()) * channelsPerIC; }
  bool valid() const {
    if (mixed()) {
      if (fixtureCount > 128) return false;
      for (unsigned i = 0; i < fixtureCount; ++i) if (!lengths[i] || !segmentCounts[i]) return false;
    }
    return fixtureCount > 0 && segmentsPerFixture > 0 && channelsPerIC > 0 &&
           startAddress >= 1 && startAddress <= DMX_CHANNELS && output < 2 &&
           totalChannels() <= uint64_t(DMX_CHANNELS - startAddress + 1);
  }
};
