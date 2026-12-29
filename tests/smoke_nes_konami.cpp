#include "cores/nes/Cartridge.hpp"
#include <algorithm>
#include <cassert>
#include <stdexcept>

namespace {
using NES::Cartridge;
Cartridge labelled(unsigned mapper, unsigned sub = 0) {
  std::vector<uint8_t> bytes(16 + 131072 + 32768);
  const uint8_t header[] = {'N',
                            'E',
                            'S',
                            26,
                            8,
                            4,
                            uint8_t(mapper << 4),
                            uint8_t((mapper & 240) | (sub ? 8 : 0)),
                            uint8_t(sub << 4),
                            0,
                            7};
  std::copy_n(header, sizeof(header), bytes.begin());
  auto p = bytes.begin() + 16;
  for (int i = 0; i < 16; ++i)
    p = std::fill_n(p, 8192, i);
  for (int i = 0; i < 32; ++i)
    p = std::fill_n(p, 1024, i);
  Cartridge c;
  c.load(bytes);
  assert(c.submapper == sub);
  return c;
}
void ticks(Cartridge &c, int n) {
  while (n--)
    c.cpuTick();
}
void irq(Cartridge &c, unsigned latch, unsigned control, unsigned ack) {
  c.cpuWrite(latch, 254, 0);
  c.cpuWrite(control, 6, 0);
  ticks(c, 1);
  assert(!c.cpuIrq());
  ticks(c, 1);
  assert(c.cpuIrq());
  c.cpuWrite(ack, 0, 0);
  ticks(c, 342);
  assert(!c.cpuIrq());
  c.cpuWrite(latch, 255, 0);
  c.cpuWrite(control, 3, 0);
  for (int clocks : {114, 114, 113}) {
    ticks(c, clocks - 1);
    assert(!c.cpuIrq());
    ticks(c, 1);
    assert(c.cpuIrq());
    c.cpuWrite(ack, 0, 0);
  }
}
void six(unsigned id) {
  auto c = labelled(id);
  unsigned one = id == 24 ? 1 : 2, two = one ^ 3;
  c.cpuWrite(0x8000, 3, 0);
  c.cpuWrite(0xc000, 11, 0);
  assert(c.cpuRead(0x8000) == 6 && c.cpuRead(0xa000) == 7 &&
         c.cpuRead(0xc000) == 11 && c.cpuRead(0xe000) == 15);
  c.cpuWrite(0xd000 + one, 9, 0);
  c.cpuWrite(0xd000 + two, 14, 0);
  assert(c.ppuPeek(0x400) == 9 && c.ppuPeek(0x800) == 14);
  c.cpuWrite(0xb003, 0x21, 0);
  assert(c.ppuPeek(0x800) == 8 && c.ppuPeek(0xc00) == 9);
  c.cpuWrite(0xb003, 0x20, 0);
  c.ppuWrite(0x2000, 1);
  c.ppuWrite(0x2400, 2);
  assert(c.ppuPeek(0x2800) == 1 && c.ppuPeek(0x2c00) == 2);
  c.cpuWrite(0xb003, 0xa4, 0);
  assert(c.ppuPeek(0x2400) == 1 && c.ppuPeek(0x2800) == 2);
  c.cpuWrite(0x6000, 17, 0);
  assert(c.cpuRead(0x6000) == 17);
  c.cpuWrite(0xb003, 0x31, 0);
  c.cpuWrite(0xe000, 8, 0);
  assert(c.cpuRead(0x6000) == 255 && c.ppuPeek(0x2000) == 8);
  c.ppuWrite(0x2000, 66);
  assert(c.ppuPeek(0x2000) == 8);
  c.cpuWrite(0x9000, 15, 0);
  c.cpuWrite(0x9000 + two, 128, 0);
  unsigned count = 0;
  for (int i = 0; i < 32; ++i) {
    c.cpuTick();
    count += c.expansionSample() != 0;
  }
  assert(count == 2);
  c.cpuWrite(0x9000 + two, 0, 0);
  c.cpuWrite(0xa000, 0x8f, 0);
  c.cpuWrite(0xa000 + two, 128, 0);
  assert(c.expansionSample() == -1500);
  c.cpuWrite(0xa000 + two, 0, 0);
  c.cpuWrite(0xb000, 8, 0);
  c.cpuWrite(0xb000 + two, 128, 0);
  ticks(c, 12);
  assert(c.expansionSample() == -600);
  c.cpuWrite(0x9003, 1, 0);
  ticks(c, 2);
  assert(c.expansionSample() == -600);
  c.cpuWrite(0x9003, 0, 0);
  ticks(c, 2);
  assert(c.expansionSample() == 0);
  irq(c, 0xf000, 0xf000 + one, 0xf000 + two);
  assert(c.validState(c.state()));
}
void seven(unsigned sub) {
  auto c = labelled(85, sub);
  unsigned hi = sub == 1 ? 8 : 16;
  c.cpuWrite(0x8000, 2, 0);
  c.cpuWrite(0x8000 + hi, 3, 0);
  c.cpuWrite(0x9000, 4, 0);
  assert(c.cpuRead(0x8000) == 2 && c.cpuRead(0xa000) == 3 &&
         c.cpuRead(0xc000) == 4 && c.cpuRead(0xe000) == 15);
  c.cpuWrite(0xd000 + hi, 13, 0);
  assert(c.ppuPeek(0x1c00) == 13);
  c.cpuWrite(0xe000, 0x83, 0);
  c.ppuWrite(0x2000, 55);
  assert(c.ppuPeek(0x2c00) == 55);
  irq(c, 0xe000 + hi, 0xf000, 0xf000 + hi);
  auto fm = [&](unsigned reg, uint8_t v) {
    c.cpuWrite(0x9010, reg, 0);
    ticks(c, 6);
    c.cpuWrite(0x9030, v, 0);
    ticks(c, 42);
  };
  fm(0x35, 0x30);
  fm(0x15, 0x8f);
  fm(0x25, 0x19);
  auto capture = [&] {
    std::vector<int16_t> values;
    for (int i = 0; i < 400; ++i) {
      ticks(c, 36);
      values.push_back(c.expansionSample());
    }
    return values;
  };
  auto snapshot = c.state();
  auto samples = capture();
  c.restore(snapshot);
  assert(samples == capture());
  auto [lo, high] = std::minmax_element(samples.begin(), samples.end());
  if (sub == 1)
    assert(*lo == 0 && *high == 0);
  else
    assert(*lo < 0 && *high > 0);
  c.cpuWrite(0xe000, 64, 0);
  assert(c.expansionSample() == 0);
  auto muted = c.state();
  muted.audio[1] = 1;
  assert(!c.validState(muted));
  ticks(c, 720);
  assert(c.expansionSample() == 0);
  if (sub == 1)
    return;
  c.cpuWrite(0xe000, 0, 0);
  // Custom patch with a sustained carrier, rapid attack and release.
  fm(1, 0x21);
  fm(5, 0xf0);
  fm(7, 0x0f);
  fm(0x10, 0);
  fm(0x20, 0x19);
  auto custom = capture();
  assert(*std::max_element(custom.begin(), custom.end()) > 100);
  // 256 * 2^4 / 2^19 gives exactly one cycle per 128 FM samples.
  for (int n = 0; n < 128; ++n) {
    assert(custom[n] == custom[n + 128]);
    assert(custom[n] == -custom[n + 64]);
  }
  fm(15, 4);
  ticks(c, 360);
  assert(c.expansionSample() == 0);
  fm(15, 0);
  ticks(c, 360);
  assert(c.expansionSample() != 0);
  fm(0x20, 9);
  ticks(c, 36000);
  assert(c.expansionSample() == 0);
  auto invalid = c.state();
  invalid.audio[1] = 0x7fffffff;
  assert(!c.validState(invalid));
}
} // namespace
int main() {
  six(24);
  six(26);
  seven(0);
  seven(1);
  seven(2);
}
