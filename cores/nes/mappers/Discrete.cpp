#include "Mapper.hpp"
namespace NES {
namespace {
struct Bank32 : Mapper {
  size_t prg(const Cartridge &c, uint16_t a) const noexcept override {
    return a < 0x8000 ? unmapped : c.bank * 32768u + (a & 32767);
  }
  size_t chr(const Cartridge &c, uint16_t a) const noexcept override {
    return c.chr0 * 8192u + a;
  }
  void init(Cartridge &c) const override {
    require(c.prgRom.size() >= 32768 && c.submapper <= 2);
  }
  static uint8_t bus(const Cartridge &c, uint16_t a, uint8_t v) {
    return c.submapper == 2 ? v & c.cpuRead(a) : v;
  }
};
struct Axrom final : Bank32 {
  void init(Cartridge &c) const override {
    Bank32::init(c);
    require(c.chrRom.empty());
  }
  unsigned nt(const Cartridge &c, uint16_t) const noexcept override {
    return c.control & 1;
  }
  bool write(Cartridge &c, uint16_t a, uint8_t v,
             uint64_t) const noexcept override {
    if (a >= 32768) {
      v = bus(c, a, v);
      c.bank = v & 15;
      c.control = (v >> 4) & 1;
    }
    return false;
  }
};
struct Gxrom final : Bank32 {
  void init(Cartridge &c) const override {
    Bank32::init(c);
    require(!c.submapper);
  }
  bool write(Cartridge &c, uint16_t a, uint8_t v,
             uint64_t) const noexcept override {
    if (a >= 32768) {
      c.bank = v >> 4;
      c.chr0 = v & 15;
    }
    return false;
  }
};
struct ColorDreams final : Bank32 {
  bool write(Cartridge &c, uint16_t a, uint8_t v,
             uint64_t) const noexcept override {
    if (a >= 32768) {
      v = bus(c, a, v);
      c.bank = v & 3;
      c.chr0 = v >> 4;
    }
    return false;
  }
};
struct Bnrom final : Bank32 {
  bool write(Cartridge &c, uint16_t a, uint8_t v,
             uint64_t) const noexcept override {
    if (a >= 32768)
      c.bank = v;
    return false;
  }
};
struct Nina001 final : Bank32 {
  void init(Cartridge &c) const override {
    Bank32::init(c);
    require(!c.chrRom.empty());
  }
  size_t chr(const Cartridge &c, uint16_t a) const noexcept override {
    return (a < 4096 ? c.chr0 : c.chr1) * 4096u + (a & 4095);
  }
  bool write(Cartridge &c, uint16_t a, uint8_t v,
             uint64_t) const noexcept override {
    if (a == 0x7ffd)
      c.bank = v & 1;
    if (a == 0x7ffe)
      c.chr0 = v & 15;
    if (a == 0x7fff)
      c.chr1 = v & 15;
    return false; // The register writes also reach RAM.
  }
};
struct Cprom final : Mapper {
  void init(Cartridge &c) const override {
    require(c.prgRom.size() == 32768 && c.chrRom.empty() && !c.submapper);
    if (!c.nes2)
      c.chrRam.resize(16384);
    require(c.chrRam.size() == 16384);
  }
  size_t chr(const Cartridge &c, uint16_t a) const noexcept override {
    return a < 4096 ? a : c.chr0 * 4096u + (a & 4095);
  }
  bool write(Cartridge &c, uint16_t a, uint8_t v,
             uint64_t) const noexcept override {
    if (a >= 32768)
      c.chr0 = v & 3;
    return false;
  }
};
struct Camerica final : Mapper {
  void init(Cartridge &c) const override {
    require(c.prgRom.size() >= 32768 && c.chrRom.empty() && c.submapper <= 1);
  }
  size_t prg(const Cartridge &c, uint16_t a) const noexcept override {
    if (a < 32768)
      return unmapped;
    return (a < 0xc000 ? c.bank * 16384u : c.prgRom.size() - 16384) +
           (a & 16383);
  }
  unsigned nt(const Cartridge &c, uint16_t a) const noexcept override {
    return c.select ? c.control & 1 : Mapper::nt(c, a);
  }
  bool write(Cartridge &c, uint16_t a, uint8_t v,
             uint64_t) const noexcept override {
    if (a >= 0xc000)
      c.bank = v & 15;
    else if (a >= 0x8000 && a < 0xa000 &&
             (c.submapper == 1 || (!c.nes2 && a >= 0x9000))) {
      c.select = 1;
      c.control = (v >> 4) & 1;
    }
    return false;
  }
};
struct Quattro final : Mapper {
  void init(Cartridge &c) const override {
    require(c.submapper <= 1 && c.chrRom.empty() && c.prgRom.size() == 262144);
  }
  size_t prg(const Cartridge &c, uint16_t a) const noexcept override {
    if (a < 32768)
      return unmapped;
    return c.select * 65536u + (a < 0xc000 ? c.bank : 3) * 16384u + (a & 16383);
  }
  bool write(Cartridge &c, uint16_t a, uint8_t v,
             uint64_t) const noexcept override {
    if (a >= 0xc000)
      c.bank = v & 3;
    else if (a >= 0x8000)
      c.select = c.submapper ? ((v & 8) >> 2) | ((v & 16) >> 4) : (v >> 3) & 3;
    return false;
  }
};
} // namespace
const Mapper *discreteMapper(uint16_t id, uint8_t sub, size_t chrSize) {
  static Axrom ax;
  static Gxrom gx;
  static ColorDreams cd;
  static Bnrom bn;
  static Nina001 nina;
  static Cprom cp;
  static Camerica cam;
  static Quattro quattro;
  switch (id) {
  case 7:
    return &ax;
  case 66:
    return &gx;
  case 11:
    return &cd;
  case 34:
    if (sub == 1 || (!sub && chrSize > 8192))
      return &nina;
    return &bn;
  case 13:
    return &cp;
  case 232:
    return &quattro;
  case 71:
    return &cam;
  default:
    return nullptr;
  }
}
} // namespace NES
