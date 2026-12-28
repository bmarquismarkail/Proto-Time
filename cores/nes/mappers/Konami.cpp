#include "Mapper.hpp"
#include "VrcIrq.hpp"
#include <algorithm>

namespace NES {
namespace {
// https://www.nesdev.org/wiki/VRC6 and /VRC6_audio
struct Vrc6 final : Mapper {
  // Three sets of four audio registers, followed by duty/saw positions
  // and the saw accumulator. counters[0..2] hold period dividers.
  static constexpr int position = 12, saw = 15;
  void init(Cartridge &c) const override {
    require(!c.submapper && c.prgRom.size() >= 32768 &&
            c.prgRom.size() <= 262144 && c.chrRom.size() <= 262144 &&
            c.prgRam.size() <= 8192);
    c.control = c.headerVertical ? 0x20 : 0x24;
    c.ramControl = 0;
    c.regs[position] = c.regs[position + 1] = 15;
  }
  bool valid(const Cartridge &,
             const CartridgeState &s) const noexcept override {
    return VrcIrq::valid(s) && s.bank < 16 && s.select < 32 &&
           s.ramControl == (s.control & 128) && s.regs[position] < 16 &&
           s.regs[position + 1] < 16 && s.regs[position + 2] < 14 &&
           s.counters[0] < 4096 && s.counters[1] < 4096 && s.counters[2] < 4096;
  }
  size_t prg(const Cartridge &c, uint16_t a) const noexcept override {
    if (a < 0x8000)
      return unmapped;
    if (a < 0xc000)
      return c.bank * 16384 + (a & 16383);
    return (a >= 0xe000 ? c.prgRom.size() - 8192 : c.select * 8192) +
           (a & 8191);
  }
  size_t chr(const Cartridge &c, uint16_t a) const noexcept override {
    auto i = a >> 10, mode = c.control & 3;
    bool pair = mode == 1 || (mode >= 2 && i >= 4);
    unsigned page = c.banks[pair ? (i / 2 + (mode == 1 ? 0 : 2)) : i];
    if (pair && (c.control & 32))
      page = (page & 254) | (i & 1);
    return page * 1024 + (a & 1023);
  }
  static unsigned ntPage(const Cartridge &c, uint16_t a) {
    unsigned slot = (a >> 10) & 3, mode = c.control & 3,
             m = (c.control >> 2) & 3;
    if (mode == 1)
      return c.banks[4 + slot];
    unsigned index = (mode >= 2) ^ (m & 1) ? slot & 1 : slot >> 1;
    unsigned page = c.banks[6 + index];
    if (!(c.control & 32) || mode == 2)
      return page;
    unsigned low = mode == 0 ? mirror(m ^ 2, a)
                             : (m < 2 ? (m ? slot & 1 : slot >> 1) : 3 - m);
    return (page & 254) | low;
  }
  unsigned nt(const Cartridge &c, uint16_t a) const noexcept override {
    return ntPage(c, a) & 1;
  }
  std::optional<uint8_t> ppuPeek(const Cartridge &c,
                                 uint16_t a) const noexcept override {
    if (a >= 0x2000 && (c.control & 16) && !c.chrRom.empty())
      return c.chrRom[(ntPage(c, a) * 1024 + (a & 1023)) % c.chrRom.size()];
    return {};
  }
  bool ppuWrite(Cartridge &c, uint16_t a, uint8_t) const noexcept override {
    return a >= 0x2000 && (c.control & 16) && !c.chrRom.empty();
  }
  bool write(Cartridge &c, uint16_t a, uint8_t v,
             uint64_t) const noexcept override {
    if (a < 0x8000)
      return false;
    const unsigned reg =
        c.mapper == 24 ? a & 3 : ((a & 1) << 1) | ((a & 2) >> 1);
    const unsigned port = a >> 12;
    if (port == 8)
      c.bank = v & 15;
    else if (port == 11 && reg == 3) {
      c.control = v;
      c.ramControl = v & 128;
    } else if (port < 12) {
      unsigned i = port - 9;
      if (reg != 3 || i == 0)
        c.regs[4 * i + reg] = v;
      if (reg == 2 && !(v & 128)) {
        c.regs[position + i] = i == 2 ? 0 : 15;
        if (i == 2)
          c.regs[saw] = 0;
      }
    } else if (port == 12)
      c.select = v & 31;
    else if (port < 15)
      c.banks[(port - 13) * 4 + reg] = v;
    else if (reg == 0)
      c.irqLatch = v;
    else if (reg == 1)
      VrcIrq::control(c, v);
    else if (reg == 2)
      VrcIrq::ack(c);
    return true;
  }
  void cpuTick(Cartridge &c) const noexcept override {
    VrcIrq::tick(c);
    auto &r = c.regs;
    if (r[3] & 1)
      return;
    const unsigned shift = (r[3] & 4) ? 8 : r[3] & 2 ? 4 : 0;
    for (unsigned i = 0; i < 3; ++i) {
      const auto *ch = &r[4 * i];
      if (!(ch[2] & 128))
        continue;
      if (c.counters[i]) {
        --c.counters[i];
        continue;
      }
      c.counters[i] = (ch[1] | ((ch[2] & 15) << 8)) >> shift;
      auto &step = r[position + i];
      if (i < 2)
        step = (step + 15) & 15;
      else if (++step == 14)
        r[saw] = step = 0;
      else if (!(step & 1))
        r[saw] += ch[0] & 63;
    }
  }
  int16_t sample(const Cartridge &c) const noexcept override {
    auto &r = c.regs;
    unsigned sum = r[saw] >> 3;
    for (int i = 0; i < 2; ++i)
      if ((r[4 * i + 2] & 128) &&
          ((r[4 * i] & 128) || r[position + i] <= (r[4 * i] >> 4)))
        sum += r[4 * i] & 15;
    return -int(sum) * 100;
  }
};

// Register layout, multiplier factors and instrument ROM parameters from
// https://www.nesdev.org/wiki/VRC7_audio. Operator 0 modulates operator 1.
// The FM path uses integer phase and attenuation throughout. The envelope
// timing, key scaling and waveform use approximations to the analog output.
struct Vrc7 final : Mapper {
  static constexpr uint8_t instruments[15][8] = {
      {3, 33, 5, 6, 232, 129, 66, 39},    {19, 65, 20, 13, 216, 246, 35, 18},
      {17, 17, 8, 8, 250, 178, 32, 18},   {49, 97, 12, 7, 168, 100, 97, 39},
      {50, 33, 30, 6, 225, 118, 1, 40},   {2, 1, 6, 0, 163, 226, 244, 244},
      {33, 97, 29, 7, 130, 129, 17, 7},   {35, 33, 34, 23, 162, 114, 1, 23},
      {53, 17, 37, 0, 64, 115, 114, 1},   {181, 1, 15, 15, 168, 165, 81, 2},
      {23, 193, 36, 7, 248, 248, 34, 18}, {113, 35, 17, 6, 101, 116, 24, 22},
      {1, 2, 211, 5, 201, 149, 3, 2},     {97, 99, 12, 0, 148, 192, 51, 246},
      {33, 114, 13, 0, 193, 213, 86, 6}};
  static constexpr unsigned divider = 12, tremolo = 13, env = 14, vibrato = 26;
  static constexpr unsigned stage = 64;
  enum Stage { Off, Attack, Decay, Hold, Release };
  static constexpr unsigned silent = 128u << 16; // units of 0.375 dB in Q16
  void init(Cartridge &c) const override {
    require(c.submapper <= 2 && c.prgRom.size() >= 32768 &&
            c.prgRom.size() <= 524288 && c.chrRom.size() <= 262144 &&
            c.prgRam.size() <= 8192);
    c.control = c.headerVertical ? 0 : 1;
    c.ramControl = 0;
  }
  bool valid(const Cartridge &c,
             const CartridgeState &s) const noexcept override {
    if ((c.submapper == 1 || (s.control & 64)) &&
        std::any_of(s.audio.begin(), s.audio.begin() + 12,
                    [](auto v) { return v != 0; }))
      return false;
    if (!VrcIrq::valid(s) || s.ramControl != (s.control & 128) ||
        s.bank >= 64 || s.chr0 >= 64 || s.chr1 >= 64 ||
        s.counters[divider] >= 36)
      return false;
    for (unsigned j = 0; j < 12; ++j)
      if (s.regs[stage + j] > Release || s.counters[env + j] > silent ||
          s.audio[j] < -4096 || s.audio[j] > 4096)
        return false;
    return true;
  }
  size_t prg(const Cartridge &c, uint16_t a) const noexcept override {
    if (a < 0x8000)
      return unmapped;
    if (a >= 0xe000)
      return c.prgRom.size() - 8192 + (a & 8191);
    return (a < 0xa000   ? c.bank
            : a < 0xc000 ? c.chr0
                         : c.chr1) *
               8192 +
           (a & 8191);
  }
  size_t chr(const Cartridge &c, uint16_t a) const noexcept override {
    return c.banks[a >> 10] * 1024 + (a & 1023);
  }
  unsigned nt(const Cartridge &c, uint16_t a) const noexcept override {
    return mirror((c.control & 3) ^ 2, a);
  }
  static void sound(Cartridge &c, uint8_t v) {
    auto &r = c.regs;
    unsigned reg = c.select;
    if (reg >= 64)
      return;
    if (reg >= 32 && reg < 38 && ((v ^ r[reg]) & 16)) {
      unsigned op = 2 * (reg - 32);
      if (v & 16) {
        for (unsigned j = op; j <= op + 1; ++j) {
          c.counters[j] = 0;
          c.audio[j] = 0;
          c.counters[env + j] = silent;
          r[stage + j] = Attack;
        }
      } else {
        r[stage + op + 1] = Release;
        unsigned patch = r[reg + 16] >> 4;
        if (!((patch ? instruments[patch - 1][0] : r[0]) & 32))
          r[stage + op] = Release;
      }
    }
    r[reg] = v;
  }
  bool write(Cartridge &c, uint16_t a, uint8_t v,
             uint64_t) const noexcept override {
    if (a < 0x8000)
      return false;
    const unsigned port = a >> 12;
    const bool high = a & (c.submapper == 1 ? 8 : c.submapper == 2 ? 16 : 24);
    if (port == 8)
      (high ? c.chr0 : c.bank) = v & 63;
    else if (port == 9) {
      if (!high)
        c.chr1 = v & 63;
      else if (c.submapper != 1 && !(c.control & 64) && (a & 16)) {
        if (a & 32)
          sound(c, v);
        else
          c.select = v;
      }
    } else if (port < 14)
      c.banks[2 * (port - 10) + high] = v;
    else if (port == 14) {
      if (high)
        c.irqLatch = v;
      else {
        c.control = v;
        c.ramControl = v & 128;
        if (v & 64) {
          std::fill_n(c.regs.begin(), stage + 12, 0);
          std::fill_n(c.counters.begin(), env + 12, 0);
          c.audio.fill(0);
          c.select = 0;
        }
      }
    } else if (high)
      VrcIrq::ack(c);
    else
      VrcIrq::control(c, v);
    return true;
  }

  // Smooth rational approximation on the positive half cycle, reflected
  // for the negative half. Input wraps at 2^20, output is Q12.
  static int wave(uint32_t phase, bool rectified) {
    int x = (phase >> 10) & 1023;
    if (rectified && x >= 512)
      return 0;
    int t = (x & 511) * (512 - (x & 511));
    int magnitude = 16384 * t / (5 * 65536 - t);
    return x >= 512 ? -magnitude : magnitude;
  }

  static unsigned attenuation(Cartridge &c, unsigned j, const uint8_t *patch,
                              unsigned key) {
    auto &state = c.regs[stage + j];
    auto &level = c.counters[env + j];
    unsigned op = j & 1, control = patch[op], ad = patch[4 + op],
             sr = patch[6 + op];
    auto rate = [&](unsigned n) {
      if (!n)
        return 0u;
      unsigned speed = std::min(63u, 4 * n + ((control & 16) ? key : key >> 2));
      return (3u + (speed & 3)) << (speed >> 2);
    };
    if (state == Attack) {
      auto step = rate(ad >> 4) * (1 + (level >> 17));
      level = (ad >= 240 || step >= level) ? 0 : level - step;
      if (!level)
        state = Decay;
    } else if (state == Decay) {
      level = std::min(silent, level + rate(ad & 15));
      if (level >= ((sr >> 4) << 19))
        state = (control & 32) ? Hold : Release;
    } else if (state == Release) {
      auto rr = c.regs[32 + j / 2] & 32 ? 5 : sr & 15;
      level = std::min(silent, level + rate(rr));
      if (level == silent)
        state = Off;
    }
    return state == Off ? 128 : level >> 16;
  }

  static int oscillator(Cartridge &c, unsigned j, const uint8_t *p,
                        int modulation) {
    static constexpr unsigned factors[] = {1,  2,  4,  6,  8,  10, 12, 14,
                                           16, 18, 20, 20, 24, 24, 30, 30};
    unsigned i = j / 2, op = j & 1, ctrl = c.regs[32 + i],
             octave = (ctrl >> 1) & 7;
    unsigned f = c.regs[16 + i] + ((ctrl & 1) << 8);
    unsigned step = (f << octave) * factors[p[op] & 15];
    static constexpr int pitch[] = {0, 4, 8, 4, 0, -4, -8, -4};
    if (p[op] & 64)
      step += int(step) * pitch[(c.counters[vibrato] >> 10) & 7] / 1024;
    c.counters[j] += step;
    unsigned loss = attenuation(c, j, p, octave * 2 + (f >> 8));
    if (c.regs[15] & 4) {
      c.counters[j] = 0;
      return 0;
    }
    if (c.regs[15] & 1)
      loss = 0;
    loss += op ? (c.regs[48 + i] & 15) * 8 : (p[2] & 63) * 2;
    unsigned scale = p[2 + op] >> 6;
    if (scale)
      loss += std::max(0, int(16 * octave + f / 32) - 64) >> (3 - scale);
    if (p[op] & 128) {
      auto position = (c.counters[tremolo] >> 6) % 210;
      loss += std::min(position, 210 - position) / 8;
    }
    if (loss >= 128)
      return 0;
    int w = wave(c.counters[j] + modulation, p[3] & (8 << op));
    return w * (32 - int(loss & 15)) / (32 << (loss >> 4));
  }

  void cpuTick(Cartridge &c) const noexcept override {
    VrcIrq::tick(c);
    if (c.submapper == 1 || (c.control & 64) || ++c.counters[divider] < 36)
      return;
    c.counters[divider] = 0;
    const unsigned test = c.regs[15];
    if (test & 2)
      c.counters[tremolo] = c.counters[vibrato] = 0;
    else {
      c.counters[tremolo] += test & 8 ? 64 : 1;
      c.counters[vibrato] += test & 8 ? 1024 : 1;
    }
    for (unsigned i = 0; i < 6; ++i) {
      unsigned j = i * 2;
      if (!c.regs[stage + j + 1] && !(test & 1)) {
        c.audio[j + 1] = 0;
        continue;
      }
      unsigned id = c.regs[48 + i] >> 4;
      auto *patch = id ? instruments[id - 1] : c.regs.data();
      unsigned feedback = patch[3] & 7;
      int mod =
          oscillator(c, j, patch, feedback ? c.audio[j] * (1 << feedback) : 0);
      c.audio[j] = mod;
      c.audio[j + 1] = oscillator(c, j + 1, patch, mod * 256);
    }
  }
  int16_t sample(const Cartridge &c) const noexcept override {
    if (c.submapper == 1 || (c.control & 64))
      return 0;
    int sum = 0;
    for (unsigned i = 1; i < 12; i += 2)
      sum += c.audio[i];
    return sum / 4;
  }
};
} // namespace

const Mapper *konamiMapper(uint16_t id) {
  static const Vrc6 six;
  static const Vrc7 seven;
  if (id == 24 || id == 26)
    return &six;
  return id == 85 ? &seven : nullptr;
}
} // namespace NES
