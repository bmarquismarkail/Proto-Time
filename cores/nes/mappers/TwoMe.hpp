#pragma once
#include "Mapper.hpp"
#include <algorithm>

namespace NES {
// Famicom Network System MMC1B board. The 93LC46 is strapped for 64
// big-endian words. Its image follows the CPU RAM in the battery file.
// https://www.nesdev.org/wiki/MMC1#2ME
struct TwoMe {
  enum Field { Clock, Selected, DataOut, Writable, Mode, Bits, Address };
  enum Phase { Command, Read, Write, WriteAll, Done };

  static void init(Cartridge &c) {
    Mapper::require(c.mapper == 1 && c.chrRom.empty() &&
                    c.prgRom.size() <= 262144);
    if (c.prgRam.size() == 128)
      c.prgRam.clear();
    Mapper::require(c.prgRam.empty() || c.prgRam.size() == 8192 ||
                    c.prgRam.size() == 16384 || c.prgRam.size() == 32768);
    c.prgRam.resize(c.prgRam.size() + 128, 0xff);
    c.nvramSize = c.prgRam.size();
    c.battery = true;
    c.regs[DataOut] = 1;
  }

  static size_t ram(const Cartridge &c, uint16_t a, bool) noexcept {
    if (a < 0x6000 || a >= 0x8000 || !c.ramControl || (c.chr0 & 16) ||
        c.prgRam.size() <= 128)
      return Mapper::unmapped;
    return (((c.chr0 >> 2) & 3) * 8192u + (a & 8191)) % (c.prgRam.size() - 128);
  }

  static std::optional<uint8_t> peek(const Cartridge &c, uint16_t a) noexcept {
    if (a >= 0x6000 && a < 0x8000 && c.ramControl && (c.chr0 & 16))
      return 0xfe | c.regs[DataOut];
    return {};
  }

  static void update(Cartridge &c) noexcept {
    auto &r = c.regs;
    const bool clock = c.chr0 & 2;
    const bool rising = clock && !r[Clock] && r[Selected];
    r[Clock] = clock;
    r[Selected] = (c.control & 3) == 1;
    auto &shift = c.counters[0];
    if (!r[Selected]) {
      r[Mode] = Command;
      r[Bits] = shift = 0;
      r[DataOut] = 1;
      return;
    }
    if (!rising || r[Mode] == Done)
      return;
    auto *memory = c.prgRam.data() + c.prgRam.size() - 128;
    auto &address = r[Address];
    auto &count = r[Bits];
    if (r[Mode] == Read) {
      r[DataOut] = (memory[2 * address + count / 8] >> (7 - count % 8)) & 1;
      if (++count == 16) {
        count = 0;
        address = (address + 1) & 63;
      }
      return;
    }
    bool bit = (c.control & 16) && (c.chr0 & 1);
    if (r[Mode] == Command && !count && !bit)
      return; // wait for start
    shift = (shift << 1) | bit;
    ++count;
    if (r[Mode] == Command && count == 9) {
      address = shift & 63;
      count = 0;
      r[Mode] = Done;
      switch ((shift >> 6) & 3) {
      case 0:
        switch (address >> 4) {
        case 0:
          r[Writable] = 0;
          break;
        case 1:
          r[Mode] = WriteAll;
          break;
        case 2:
          if (r[Writable])
            std::fill_n(memory, 128, 255);
          break;
        case 3:
          r[Writable] = 1;
          break;
        }
        break;
      case 1:
        r[Mode] = Write;
        break;
      case 2:
        r[Mode] = Read;
        r[DataOut] = 0;
        break; // dummy zero before first word
      case 3:
        if (r[Writable])
          std::fill_n(memory + address * 2, 2, 255);
        break;
      }
      shift = 0;
    } else if (count == 16) {
      if (r[Writable]) {
        const unsigned first = r[Mode] == WriteAll ? 0 : address;
        const unsigned end = r[Mode] == WriteAll ? 64 : address + 1;
        for (unsigned i = first; i < end; ++i) {
          memory[2 * i] = shift >> 8;
          memory[2 * i + 1] = shift;
        }
      }
      r[Mode] = Done;
      count = shift = 0;
    }
  }

  static bool valid(const CartridgeState &c) noexcept {
    auto &r = c.regs;
    return c.prgRam.size() >= 128 && r[Clock] <= 1 && r[Selected] <= 1 &&
           r[DataOut] <= 1 && r[Writable] <= 1 && r[Mode] <= Done &&
           r[Bits] < (r[Mode] == Command ? 9 : 16) && r[Address] < 64 &&
           c.counters[0] < 65536;
  }
};
} // namespace NES
