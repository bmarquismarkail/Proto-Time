#include "Mapper.hpp"
namespace NES {
namespace {
struct Latch : Mapper {
  void init(Cartridge &c) const override {
    require(!c.submapper && c.prgRom.size() >= 32768 && !c.chrRom.empty() &&
            c.chrRom.size() <= 131072);
    c.select = 3;
  }
  bool valid(const Cartridge &,
             const CartridgeState &s) const noexcept override {
    return s.select <= 3 && s.bank <= 15 && s.banks[0] < 32 &&
           s.banks[1] < 32 && s.banks[2] < 32 && s.banks[3] < 32;
  }
  bool write(Cartridge &c, uint16_t a, uint8_t v,
             uint64_t) const noexcept override {
    if (a >= 0xf000)
      c.vertical = !(v & 1);
    else if (a >= 0xb000)
      c.banks[(a >> 12) - 11] = v & 31;
    else if (a >= 0xa000)
      c.bank = v & 15;
    return false;
  }
  size_t chr(const Cartridge &c, uint16_t a) const noexcept override {
    unsigned half = a >> 12;
    return c.banks[2 * half + ((c.select >> half) & 1)] * 4096u + (a & 4095);
  }
  void afterRead(Cartridge &c, uint16_t a, uint8_t) const noexcept override {
    if (a >= 8192)
      return;
    unsigned bit = a < 4096 ? 1 : 2;
    if ((a & 0xff8) == 0xfd8)
      c.select &= ~bit;
    if ((a & 0xff8) == 0xfe8)
      c.select |= bit;
  }
};
struct Mmc2 final : Latch {
  size_t prg(const Cartridge &c, uint16_t a) const noexcept override {
    if (a < 32768)
      return unmapped;
    return a < 0xa000 ? c.bank * 8192u + (a & 8191)
                      : c.prgRom.size() - (65536u - a);
  }
  void afterRead(Cartridge &c, uint16_t a, uint8_t v) const noexcept override {
    if (a >= 4096 || !(a & 7))
      Latch::afterRead(c, a, v);
  }
};
struct Mmc4 final : Latch {
  size_t prg(const Cartridge &c, uint16_t a) const noexcept override {
    if (a < 32768)
      return unmapped;
    return (a < 0xc000 ? c.bank * 16384u : c.prgRom.size() - 16384) +
           (a & 16383);
  }
};
} // namespace
const Mapper *latchMapper(uint16_t id) {
  static Mmc2 m2;
  static Mmc4 m4;
  if (id == 9)
    return &m2;
  if (id == 10)
    return &m4;
  return nullptr;
}
} // namespace NES
