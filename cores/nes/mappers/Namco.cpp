#include "Mapper.hpp"

namespace NES {
namespace {
// $8000..$DFFF selects twelve PPU pages, $E000..$F7FF three PRG pages.
// The last 8 KiB (including reset vectors) always comes from the end of PRG.
struct Namco : Mapper {
  void init(Cartridge &c) const override {
    require(c.prgRom.size() >= 32768 && c.prgRom.size() <= 524288 &&
            c.chrRom.size() <= 262144);
  }
  size_t prg(const Cartridge &c, uint16_t a) const noexcept override {
    if (a < 32768)
      return unmapped;
    auto page = a >= 0xe000 ? c.prgRom.size() / 8192 - 1
                            : c.regs[12 + ((a >> 13) & 3)] & 63;
    return page * 8192 + (a & 8191);
  }
  size_t chr(const Cartridge &c, uint16_t a) const noexcept override {
    return c.regs[(a >> 10) & 7] * 1024u + (a & 1023);
  }
  bool write(Cartridge &c, uint16_t a, uint8_t v,
             uint64_t) const noexcept override {
    if (a >= 32768)
      c.regs[(a - 32768) >> 11] = v;
    return a >= 32768;
  }
};
struct Namco210 final : Namco {
  static bool hasRam(const Cartridge &c) {
    return c.submapper == 1 ||
           (!c.submapper && (c.battery || (c.nes2 && !c.prgRam.empty())));
  }
  void init(Cartridge &c) const override {
    Namco::init(c);
    require(c.submapper <= 2);
  }
  size_t ram(const Cartridge &c, uint16_t a, bool w) const noexcept override {
    return hasRam(c) && (c.regs[8] & 1) ? Mapper::ram(c, a, w) : unmapped;
  }
  unsigned nt(const Cartridge &c, uint16_t a) const noexcept override {
    constexpr unsigned modes[] = {0, 2, 1, 3};
    return hasRam(c) ? Mapper::nt(c, a) : mirror(modes[c.regs[12] >> 6], a);
  }
};
struct Namco163 final : Namco {
  bool storagePort(const Cartridge &, uint16_t a) const noexcept override {
    return a >= 0x4800 && a < 0x5000;
  }

  // Keep internal audio RAM and battery RAM in a single persistent image.
  // The internal RAM precedes any external RAM and is never CPU-mapped
  // directly.
  void init(Cartridge &c) const override {
    Namco::init(c);
    require(c.submapper <= 5 && c.prgRam.size() <= 8192);
    if (c.submapper == 1) {
      c.prgRam.clear();
      c.nvramSize = 0;
    }
    c.prgRam.insert(c.prgRam.begin(), 128, 0);
    if (c.battery)
      c.nvramSize += 128;
    for (unsigned i = 0; i < 4; i++)
      c.regs[8 + i] = 0xe0 + Mapper::nt(c, i * 1024);
  }
  size_t ram(const Cartridge &c, uint16_t a, bool w) const noexcept override {
    if (a < 0x6000 || a >= 0x8000 || c.prgRam.size() <= 128)
      return unmapped;
    const auto protect = c.regs[15];
    if (w && ((protect & 240) != 64 || (protect & (1u << ((a >> 11) & 3)))))
      return unmapped;
    return 128 + (a - 0x6000) % (c.prgRam.size() - 128);
  }
  static unsigned page(const Cartridge &c, uint16_t a) {
    return c.regs[a < 8192 ? a >> 10 : 8 + ((a >> 10) & 3)];
  }
  static bool ciram(const Cartridge &c, uint16_t a) {
    return page(c, a) >= 224 &&
           (a >= 8192 || !(c.regs[13] & (a < 4096 ? 64 : 128)));
  }
  size_t chr(const Cartridge &c, uint16_t a) const noexcept override {
    return ciram(c, a) ? unmapped : Namco::chr(c, a);
  }
  unsigned nt(const Cartridge &c, uint16_t a) const noexcept override {
    return page(c, a) & 1;
  }
  std::optional<uint8_t> ppuPeek(const Cartridge &c,
                                 uint16_t a) const noexcept override {
    if (ciram(c, a))
      return c.nametables[nt(c, a) * 1024 + (a & 1023)];
    if (a < 8192)
      return {};
    const auto &data = c.chrRom.empty() ? c.chrRam : c.chrRom;
    return data.empty() ? 0
                        : data[(page(c, a) * 1024 + (a & 1023)) % data.size()];
  }
  bool ppuWrite(Cartridge &c, uint16_t a, uint8_t v) const noexcept override {
    if (ciram(c, a)) {
      c.nametables[nt(c, a) * 1024 + (a & 1023)] = v;
      return true;
    }
    if (a < 8192)
      return false;
    if (c.chrRom.empty() && !c.chrRam.empty())
      c.chrRam[(page(c, a) * 1024 + (a & 1023)) % c.chrRam.size()] = v;
    return true;
  }
  static void advance(Cartridge &c) {
    if (c.select & 128)
      c.select = 128 | ((c.select + 1) & 127);
  }
  std::optional<uint8_t> peek(const Cartridge &c,
                              uint16_t a) const noexcept override {
    switch (a & 0xf800) {
    case 0x4800:
      return c.prgRam[c.select & 127];
    case 0x5000:
      return c.counters[0] & 255;
    case 0x5800:
      return (c.counters[0] >> 8) | (c.irqEnabled << 7);
    default:
      return {};
    }
  }
  void read(Cartridge &c, uint16_t a, uint8_t) const noexcept override {
    if ((a & 0xf800) == 0x4800)
      advance(c);
  }
  bool write(Cartridge &c, uint16_t a, uint8_t v,
             uint64_t cycle) const noexcept override {
    switch (a & 0xf800) {
    case 0x4800:
      c.prgRam[c.select & 127] = v;
      advance(c);
      return true;
    case 0x5000:
      c.counters[0] = (c.counters[0] & 0x7f00) | v;
      c.irqPending = 0;
      return true;
    case 0x5800:
      c.counters[0] = (c.counters[0] & 255) | ((v & 127) << 8);
      c.irqEnabled = v >> 7;
      c.irqPending = 0;
      return true;
    case 0xf800:
      c.select = v;
      break;
    }
    return Namco::write(c, a, v, cycle);
  }
  static bool muted(const Cartridge &c) {
    return c.submapper == 1 || c.submapper == 2 || (c.regs[12] & 64);
  }
  void cpuTick(Cartridge &c) const noexcept override {
    if (c.irqEnabled) {
      if (c.counters[0] < 32767)
        ++c.counters[0];
      if (c.counters[0] == 32767)
        c.irqPending = 1;
    }
    if (muted(c) || ++c.counters[1] < 15)
      return;
    c.counters[1] = 0;
    auto &ram = c.prgRam;
    const unsigned channels = 1 + ((ram[127] >> 4) & 7);
    unsigned voice = c.counters[2] % channels;
    c.counters[2] = (voice + 1) % channels;
    auto r = ram.data() + 120 - 8 * voice;
    unsigned phase = r[1] | (r[3] << 8) | (r[5] << 16);
    unsigned frequency = r[0] | (r[2] << 8) | ((r[4] & 3) << 16);
    phase = (phase + frequency) % ((256u - (r[4] & 252)) << 16);
    r[1] = phase;
    r[3] = phase >> 8;
    r[5] = phase >> 16;
    auto index = ((phase >> 16) + r[6]) & 255;
    int wave = (ram[index >> 1] >> ((index & 1) * 4)) & 15;
    c.audio[0] = (wave - 8) * (r[7] & 15);
  }
  int16_t sample(const Cartridge &c) const noexcept override {
    static constexpr int gains[] = {48, 0, 0, 32, 52, 68};
    return muted(c) ? 0 : c.audio[0] * gains[c.submapper];
  }
  bool valid(const Cartridge &,
             const CartridgeState &s) const noexcept override {
    return s.irqEnabled <= 1 && s.counters[0] < 32768 && s.counters[1] < 15 &&
           s.counters[2] < 8 && s.audio[0] >= -120 && s.audio[0] <= 105;
  }
};
} // namespace
const Mapper *namcoMapper(uint16_t id) {
  static Namco163 n;
  static Namco210 p;
  if (id == 19)
    return &n;
  if (id == 210)
    return &p;
  return nullptr;
}
} // namespace NES
