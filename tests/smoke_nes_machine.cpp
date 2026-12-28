#include "cores/nes/Ir.hpp"
#include "cores/nes/NesMachine.hpp"
#include "emulator/MachineFactory.hpp"
#include "inst_cycle/executor/PluginContract.hpp"
#include "machine/SaveState.hpp"
#include <cassert>
#include <fstream>
#include <unistd.h>
using namespace BMMQ;
namespace {
std::vector<uint8_t> image() {
  std::vector<uint8_t> rom(16 + 16384);
  const uint8_t header[] = {'N', 'E', 'S', 0x1a, 1};
  std::copy_n(header, sizeof(header), rom.begin());
  // Enable NMI. Increment zero-page RAM in a tight loop and count NMIs at $01.
  const uint8_t code[] = {0xa9, 0x80, 0x8d, 0x00, 0x20, 0xe6, 0,
                          0x4c, 5,    0x80, 0xe6, 1,    0x40};
  std::copy_n(code, sizeof(code), rom.begin() + 16);
  const uint8_t vectors[] = {10, 0x80, 0, 0x80, 10, 0x80};
  std::copy_n(vectors, 6, rom.end() - 6);
  return rom;
}
void run(Machine &m, unsigned instructions) {
  while (instructions) {
    auto result = m.runSlice({.maxInstructions = instructions});
    assert(result.progress.retiredInstructions);
    instructions -= result.progress.retiredInstructions;
  }
}
} // namespace
int main() {
  auto built = createMachine("nes");
  assert(built.descriptor.defaultFrameWidth == 256 &&
         built.descriptor.defaultFrameHeight == 240);
  auto &m = dynamic_cast<NesMachine &>(*built.machine);
  auto &r = m.runtimeContext();
  auto rom = image();
  m.loadRom(rom);
  assert(m.clockHz() == 1789773 && r.readRegister16("PC") == 0x8000);
  m.step();
  assert(r.getLastFeedback().retiredCycles == 2 && r.readRegister8("A") == 128);
  m.step();
  assert(r.getLastFeedback().retiredCycles == 4);
  r.write8(0x200, 0x55);
  assert(r.peek8(0x1a00) == 0x55);
  r.write8(0x4014, 2);
  m.step();
  assert(r.getLastFeedback().retiredCycles >= 518 &&
         r.getLastFeedback().retiredCycles <= 519);
  assert(m.videoStateSnapshot()->oam.at(0) == 0x55);
  m.setAnalysisInput(0x51);
  r.write8(0x4016, 1);
  r.write8(0x4016, 0);
  for (unsigned i = 0; i < 8; ++i) {
    assert((r.peek8(0x4016) & 1) == ((0x85 >> i) & 1));
    assert((r.read8(0x4016) & 1) == ((0x85 >> i) & 1));
  }
  assert(r.read8(0x4016) & 1);
  r.write8(0x4015, 1);
  r.write8(0x4000, 0xbf);
  r.write8(0x4002, 100);
  r.write8(0x4003, 0);
  run(m, 2500);
  auto first = m.realtimeAudioPacket();
  assert(first && !first->events.empty());
  const auto &note = first->events.back();
  assert(note.voiceId == 0 && note.gate && note.frequencyMilliHz > 1000000);
  run(m, 15500);
  assert(r.peek8(1) >= 2);
  assert(m.audioFrameCounter() > 0);
  auto audio = m.realtimeAudioPacket();
  assert(audio && audio->pcmSamples.size() == 256 &&
         audio->voiceStems.size() == 1280);
  assert(m.realtimeVideoPacket({256, 240})->packet.pixelCount() == 61440);
  assert(m.videoDebugFrameModel({256, 240})->pixelCount() == 61440);
  auto path = std::filesystem::temp_directory_path() /
              ("nes-test-" + std::to_string(getpid()) + ".state");
  m.save_state(path);
  const auto previous = m.deterministicStateFingerprint();
  run(m, 3000);
  const auto after = m.deterministicStateFingerprint();
  m.load_state(path);
  assert(previous == m.deterministicStateFingerprint());
  run(m, 3000);
  assert(after == m.deterministicStateFingerprint());
  auto invalid = SaveStateReader::read(path);
  invalid.chunks.front().data.at(7) = 2;
  SaveStateReader::write(invalid, path);
  bool rejected = false;
  try {
    m.load_state(path);
  } catch (const std::invalid_argument &) {
    rejected = true;
  }
  assert(rejected && after == m.deterministicStateFingerprint());
  std::filesystem::remove(path);
  rejected = false;
  try {
    m.loadRom({});
  } catch (const std::invalid_argument &) {
    rejected = true;
  }
  assert(rejected && after == m.deterministicStateFingerprint());
}
