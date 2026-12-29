#pragma once
#include "../Cartridge.hpp"
#include <optional>
#include <stdexcept>

namespace NES {
// Stateless strategies are shared. Every latch and oscillator lives in the
// cartridge's checkpoint, so copies never retain pointers into another machine.
struct Mapper {
  virtual ~Mapper() = default;
  virtual void init(Cartridge &) const {}
  virtual bool valid(const Cartridge &, const CartridgeState &) const noexcept {
    return true;
  }
  // Offsets are normalized to installed storage by Cartridge. Return unmapped
  // for an address which does not select that chip.
  static constexpr size_t unmapped = size_t(-1);
  virtual size_t prg(const Cartridge &, uint16_t a) const noexcept {
    return a >= 0x8000 ? a & 0x7fff : unmapped;
  }
  virtual size_t ram(const Cartridge &c, uint16_t a,
                     bool write) const noexcept {
    return a >= 0x6000 && a < 0x8000 &&
                   (write ? c.ramControl == 0x80 : c.ramControl & 0x80)
               ? a - 0x6000
               : unmapped;
  }
  virtual size_t chr(const Cartridge &, uint16_t a) const noexcept { return a; }
  // CIRAM page 0..3. Four-screen wiring takes precedence.
  virtual unsigned nt(const Cartridge &c, uint16_t a) const noexcept {
    return (a >> (c.vertical ? 10 : 11)) & 1;
  }
  virtual std::optional<uint8_t> peek(const Cartridge &,
                                      uint16_t) const noexcept {
    return {};
  }
  virtual void read(Cartridge &, uint16_t, uint8_t) const noexcept {}
  // Return true to suppress a simultaneous PRG RAM write.
  virtual bool write(Cartridge &, uint16_t, uint8_t, uint64_t) const noexcept {
    return false;
  }
  // EEPROM and chip RAM may be reached through ports outside RAM windows.
  virtual bool storagePort(const Cartridge &, uint16_t) const noexcept {
    return false;
  }
  virtual void cpuTick(Cartridge &) const noexcept {}
  virtual int16_t sample(const Cartridge &) const noexcept { return 0; }
  virtual void ppuTick(Cartridge &, uint16_t, uint16_t, uint8_t,
                       uint8_t) const noexcept {}
  virtual void address(Cartridge &, uint16_t) const noexcept {}
  virtual void afterRead(Cartridge &, uint16_t, uint8_t) const noexcept {}
  virtual std::optional<uint8_t> ppuPeek(const Cartridge &,
                                         uint16_t) const noexcept {
    return {};
  }
  virtual bool ppuWrite(Cartridge &, uint16_t, uint8_t) const noexcept {
    return false;
  }
  static void require(bool ok) {
    if (!ok)
      throw std::invalid_argument(
          "Invalid or unsupported NES board configuration");
  }
  static unsigned mirror(unsigned mode, uint16_t a) {
    return mode < 2 ? mode : (a >> (mode == 2 ? 10 : 11)) & 1;
  }
};
const Mapper *originalMapper(uint16_t, uint8_t);
const Mapper *discreteMapper(uint16_t, uint8_t, size_t);
const Mapper *latchMapper(uint16_t);
const Mapper *advancedMapper(uint16_t);
const Mapper *konamiMapper(uint16_t);
const Mapper *mmc5Mapper(uint16_t);
const Mapper *namcoMapper(uint16_t);
} // namespace NES
