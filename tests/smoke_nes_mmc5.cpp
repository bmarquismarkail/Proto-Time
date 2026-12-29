#include "cores/nes/Cartridge.hpp"
#include "cores/nes/Ppu.hpp"
#include <algorithm>
#include <cassert>

namespace {
using NES::Cartridge;
Cartridge fixture() {
  constexpr unsigned size = 128 * 1024;
  std::vector<uint8_t> rom(16 + size * 2);
  const uint8_t header[] = {'N', 'E', 'S', 26, 8, 16, 0x50};
  std::copy_n(header, sizeof(header), rom.begin());
  for (unsigned i = 0; i < size; ++i) {
    rom[16 + i] = i / 8192;
    rom[16 + size + i] = i / 1024;
  }
  Cartridge c;
  c.load(rom);
  return c;
}
void memory() {
  auto c = fixture();
  auto write = [&](uint16_t a, uint8_t v) { c.cpuWrite(a, v, 0); };
  assert(c.cpuRead(0xfffc) == 15);
  write(0x5117, 7);
  write(0x5116, 0x89);
  write(0x5115, 0x83);
  write(0x5114, 0x81);
  for (int mode = 0; mode < 4; ++mode) {
    write(0x5100, mode);
    assert(c.cpuRead(0x8000) == (mode == 0 ? 4 : mode == 3 ? 1 : 2));
    assert(c.cpuRead(0xa000) == (mode == 0 ? 5 : 3));
    assert(c.cpuRead(0xc000) == (mode < 2 ? 6 : 9));
    assert(c.cpuRead(0xe000) == 7);
  }
  write(0x5114, 1);
  write(0x5113, 1);
  write(0x8003, 42);
  assert(c.cpuRead(0x6003) == 0);
  write(0x5102, 2);
  write(0x5103, 1);
  write(0x8003, 66);
  assert(c.cpuRead(0x6003) == 66);
  write(0x5113, 3);
  assert(c.cpuRead(0x6003) == 0);
  write(0x5205, 73);
  write(0x5206, 19);
  assert(c.cpuRead(0x5205) + 256 * c.cpuRead(0x5206) == 73 * 19);
  write(0x5105, 0xe4);
  write(0x5106, 77);
  write(0x5107, 2);
  assert(c.ppuRead(0x2c01) == 77 && c.ppuRead(0x2fc0) == 0xaa);
  write(0x5104, 2);
  write(0x5c00, 0x86);
  assert(c.cpuRead(0x5c00) == 0x86 && c.ppuRead(0x2800) == 0);
  write(0x5104, 3);
  write(0x5c00, 33);
  assert(c.cpuRead(0x5c00) == 0x86);
  write(0x5104, 0);
  assert(c.ppuRead(0x2800) == 0x86);
  // CHR bank numbers count windows of the selected size, unlike PRG banks.
  // The fixture marks each 1 KiB page with its physical index.
  write(0x5127, 8);
  for (int mode = 0; mode < 4; ++mode) {
    write(0x5101, mode);
    const int pages = 8 >> mode;
    assert(c.ppuRead(0x2000 - pages * 1024) == 8 * pages);
    assert(c.ppuRead(0x1fff) == 9 * pages - 1);
  }
  write(0x5101, 3);
  write(0x5120, 7);
  write(0x5128, 9);
  assert(c.ppuRead(0) == 7);
  c.ppuTick(5, 5, 32, 24);
  assert(c.ppuRead(0) == 9);
  c.ppuTick(5, 261, 32, 24);
  assert(c.ppuRead(0) == 7);
  write(0x5104, 1);
  c.ppuTick(5, 1, 32, 24);
  (void)c.ppuRead(0x2000);
  c.ppuTick(5, 3, 32, 24);
  assert(c.ppuRead(0x23c0) == 0xaa);
  c.ppuTick(5, 5, 32, 24);
  assert(c.ppuRead(0) == 24);
  write(0x5200, 0x83);
  write(0x5202, 3);
  c.ppuTick(261, 321, 32, 24);
  assert(c.ppuRead(0x2000) == 0x86);
  c.ppuTick(261, 325, 32, 24);
  assert(c.ppuRead(0) == 12);
}
void irq() {
  auto c = fixture();
  NES::Ppu ppu;
  ppu.mask = 24;
  c.cpuWrite(0x5203, 2, 0);
  for (int i = 0; i < 341 * 3 + 6; ++i) {
    ppu.tick(c);
    if (i % 3 == 2)
      c.cpuTick();
  }
  assert(c.cpuRead(0x5204) == 0xc0 && !c.cpuIrq());
  c.cpuWrite(0x5204, 128, 0);
  assert(c.cpuIrq());
  auto save = c.state();
  auto invalid = save;
  invalid.irqPending = 0;
  assert(!c.validState(invalid));
  assert(c.cpuBusRead(0x5204) == 0xc0 && !c.cpuIrq());
  c.restore(save);
  c.cpuWrite(0x5010, 128, 0);
  c.cpuWrite(0x5011, 0, 0);
  assert(c.cpuBusRead(0x5204) == 0xc0 && c.cpuIrq());
  assert(c.cpuBusRead(0x5010) == 128 && !c.cpuIrq());
  (void)c.cpuBusRead(0xfffa);
  assert(c.cpuRead(0x5204) == 0);
}
void audio() {
  auto c = fixture();
  c.cpuWrite(0x5015, 3, 0);
  for (unsigned base : {0x5000u, 0x5004u}) {
    c.cpuWrite(base, 0x9f, 0);
    c.cpuWrite(base + 2, 50, 0);
    c.cpuWrite(base + 3, 24, 0);
  }
  assert(c.cpuRead(0x5015) == 3);
  auto save = c.state();
  auto play = [&] {
    std::vector<int16_t> samples;
    for (int i = 0; i < 15000; ++i) {
      c.cpuTick();
      samples.push_back(c.expansionSample());
    }
    return samples;
  };
  auto samples = play();
  assert(c.cpuRead(0x5015) == 0 && c.expansionSample() == 0);
  assert(*std::min_element(samples.begin(), samples.end()) < 0);
  assert(*std::max_element(samples.begin(), samples.end()) > 0);
  c.restore(save);
  assert(samples == play());
  c.cpuWrite(0x5010, 129, 0);
  c.cpuWrite(0x5114, 0x81, 0);
  (void)c.cpuBusRead(0x8000);
  assert(c.expansionSample() > 0);
  c.cpuWrite(0x5114, 0x80, 0);
  (void)c.cpuRead(0x8000);
  assert(!c.cpuIrq());
  (void)c.cpuBusRead(0x8000);
  assert(c.cpuIrq());
}
} // namespace
int main() {
  memory();
  irq();
  audio();
}
