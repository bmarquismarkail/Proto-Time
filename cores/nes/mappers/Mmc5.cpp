#include "Mapper.hpp"

// Register and bus behavior: https://www.nesdev.org/wiki/INES_Mapper_005
// Pulse clocks and PCM IRQ: https://www.nesdev.org/wiki/MMC5_audio
namespace NES {
namespace {
struct Mmc5 final : Mapper {
  // Keep the $51xx register file at its low byte. ExRAM uses the third
  // 1 KiB page of nametable storage, separate from physical CIRAM.
  enum Reg {
    PrgMode = 0,
    ChrMode,
    Protect1,
    Protect2,
    ExMode,
    Nt,
    Fill,
    Color,
    Prg = 0x13,
    Upper = 0x30,
    LastB,
    Split = 0x40,
    Scroll,
    SplitBank,
    Compare,
    Enable,
    Factor1,
    Factor2,
    InFrame,
    ScanIrq,
    Line,
    Matches,
    Idle,
    Reading,
    Background,
    Tall,
    Rendering,
    Attribute,
    SplitTile,
    SplitLine,
    Column,
    Extended,
    Pulse = 0x60,
    PcmMode = 0x70,
    Dac,
    PcmIrq,
    Channels,
    Length,
    Phase = Length + 2,
    Env = Phase + 2,
    Divider = Env + 2,
    Restart = Divider + 2
  };
  enum Count { PrevAddress, FrameClock, Timer0, Timer1, ChrPages };
  static constexpr size_t ex = 2048;
  static bool interrupt(const CartridgeState &c) {
    return (c.regs[ScanIrq] && c.regs[Enable]) || c.regs[PcmIrq];
  }
  void init(Cartridge &c) const override {
    require(c.prgRom.size() <= 1024 * 1024 && c.chrRom.size() <= 1024 * 1024 &&
            c.prgRam.size() <= 128 * 1024 && !c.submapper && !c.fourScreen);
    // Legacy headers commonly omit the second WRAM chip.
    if (!c.nes2 && c.prgRam.size() == 8192) {
      c.prgRam.resize(65536);
      if (c.battery)
        c.nvramSize = c.prgRam.size();
    }
    c.regs[PrgMode] = 3;
    c.regs[Prg + 4] = 0xff;
    c.regs[ExMode] = 3;
    c.regs[Nt] = c.vertical ? 0x50 : 0x44;
  }
  bool valid(const Cartridge &,
             const CartridgeState &c) const noexcept override {
    const auto &r = c.regs;
    if (r[PrgMode] > 3 || r[ChrMode] > 3 || r[Upper] > 3 || r[ExMode] > 3 ||
        r[Protect1] > 3 || r[Protect2] > 3 || (r[PcmMode] & 126) ||
        r[Channels] > 3 || r[Matches] > 3 || r[Idle] > 3 || r[Column] > 31 ||
        r[Color] > 3 || c.counters[FrameClock] >= 7424 ||
        c.counters[PrevAddress] > 0x3fff || c.irqPending != interrupt(c) ||
        c.irqPollDelay)
      return false;
    for (auto i : {LastB, InFrame, ScanIrq, Enable, Reading, Background, Tall,
                   Rendering, Attribute, SplitTile, PcmIrq})
      if (r[i] > 1)
        return false;
    for (unsigned i = 0; i < 12; ++i)
      if (c.counters[ChrPages + i] > 1023)
        return false;
    for (unsigned i = 0; i < 2; ++i)
      if (r[Phase + i] > 7 || r[Env + i] > 15 || r[Divider + i] > 15 ||
          r[Restart + i] > 1 || c.counters[Timer0 + i] > 4095)
        return false;
    return true;
  }
  struct Window {
    bool rom;
    size_t offset;
  };
  static Window window(const Cartridge &c, uint16_t a) {
    // The last 8K register of each combined group selects its aligned bank.
    unsigned slot = (a >> 13) - 3;
    unsigned mask = 0;
    if (slot) {
      if (!c.regs[PrgMode])
        mask = 3;
      else if (c.regs[PrgMode] == 1 || (c.regs[PrgMode] == 2 && slot <= 2))
        mask = 1;
    }
    auto index = slot ? ((slot - 1) | mask) + 1 : 0;
    auto value = c.regs[Prg + index];
    bool rom = index == 4 || (index && (value & 128));
    unsigned page = (value & (rom ? 127 : 15) & ~mask) | ((a >> 13) & mask);
    return {rom, page * 8192 + (a & 8191)};
  }
  size_t prg(const Cartridge &c, uint16_t a) const noexcept override {
    if (a < 0x8000)
      return unmapped;
    auto w = window(c, a);
    return w.rom ? w.offset : unmapped;
  }
  size_t ram(const Cartridge &c, uint16_t a,
             bool writing) const noexcept override {
    if (a < 0x6000 ||
        (writing && (c.regs[Protect1] != 2 || c.regs[Protect2] != 1)))
      return unmapped;
    auto w = window(c, a);
    return w.rom ? unmapped : w.offset;
  }
  static void pcm(Cartridge &c, uint8_t value) {
    if (value)
      c.regs[Dac] = value;
    else if (c.regs[PcmMode] & 128)
      c.regs[PcmIrq] = 1;
    c.irqPending = interrupt(c);
  }
  std::optional<uint8_t> peek(const Cartridge &c,
                              uint16_t a) const noexcept override {
    auto &r = c.regs;
    switch (a) {
    case 0x5010:
      return r[PcmIrq] << 7;
    case 0x5015:
      return (r[Length] != 0) | ((r[Length + 1] != 0) << 1);
    case 0x5204:
      return (r[InFrame] << 6) | (r[ScanIrq] << 7);
    case 0x5205:
      return uint8_t(r[Factor1] * r[Factor2]);
    case 0x5206:
      return (r[Factor1] * r[Factor2]) >> 8;
    }
    if (a >= 0x5c00 && a <= 0x5fff && r[ExMode] >= 2)
      return c.nametables[ex + (a & 1023)];
    return {};
  }
  void read(Cartridge &c, uint16_t a, uint8_t v) const noexcept override {
    auto &r = c.regs;
    if (a == 0x5204)
      r[ScanIrq] = 0;
    if (a == 0x5010)
      r[PcmIrq] = 0;
    if (a == 0xfffa || a == 0xfffb)
      r[InFrame] = r[Matches] = 0;
    if (a >= 0x8000 && a < 0xc000 && (r[PcmMode] & 1))
      pcm(c, v);
    c.irqPending = interrupt(c);
  }
  bool write(Cartridge &c, uint16_t a, uint8_t v,
             uint64_t) const noexcept override {
    auto &r = c.regs;
    if (a >= 0x6000)
      return false;
    if (a == 0x4014)
      r[InFrame] = r[Matches] = 0;
    if (a >= 0x5c00 && r[ExMode] != 3)
      c.nametables[ex + (a & 1023)] = (r[ExMode] == 2 || r[InFrame]) ? v : 0;
    if (a >= 0x5100 && a <= 0x5107)
      r[a & 7] = (a == 0x5105 || a == 0x5106) ? v : v & 3;
    if (a >= 0x5113 && a <= 0x5117)
      r[a & 255] = v;
    if (a >= 0x5120 && a <= 0x512b) {
      c.counters[ChrPages + a - 0x5120] = (r[Upper] << 8) | v;
      r[LastB] = a >= 0x5128;
    }
    if (a == 0x5130)
      r[Upper] = v & 3;
    if (a >= 0x5200 && a <= 0x5206)
      r[Split + (a & 7)] = a == 0x5204 ? v >> 7 : v;
    if (a >= 0x5000 && a <= 0x5007) {
      unsigned i = (a >> 2) & 1;
      r[Pulse + (a & 7)] = v;
      if ((a & 3) == 3) {
        static constexpr uint8_t lengths[] = {
            10, 254, 20, 2,  40, 4,  80, 6,  160, 8,  60, 10, 14, 12, 26, 14,
            12, 16,  24, 18, 48, 20, 96, 22, 192, 24, 72, 26, 16, 28, 32, 30};
        if (r[Channels] & (1 << i))
          r[Length + i] = lengths[v >> 3];
        r[Phase + i] = 0;
        r[Restart + i] = 1;
      }
    }
    if (a == 0x5015) {
      r[Channels] = v & 3;
      for (unsigned i = 0; i < 2; ++i)
        if (!(v & (1 << i)))
          r[Length + i] = 0;
    }
    if (a == 0x5010) {
      r[PcmMode] = v & 129;
      if (!(v & 128))
        r[PcmIrq] = 0;
    }
    if (a == 0x5011 && !(r[PcmMode] & 1))
      pcm(c, v);
    c.irqPending = interrupt(c);
    return true;
  }

  unsigned nt(const Cartridge &c, uint16_t a) const noexcept override {
    return (c.regs[Nt] >> ((a >> 10 & 3) * 2)) & 3;
  }
  std::optional<uint8_t> ppuPeek(const Cartridge &c,
                                 uint16_t a) const noexcept override {
    if (a < 0x2000)
      return {};
    const auto &r = c.regs;
    if (r[Background]) {
      if (r[SplitTile]) {
        unsigned x = r[Column], y = r[SplitLine] >> 3;
        if (!r[Attribute])
          return c.nametables[ex + y * 32 + x];
        auto attr = c.nametables[ex + 960 + (y >> 2) * 8 + (x >> 2)];
        return ((attr >> ((y & 2) * 2 + (x & 2))) & 3) * 85;
      }
      if (r[Attribute] && r[ExMode] == 1)
        return (r[Extended] >> 6) * 85;
    }
    auto table = nt(c, a);
    if (table == 2 && r[ExMode] >= 2)
      return 0;
    if (table == 3)
      return (a & 1023) >= 960 ? r[Color] * 85 : r[Fill];
    return {};
  }
  bool ppuWrite(Cartridge &c, uint16_t a, uint8_t) const noexcept override {
    return a >= 0x2000 &&
           (nt(c, a) == 3 || (nt(c, a) == 2 && c.regs[ExMode] >= 2));
  }
  size_t chr(const Cartridge &c, uint16_t a) const noexcept override {
    const auto &r = c.regs;
    if (r[Background]) {
      if (r[SplitTile])
        return r[SplitBank] * 4096 + (a & 0xff8) + (r[SplitLine] & 7);
      if (r[ExMode] == 1)
        return ((r[Upper] << 6) | (r[Extended] & 63)) * 4096 + (a & 4095);
    }
    const unsigned size = 8192 >> r[ChrMode];
    const auto slot = (a | (size - 1)) >> 10;
    bool useB = r[Tall] && (r[Rendering] ? r[Background] : r[LastB]);
    auto page = c.counters[ChrPages + (useB ? 8 + (slot & 3) : slot)];
    return page * size + (a & (size - 1));
  }
  void ppuTick(Cartridge &c, uint16_t line, uint16_t dot, uint8_t ctrl,
               uint8_t mask) const noexcept override {
    auto &r = c.regs;
    r[Tall] = (ctrl & 32) != 0;
    bool rendering = (mask & 24) && (line < 240 || line == 261);
    r[Rendering] = rendering;
    r[Background] =
        rendering && ((dot >= 1 && dot <= 256) || (dot >= 321 && dot <= 336));
    r[Attribute] = r[Background] && (dot & 7) == 3;
    if (!rendering)
      r[InFrame] = r[Matches] = 0;
    if (!r[Background] || (dot & 7) != 1)
      return;
    // Slots 0 and 1 are prefetched at the end of the preceding scanline.
    unsigned x = dot >= 321 ? (dot - 321) / 8 : (dot - 1) / 8 + 2;
    unsigned y = (dot >= 321 ? (line == 261 ? 0 : line + 1) : line) + r[Scroll];
    if (r[Scroll] >= 240)
      y &= 255;
    else
      y %= 240;
    r[Column] = x & 31;
    r[SplitLine] = y;
    r[SplitTile] =
        r[ExMode] <= 1 && (r[Split] & 128) && x < 32 &&
        ((r[Split] & 64) ? x >= (r[Split] & 31) : x < (r[Split] & 31));
  }
  void afterRead(Cartridge &c, uint16_t a, uint8_t) const noexcept override {
    auto &r = c.regs;
    r[Reading] = 1;
    if (r[Matches] == 3) {
      if (!r[InFrame]) {
        r[InFrame] = 1;
        r[Line] = 0;
      } else if (++r[Line] == r[Compare] && r[Compare])
        r[ScanIrq] = 1;
      r[Matches] = 0;
      c.irqPending = interrupt(c);
    }
    if (a >= 0x2000 && a < 0x3000) {
      if (r[Background] && !r[Attribute])
        r[Extended] = c.nametables[ex + (a & 1023)];
      r[Matches] = a == c.counters[PrevAddress] ? r[Matches] + 1 : 1;
    } else
      r[Matches] = 0;
    c.counters[PrevAddress] = a & 0x3fff;
  }
  void cpuTick(Cartridge &c) const noexcept override {
    auto &r = c.regs;
    if (r[Reading])
      r[Idle] = r[Reading] = 0;
    else if (r[Idle] < 3 && ++r[Idle] == 3)
      r[InFrame] = r[Matches] = 0;
    bool clock = ++c.counters[FrameClock] == 7424;
    if (clock)
      c.counters[FrameClock] = 0;
    for (unsigned i = 0; i < 2; ++i) {
      auto base = Pulse + i * 4;
      auto &timer = c.counters[Timer0 + i];
      if (!timer) {
        timer = 2 * (r[base + 2] + 256 * (r[base + 3] & 7)) + 1;
        r[Phase + i] = (r[Phase + i] + 1) & 7;
      } else
        --timer;
      if (!clock)
        continue;
      if (r[Length + i] && !(r[base] & 32))
        --r[Length + i];
      if (r[Restart + i]) {
        r[Restart + i] = 0;
        r[Env + i] = 15;
      } else if (r[Divider + i]) {
        --r[Divider + i];
        continue;
      } else if (r[Env + i])
        --r[Env + i];
      else if (r[base] & 32)
        r[Env + i] = 15;
      r[Divider + i] = r[base] & 15;
    }
  }
  int16_t sample(const Cartridge &c) const noexcept override {
    static constexpr uint8_t duty[] = {2, 6, 30, 249};
    auto &r = c.regs;
    int level = 0;
    for (unsigned i = 0; i < 2; ++i) {
      auto vol = r[Pulse + i * 4];
      if (!r[Length + i])
        continue;
      int amplitude = (vol & 16) ? vol & 15 : r[Env + i];
      level +=
          ((duty[vol >> 6] >> r[Phase + i]) & 1 ? 1 : -1) * amplitude * 100;
    }
    if (r[Dac])
      level += (128 - int(r[Dac])) * 23;
    return int16_t(level);
  }
};
} // namespace
const Mapper *mmc5Mapper(uint16_t id) {
  static const Mmc5 board;
  return id == 5 ? &board : nullptr;
}
} // namespace NES
