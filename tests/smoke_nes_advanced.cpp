#include "cores/nes/Cartridge.hpp"
#include <algorithm>
#include <cassert>

namespace {
using NES::Cartridge;
Cartridge fixture(unsigned id, bool battery = false, int sub = -1,
                  uint8_t ram = 0) {
  unsigned prg = id == 153 ? 32 : 16;
  unsigned chr = id == 1 || id == 153 || id == 157 ? 0 : 16;
  std::vector<uint8_t> bytes(16 + prg * 16384 + chr * 8192);
  const uint8_t header[] = {'N',
                            'E',
                            'S',
                            26,
                            uint8_t(prg),
                            uint8_t(chr),
                            uint8_t((id << 4) | (battery ? 2 : 0)),
                            uint8_t(id & 240)};
  std::copy_n(header, sizeof(header), bytes.begin());
  if (sub >= 0) {
    bytes[7] |= 8;
    bytes[8] = sub << 4;
    bytes[10] = ram;
    if (!chr && id != 1)
      bytes[11] = 7;
  }
  auto it = bytes.begin() + 16;
  for (unsigned i = 0; i < prg * 2; i++)
    it = std::fill_n(it, 8192, i);
  for (unsigned i = 0; i < chr * 8; i++)
    it = std::fill_n(it, 1024, i);
  Cartridge c;
  c.load(bytes);
  assert(c.validState(c));
  return c;
}
void konami() {
  auto latch = fixture(22);
  latch.cpuWrite(0x6000, 1, 0);
  assert(latch.cpuRead(0x6000) == 0x61);
  latch.cpuWrite(0xb000, 6, 0);
  latch.cpuWrite(0xb002, 2, 0);
  assert(latch.ppuPeek(0) == 19);
  struct Pins {
    unsigned id, a0, a1;
  };
  for (auto [id, p, q] : {Pins{21, 2, 4},
                          {21, 64, 128},
                          {23, 1, 2},
                          {23, 4, 8},
                          {25, 2, 1},
                          {25, 8, 4}}) {
    auto c = fixture(id);
    c.cpuWrite(0x8000, 7, 0);
    c.cpuWrite(0x9000 + q, 3, 0);
    assert(c.cpuRead(0x8000) == 30 && c.cpuRead(0xc000) == 7);
    c.cpuWrite(0xb000 + q, 5, 0);
    c.cpuWrite(0xb000 + p + q, 2, 0);
    assert(c.ppuPeek(1024) == 37);
    c.cpuWrite(0xf000, 14, 0);
    c.cpuWrite(0xf000 + p, 15, 0);
    c.cpuWrite(0xf000 + q, 6, 0);
    c.cpuTick();
    assert(!c.cpuIrq());
    c.cpuTick();
    assert(c.cpuIrq());
    c.cpuWrite(0xf000 + p + q, 0, 0);
    assert(!c.cpuIrq() && !c.irqEnabled);
    c.cpuWrite(0xf000 + q, 2, 0);
    for (int n = 0; n < 227; n++)
      c.cpuTick();
    assert(!c.cpuIrq());
    c.cpuTick();
    assert(c.cpuIrq());
  }
}
void jaleco() {
  auto c = fixture(18);
  c.cpuWrite(0x9000, 3, 0);
  c.cpuWrite(0x9001, 1, 0);
  assert(c.cpuRead(0xc000) == 19 && c.cpuRead(0xe000) == 31);
  c.cpuWrite(0x9002, 3, 0);
  c.cpuWrite(0x6000, 0x42, 0);
  c.cpuWrite(0x9002, 1, 0);
  c.cpuWrite(0x6000, 0, 0);
  assert(c.cpuRead(0x6000) == 0x42);
  for (unsigned i = 0; i < 8; ++i) {
    unsigned a = 0xa000 + (i / 2) * 4096 + (i % 2) * 2;
    c.cpuWrite(a, i + 1, 0);
    c.cpuWrite(a + 1, 3, 0);
    assert(c.ppuPeek(i * 1024) == 49 + i);
  }
  c.cpuWrite(0xe000, 2, 0);
  c.cpuWrite(0xe001, 3, 0);
  c.cpuWrite(0xf000, 0, 0);
  c.cpuWrite(0xf001, 9, 0);
  c.cpuTick();
  c.cpuTick();
  assert(!c.cpuIrq());
  c.cpuTick();
  assert(c.cpuIrq());
  c.cpuWrite(0xf001, 1, 0);
  for (int i = 0; i < 63; ++i)
    c.cpuTick();
  assert(!c.cpuIrq());
  c.cpuTick();
  assert(c.cpuIrq());
}
struct I2c {
  Cartridge &c;
  void lines(bool clk, bool data) {
    c.cpuWrite(0x800d, (clk ? 32 : 0) | (data ? 64 : 0), 0);
  }
  void start() {
    lines(false, true);
    lines(true, true);
    lines(true, false);
    lines(false, false);
  }
  void stop() {
    lines(false, false);
    lines(true, false);
    lines(true, true);
  }
  bool bit(bool b) {
    lines(false, b);
    lines(true, b);
    bool out = c.cpuRead(0x6000) & 16;
    lines(false, b);
    return out;
  }
  void send(unsigned byte) {
    for (int i = 7; i >= 0; i--)
      bit(byte & (1 << i));
    assert(!bit(1));
  }
  unsigned receive() {
    unsigned result = 0;
    for (int i = 0; i < 8; i++)
      result = result * 2 + bit(1);
    bit(1);
    return result;
  }
};
void bandai() {
  for (unsigned a : {0x6000, 0x8000}) {
    auto c = fixture(16);
    c.cpuWrite(a + 8, 4, 0);
    assert(c.cpuRead(0x8000) == 8 && c.cpuRead(0xc000) == 30);
    c.cpuWrite(a + 11, 2, 0);
    c.cpuWrite(a + 10, 1, 0);
    c.cpuTick();
    assert(!c.cpuIrq());
    c.cpuTick();
    assert(c.cpuIrq());
    c.cpuWrite(a + 10, 0, 0);
    assert(!c.cpuIrq());
  }
  auto ram = fixture(153, true);
  ram.cpuWrite(0x800d, 32, 0);
  ram.cpuWrite(0x6000, 0x44, 0);
  assert(ram.cpuRead(0x6000) == 0x44);
  ram.cpuWrite(0x8002, 1, 0);
  (void)ram.ppuRead(0x800);
  assert(ram.cpuRead(0xc000) == 62);
  for (unsigned id : {16, 157, 159}) {
    auto c = fixture(id, true);
    I2c bus{c};
    assert(c.nvramSize == (id == 159 ? 128 : 256));
    bus.start();
    if (id != 159)
      bus.send(0xa0);
    bus.send(id == 159 ? 14 : 7);
    auto saved = c.state();
    bus.send(0xff);
    c.restore(saved);
    bus.send(0xa6);
    bus.stop();
    assert(c.prgRam[7] == 0xa6);
    bus.start();
    if (id != 159) {
      bus.send(0xa0);
      bus.send(7);
      bus.start();
    }
    bus.send(id == 159 ? 15 : 0xa1);
    assert(bus.receive() == 0xa6);
    bus.stop();
    assert(c.validState(c));
  }
}
void sunsoft() {
  auto c = fixture(69);
  auto cmd = [&](unsigned i, unsigned v) {
    c.cpuWrite(0x8000, i, 0);
    c.cpuWrite(0xa000, v, 0);
  };
  cmd(8, 4);
  assert(c.cpuRead(0x6000) == 4);
  cmd(8, 0xc0);
  c.cpuWrite(0x6000, 44, 0);
  assert(c.cpuRead(0x6000) == 44);
  cmd(8, 0x40);
  assert(c.cpuRead(0x6000) == 255);
  cmd(9, 8);
  cmd(10, 6);
  cmd(11, 5);
  assert(c.cpuRead(0x8000) == 8 && c.cpuRead(0xa000) == 6 &&
         c.cpuRead(0xc000) == 5 && c.cpuRead(0xe000) == 31);
  cmd(14, 1);
  cmd(13, 129);
  c.cpuTick();
  assert(!c.cpuIrq());
  c.cpuTick();
  assert(c.cpuIrq());
  cmd(13, 0);
  assert(!c.cpuIrq());
  auto audio = [&](unsigned i, unsigned v) {
    c.cpuWrite(0xc000, i, 0);
    c.cpuWrite(0xe000, v, 0);
  };
  assert(!c.expansionSample());
  audio(7, 0x3e);
  audio(8, 15);
  auto start = c.expansionSample();
  audio(14, 255);
  audio(15, 255);
  assert(c.validState(c.state()) && c.expansionSample() == start);
  assert(start);
  for (int n = 0; n < 16; n++)
    c.cpuTick();
  assert(c.expansionSample() == -start);
  audio(8, 16);
  audio(13, 14);
  audio(7, 0x36);
  auto saved = c.state();
  for (int n = 0; n < 723; n++)
    c.cpuTick();
  auto sample = c.expansionSample();
  c.restore(saved);
  for (int n = 0; n < 723; n++)
    c.cpuTick();
  assert(sample == c.expansionSample());
}
void variants() {
  auto v2 = fixture(23, false, 3);
  v2.cpuWrite(0x6000, 1, 0);
  assert(v2.cpuRead(0x6000) == 0x61);
  v2.cpuWrite(0x9002, 2, 0);
  v2.cpuWrite(0xf002, 6, 0);
  assert(!v2.irqEnabled && v2.cpuRead(0xc000) == 30);
  auto v2ram = fixture(25, true, 3, 0x70);
  v2ram.cpuWrite(0x6000, 123, 0);
  assert(v2ram.cpuRead(0x6000) == 123);
  auto v4 = fixture(21, false, 2, 5);
  v4.cpuWrite(0x9002, 3, 0);
  assert(v4.cpuRead(0x8000) == 0);
  v4.cpuWrite(0x9080, 3, 0);
  assert(v4.cpuRead(0x8000) == 30);
  v4.cpuWrite(0x6000, 22, 0);
  assert(v4.cpuRead(0x6800) == 22 && v4.cpuRead(0x7000) == 255);
  auto early = fixture(16, false, 4);
  early.cpuWrite(0x8008, 2, 0);
  assert(early.cpuRead(0x8000) == 0);
  early.cpuWrite(0x6008, 2, 0);
  assert(early.cpuRead(0x8000) == 4);
  auto late = fixture(16, true, 5, 0x20);
  late.cpuWrite(0x6008, 2, 0);
  assert(late.cpuRead(0x8000) == 0);
  assert(late.nvramSize == 256);
  assert(fixture(157, true, 0, 0x10).nvramSize == 384);
  assert(fixture(157, false, 0).nvramSize == 256);
}
void twoMe() {
  auto c = fixture(1, true, 6, 0x90);
  assert(c.nvramSize == 32768 + 128);
  uint64_t cycle = 0;
  auto serial = [&](int a, int v) {
    for (int i = 0; i < 5; i++)
      c.cpuWrite(a, (v >> i) & 1, cycle += 2);
  };
  auto clock = [&](int bit) {
    serial(0xa000, 16 | bit);
    serial(0xa000, 18 | bit);
    return c.cpuRead(0x6000) & 1;
  };
  auto send = [&](unsigned value, int bits) {
    for (int i = bits - 1; i >= 0; i--)
      clock((value >> i) & 1);
  };
  auto command = [&](unsigned opcode) {
    serial(0x8000, 0x1c);
    serial(0xa000, 16);
    serial(0x8000, 0x1d);
    send(0x100 | opcode, 9);
  };
  serial(0xa000, 12);
  c.cpuWrite(0x6000, 99, cycle += 2);
  serial(0xa000, 0);
  assert(c.cpuRead(0x6000) != 99);
  serial(0xa000, 12);
  assert(c.cpuRead(0x6000) == 99);
  command(0x42);
  send(0, 16);
  assert(c.prgRam[32768 + 4] == 255);
  command(0x30);
  command(0x42);
  send(0xb3, 8);
  auto saved = c.state();
  send(0, 8);
  c.restore(saved);
  send(0x65, 8);
  assert(c.prgRam[32768 + 4] == 0xb3 && c.prgRam[32768 + 5] == 0x65);
  command(0x82);
  assert(!(c.cpuRead(0x6000) & 1));
  int value = 0;
  for (int i = 0; i < 16; i++)
    value = value * 2 + clock(0);
  assert(value == 0xb365);
  command(0xc2);
  assert(c.prgRam[32768 + 4] == 255 && c.prgRam[32768 + 5] == 255);
}
} // namespace
int main() {
  variants();
  twoMe();
  konami();
  bandai();
  jaleco();
  sunsoft();
}
