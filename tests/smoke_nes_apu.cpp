#include "cores/nes/Apu.hpp"
#include <algorithm>
#include <cassert>
int main() {
  NES::Apu a;
  a.write(0x4015, 1);
  a.write(0x4000, 0xbf);
  a.write(0x4002, 100);
  a.write(0x4003, 0);
  assert(a.status() == 1);
  assert(a.writing.size && a.writing.entries[a.writing.size - 1].gate);
  for (unsigned i = 0; i < 29830; i++)
    a.tick();
  assert(a.frameIrq && a.frames == 3 && a.valid());
  assert(std::ranges::max(a.recent[0]) > 0 &&
         std::ranges::min(a.recent[0]) < 0);
  a.write(0x4017, 64);
  a.write(0x4010, 128);
  a.write(0x4015, 16);
  assert(a.needsSample() && a.address == 0xc000 && a.status() == 16);
  a.acceptSample(255);
  assert(a.status() == 128);
  for (unsigned i = 0; i < 8000; i++)
    a.tick();
  assert(a.level == 16);
  a.write(0x4015, 0);
  assert(!a.status());
}
