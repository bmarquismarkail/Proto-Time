#pragma once
#include <cstdint>
#include <span>
#include <stdexcept>

namespace NES {
// Shared by the machine and mod patcher so trainers and extended ROM sizes
// cannot cause patches to escape the PRG region.
struct Image {
  size_t start{}, prg{}, chr{}, ram{}, nvram{}, chrRam{}, chrNvram{};
  uint16_t mapper{};
  uint8_t submapper{};
  bool nes2{};
  explicit Image(std::span<const uint8_t> b) {
    if (b.size() < 16 || b[0] != 'N' || b[1] != 'E' || b[2] != 'S' ||
        b[3] != 26)
      throw std::invalid_argument("Missing iNES cartridge header");
    nes2 = (b[7] & 12) == 8;
    if ((b[7] & 3) || (nes2 && ((b[12] & 1) || (b[14] & 3))))
      throw std::invalid_argument(
          "Unsupported NES system, timing or miscellaneous ROMs");
    start = (b[6] & 4) ? 528 : 16;
    mapper = (b[6] >> 4) | (b[7] & 240);
    if (nes2) {
      mapper |= (b[8] & 15) << 8;
      submapper = b[8] >> 4;
      ram = memory(b[10] & 15);
      nvram = memory(b[10] >> 4);
      chrRam = memory(b[11] & 15);
      chrNvram = memory(b[11] >> 4);
      if ((nvram || chrNvram) && !(b[6] & 2))
        throw std::invalid_argument("Missing NES 2.0 battery flag");
    } else {
      size_t bytes = 8192u * (b[8] ? b[8] : 1);
      if (b[6] & 2)
        nvram = bytes;
      else
        ram = bytes;
      chrRam = 8192; // preserve the original iNES checkpoint layout
    }
    prg = romSize(b[4], nes2 ? b[9] & 15 : 0, 16384);
    chr = romSize(b[5], nes2 ? b[9] >> 4 : 0, 8192);
    if (!prg || start > b.size() || prg > b.size() - start ||
        chr > b.size() - start - prg)
      throw std::invalid_argument("Truncated NES cartridge");
    if (mapper == 1 && submapper == 6 && !chr && !chrRam && !chrNvram)
      chrRam = 8192;
    if ((!chr && !chrRam && !chrNvram) || ram + nvram > 131072 ||
        chrRam + chrNvram > 1048576)
      throw std::invalid_argument("Unsupported NES RAM size");
  }

private:
  static size_t memory(unsigned shift) { return shift ? 64u << shift : 0; }
  static size_t romSize(unsigned lo, unsigned hi, size_t unit) {
    if (hi != 15)
      return (lo | (hi << 8)) * unit;
    // Exponent/multiplier notation. Check before shifting even on malformed
    // files.
    unsigned exponent = lo >> 2;
    if (exponent > 26)
      throw std::invalid_argument("Oversized NES ROM");
    return (size_t(1) << exponent) * (2 * (lo & 3) + 1);
  }
};
} // namespace NES
