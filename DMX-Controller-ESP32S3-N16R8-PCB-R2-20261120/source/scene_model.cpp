#include "scene_model.h"
#include <algorithm>
#include <cstring>
namespace {
template <size_t N> bool text(const char (&s)[N], bool empty = false) {
  size_t i = 0;
  for (; i < N && s[i]; ++i)
    if (uint8_t(s[i]) < 32 || uint8_t(s[i]) > 126)
      return false;
  return i < N && (empty || i);
}
uint8_t mul(unsigned a, unsigned b) { return (a * b + 127) / 255; }
uint8_t lerp(unsigned a, unsigned b, unsigned t) {
  return (a * (255 - t) + b * t + 127) / 255;
}
SceneColor mix(SceneColor a, SceneColor b, unsigned t) {
  return {lerp(a.r, b.r, t), lerp(a.g, b.g, t), lerp(a.b, b.b, t),
          lerp(a.w, b.w, t)};
}
SceneColor scale(SceneColor c, unsigned v) {
  return {mul(c.r, v), mul(c.g, v), mul(c.b, v), mul(c.w, v)};
}
unsigned triangle(unsigned phase) {
  phase %= 512;
  return phase < 256 ? phase : 511 - phase;
}
unsigned smooth(unsigned v, unsigned amount) {
  unsigned eased = (v * v * (765 - 2 * v) + 32512) / 65025;
  return lerp(v, eased, amount * 255 / 100);
}
unsigned order(unsigned p, unsigned n, SceneDirection d) {
  if (n <= 1)
    return 0;
  if (d == SceneDirection::REVERSE)
    return n - 1 - p;
  if (d == SceneDirection::CENTER_OUT)
    return p < n / 2 ? (n / 2 - 1 - p) * 2 + 1 : (p - n / 2) * 2;
  if (d == SceneDirection::OUTSIDE_IN)
    return std::min(p, n - 1 - p) * 2 + (p > (n - 1) / 2);
  return p;
}
SceneColor palette(const SceneLayer &l, unsigned phase) {
  const unsigned index = (phase / 256) % l.paletteCount;
  return mix(l.palette[index], l.palette[(index + 1) % l.paletteCount],
             phase % 256);
}
bool target(const SceneLayer &l, const PatchItem &p, const FixtureProfile &f,
            unsigned instance, const FixtureGroup *groups, size_t n) {
  switch (l.target) {
  case SceneTarget::ALL:
    return true;
  case SceneTarget::PORT:
    return p.outputIndex == l.output;
  case SceneTarget::PROFILE:
    return f.id == l.reference;
  case SceneTarget::FIXTURE:
    return p.outputIndex == l.output && p.id == l.reference &&
           instance == l.instance;
  case SceneTarget::GROUP:
    for (size_t i = 0; i < n; ++i)
      if (groups[i].id && l.reference[0] == char('0' + groups[i].id) &&
          !l.reference[1]) {
        for (unsigned j = 0; j < groups[i].count; ++j) {
          const auto &r = groups[i].members[j];
          if (r.output == p.outputIndex && p.id == r.patchId &&
              instance == r.instance)
            return true;
        }
        return false;
      }
    return false;
  }
  return false;
}
} // namespace
bool validScene(const Scene &s) {
  if (s.id > 64 || !text(s.name) || !text(s.notes, true) || s.layerCount < 1 ||
      s.layerCount > 4 || s.loop > 1)
    return false;
  for (unsigned i = 0; i < s.layerCount; ++i) {
    const auto &l = s.layers[i];
    if (!text(l.name) || !text(l.reference, true) || unsigned(l.target) > 4 ||
        l.output > 1 || l.instance > 127 || unsigned(l.effect) > 13 ||
        unsigned(l.direction) > 4 || unsigned(l.blend) > 2 || l.enabled > 1 ||
        l.speedMs < 100 || l.speedMs > 60000 || l.transitionMs > 60000 ||
        l.holdMs > 60000 || !l.width || l.width > 512 || l.spacing > 512 ||
        l.tail > 512 || l.phase > 359 || l.smoothness > 100 ||
        l.minBrightness > l.maxBrightness || !l.paletteCount ||
        l.paletteCount > 8)
      return false;
    for (const auto &ch : s.channels[i]) {
      const unsigned format = ch.format & 0x7f;
      if (ch.mode > 3 || format > 2 ||
          (format == 0 && (ch.from > 255 || ch.to > 255)) ||
          (format != 0 && (ch.format & 0x80))) return false;
    }
    if (unsigned(l.target) >= 2 && !l.reference[0])
      return false;
    if ((l.effect == SceneEffect::COLOR_FADE ||
         l.effect == SceneEffect::COLOR_CYCLE ||
         l.effect == SceneEffect::GRADIENT) &&
        l.paletteCount < 2)
      return false;
  }
  return true;
}
bool validPlaylist(const ScenePlaylist &p) {
  if (!text(p.name) || p.count > 32 || p.loop > 1)
    return false;
  for (unsigned i = 0; i < p.count; ++i)
    if (!p.items[i].sceneId || p.items[i].sceneId > 64 ||
        !p.items[i].durationSec || p.items[i].durationSec > 3600)
      return false;
  return true;
}
bool validGroup(const FixtureGroup &g) {
  if (!g.id || g.id > 8 || !text(g.name) || g.count > MAX_GROUP_MEMBERS)
    return false;
  for (unsigned i = 0; i < g.count; ++i)
    if (!text(g.members[i].patchId) || g.members[i].output > 1 ||
        g.members[i].instance > 127)
      return false;
  return true;
}
bool validSceneSettings(const SceneSettings &s) {
  return unsigned(s.source) <= 2 && unsigned(s.failover) <= 2 &&
         s.defaultScene <= 64 && s.activeScene <= 64 && s.timeoutSec >= 1 &&
         s.timeoutSec <= 60 && s.lowHeapKB >= 32 && s.lowHeapKB <= 180;
}
SceneColor sceneEffectColor(const SceneLayer &l, uint32_t elapsed,
                            uint16_t position, uint16_t count, bool loop) {
  if (!count)
    return {};
  unsigned p = order(position, count, l.direction), n = count;
  // COLOR_CYCLE has explicit hold and transition fields.  Their sum is the
  // complete color interval; do not add an invisible pause up to speedMs.
  const unsigned cycleTiming = unsigned(l.holdMs) + l.transitionMs;
  const unsigned interval = cycleTiming ? cycleTiming : l.speedMs;
  uint64_t duration = l.speedMs;
  switch (l.effect) {
  case SceneEffect::COLOR_FADE:
    duration = uint64_t(l.speedMs) * l.paletteCount;
    break;
  case SceneEffect::COLOR_CYCLE:
    duration = uint64_t(interval) * l.paletteCount;
    break;
  case SceneEffect::CHASE:
  case SceneEffect::SWEEP:
  case SceneEffect::COMET:
  case SceneEffect::FILL:
  case SceneEffect::SCANNER:
    duration = uint64_t(l.speedMs) * ((l.direction == SceneDirection::BOUNCE ||
                                       l.effect == SceneEffect::SCANNER)
                                          ? std::max(1u, 2 * (n - 1))
                                          : n);
    break;
  case SceneEffect::ALTERNATE:
    duration = uint64_t(l.speedMs) * l.paletteCount;
    break;
  default:
    break;
  }
  if (!loop && elapsed >= duration)
    elapsed = duration - 1;
  uint64_t motion = elapsed;
  if (l.direction == SceneDirection::BOUNCE) {
    unsigned cycle = elapsed % (2u * l.speedMs);
    motion = cycle < l.speedMs ? cycle : 2u * l.speedMs - cycle;
  }
  unsigned step = elapsed / l.speedMs;
  unsigned head = step % n;
  if (l.direction == SceneDirection::BOUNCE ||
      l.effect == SceneEffect::SCANNER) {
    unsigned cycle = n > 1 ? 2 * (n - 1) : 1;
    head = step % cycle;
    if (head >= n)
      head = cycle - head;
  }
  SceneColor c = l.palette[0];
  unsigned level = 255;
  switch (l.effect) {
  case SceneEffect::STATIC:
  case SceneEffect::CUSTOM_CHANNELS:
    break;
  case SceneEffect::COLOR_FADE: {
    unsigned i = (elapsed / l.speedMs) % l.paletteCount;
    unsigned local = elapsed % l.speedMs;
    // Fade continuously for the whole period.  The old implementation used
    // transitionMs and then held the color until speedMs, which looked like a
    // freeze at every color and at the loop boundary.
    unsigned t = local * 255u / l.speedMs;
    c = mix(l.palette[i], l.palette[(i + 1) % l.paletteCount], t);
    break;
  }
  case SceneEffect::COLOR_CYCLE: {
    unsigned i = (elapsed / interval) % l.paletteCount,
             local = elapsed % interval;
    unsigned t = local < l.holdMs ? 0
                 : l.transitionMs
                     ? std::min(255u, (local - l.holdMs) * 255 / l.transitionMs)
                     : 255;
    c = mix(l.palette[i], l.palette[(i + 1) % l.paletteCount], t);
    break;
  }
  case SceneEffect::CHASE: {
    unsigned repeat = l.width + l.spacing;
    unsigned d = (p + n - head) % n;
    bool on = l.spacing ? (d % repeat) < l.width : d < l.width;
    level = on ? 255
            : l.tail && d < l.width + l.tail
                ? 255 * (l.width + l.tail - d) / l.tail
                : 0;
    c = l.palette[(p / repeat) % l.paletteCount];
    break;
  }
  case SceneEffect::SWEEP: {
    unsigned d = p > head ? p - head : head - p;
    level = d < l.width ? 255 : 0;
    if (level && l.transitionMs)
      level = std::min(255u, (elapsed % l.speedMs) * 255 / l.transitionMs);
    c = l.palette[(step / n) % l.paletteCount];
    break;
  }
  case SceneEffect::WAVE: {
    unsigned phase = p * 512 / std::max<unsigned>(1, l.width) +
                     motion * 512 / l.speedMs + l.phase * 512 / 360;
    level = smooth(triangle(phase), l.smoothness);
    c = palette(l, phase * l.paletteCount / 2);
    break;
  }
  case SceneEffect::COMET:
  case SceneEffect::SCANNER: {
    unsigned d = l.effect == SceneEffect::COMET
                     ? (head + n - p) % n
                     : (head > p ? head - p : p - head);
    level = d < l.width ? 255
            : l.tail && d < l.width + l.tail
                ? 255 * (l.width + l.tail - d) / l.tail
                : 0;
    level = smooth(level, l.smoothness);
    break;
  }
  case SceneEffect::PULSE:
    level = lerp(l.minBrightness, l.maxBrightness,
                 smooth(triangle(uint64_t(elapsed) * 512 / l.speedMs +
                                 l.phase * 512 / 360),
                        l.smoothness));
    break;
  case SceneEffect::RAINBOW: {
    unsigned hue = (p * 1536 / std::max<unsigned>(1, l.width) +
                    motion * 1536 / l.speedMs + l.phase * 1536 / 360) %
                   1536;
    unsigned x = hue % 256;
    switch (hue / 256) {
    case 0:
      c = {255, uint8_t(x), 0, 0};
      break;
    case 1:
      c = {uint8_t(255 - x), 255, 0, 0};
      break;
    case 2:
      c = {0, 255, uint8_t(x), 0};
      break;
    case 3:
      c = {0, uint8_t(255 - x), 255, 0};
      break;
    case 4:
      c = {uint8_t(x), 0, 255, 0};
      break;
    default:
      c = {255, 0, uint8_t(255 - x), 0};
    }
    break;
  }
  case SceneEffect::GRADIENT: {
    unsigned x = n <= 1 ? 0 : p * (l.paletteCount - 1) * 255 / (n - 1),
             i = std::min<unsigned>(x / 255, l.paletteCount - 1);
    c = mix(l.palette[i],
            l.palette[std::min<unsigned>(i + 1, l.paletteCount - 1)], x % 255);
    break;
  }
  case SceneEffect::ALTERNATE:
    c = l.palette[(p + step + l.phase) % l.paletteCount];
    break;
  case SceneEffect::FILL:
    level = p <= head ? 255 : 0;
    c = l.palette[(step / n) % l.paletteCount];
    break;
  }
  c = scale(c, mul(level, l.brightness));
  c.r = mul(c.r, l.rgbLimit);
  c.g = mul(c.g, l.rgbLimit);
  c.b = mul(c.b, l.rgbLimit);
  c.w = mul(c.w, l.whiteLimit);
  return c;
}
SceneRenderResult renderScene(const Scene &s, const UniversalConfig &patch,
                              const FixtureGroup *groups, size_t groupCount,
                              uint32_t elapsed, uint8_t (&frames)[2][513],
                              uint8_t masterBrightness) {
  std::memset(frames, 0, sizeof(frames));
  SceneRenderResult result;
  bool fits[2] = {outputFits(patch, 0), outputFits(patch, 1)};
  for (unsigned o = 0; o < 2; ++o)
    if (!fits[o])
      result.overflowMask |= 1 << o;
  for (unsigned layer = 0; layer < s.layerCount; ++layer) {
    const auto &l = s.layers[layer];
    if (!l.enabled)
      continue;
    if (l.target == SceneTarget::GROUP) {
      const FixtureGroup *group = nullptr;
      for (size_t gi = 0; gi < groupCount; ++gi)
        if (groups[gi].id && l.reference[0] == char('0' + groups[gi].id) &&
            !l.reference[1])
          group = &groups[gi];
      bool missing = !group || !group->count;
      if (group)
        for (unsigned m = 0; m < group->count; ++m) {
          bool found = false;
          const auto &ref = group->members[m];
          for (const auto &item : patch.patch)
            if (item.enabled && item.outputIndex == ref.output &&
                item.id == ref.patchId && ref.instance < item.quantity)
              found = true;
          if (!found)
            missing = true;
        }
      if (missing) {
        result.missingLayers |= 1 << layer;
        continue;
      }
    }
    unsigned total = 0;
    for (const auto &item : patch.patch) {
      if (!item.enabled || !fits[item.outputIndex])
        continue;
      const auto *f = findFixture(patch, item.fixtureProfileId);
      if (!f)
        continue;
      for (unsigned q = 0; q < item.quantity; ++q)
        if (target(l, item, *f, q, groups, groupCount))
          total += f->segmentCount;
    }
    if (!total) {
      result.missingLayers |= 1 << layer;
      continue;
    }
    unsigned pos = 0;
    for (const auto &item : patch.patch) {
      if (!item.enabled || !fits[item.outputIndex])
        continue;
      const auto *f = findFixture(patch, item.fixtureProfileId);
      if (!f)
        continue;
      for (unsigned q = 0; q < item.quantity; ++q) {
        if (!target(l, item, *f, q, groups, groupCount))
          continue;
        result.outputMask |= 1 << item.outputIndex;
        for (unsigned seg = 0; seg < f->segmentCount; ++seg) {
          auto c = scale(scale(sceneEffectColor(l, elapsed, pos++, total, s.loop),
                               s.brightness), masterBrightness);
          unsigned start = item.startChannel +
                           (q * f->segmentCount + seg) * f->channelsPerSegment;
          ++result.segments;
          for (unsigned ch = 0; ch < f->channelOrder.size(); ++ch) {
            const auto &control = s.channels[layer][ch];
            if (l.effect == SceneEffect::CUSTOM_CHANNELS && !control.mode)
              continue; // disabled channels preserve earlier layers
            const auto &label = f->channelOrder[ch];
            uint8_t value =
                label == "R"                                       ? c.r
                : label == "G"                                     ? c.g
                : label == "B"                                     ? c.b
                : (label == "W" || label == "WW" || label == "CW") ? c.w
                : label == "Dimmer" ? mul(mul(s.brightness, l.brightness), masterBrightness)
                                    : 0;
            if (l.effect == SceneEffect::CUSTOM_CHANNELS) {
              const uint64_t time = uint64_t(elapsed) + uint64_t(l.phase) * l.speedMs / 360;
              uint32_t t = 0;
              if (control.mode > 1) {
                if (!s.loop && elapsed >= l.speedMs)
                  t = control.mode == 2 ? 0 : 65535;
                else {
                  t = (time % l.speedMs) * 65535 / l.speedMs;
                  if (control.mode == 2) t = t < 32768 ? t * 2 : (65535 - t) * 2;
                }
              }
              const uint32_t raw = (uint64_t(control.from) * (65535 - t) +
                                    uint64_t(control.to) * t + 32767) / 65535;
              const unsigned format = control.format & 0x7f;
              value = format == 1 ? raw >> 8 : format == 2 ? raw & 255 : raw;
              if (control.format & 0x80) value = mul(mul(value, mul(s.brightness, l.brightness)), masterBrightness);
            }
            auto &dest = frames[item.outputIndex][start + ch];
            switch (l.blend) {
            case BlendMode::REPLACE:
              dest = value;
              break;
            case BlendMode::MAXIMUM:
              dest = std::max(dest, value);
              break;
            case BlendMode::ADD:
              dest = std::min<unsigned>(255, unsigned(dest) + value);
              break;
            }
          }
        }
      }
    }
  }
  return result;
}
