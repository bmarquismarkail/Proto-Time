#include "cores/nes/Cartridge.hpp"
#include <algorithm>
#include <cassert>
using NES::Cartridge;
static Cartridge load(int mapper, int chr = 0) {
  std::vector<uint8_t> rom(16 + 131072 + chr * 8192);
  rom[0] = 'N';
  rom[1] = 'E';
  rom[2] = 'S';
  rom[3] = 26;
  rom[4] = 8;
  rom[5] = chr;
  rom[6] = mapper << 4;
  rom[7] = mapper & 240;
  for (int i = 0; i < 16; i++)
    std::fill_n(rom.begin() + 16 + i * 8192, 8192, i);
  for (int i = 0; i < chr * 2; i++)
    std::fill_n(rom.begin() + 16 + 131072 + i * 4096, 4096, i);
  Cartridge c;
  c.load(rom);
  return c;
}
int main() {
  for (auto id : {7, 34, 11, 66}) {
    auto c = load(id, id == 11 || id == 66 ? 4 : 0);
    c.cpuWrite(0x8000, id == 66 ? 0x32 : 0x23, 0);
    assert(c.cpuRead(0x8000) == 12 && c.cpuRead(0xffff) == 15);
    if (id == 11 || id == 66)
      assert(c.ppuRead(0) == 4);
    if (id == 7) {
      c.ppuWrite(0x2000, 9);
      c.cpuWrite(0x8000, 16, 1);
      assert(c.ppuRead(0x2000) == 0);
      c.cpuWrite(0x8000, 0, 2);
      assert(c.ppuRead(0x2c00) == 9);
    }
  }
  auto n = load(34, 4);
  n.cpuWrite(0x7ffd, 1, 0);
  n.cpuWrite(0x7ffe, 4, 1);
  n.cpuWrite(0x7fff, 7, 2);
  assert(n.cpuRead(0x8000) == 4 && n.cpuRead(0x7ffe) == 4 &&
         n.ppuRead(0) == 4 && n.ppuRead(4096) == 7);
  auto cam = load(71);
  cam.cpuWrite(0xc000, 2, 0);
  cam.cpuWrite(0x9000, 16, 1);
  cam.ppuWrite(0x2000, 77);
  assert(cam.cpuRead(0x8000) == 4 && cam.cpuRead(0xc000) == 14 &&
         cam.ppuRead(0x2800) == 77);
  for (auto id : {9, 10}) {
    auto c = load(id, 4);
    c.cpuWrite(0xa000, 2, 0);
    assert(c.cpuRead(0x8000) == (id == 9 ? 2 : 4) && c.cpuRead(0xffff) == 15);
    for (int i = 0; i < 4; i++)
      c.cpuWrite(0xb000 + i * 4096, i + 2, i);
    (void)c.ppuRead(0xfe8);
    (void)c.ppuRead(0x1fe8);
    auto s = c.state();
    assert(c.ppuPeek(0xfd8) == 3 && c.ppuRead(0xfd9) == 3);
    assert(c.ppuPeek(0) == (id == 9 ? 3 : 2));
    (void)c.ppuRead(0xfd8);
    assert(c.ppuRead(0) == 2);
    assert(c.ppuRead(0x1fdf) == 5 && c.ppuPeek(4096) == 4);
    c.restore(s);
    assert(c.ppuRead(0) == 3 && c.ppuRead(4096) == 5);
  }
}
