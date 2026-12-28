#include "cores/nes/Cartridge.hpp"
#include <algorithm>
#include <cassert>
#include <iostream>
#include <random>
#include <stdexcept>
using NES::Cartridge;
namespace {
std::vector<uint8_t> image(unsigned id, unsigned sub = 0, unsigned prg = 16,
                           unsigned chr = 8) {
  std::vector<uint8_t> bytes(16 + prg * 16384 + chr * 8192);
  const uint8_t h[] = {'N',
                       'E',
                       'S',
                       26,
                       uint8_t(prg),
                       uint8_t(chr),
                       uint8_t(id << 4),
                       uint8_t((id & 240) | 8),
                       uint8_t((sub << 4) | (id >> 8)),
                       0,
                       7,
                       uint8_t(chr ? 0 : 7)};
  std::copy_n(h, sizeof(h), bytes.begin());
  auto it = bytes.begin() + 16;
  for (unsigned i = 0; i < prg * 2; i++)
    it = std::fill_n(it, 8192, i);
  for (unsigned i = 0; i < chr * 8; i++)
    it = std::fill_n(it, 1024, i);
  return bytes;
}
void reject(Cartridge &c, const std::vector<uint8_t> &bytes) {
  try {
    c.load(bytes);
  } catch (const std::invalid_argument &) {
    return;
  }
  throw std::runtime_error("Unsupported board accepted");
}
void header() {
  Cartridge c;
  auto rom = image(0, 0, 2, 1);
  rom[4] = 15 << 2;
  rom[5] = 13 << 2;
  rom[9] = 255;
  c.load(rom);
  assert(c.nes2 && c.prgRom.size() == 32768 && c.chrRom.size() == 8192);
  auto bad = rom;
  bad[4] = 255;
  reject(c, bad);
  bad = rom;
  bad.pop_back();
  reject(c, bad);
  bad = rom;
  bad[12] = 1;
  reject(c, bad);
  bad = rom;
  bad[10] = 0x70;
  reject(c, bad);
  reject(c, image(0x100, 0, 2, 1));
  reject(c, image(0x107, 0, 4, 0));
  reject(c, image(4, 15));
  assert(c.mapper == 0 && c.cpuRead(0xffff) == 3);
  rom = image(0, 0, 2, 0);
  rom[6] |= 2;
  rom[10] = 0;
  rom[11] = 0x70;
  c.load(rom);
  c.ppuWrite(1, 99);
  assert(c.prgRam.empty() && c.cpuRead(0x6000) == 255 &&
         c.persistentData().at(1) == 99);
  rom[11] = 0;
  reject(c, rom);
}
void simple() {
  Cartridge c;
  for (unsigned sub : {1, 2}) {
    c.load(image(2, sub, 8, 0));
    c.cpuWrite(0x8000, 3, 0);
    assert(c.cpuRead(0x8000) == (sub == 1 ? 6 : 0));
    c.load(image(34, sub, 4, 1));
    c.cpuWrite(0x7ffd, 1, 0);
    assert(c.cpuRead(0x8000) == (sub == 1 ? 4 : 0));
    c.load(image(232, sub - 1, 16, 0));
    c.cpuWrite(0x8000, 8, 0);
    c.cpuWrite(0xc000, 1, 1);
    assert(c.cpuRead(0x8000) == (sub == 1 ? 10 : 18));
  }
  auto un1 = image(94, 0, 8, 0);
  un1[16] = 0xff;
  c.load(un1);
  c.cpuWrite(0x8000, 12, 0);
  assert(c.cpuRead(0x8001) == 6);
  c.load(image(180, 0, 8, 0));
  c.cpuWrite(0x8000, 3, 0);
  assert(c.cpuRead(0x8000) == 0 && c.cpuRead(0xc000) == 6);
  for (unsigned pins = 0; pins < 4; pins++) {
    auto protect = image(185, 4 + pins, 2, 1);
    protect[16] = 0xff;
    c.load(protect);
    c.cpuWrite(0x8000, pins ^ 1, 0);
    assert(c.ppuRead(0) == 1);
    c.cpuWrite(0x8000, pins, 0);
    assert(c.ppuRead(0) == 0);
  }
  auto cp = image(13, 0, 2, 0);
  cp[11] = 8;
  c.load(cp);
  for (unsigned i = 0; i < 4; i++) {
    c.cpuWrite(0x8000, i, 0);
    c.ppuWrite(4096, i + 1);
  }
  for (unsigned i = 0; i < 4; i++) {
    c.cpuWrite(0x8000, i, 0);
    assert(c.ppuRead(4096) == i + 1 && c.ppuRead(0) == 1);
  }
  c.load(image(71, 1, 8, 0));
  c.cpuWrite(0x8000, 16, 0);
  c.ppuWrite(0x2000, 23);
  assert(c.ppuRead(0x2c00) == 23);
}
void mmc() {
  Cartridge c;
  auto serial = [&](uint8_t data) {
    for (unsigned i = 0; i < 5; i++)
      c.cpuWrite(0xe000, (data >> i) & 1, 2 * i);
  };
  c.load(image(155));
  serial(16);
  assert(c.cpuRead(0xc000) == 14 && c.ramControl == 128);
  c.load(image(1, 5, 2, 1));
  serial(1);
  assert(c.cpuRead(0x8000) == 0);
  c.load(image(118, 0, 8, 16));
  c.cpuWrite(0x8000, 0, 0);
  c.cpuWrite(0x8001, 128, 0);
  c.ppuWrite(0x2000, 87);
  assert(c.ppuRead(0x2400) == 87 && c.ppuRead(0x2800) == 0);
  auto tq = image(119);
  tq[11] = 7;
  c.load(tq);
  c.cpuWrite(0x8000, 0, 0);
  c.cpuWrite(0x8001, 66, 0);
  c.ppuWrite(0, 87);
  assert(c.ppuRead(0) == 87 && c.chrPage(0) == 66);
  c.cpuWrite(0x8001, 2, 0);
  assert(c.ppuRead(0) == 2);
  c.cpuWrite(0x8001, 66, 0);
  assert(c.ppuRead(0) == 87);
  auto six = image(4, 1);
  six[10] = 4;
  c.load(six);
  c.cpuWrite(0x8000, 32, 0);
  c.cpuWrite(0xa001, 0x30, 1);
  c.cpuWrite(0x7000, 45, 2);
  c.cpuWrite(0x7200, 12, 3);
  assert(c.cpuRead(0x7400) == 45 && c.cpuRead(0x7200) == 0);
  c.cpuWrite(0xa001, 0xe0, 4);
  c.cpuWrite(0x7000, 0, 5);
  c.cpuWrite(0x7200, 44, 6);
  assert(c.cpuRead(0x7000) == 45 && c.cpuRead(0x7e00) == 44);
  c.cpuWrite(0x8000, 0, 7);
  assert(c.cpuRead(0x7000) == 255);
  c.load(image(4, 2));
  c.cpuWrite(0xa000, 0, 0);
  assert(!c.vertical);
  c.load(image(4, 3));
  c.cpuWrite(0xe001, 1, 0);
  c.ppuAddress(4096);
  assert(!c.irqPending);
  c.ppuAddress(0);
  assert(c.irqPending);
  c.load(image(4, 4));
  c.cpuWrite(0xe001, 1, 0);
  for (int i = 0; i < 9; i++)
    c.ppuTick();
  c.ppuAddress(4096);
  assert(!c.irqPending);
  c.load(image(4, 5));
  c.cpuWrite(0x8000, 6, 0);
  c.cpuWrite(0x8001, 2, 0);
  assert(c.cpuRead(0x8000) != 2);
  c.cpuWrite(0x5000, 2, 0);
  assert(c.cpuRead(0x8000) == 2);
}
void namco() {
  Cartridge c;
  c.load(image(19, 3));
  c.cpuWrite(0xe000, 9, 0);
  assert(c.cpuRead(0x8000) == 9 && c.cpuRead(0xffff) == 31);
  c.cpuWrite(0xc000, 3, 0);
  assert(c.ppuRead(0x2000) == 3);
  c.cpuWrite(0xc000, 0xe1, 0);
  c.cpuWrite(0x8000, 0xe1, 0);
  c.ppuWrite(0x2000, 99);
  assert(c.ppuRead(0) == 99);
  c.cpuWrite(0xe800, 64, 0);
  assert(c.ppuRead(0) == 33);
  c.cpuWrite(0xf800, 0x41, 0);
  c.cpuWrite(0x6000, 55, 0);
  c.cpuWrite(0x6800, 44, 0);
  assert(c.cpuRead(0x6000) == 0 && c.cpuRead(0x6800) == 44);
  c.cpuWrite(0x5000, 254, 0);
  c.cpuWrite(0x5800, 255, 0);
  c.cpuTick();
  assert(c.cpuIrq());
  c.cpuWrite(0x5800, 0, 0);
  assert(!c.cpuIrq());
  c.cpuWrite(0xf800, 0x80, 0);
  c.cpuWrite(0x4800, 0xf0, 0);
  c.cpuWrite(0x4800, 0x7a, 0);
  c.cpuWrite(0xf800, 0x80, 0);
  assert(c.cpuRead(0x4800) == 0xf0 && c.cpuBusRead(0x4800) == 0xf0 &&
         c.cpuBusRead(0x4800) == 0x7a);
  c.cpuWrite(0xf800, 0xf8, 0);
  for (int v : {0, 0, 0, 0, 1, 0, 0, 15})
    c.cpuWrite(0x4800, v, 0);
  for (int i = 0; i < 15; i++)
    c.cpuTick();
  assert(c.expansionSample() > 0);
  auto s = c.state();
  for (int i = 0; i < 15; i++)
    c.cpuTick();
  auto value = c.expansionSample();
  assert(value != 0);
  c.restore(s);
  for (int i = 0; i < 15; i++)
    c.cpuTick();
  assert(c.expansionSample() == value);
  c.cpuWrite(0xe000, 64, 0);
  assert(c.expansionSample() == 0);
  c.load(image(210, 1));
  c.cpuWrite(0xc000, 1, 0);
  c.cpuWrite(0x6000, 8, 0);
  assert(c.cpuRead(0x6000) == 8);
  c.load(image(210, 2));
  c.cpuWrite(0xe000, 64, 0);
  c.ppuWrite(0x2000, 5);
  assert(c.ppuRead(0x2800) == 5);
}
// A hardware write must never make the board reject its own checkpoint.
// Sweep both header formats and alternate writable and read-only setups.
void stress() {
  std::mt19937 rand(1234);
  unsigned total = 0;
  for (unsigned id :
       {0,  1,  2,   3,   4,   5,   7,   9,   10,  11,  13,  16,
        18, 19, 21,  22,  23,  24,  25,  26,  34,  66,  69,  71,
        85, 94, 118, 119, 153, 155, 157, 159, 180, 185, 210, 232}) {
    const unsigned before = total;
    for (int sub = -1; sub <= 7; sub++)
      for (bool battery : {false, true}) {
        unsigned prg = id == 232 ? 16 : id == 153 ? 32 : 2;
        unsigned chr = id == 119 ? 8
                       : id == 232 || id == 7 || id == 2 || id == 13 ||
                               id == 71 || id == 94 || id == 180 || id == 157 ||
                               id == 153 || (id == 1 && sub == 6)
                           ? 0
                           : 1;
        auto bytes = image(id, sub < 0 ? 0 : sub, prg, chr);
        if (battery)
          bytes[6] |= 2;
        if (sub < 0) {
          bytes[7] &= 240;
          bytes[10] = bytes[11] = 0;
        } else {
          bytes[10] = battery ? (id == 4 && sub == 1 ? 0x40 : 0x70) : 0;
          if (id == 13)
            bytes[11] = 8;
          if (id == 119)
            bytes[11] = 7;
        }
        Cartridge c;
        try {
          c.load(bytes);
        } catch (const std::invalid_argument &) {
          continue;
        }
        ++total;
        for (unsigned i = 0; i < 16384; i++) {
          uint16_t a = 0x4020 + rand() % (65536 - 0x4020);
          if (i % 2)
            c.cpuWrite(a, rand(), i);
          else
            (void)c.cpuBusRead(a);
          c.cpuTick();
          (void)c.expansionSample();
          uint8_t control = rand();
          c.ppuTick((i / 341) % 262, i % 341, control, rand());
          uint16_t addr = rand() % 0x4000;
          if (i % 3)
            (void)c.ppuRead(addr);
          else
            c.ppuWrite(addr, rand());
          if (!c.validState(c.state()))
            throw std::runtime_error("Invalid checkpoint on mapper " +
                                     std::to_string(id) + " submapper " +
                                     std::to_string(sub) + " step " +
                                     std::to_string(i));
        }
      }
    assert(total > before);
  }
  std::cout << total << " cartridge configurations passed\n";
}
} // namespace
int main() {
  header();
  simple();
  mmc();
  namco();
  stress();
}
