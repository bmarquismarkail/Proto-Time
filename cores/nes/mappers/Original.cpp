#include "Mapper.hpp"
#include "TwoMe.hpp"
#include <algorithm>
namespace NES {
namespace {
struct Nrom final : Mapper {
  void init(Cartridge &c) const override {
    require(c.prgRom.size() <= 32768 && c.prgRam.size() <= 8192 &&
            c.chrRom.size() <= 8192 && !c.submapper);
  }
};
struct Uxrom : Mapper {
  void init(Cartridge &c) const override {
    require(c.prgRom.size() >= 32768 && c.chrRom.empty() && c.submapper <= 2);
  }
  size_t prg(const Cartridge &c, uint16_t a) const noexcept override {
    return a < 0x8000
               ? unmapped
               : (a < 0xc000 ? c.bank * 16384u : c.prgRom.size() - 16384) +
                     (a & 16383);
  }
  bool write(Cartridge &c, uint16_t a, uint8_t v,
             uint64_t) const noexcept override {
    if (a >= 0x8000)
      c.bank = c.submapper == 2 ? v & c.cpuRead(a) : v;
    return false;
  }
};
struct Un1rom final : Uxrom {
  bool write(Cartridge &c, uint16_t a, uint8_t v,
             uint64_t) const noexcept override {
    if (a >= 0x8000)
      c.bank = ((v & c.cpuRead(a)) >> 2) & 7;
    return false;
  }
};
struct CrazyClimber final : Uxrom {
  size_t prg(const Cartridge &c, uint16_t a) const noexcept override {
    if (a < 32768)
      return unmapped;
    return (a >= 0xc000 ? c.bank * 16384u : 0) + (a & 16383);
  }
};
struct ProtectedCnrom final : Mapper {
  void init(Cartridge &c) const override {
    require(c.prgRom.size() <= 32768 && c.chrRom.size() == 8192 &&
            (!c.submapper || (c.submapper >= 4 && c.submapper <= 7)));
  }
  bool write(Cartridge &c, uint16_t a, uint8_t v,
             uint64_t) const noexcept override {
    if (a >= 0x8000)
      c.bank = v & c.cpuRead(a) & 3;
    return false;
  }
  std::optional<uint8_t> ppuPeek(const Cartridge &c,
                                 uint16_t a) const noexcept override {
    // Old dumps omit the chip select wiring. Treat the two initial
    // protection reads as open bus before making pattern data available.
    if (a < 8192 && (c.submapper ? c.bank != (c.submapper & 3) : c.select < 2))
      return uint8_t(a | 1);
    return {};
  }
  void afterRead(Cartridge &c, uint16_t a, uint8_t) const noexcept override {
    if (a < 8192 && !c.submapper && c.select < 2)
      ++c.select;
  }
};
struct Cnrom final : Mapper {
  void init(Cartridge &c) const override {
    require(c.prgRom.size() <= 32768 && !c.chrRom.empty() && c.submapper <= 2);
  }
  size_t chr(const Cartridge &c, uint16_t a) const noexcept override {
    return c.bank * 8192u + a;
  }
  bool write(Cartridge &c, uint16_t a, uint8_t v,
             uint64_t) const noexcept override {
    if (a >= 0x8000)
      c.bank = c.submapper == 2 ? v & c.cpuRead(a) : v;
    return false;
  }
};
struct Mmc1 final : Mapper {
  bool storagePort(const Cartridge &c, uint16_t a) const noexcept override {
    return c.submapper == 6 && a >= 0x8000;
  }

  void init(Cartridge &c) const override {
    require((c.prgRom.size() <= 262144 ||
             (c.prgRom.size() == 524288 && c.chrRom.empty())) &&
            c.chrRom.size() <= 131072 && c.prgRam.size() <= 32768 &&
            (c.submapper <= 6));
    if (c.mapper == 155)
      require(!c.submapper);
    if (c.submapper == 6)
      TwoMe::init(c);
  }
  std::optional<uint8_t> peek(const Cartridge &c,
                              uint16_t a) const noexcept override {
    return c.submapper == 6 ? TwoMe::peek(c, a) : std::nullopt;
  }
  unsigned nt(const Cartridge &c, uint16_t a) const noexcept override {
    return mirror(c.control & 3, a);
  }
  size_t prg(const Cartridge &c, uint16_t a) const noexcept override {
    if (a < 0x8000)
      return unmapped;
    if (c.submapper == 5)
      return a & 32767;
    auto half = c.prgRom.size() == 524288 ? c.chr0 & 16 : 0;
    unsigned bank = c.bank & 15;
    switch ((c.control >> 2) & 3) {
    case 0:
    case 1:
      bank = (bank & 14) | ((a >> 14) & 1);
      break;
    case 2:
      if (a < 0xc000)
        bank = 0;
      break;
    case 3:
      if (a >= 0xc000)
        bank = std::min<size_t>(16, c.prgRom.size() / 16384) - 1;
      break;
    }
    if ((c.mapper == 155 || c.submapper == 3) && (c.bank & 16))
      bank = (bank & 7) | (c.bank & 8);
    return (half | bank) * 16384u + (a & 16383);
  }
  size_t ram(const Cartridge &c, uint16_t a, bool w) const noexcept override {
    if (c.submapper == 6)
      return TwoMe::ram(c, a, w);
    auto index = Mapper::ram(c, a, w);
    if (index == unmapped || c.prgRam.size() <= 8192)
      return index;
    return index + ((c.chr0 >> (c.prgRam.size() == 16384 ? 3 : 2)) & 3) * 8192u;
  }
  size_t chr(const Cartridge &c, uint16_t a) const noexcept override {
    if (c.submapper == 6)
      return a;
    if (c.control & 16)
      return (a < 4096 ? c.chr0 : c.chr1) * 4096u + (a & 4095);
    return (c.chr0 & 30) * 4096u + a;
  }
  bool write(Cartridge &c, uint16_t a, uint8_t v,
             uint64_t cycle) const noexcept override {
    if (a < 0x8000)
      return false;
    const bool consecutive = c.serialWritten && cycle - c.lastSerialCycle == 1;
    c.lastSerialCycle = cycle;
    c.serialWritten = 1;
    if (v & 128) {
      c.shift = 16;
      c.control |= 12;
    } else if (!consecutive) {
      bool complete = c.shift & 1;
      c.shift = (c.shift >> 1) | ((v & 1) << 4);
      if (complete) {
        switch ((a >> 13) & 3) {
        case 0:
          c.control = c.shift;
          break;
        case 1:
          c.chr0 = c.shift;
          break;
        case 2:
          c.chr1 = c.shift;
          break;
        case 3:
          c.bank = c.shift;
          c.ramControl =
              (c.bank & 16) && c.mapper != 155 && c.submapper != 3 ? 0 : 128;
          break;
        }
        c.shift = 16;
      }
    }
    if (c.submapper == 6)
      TwoMe::update(c);
    return true;
  }
  bool valid(const Cartridge &board,
             const CartridgeState &c) const noexcept override {
    if (board.submapper == 6 && !TwoMe::valid(c))
      return false;
    return c.shift && c.shift <= 31 && c.control <= 31 && c.chr0 <= 31 &&
           c.chr1 <= 31 && c.bank <= 31 && c.serialWritten <= 1 &&
           c.ramControl ==
               ((c.bank & 16) && board.mapper != 155 && board.submapper != 3
                    ? 0
                    : 128);
  }
};
struct Mmc3 : Mapper {
  void init(Cartridge &c) const override {
    require(c.prgRom.size() >= 32768 && c.prgRom.size() <= 524288 &&
            c.chrRom.size() <= 262144 && c.submapper <= 5);
  }
  size_t prg(const Cartridge &c, uint16_t a) const noexcept override {
    if (a < 0x8000)
      return unmapped;
    unsigned slot = (a >> 13) & 3;
    if ((c.select & 64) && !(slot & 1))
      slot ^= 2;
    auto page =
        slot < 2 ? c.banks[6 + slot] : c.prgRom.size() / 8192 - 1 - (3 - slot);
    return page * 8192u + (a & 8191);
  }
  size_t chr(const Cartridge &c, uint16_t a) const noexcept override {
    unsigned slot = (a >> 10) ^ ((c.select & 128) ? 4 : 0);
    unsigned page =
        slot < 4 ? c.banks[slot / 2] + (slot & 1) : c.banks[slot - 2];
    return page * 1024u + (a & 1023);
  }
  bool write(Cartridge &c, uint16_t a, uint8_t v,
             uint64_t) const noexcept override {
    switch (a & 0xe001) {
    case 0x8000:
      c.select = v & 0xc7;
      break;
    case 0x8001: {
      auto r = c.select & 7;
      c.banks[r] = r < 2 ? v & 254 : r >= 6 ? v & 63 : v;
      break;
    }
    case 0xa000:
      if (!c.fourScreen && c.submapper != 2)
        c.vertical = !(v & 1);
      break;
    case 0xa001:
      c.ramControl = v & 0xc0;
      break;
    case 0xc000:
      c.irqLatch = v;
      break;
    case 0xc001:
      c.irqCounter = 0;
      c.irqReload = 1;
      c.regs[0] = 0;
      break;
    case 0xe000:
      c.irqEnabled = c.irqPending = c.irqPollDelay = 0;
      break;
    case 0xe001:
      c.irqEnabled = 1;
      break;
    }
    return false;
  }
  void ppuTick(Cartridge &c, uint16_t, uint16_t, uint8_t,
               uint8_t) const noexcept override {
    if (c.irqPollDelay)
      --c.irqPollDelay;
    if (++c.dotPhase == 3) {
      c.dotPhase = 0;
      if (!c.a12 && c.lowClocks < 3)
        ++c.lowClocks;
    }
  }
  void address(Cartridge &c, uint16_t a) const noexcept override {
    bool high = a & 4096;
    bool clock = high && !c.a12 && c.lowClocks == 3;
    if (c.submapper == 3) {
      // MC-ACC uses a divide-by-eight prescaler on falling A12.
      clock = false;
      if (!high && c.a12) {
        clock = !c.regs[0];
        c.regs[0] = (c.regs[0] + 1) & 7;
      }
    }
    if (clock) {
      bool decrement = c.irqCounter && !c.irqReload;
      if (decrement)
        --c.irqCounter;
      else
        c.irqCounter = c.irqLatch;
      bool trigger = decrement || c.irqReload || c.submapper != 4;
      c.irqReload = 0;
      // Two PPU dots per fetch plus the CPU's one-cycle polling delay.
      if (trigger && !c.irqCounter && c.irqEnabled && !c.irqPending) {
        c.irqPending = 1;
        c.irqPollDelay = 5;
      }
    }
    c.a12 = high;
    if (high)
      c.lowClocks = 0;
  }
  bool valid(const Cartridge &,
             const CartridgeState &c) const noexcept override {
    return !(c.select & 0x38) && !(c.ramControl & 63) &&
           !((c.banks[0] | c.banks[1]) & 1) && c.banks[6] < 64 &&
           c.banks[7] < 64 && c.irqReload <= 1 &&
           (!c.irqReload || !c.irqCounter) && c.irqEnabled <= 1 &&
           c.irqPending <= c.irqEnabled && c.a12 <= 1 && c.lowClocks <= 3 &&
           (!c.a12 || !c.lowClocks) && c.dotPhase < 3 && c.irqPollDelay <= 5 &&
           (!c.irqPollDelay || c.irqPending);
  }
};

struct TxSrom final : Mmc3 {
  void init(Cartridge &c) const override {
    Mmc3::init(c);
    require(!c.submapper && !c.fourScreen && c.chrRom.size() <= 131072);
  }
  unsigned nt(const Cartridge &c, uint16_t a) const noexcept override {
    // CHR A17 drives CIRAM A10, independent of the $A000 mirror bit.
    return (Mmc3::chr(c, a & 4095) >> 17) & 1;
  }
};
struct Tqrom final : Mmc3 {
  void init(Cartridge &c) const override {
    Mmc3::init(c);
    require(!c.submapper && c.chrRom.size() == 65536 &&
            c.chrRam.size() == 8192);
  }
  size_t chr(const Cartridge &c, uint16_t a) const noexcept override {
    auto raw = Mmc3::chr(c, a);
    return raw & 65536 ? 65536 + (raw & 8191) : raw & 65535;
  }
  std::optional<uint8_t> ppuPeek(const Cartridge &c,
                                 uint16_t a) const noexcept override {
    if (a < 8192 && (chr(c, a) & 65536))
      return c.chrRam[chr(c, a) & 8191];
    return {};
  }
  bool ppuWrite(Cartridge &c, uint16_t a, uint8_t v) const noexcept override {
    if (a >= 8192)
      return false;
    if (chr(c, a) & 65536)
      c.chrRam[chr(c, a) & 8191] = v;
    return true;
  }
};
struct Mmc6 final : Mmc3 {
  void init(Cartridge &c) const override {
    Mmc3::init(c);
    require(c.prgRam.size() == 1024 || c.prgRam.empty());
    c.prgRam.resize(1024);
    if (c.battery)
      c.nvramSize = 1024;
  }
  bool write(Cartridge &c, uint16_t a, uint8_t v,
             uint64_t cycle) const noexcept override {
    if ((a & 0xe001) == 0x8000) {
      c.regs[1] = v & 32;
      if (!c.regs[1])
        c.regs[2] = 0;
    }
    if ((a & 0xe001) == 0xa001) {
      if (c.regs[1])
        c.regs[2] = v & 240;
      return true;
    }
    return Mmc3::write(c, a, v, cycle);
  }
  size_t ram(const Cartridge &c, uint16_t a, bool w) const noexcept override {
    if (a < 0x7000 || a >= 0x8000)
      return unmapped;
    auto flags = (c.regs[2] >> ((a & 512) ? 6 : 4)) & 3;
    return (flags & 2) && (!w || (flags & 1)) ? a & 1023 : unmapped;
  }
  std::optional<uint8_t> peek(const Cartridge &c,
                              uint16_t a) const noexcept override {
    if (a >= 0x7000 && a < 0x8000 && (c.regs[2] & 0xa0) &&
        ram(c, a, false) == unmapped)
      return 0;
    return {};
  }
  bool valid(const Cartridge &c,
             const CartridgeState &s) const noexcept override {
    return Mmc3::valid(c, s) && !(s.regs[1] & ~32) && !(s.regs[2] & 15) &&
           (s.regs[1] || !s.regs[2]);
  }
};
struct T9552 final : Mmc3 {
  // Permute the lines above 16 KiB PRG / 4 KiB CHR. Submapper 5 dumps
  // store pattern 2 in natural order. See https://www.nesdev.org/wiki/T9552
  template <size_t N>
  static size_t lines(size_t offset, unsigned shift,
                      const unsigned (&bits)[N]) {
    size_t out = offset & ~(((size_t(1) << N) - 1) << shift);
    for (unsigned i = 0; i < N; i++)
      out |= ((offset >> (shift + bits[i])) & 1) << (i + shift);
    return out;
  }
  size_t prg(const Cartridge &c, uint16_t a) const noexcept override {
    if (a < 0x8000)
      return unmapped;
    constexpr unsigned bits[][4] = {
        {2, 3, 1, 0}, {3, 2, 0, 1}, {0, 1, 2, 3}, {1, 0, 3, 2}};
    return lines(Mmc3::prg(c, a), 14, bits[c.regs[3] & 3]);
  }
  size_t chr(const Cartridge &c, uint16_t a) const noexcept override {
    constexpr unsigned bits[][6] = {{3, 0, 4, 5, 2, 1}, {2, 3, 1, 0, 5, 4},
                                    {0, 1, 2, 3, 4, 5}, {4, 2, 0, 1, 5, 3},
                                    {3, 1, 5, 4, 0, 2}, {2, 0, 3, 4, 5, 1},
                                    {1, 4, 2, 3, 0, 5}, {0, 3, 4, 5, 1, 2}};
    return lines(Mmc3::chr(c, a), 12, bits[c.regs[3] & 7]);
  }
  bool write(Cartridge &c, uint16_t a, uint8_t v,
             uint64_t cycle) const noexcept override {
    if ((a & 0xf000) == 0x5000) {
      c.regs[3] = v & 7;
      return true;
    }
    return Mmc3::write(c, a, v, cycle);
  }
};
} // namespace
const Mapper *originalMapper(uint16_t id, uint8_t sub) {
  static Nrom n;
  static Mmc1 m;
  static Uxrom u;
  static Cnrom c;
  static Mmc3 t;
  static Un1rom un1;
  static CrazyClimber crazy;
  static ProtectedCnrom protectedCn;
  static TxSrom tx;
  static Tqrom tq;
  static Mmc6 mmc6;
  static T9552 scrambled;
  switch (id) {
  case 94:
    return sub ? nullptr : &un1;
  case 180:
    return sub ? nullptr : &crazy;
  case 185:
    return &protectedCn;
  case 118:
    return &tx;
  case 119:
    return &tq;
  case 0:
    return &n;
  case 155:
  case 1:
    return &m;
  case 2:
    return &u;
  case 3:
    return &c;
  case 4:
    if (sub == 1)
      return &mmc6;
    if (sub == 5)
      return &scrambled;
    return &t;
  default:
    return nullptr;
  }
}
} // namespace NES
