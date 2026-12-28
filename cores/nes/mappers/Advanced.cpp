#include "Mapper.hpp"
#include "VrcIrq.hpp"
#include <algorithm>

namespace NES {
namespace {
// Most of these boards select CIRAM A10 from PPU A10, A11, ground or Vcc.
struct Banked : Mapper {
  unsigned nt(const Cartridge &c, uint16_t a) const noexcept override {
    return mirror(c.control ^ 2, a);
  }
  size_t chr(const Cartridge &c, uint16_t a) const noexcept override {
    return c.banks[a >> 10] * 1024u + (a & 1023);
  }
  static void setup(Cartridge &c) {
    require(c.prgRom.size() >= 16384 && c.prgRom.size() % 8192 == 0);
    c.control = !c.vertical;
    c.ramControl = 0;
  }
  static void half(uint8_t &dst, uint8_t data, bool high) {
    dst = high ? (dst & 15) | (data << 4) : (dst & 240) | (data & 15);
  }
};

// https://www.nesdev.org/wiki/VRC2_and_VRC4
struct Vrc2 : Banked {
  static bool simple(const Cartridge &c) {
    return c.mapper == 22 || c.submapper == 3;
  }
  void init(Cartridge &c) const override {
    require(c.prgRom.size() <= 256 * 1024 &&
            c.chrRom.size() <= (simple(c) ? 256 : 512) * 1024u);
    require(c.submapper <= (c.mapper == 22 ? 0 : c.mapper == 21 ? 2 : 3));
    setup(c);
    if (simple(c) && (c.nes2 || c.battery) && !c.prgRam.empty())
      c.ramControl = 0x80;
  }
  static unsigned pins(const Cartridge &c, uint16_t a) {
    // Legacy headers combine disjoint pin pairs within a mapper number.
    const unsigned lo = c.mapper == 21 ? 1 : 0, hi = c.mapper == 21 ? 6 : 2;
    unsigned bits = c.submapper == 2 ? 0 : (a >> lo) & 3;
    if (c.submapper == 2 || (!c.submapper && c.mapper != 22))
      bits |= (a >> hi) & 3;
    return c.mapper == 25 || c.mapper == 22 ? ((bits & 1) << 1) | (bits >> 1)
                                            : bits;
  }
  size_t prg(const Cartridge &c, uint16_t a) const noexcept override {
    if (a < 0x8000)
      return unmapped;
    unsigned slot = (a >> 13) & 3;
    if (c.regs[2] && !(slot & 1))
      slot ^= 2;
    return (slot < 2 ? c.regs[slot] : c.prgRom.size() / 8192 - (4 - slot)) *
               8192 +
           (a & 8191);
  }
  size_t chr(const Cartridge &c, uint16_t a) const noexcept override {
    unsigned i = a >> 10;
    unsigned page = c.banks[i] | (c.regs[4 + i] << 8);
    return (page >> (c.mapper == 22)) * 1024 + (a & 1023);
  }
  size_t ram(const Cartridge &c, uint16_t a, bool w) const noexcept override {
    if (c.prgRam.size() == 2048 && a >= 0x7000)
      return unmapped;
    return Mapper::ram(c, a, w);
  }
  std::optional<uint8_t> peek(const Cartridge &c,
                              uint16_t a) const noexcept override {
    if (a >= 0x6000 && a < 0x7000 && !c.ramControl &&
        (simple(c) || (!c.submapper && c.mapper != 21)))
      return ((a >> 8) & 0xfe) | c.regs[3];
    return {};
  }
  bool write(Cartridge &c, uint16_t a, uint8_t v,
             uint64_t) const noexcept override {
    if (a < 0x8000) {
      if (a >= 0x6000 && a < 0x7000 && !c.ramControl &&
          (simple(c) || (!c.submapper && c.mapper != 21)))
        c.regs[3] = v & 1;
      return false;
    }
    unsigned reg = pins(c, a);
    switch (a >> 12) {
    case 8:
      c.regs[0] = v & 31;
      break;
    case 10:
      c.regs[1] = v & 31;
      break;
    case 9:
      if (simple(c))
        c.control = v & 1;
      else if (!reg)
        c.control = v & 3;
      else if (reg == 2) {
        c.regs[2] = (v >> 1) & 1;
        c.ramControl = (v & 1) << 7;
      }
      break;
    case 15:
      if (!simple(c)) {
        if (reg < 2)
          half(c.irqLatch, v, reg);
        else if (reg == 2)
          VrcIrq::control(c, v);
        else
          VrcIrq::ack(c);
      }
      break;
    default: {
      unsigned i = ((a >> 12) - 11) * 2 + (reg >> 1);
      half(c.banks[i], v, reg & 1);
      if ((reg & 1) && !simple(c))
        c.regs[4 + i] = (v >> 4) & 1;
    }
    }
    return true;
  }
  bool valid(const Cartridge &c,
             const CartridgeState &s) const noexcept override {
    return s.control <= 3 && s.regs[0] <= 31 && s.regs[1] <= 31 &&
           s.regs[2] <= 1 && s.regs[3] <= 1 &&
           std::all_of(s.regs.begin() + 4, s.regs.begin() + 12,
                       [](auto b) { return b <= 1; }) &&
           (!simple(c) || (!s.irqEnabled && !s.irqPending && !s.regs[2])) &&
           VrcIrq::valid(s);
  }
};
struct Vrc4 final : Vrc2 {
  void cpuTick(Cartridge &c) const noexcept override {
    if (!simple(c))
      VrcIrq::tick(c);
  }
};

// https://www.nesdev.org/wiki/INES_Mapper_018
struct Jaleco final : Banked {
  void init(Cartridge &c) const override {
    require(!c.submapper && c.prgRom.size() <= 524288 &&
            c.chrRom.size() <= 262144);
    setup(c);
  }
  size_t prg(const Cartridge &c, uint16_t a) const noexcept override {
    if (a < 0x8000)
      return unmapped;
    return (a >= 0xe000 ? c.prgRom.size() - 8192
                        : c.regs[(a >> 13) & 3] * 8192u) +
           (a & 8191);
  }
  bool write(Cartridge &c, uint16_t a, uint8_t v,
             uint64_t) const noexcept override {
    if (a < 0x8000)
      return false;
    unsigned sub = a & 3;
    if (a < 0xa000) {
      unsigned i = ((a >> 11) & 2) + (sub >> 1);
      if (i < 3) {
        half(c.regs[i], v, sub & 1);
        c.regs[i] &= 63;
      } else if (sub == 2)
        c.ramControl = (v & 1) ? ((v & 2) ? 0x80 : 0xc0) : 0;
    } else if (a < 0xe000)
      half(c.banks[((a - 0xa000) >> 12) * 2 + (sub >> 1)], v, sub & 1);
    else if (a < 0xf000) {
      auto &latch = c.counters[1];
      latch = (latch & ~(15u << (sub * 4))) | ((v & 15u) << (sub * 4));
    } else
      switch (sub) {
      case 0:
        c.counters[0] = c.counters[1];
        c.irqPending = 0;
        break;
      case 1:
        c.irqEnabled = v & 1;
        c.regs[3] = v & 14;
        c.irqPending = 0;
        break;
      case 2:
        c.control = (v & 3) ^ ((v & 3) < 2);
        break;
      case 3:
        c.regs[4] = v;
        break; // Optional external speech IC control pins.
      }
    return true;
  }
  void cpuTick(Cartridge &c) const noexcept override {
    if (!c.irqEnabled)
      return;
    unsigned size = c.regs[3];
    unsigned mask = size & 8 ? 15 : size & 4 ? 255 : size & 2 ? 4095 : 65535;
    auto &timer = c.counters[0];
    if (!(timer & mask))
      c.irqPending = 1;
    timer = (timer & ~mask) | ((timer - 1) & mask);
  }
  bool valid(const Cartridge &,
             const CartridgeState &s) const noexcept override {
    return s.control <= 3 && s.regs[3] <= 14 && !(s.regs[3] & 1) &&
           s.counters[0] <= 65535 && s.counters[1] <= 65535;
  }
};

// Bandai 24C02/X24C01 serial lines. Each EEPROM keeps its own shift register,
// ACK phase and address across repeated starts and mid-byte save states.
struct Serial {
  enum Field { Clock, Data, Output, Mode, Count, Byte, Address, Next, Width };
  enum Phase { Idle, Select, Word, Write, Ack, Read, MasterAck };
  static bool valid(const uint8_t *r) {
    return r[Clock] <= 1 && r[Data] <= 1 && r[Output] <= 1 &&
           r[Mode] <= MasterAck && r[Count] <= 8 && r[Next] <= MasterAck;
  }
  static void drive(uint8_t *r, uint8_t *memory, bool small, bool clock,
                    bool data) {
    const unsigned mask = small ? 127 : 255;
    auto &mode = r[Mode];
    auto &count = r[Count];
    auto &address = r[Address];
    if (clock && r[Clock] && data != r[Data]) {
      mode = data ? Idle : Select;
      r[Output] = 1;
      r[Byte] = count = 0;
    } else if (clock && !r[Clock]) {
      if (mode == Read)
        ++count;
      else if (mode == MasterAck)
        r[Next] = data ? Idle : Read;
      else if (mode != Idle && mode != Ack) {
        r[Byte] = (r[Byte] << 1) | data;
        if (++count == 8) {
          auto v = r[Byte];
          if (mode == Select) {
            if (small)
              address = v >> 1;
            if (!small && (v & 0xfe) != 0xa0)
              mode = Idle;
            r[Next] = (v & 1) ? Read : small ? Write : Word;
          } else if (mode == Word) {
            address = v;
            r[Next] = Write;
          } else {
            memory[address & mask] = v;
            unsigned page = small ? 3 : 7;
            address = (address & ~page) | ((address + 1) & page);
            r[Next] = Write;
          }
        }
      }
    } else if (!clock && r[Clock]) {
      if (mode == Ack || mode == MasterAck) {
        mode = r[Next];
        count = r[Byte] = 0;
        r[Output] = 1;
      } else if (count == 8) {
        count = 0;
        if (mode == Read) {
          address = (address + 1) & mask;
          mode = MasterAck;
          r[Output] = 1;
        } else if (mode != Idle) {
          mode = Ack;
          r[Output] = 0;
        }
      }
      if (mode == Read && count < 8)
        r[Output] = (memory[address & mask] >> (7 - count)) & 1;
    }
    r[Clock] = clock;
    r[Data] = data;
  }
};

// https://www.nesdev.org/wiki/INES_Mapper_016 and related boards.
struct Bandai final : Banked {
  bool storagePort(const Cartridge &c, uint16_t a) const noexcept override {
    return c.mapper != 153 && a >= 0x6000;
  }

  static constexpr int internal = 16, external = internal + Serial::Width;
  void init(Cartridge &c) const override {
    require(c.prgRom.size() <= (c.mapper == 153 ? 524288u : 262144u) &&
            c.chrRom.size() <= 262144 &&
            (!c.submapper ||
             (c.mapper == 16 && (c.submapper == 4 || c.submapper == 5))));
    setup(c);
    require(c.prgRom.size() % 16384 == 0);
    if (c.mapper == 153 || c.mapper == 157)
      require(c.chrRom.empty());
    if (c.mapper == 153) {
      require(c.prgRam.size() == 8192);
      std::fill(c.prgRam.begin(), c.prgRam.end(), 255);
    } else if (c.mapper != 16 || (c.battery && c.submapper != 4)) {
      // Datach's internal 256 bytes are not included in the NES 2.0
      // PRG-NVRAM field. A value of 128 adds the cartridge EEPROM.
      size_t bytes = c.mapper == 159                                   ? 128
                     : c.mapper == 157 && c.nvramSize == 128 && c.nes2 ? 384
                                                                       : 256;
      c.prgRam.assign(bytes, 255);
      c.battery = true;
      c.nvramSize = bytes;
      c.regs[internal + Serial::Output] = c.regs[external + Serial::Output] = 1;
    } else {
      c.prgRam.clear();
      c.battery = false;
      c.nvramSize = 0;
    }
  }
  size_t prg(const Cartridge &c, uint16_t a) const noexcept override {
    if (a < 0x8000)
      return unmapped;
    unsigned outer = c.mapper == 153 ? (c.banks[c.regs[0] & 3] & 1) << 4 : 0;
    return (outer | (a < 0xc000 ? c.bank : 15)) * 16384u + (a & 16383);
  }
  void address(Cartridge &c, uint16_t a) const noexcept override {
    if (c.mapper == 153)
      c.regs[0] = (a >> 10) & 3;
  }
  size_t chr(const Cartridge &c, uint16_t a) const noexcept override {
    return c.chrRom.empty() ? a : Banked::chr(c, a);
  }
  std::optional<uint8_t> peek(const Cartridge &c,
                              uint16_t a) const noexcept override {
    if (a >= 0x6000 && a < 0x8000 && c.mapper != 153 && !c.prgRam.empty())
      return ((a >> 8) & 0xe7) | ((c.regs[internal + Serial::Output] &
                                   c.regs[external + Serial::Output])
                                  << 4);
    return {};
  }
  bool write(Cartridge &c, uint16_t a, uint8_t v,
             uint64_t) const noexcept override {
    const bool fcg = a < 0x8000;
    if (a < 0x6000 || (fcg && (c.mapper != 16 || c.submapper == 5)) ||
        (!fcg && c.submapper == 4))
      return false;
    unsigned reg = a & 15;
    if (reg < 8) {
      c.banks[reg] = v;
      if (c.mapper == 157 && reg < 4 && c.prgRam.size() >= 384)
        Serial::drive(&c.regs[external], c.prgRam.data() + 256, true, v & 8,
                      c.regs[internal + Serial::Data]);
    } else
      switch (reg) {
      case 8:
        c.bank = v & 15;
        break;
      case 9:
        c.control = v & 3;
        break;
      case 10:
        if (!fcg)
          c.counters[0] = c.counters[1];
        c.irqEnabled = v & 1;
        c.irqPending = c.irqEnabled && !c.counters[0];
        break;
      case 11:
      case 12: {
        auto &timer = c.counters[!fcg];
        timer = reg == 11 ? (timer & 0xff00) | v : (timer & 255) | (v << 8);
        break;
      }
      case 13:
        if (c.mapper == 153)
          c.ramControl = (v & 32) ? 128 : 0;
        else if (!fcg && !c.prgRam.empty()) {
          Serial::drive(&c.regs[internal], c.prgRam.data(), c.mapper == 159,
                        v & 32, v & 192);
          if (c.mapper == 157 && c.prgRam.size() >= 384)
            Serial::drive(&c.regs[external], c.prgRam.data() + 256, true,
                          c.regs[external + Serial::Clock], v & 192);
        }
        break;
      }
    return true;
  }
  void cpuTick(Cartridge &c) const noexcept override {
    if (c.irqEnabled && !(c.counters[0] = (c.counters[0] - 1) & 65535))
      c.irqPending = 1;
  }
  bool valid(const Cartridge &c,
             const CartridgeState &s) const noexcept override {
    return s.control <= 3 && s.bank <= 15 && s.regs[0] <= 3 &&
           s.irqEnabled <= 1 && s.counters[0] <= 65535 &&
           s.counters[1] <= 65535 &&
           (!s.ramControl || (c.mapper == 153 && s.ramControl == 128)) &&
           Serial::valid(&s.regs[internal]) && Serial::valid(&s.regs[external]);
  }
};

// https://www.nesdev.org/wiki/Sunsoft_5B_audio
struct Psg5B {
  enum Registers {
    Index = 16,
    Base,
    Mixer = Base + 7,
    Shape = Base + 13,
    Outputs,
    Step,
    Attack,
    Hold
  };
  enum Timers { Divider = 1, Tone0, Tone1, Tone2, Noise, Lfsr, Envelope };
  static void write(Cartridge &c, uint8_t v) {
    auto &r = c.regs;
    // I/O ports 14 and 15 are not connected on the 5B.
    if (r[Index] > 13)
      return;
    r[Base + r[Index]] = v;
    if (r[Index] == 13) {
      r[Attack] = (v & 4) ? 31 : 0;
      r[Step] = 31;
      r[Hold] = 0;
      c.counters[Envelope] = 0;
    }
  }
  static void tick(Cartridge &c) {
    auto &t = c.counters;
    if (++t[Divider] < 16)
      return;
    t[Divider] = 0;
    auto &r = c.regs;
    for (unsigned i = 0; i < 3; ++i) {
      unsigned period = r[Base + 2 * i] | ((r[Base + 2 * i + 1] & 15) << 8);
      if (++t[Tone0 + i] >= period) {
        t[Tone0 + i] = 0;
        r[Outputs] ^= 1 << i;
      }
    }
    if (++t[Noise] >= 2u * std::max(1, r[Base + 6] & 31)) {
      t[Noise] = 0;
      auto &l = t[Lfsr];
      l = (l >> 1) | (((l ^ (l >> 3)) & 1) << 16);
    }
    unsigned period = r[Base + 11] | (r[Base + 12] << 8);
    if (!r[Hold] && ++t[Envelope] >= period) {
      t[Envelope] = 0;
      if (r[Step])
        --r[Step];
      else if (!(r[Shape] & 8)) {
        r[Attack] = 0;
        r[Hold] = 1;
      } else {
        if (r[Shape] & 2)
          r[Attack] ^= 31;
        if (r[Shape] & 1)
          r[Hold] = 1;
        else
          r[Step] = 31;
      }
    }
  }
  static int16_t sample(const Cartridge &c) {
    static constexpr int level[32] = {
        0,   0,   13,  16,  19,  22,   27,   32,   38,   45,  53,
        63,  75,  89,  106, 126, 150,  178,  211,  251,  299, 355,
        422, 502, 597, 710, 843, 1002, 1191, 1416, 1683, 2000};
    auto &r = c.regs;
    int sum = 0;
    for (unsigned i = 0; i < 3; i++) {
      const bool tone = (r[Mixer] | r[Outputs]) & (1 << i);
      const bool noise = (r[Mixer] & (8 << i)) || (c.counters[Lfsr] & 1);
      unsigned volume = r[Base + 8 + i];
      unsigned amplitude =
          (volume & 16) ? (r[Step] ^ r[Attack]) : (volume * 2 + 1);
      sum += (tone && noise ? 1 : -1) * level[amplitude & 31];
    }
    return sum;
  }
};

struct Fme7 final : Banked {
  void init(Cartridge &c) const override {
    require(!c.submapper && c.prgRom.size() <= 524288 &&
            c.chrRom.size() <= 262144);
    setup(c);
    c.counters[Psg5B::Lfsr] = 1;
  }
  size_t prg(const Cartridge &c, uint16_t a) const noexcept override {
    if (a < 0x6000 || (a < 0x8000 && (c.regs[8] & 64)))
      return unmapped;
    return (a >= 0xe000 ? c.prgRom.size() - 8192
                        : (c.regs[5 + (a >> 13)] & 63) * 8192u) +
           (a & 8191);
  }
  size_t ram(const Cartridge &c, uint16_t a, bool) const noexcept override {
    return a >= 0x6000 && a < 0x8000 && (c.regs[8] & 192) == 192
               ? (c.regs[8] & 63) * 8192u + (a & 8191)
               : unmapped;
  }
  bool write(Cartridge &c, uint16_t a, uint8_t v,
             uint64_t) const noexcept override {
    if (a < 0x8000)
      return false;
    if (a < 0xa000)
      c.select = v & 15;
    else if (a < 0xc000) {
      auto &timer = c.counters[0];
      if (c.select < 8)
        c.banks[c.select] = v;
      else if (c.select < 12)
        c.regs[c.select] = v;
      else
        switch (c.select) {
        case 12:
          c.control = v & 3;
          break;
        case 13:
          c.regs[13] = v & 129;
          c.irqPending = 0;
          break;
        case 14:
          timer = (timer & 0xff00) | v;
          break;
        case 15:
          timer = (timer & 255) | (v << 8);
          break;
        }
    } else if (a < 0xe000)
      c.regs[Psg5B::Index] = v;
    else
      Psg5B::write(c, v);
    return true;
  }
  void cpuTick(Cartridge &c) const noexcept override {
    if (c.regs[13] & 128) {
      if (!c.counters[0] && (c.regs[13] & 1))
        c.irqPending = 1;
      c.counters[0] = (c.counters[0] - 1) & 65535;
    }
    Psg5B::tick(c);
  }
  int16_t sample(const Cartridge &c) const noexcept override {
    return Psg5B::sample(c);
  }
  bool valid(const Cartridge &,
             const CartridgeState &s) const noexcept override {
    return s.select <= 15 && s.control <= 3 && s.counters[0] <= 65535 &&
           s.counters[Psg5B::Divider] < 16 && s.counters[Psg5B::Lfsr] &&
           s.counters[Psg5B::Lfsr] < 131072 && s.regs[Psg5B::Step] < 32 &&
           s.regs[Psg5B::Attack] < 32 && s.regs[Psg5B::Hold] <= 1;
  }
};
} // namespace

const Mapper *advancedMapper(uint16_t id) {
  static const Vrc2 vrc2;
  static const Vrc4 vrc4;
  static const Bandai bandai;
  static const Jaleco jaleco;
  static const Fme7 sunsoft;
  switch (id) {
  case 16:
  case 153:
  case 157:
  case 159:
    return &bandai;
  case 18:
    return &jaleco;
  case 22:
    return &vrc2;
  case 21:
  case 23:
  case 25:
    return &vrc4;
  case 69:
    return &sunsoft;
  default:
    return nullptr;
  }
}
} // namespace NES
