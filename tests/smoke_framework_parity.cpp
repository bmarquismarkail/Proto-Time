// Exercise the same public contracts on every built-in, without core downcasts.
#include "emulator/MachineFactory.hpp"
#include "inst_cycle/executor/PluginContract.hpp"
#include "machine/plugins/debug/DebugMachine.hpp"
#include <cassert>
#include <iostream>
#include <unistd.h>

namespace {
using namespace BMMQ;
std::vector<uint8_t> fixture(std::string_view id) {
  std::vector<uint8_t> image(id == "nes" ? 16 + 16384 : 32768);
  if (id == "nes") {
    const uint8_t header[] = {'N', 'E', 'S', 26, 1};
    const uint8_t loop[] = {0xe8, 0x4c, 0, 0x80}; // INX, JMP
    std::copy_n(header, sizeof(header), image.begin());
    std::copy_n(loop, sizeof(loop), image.begin() + 16);
    image[image.size() - 3] = 0x80;
  } else {
    assert(id == "gameboy" || id == "gamegear");
    auto pc = id == "gameboy" ? 0x100 : 0;
    image[pc] = 0x04; // INC B, JR -3 on both CPUs
    image[pc + 1] = 0x18;
    image[pc + 2] = 0xfd;
  }
  return image;
}

void run(Machine &machine, unsigned count) {
  while (count) {
    const auto result = machine.runSlice({.maxInstructions = count});
    assert(result.progress.retiredInstructions > 0 &&
           result.progress.retiredInstructions <= count);
    assert(result.progress.retiredCycles > 0);
    count -= result.progress.retiredInstructions;
  }
}

void check(const MachineDescriptor &descriptor) {
  const auto &id = descriptor.id;
  const auto image = fixture(id);
  std::string reference;
  for (auto backend :
       {ExecutionBackend::Baseline, ExecutionBackend::CachedBlock,
        ExecutionBackend::PortableIr}) {
    auto machine = MachineRegistry::builtins().create(id);
    auto &m = *machine;
    assert(dynamic_cast<IIrComponentAwareMachine *>(&m));
    assert(dynamic_cast<Debug::IDebugMachineV1 *>(&m));
    assert(m.supportsVisualPacks() && m.supportsVisualCapture() &&
           m.visualTargetId() == id);
    assert(!m.describeIoRegions().empty());
    if (backend == ExecutionBackend::CachedBlock)
      m.attachExecutorPolicy(Plugin::VisibleStatePreservingStepPolicy{});
    if (backend == ExecutionBackend::PortableIr)
      m.attachExecutorPolicy(Plugin::PortableIrStepPolicy{});
    const auto beforeLoad = m.observationGeneration();
    m.loadRom(image);
    assert(m.observationGeneration() > beforeLoad);
    assert(m.attachedExecutorPolicy().backend() == backend);
    const auto region = m.modHost().createRegion("parity", 8);
    m.modHost().region(region)[0] = 42;
    run(m, 15000);
    const auto audio = m.realtimeAudioPacket();
    assert(audio && audio->frameCounter && !audio->pcmSamples.empty());
    const VideoDebugRenderRequest request{descriptor.defaultFrameWidth,
                                          descriptor.defaultFrameHeight};
    const auto video = m.realtimeVideoPacket(request);
    assert(video &&
           video->packet.pixelCount() == size_t(descriptor.defaultFrameWidth *
                                                descriptor.defaultFrameHeight));
    assert(m.videoStateSnapshot() && m.videoDebugFrameModel(request));
    const auto path =
        std::filesystem::temp_directory_path() /
        ("parity-" + id + "-" + std::to_string(getpid()) + ".state");
    m.save_state(path);
    run(m, 1000);
    const auto fingerprint = m.deterministicStateFingerprint();
    if (reference.empty())
      reference = fingerprint;
    assert(!fingerprint.empty() && fingerprint == reference);
    m.modHost().region(region)[0] = 0;
    const auto beforeRestore = m.observationGeneration();
    m.load_state(path);
    assert(m.observationGeneration() > beforeRestore);
    assert(m.modHost().region(region)[0] == 42);
    run(m, 1000);
    assert(m.deterministicStateFingerprint() == fingerprint);
    std::filesystem::remove(path);
    std::cout << id << " " << executionBackendName(backend) << " passed"
              << std::endl;
  }
}
} // namespace
int main() {
  const auto descriptors = BMMQ::MachineRegistry::builtins().descriptors();
  assert(descriptors.size() == 3);
  for (const auto &descriptor : descriptors)
    check(descriptor);
}
