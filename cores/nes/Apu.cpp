#include "Apu.hpp"
#include <algorithm>

namespace NES {
namespace {
constexpr uint8_t lengths[] = {10, 254, 20,  2,  40, 4,  80, 6,  160, 8,  60,
                               10, 14,  12,  26, 14, 12, 16, 24, 18,  48, 20,
                               96, 22,  192, 24, 72, 26, 16, 28, 32,  30};
constexpr unsigned noisePeriod[] = {4,   8,   16,  32,  64,  96,   128,  160,
                                    202, 254, 380, 508, 762, 1016, 2034, 4068};
constexpr unsigned samplePeriod[] = {428, 380, 340, 320, 286, 254, 226, 214,
                                     190, 160, 142, 128, 106, 84,  72,  54};
constexpr unsigned duty[] = {0x02, 0x06, 0x1e, 0xf9};
} // namespace
bool Apu::EventBlock::valid() const {
  if (size > entries.size())
    return false;
  for (unsigned i = 0; i < size; i++) {
    const auto &e = entries[i];
    if (e.voice >= 5 || e.offset >= chunk || e.volume > 32767 ||
        (i && e.offset < entries[i - 1].offset))
      return false;
  }
  return true;
}
void Apu::record(unsigned i, uint16_t addr, uint8_t data) {
  if (writing.size == writing.entries.size()) {
    ++dropped;
    return;
  }
  const auto &c = channels[i];
  unsigned volume = i == 4   ? level * 32767u / 127
                    : i == 2 ? 32767
                             : c.volume() * 32767u / 15;
  bool active = i == 4 ? remaining != 0 : c.length && volume;
  if (i < 2)
    active = active && c.period() >= 8 && target(i) < 2048;
  if (i == 2)
    active = active && linear && c.period() > 1;
  const uint32_t hz =
      i < 3 ? clock * 1000u / ((i == 2 ? 32 : 16) * (c.period() + 1)) : 0;
  const auto &prev = last[i];
  const uint8_t timbre = i == 3 ? c.r[2] & 15 : c.r[0] >> 6;
  if (!addr && prev.gate == active &&
      (!active || (prev.frequency == hz && prev.volume == volume &&
                   prev.timbre == timbre)))
    return;
  writing.entries[writing.size++] = {++eventSequence,
                                     hz,
                                     count,
                                     addr,
                                     uint16_t(volume),
                                     data,
                                     uint8_t(i),
                                     timbre,
                                     active,
                                     addr && (addr & 3) == 3 && addr < 0x4010,
                                     prev.gate != active,
                                     prev.frequency != hz};
  last[i] = writing.entries[writing.size - 1];
}
bool Apu::valid() const {
  if (!writing.valid() || !published.valid())
    return false;
  for (const auto &c : channels)
    if (c.phase >= 32 || c.decay > 15 || c.divider > 15 || c.sweep > 7)
      return false;
  return count < chunk && phase < clock && sequence <= 37282 &&
         address >= 0x8000 && remaining <= 4081 && bits > 0 && bits <= 8 &&
         level <= 127 && linear <= 127 && noise > 0 && noise < 0x8000 &&
         resetDelay <= 4 && dc >= 0 && dc < 65536;
}
void Apu::startSample() {
  address = 0xc000 + 64 * channels[4].r[2];
  remaining = 1 + 16 * channels[4].r[3];
}
void Apu::acceptSample(uint8_t data) {
  if (!needsSample())
    return;
  buffer = data;
  empty = false;
  if (!++address)
    address = 0x8000;
  if (!--remaining) {
    if (channels[4].r[0] & 64)
      startSample();
    else if (channels[4].r[0] & 128)
      dmcIrq = true;
  }
}
uint8_t Apu::status() const {
  uint8_t value =
      (frameIrq ? 64 : 0) | (dmcIrq ? 128 : 0) | (remaining ? 16 : 0);
  for (unsigned i = 0; i < 4; i++)
    if (channels[i].length)
      value |= 1u << i;
  return value;
}
void Apu::write(uint16_t addr, uint8_t value) {
  if (addr == 0x4015) {
    enabled = value & 31;
    for (unsigned i = 0; i < 4; i++)
      if (!(enabled & (1u << i)))
        channels[i].length = 0;
    dmcIrq = false;
    if (!(enabled & 16))
      remaining = 0;
    else if (!remaining)
      startSample();
  } else if (addr == 0x4017) {
    pendingMode = value;
    resetDelay = (cycles & 1) ? 3 : 4;
    if (value & 64)
      frameIrq = false;
  } else if (addr >= 0x4000 && addr <= 0x4013) {
    unsigned i = (addr - 0x4000) / 4;
    auto &c = channels[i];
    c.r[addr & 3] = value;
    if (i == 4) {
      if (addr == 0x4010 && !(value & 128))
        dmcIrq = false;
      if (addr == 0x4011)
        level = value & 127;
    } else if ((addr & 3) == 3) {
      if (enabled & (1u << i))
        c.length = lengths[value >> 3];
      c.restart = true;
      if (i < 2)
        c.phase = 0;
    } else if (i < 2 && (addr & 3) == 1)
      c.reload = true;
  }
  if (addr == 0x4015 || addr == 0x4017) {
    for (unsigned i = 0; i < 5; i++)
      record(i, i ? 0 : addr, value);
  } else if (addr >= 0x4000 && addr <= 0x4013)
    record((addr - 0x4000) / 4, addr, value);
}
void Apu::quarter() {
  for (unsigned i = 0; i < 4; i++) {
    auto &c = channels[i];
    if (i == 2) {
      if (c.restart)
        linear = c.r[0] & 127;
      else if (linear)
        --linear;
      if (!(c.r[0] & 128))
        c.restart = false;
    } else if (c.restart) {
      c.restart = false;
      c.decay = 15;
      c.divider = c.r[0] & 15;
    } else if (c.divider)
      --c.divider;
    else {
      c.divider = c.r[0] & 15;
      if (c.decay)
        --c.decay;
      else if (c.r[0] & 32)
        c.decay = 15;
    }
  }
}
int Apu::target(unsigned i) const {
  const auto &c = channels[i];
  const int period = c.period(), delta = period >> (c.r[1] & 7);
  return (c.r[1] & 8) ? period - delta - int(i == 0) : period + delta;
}
void Apu::half() {
  for (unsigned i = 0; i < 4; i++) {
    auto &c = channels[i];
    if (c.length && !(c.r[0] & (i == 2 ? 128 : 32)))
      --c.length;
    if (i >= 2)
      continue;
    const auto next = target(i);
    if (!c.sweep && (c.r[1] & 128) && (c.r[1] & 7) && c.period() >= 8 &&
        next >= 0 && next <= 2047) {
      c.r[2] = uint8_t(next);
      c.r[3] = (c.r[3] & 248) | (next >> 8);
    }
    if (!c.sweep || c.reload) {
      c.sweep = (c.r[1] >> 4) & 7;
      c.reload = false;
    } else
      --c.sweep;
  }
}
void Apu::tick(int16_t expansion) {
  ++cycles;
  ++sequence;
  const bool five = mode & 128;
  if (sequence == 7457 || sequence == 22371)
    quarter();
  if (sequence == 14913 || sequence == (five ? 37281u : 29829u)) {
    quarter();
    half();
  }
  if (!five && sequence >= 29828 && !(pendingMode & 64))
    frameIrq = true;
  if (sequence >= (five ? 37282u : 29830u))
    sequence = 0;
  if (resetDelay && !--resetDelay) {
    mode = pendingMode;
    sequence = 0;
    if (mode & 128) {
      quarter();
      half();
    }
  }
  for (unsigned i = 0; i < 5; i++) {
    auto &c = channels[i];
    if (i < 2 && (cycles & 1))
      continue;
    if (c.counter) {
      --c.counter;
      continue;
    }
    if (i < 2) {
      c.counter = c.period();
      c.phase = (c.phase + 1) & 7;
    } else if (i == 2) {
      c.counter = c.period();
      if (c.length && linear && c.period() > 1)
        c.phase = (c.phase + 1) & 31;
    } else if (i == 3) {
      c.counter = noisePeriod[c.r[2] & 15] - 1;
      const auto bit = (noise ^ (noise >> ((c.r[2] & 128) ? 6 : 1))) & 1;
      noise = (noise >> 1) | (bit << 14);
    } else {
      c.counter = samplePeriod[c.r[0] & 15] - 1;
      if (!silence) {
        if ((shift & 1) && level <= 125)
          level += 2;
        if (!(shift & 1) && level >= 2)
          level -= 2;
      }
      shift >>= 1;
      if (!--bits) {
        bits = 8;
        silence = empty;
        shift = buffer;
        empty = true;
      }
    }
  }
  phase += sampleRate;
  if (phase >= clock) {
    phase -= clock;
    mix(expansion);
  }
}
void Apu::mix(int16_t expansion) {
  // Sample envelope, sweep and length changes as well as register writes.
  if (count == 0 || count == 128)
    for (unsigned i = 0; i < 5; ++i)
      record(i);
  unsigned v[5] = {0, 0, 0, 0, level};
  for (unsigned i = 0; i < 2; i++) {
    const auto &c = channels[i];
    if (c.length && c.period() >= 8 && target(i) < 2048 &&
        (duty[c.r[0] >> 6] & (1u << (c.phase & 7))))
      v[i] = c.volume();
  }
  const auto &tri = channels[2];
  if (linear && tri.length)
    v[2] = tri.phase < 16 ? 15 - tri.phase : tri.phase - 16;
  if (channels[3].length && !(noise & 1))
    v[3] = channels[3].volume();
  // Integer forms of the pulse and weighted TND mixing curves, then DC removal.
  unsigned pulse = v[0] + v[1], tnd = 3 * v[2] + 2 * v[3] + v[4];
  int sample = int(3144745u * pulse / (8128 + 100 * pulse) +
                   5356585u * tnd / (24329 + 100 * tnd));
  dc += (sample - dc) / 128;
  pending[0][count] = int16_t(std::clamp(sample - dc + expansion, -32768, 32767));
  for (unsigned i = 0; i < 5; i++)
    pending[i + 1][count] = int16_t(v[i] * (i == 4 ? 128 : 1024));
  if (++count == chunk) {
    count = 0;
    published = writing;
    writing.size = 0;
    recent = pending;
    ++frames;
  }
}
} // namespace NES
