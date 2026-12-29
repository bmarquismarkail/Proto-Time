// End-to-end MMC5 regression using only the public machine interface.
#include "cores/nes/NesMachine.hpp"
#include <algorithm>
#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <vector>

namespace {
std::vector<uint8_t> fixture() {
  std::vector<uint8_t> image(16 + 65536 + 8192);
  const uint8_t header[] = {'N', 'E', 'S', 26, 4, 1, 0x52}; // mapper 5, battery
  std::copy_n(header, sizeof(header), image.begin());
  auto prg = image.begin() + 16;
  for (unsigned i = 0; i < 8; ++i)
    std::fill_n(prg + 8192 * i, 8192, i);
  // Fixed bank. Enable interrupts and loop until a scanline IRQ is raised.
  const uint8_t code[] = {0x58, 0x4c, 0x01, 0xe0};
  // Acknowledge via $5204, store its status in $01 and count IRQs in $00.
  const uint8_t irq[] = {0xad, 0x04, 0x52, 0x85, 1, 0xe6, 0, 0x40};
  const uint8_t vectors[] = {0, 0xe0, 0x10, 0xe0};
  std::copy_n(code, sizeof(code), prg + 0xe000);
  std::copy_n(irq, sizeof(irq), prg + 0xe010);
  std::copy_n(vectors, sizeof(vectors), prg + 0xfffc);
  return image;
}

void run(BMMQ::NesMachine &machine, unsigned n) {
  while (n--)
    machine.step();
}
} // namespace

int main() {
  char directory[] = "/tmp/nes-mapper-machine-XXXXXX";
  auto tmp = ::mkdtemp(directory);
  if (!tmp)
    return 1;
  const std::filesystem::path root(tmp);
  struct Cleanup {
    std::filesystem::path path;
    ~Cleanup() { std::filesystem::remove_all(path); }
  } cleanup{root};
  const auto path = root / "test.nes";
  const auto state = root / "test.state";
  const auto rom = fixture();
  {
    BMMQ::NesMachine m;
    m.setRomSourcePath(path);
    m.loadRom(rom);
    auto &r = m.runtimeContext();
    assert(r.readRegister16("PC") == 0xe000);
    r.write8(0x5102, 2);
    r.write8(0x5103, 1);
    r.write8(0x5113, 1);
    r.write8(0x6003, 0x51);
    r.write8(0x5114, 3);
    r.write8(0x8003, 0xa7);
    r.write8(0x5115, 0x85);
    assert(r.peek8(0x6003) == 0x51 && r.peek8(0x8003) == 0xa7 &&
           r.peek8(0xa000) == 5);
    // Only the cartridge produces sound. The five base APU stems stay silent.
    r.write8(0x5015, 1);
    r.write8(0x5000, 0xbf);
    r.write8(0x5002, 99);
    r.write8(0x5003, 8);
    r.write8(0x5203, 30);
    r.write8(0x5204, 128);
    r.write8(0x2001, 0x18);
    run(m, 500);
    assert(r.peek8(0) == 0 && (r.peek8(0x5204) & 0x40));
    m.save_state(state);
    auto start = m.deterministicStateFingerprint();
    run(m, 7000);
    assert(r.peek8(0) == 1 && (r.peek8(1) & 0xc0) == 0xc0);
    const auto packet = m.realtimeAudioPacket();
    assert(packet && !packet->pcmSamples.empty() &&
           !packet->voiceStems.empty());
    const auto &pcm = packet->pcmSamples;
    assert(*std::min_element(pcm.begin(), pcm.end()) < 0);
    assert(*std::max_element(pcm.begin(), pcm.end()) > 0);
    assert(std::all_of(packet->voiceStems.begin(), packet->voiceStems.end(),
                       [](auto v) { return v == 0; }));
    auto finish = m.deterministicStateFingerprint();
    r.write8(0x5015, 0);
    r.write8(0x5204, 0);
    r.write8(0x8003, 0);
    r.write8(0x5113, 3);
    r.write8(0x5114, 0x82);
    assert(r.peek8(0x6003) == 0 && r.peek8(0x8003) == 2);
    m.load_state(state);
    assert(m.deterministicStateFingerprint() == start);
    assert(r.peek8(0x6003) == 0x51 && r.peek8(0x8003) == 0xa7);
    run(m, 7000);
    assert(m.deterministicStateFingerprint() == finish);
    assert(m.recentAudioSamples() == pcm);
    m.flushPendingBackgroundWork();
  }
  BMMQ::NesMachine reloaded;
  reloaded.setRomSourcePath(path);
  reloaded.loadRom(rom);
  auto &bus = reloaded.runtimeContext();
  bus.write8(0x5113, 3);
  assert(bus.peek8(0x6003) == 0xa7);
  bus.write8(0x5113, 1);
  assert(bus.peek8(0x6003) == 0x51);
}
