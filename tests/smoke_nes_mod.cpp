#include "cores/nes/NesMachine.hpp"
#include "machine/BackgroundTaskService.hpp"
#include <cassert>
#include <chrono>
#include <fstream>
#include <future>
#include <memory>
#include <nlohmann/json.hpp>
#include <openssl/sha.h>

namespace {
void batterySaves(const std::filesystem::path &root) {
  using namespace BMMQ;
  using namespace std::chrono_literals;
  BackgroundTaskService tasks(1, 1);
  NesMachine m;
  m.setBackgroundTaskService(&tasks);
  const auto save = root / "background.sav";
  const auto sentinel = root / "background.sav.tmp";
  std::ofstream(sentinel) << "unrelated";
  std::vector<uint8_t> image(16 + 16384);
  const uint8_t header[] = {'N', 'E', 'S', 26, 1, 0, 2};
  std::copy_n(header, sizeof(header), image.begin());
  image[16] = 0x4c; // JMP $8000, three CPU cycles per instruction
  image[18] = image[image.size() - 3] = 0x80;
  m.setRomSourcePath(root / "background.nes");
  m.loadRom(image);
  auto run = [&] {
    for (int i = 0; i < 10000; ++i)
      m.step(); // at least one VBlank
  };
  auto stored = [&] {
    assert(std::filesystem::file_size(save) == 8192);
    return std::ifstream(save, std::ios::binary).get();
  };
  auto saves = [&] {
    return tasks.stats().categories[size_t(BackgroundJobCategory::SaveFlush)];
  };
  auto &r = m.runtimeContext();
  r.write8(0x6000, 11);
  run(); // stopped service rejects the job; dirty RAM must survive
  assert(!std::filesystem::exists(save));
  tasks.start();
  auto holdWorker = [&] {
    auto started = std::make_shared<std::promise<void>>();
    std::promise<void> release;
    assert(tasks.submit([started, gate = release.get_future().share()] {
      started->set_value();
      gate.wait_for(10s);
    }));
    assert(started->get_future().wait_for(5s) == std::future_status::ready);
    return release;
  };
  auto release = holdWorker();
  run();
  assert(saves().submitted == 1 && !std::filesystem::exists(save));
  r.write8(0x6000, 22);
  run(); // no second writer while the first snapshot is outstanding
  assert(saves().submitted == 1);
  release.set_value();
  assert(tasks.waitUntilIdle(5s) && stored() == 11);
  run();
  assert(tasks.waitUntilIdle(5s) && stored() == 22);
  assert(saves().completed == 2);

  // Force a rename failure after the temporary file has been fully written.
  std::filesystem::remove(save);
  std::filesystem::create_directory(save);
  r.write8(0x6000, 33);
  run();
  assert(tasks.waitUntilIdle(5s) && tasks.stats().taskFailures == 1);
  bool failed = false;
  try {
    m.flushPendingBackgroundWork();
  } catch (const std::system_error &) {
    failed = true;
  }
  assert(failed && std::filesystem::is_directory(save));
  for (const auto &entry : std::filesystem::directory_iterator(root))
    assert(!entry.path().filename().string().starts_with("background.sav.tmp."));
  assert(std::filesystem::file_size(sentinel) == 9);
  std::filesystem::remove(save);
  run();
  assert(tasks.waitUntilIdle(5s) && stored() == 33);
  // Shutdown can discard a queued snapshot. Draining must still persist RAM.
  release = holdWorker();
  r.write8(0x6000, 41);
  run();
  assert(tasks.cancelAll() == 1);
  release.set_value();
  assert(tasks.waitUntilIdle(5s) && stored() == 33);
  m.flushPendingBackgroundWork();
  assert(stored() == 41);
  m.setBackgroundTaskService(nullptr);
  r.write8(0x6000, 44);
  run();
  assert(stored() == 44);
}
} // namespace

int main(int argc, char **argv) {
  using namespace BMMQ;
  assert(argc == 2);
  auto pattern =
      (std::filesystem::temp_directory_path() / "time-nes-mod-XXXXXX").string();
  auto *dir = mkdtemp(pattern.data());
  assert(dir);
  const std::filesystem::path root(dir);
  struct Cleanup {
    std::filesystem::path path;
    ~Cleanup() { std::filesystem::remove_all(path); }
  } cleanup{root};
  batterySaves(root);
  std::vector<uint8_t> rom(16 + 512 + 0x8000);
  const uint8_t header[] = {'N', 'E', 'S', 26, 2, 0, 6}; // battery and trainer
  std::copy_n(header, sizeof(header), rom.begin());
  rom[16] = 0x72;
  rom[528] = 0x20;
  rom[529] = 0;
  rom[530] = 0xc0; // JSR $C000
  rom[528 + 0x4000] = 0xea;
  rom[rom.size() - 3] = 0x80;
  uint8_t digest[SHA256_DIGEST_LENGTH];
  SHA256(rom.data(), rom.size(), digest);
  std::string hash;
  constexpr char digits[] = "0123456789abcdef";
  for (auto b : digest) {
    hash += digits[b >> 4];
    hash += digits[b & 15];
  }
  auto patch = [&](int bank) {
    nlohmann::json manifest = {{"schemaVersion", 1},
                               {"id", "fixture"},
                               {"version", "1"},
                               {"target", "nes"},
                               {"romSha256", hash}};
    manifest["patches"].push_back({{"bank", bank},
                                   {"address", 0xc000},
                                   {"expected", "ea"},
                                   {"replacement", "60"}});
    std::ofstream(root / "manifest.json") << manifest;
    return Modding::loadModDirectories(std::span(&root, 1), rom, "nes");
  };
  assert(!patch(2).prepared);
  auto result = patch(1);
  assert(result.prepared && result.prepared->rom[528 + 0x4000] == 0x60);
  NesMachine m;
  m.setRomSourcePath(root / "fixture.nes");
  m.loadRom(result.prepared->rom);
  auto &r = m.runtimeContext();
  assert(r.peek8(0x7000) == 0x72);
  r.write8(0x6000, 0x42);
  m.flushPendingBackgroundWork();
  assert(std::filesystem::file_size(root / "fixture.sav") == 8192);
  m.setRomSourcePath(root / "fixture.nes");
  m.loadRom(result.prepared->rom);
  assert(r.peek8(0x6000) == 0x42);
  const auto region = m.modHost().createRegion("fixture:pool", 4);
  Modding::LoadedMod metadata{"fixture",          "1",     0,
                              {{"pool", region}}, argv[1], {}};
  auto load = [&] { return Modding::NativeMod::load(metadata, m.modHost()); };
  assert(!m.installNativeTrampoline(0xc000, 0, load(), 1));
  assert(m.installNativeTrampoline(0xc000, 1, load(), 1));
  m.step();
  assert(r.readRegister16("PC") == 0xc000);
  m.step();
  assert(r.readRegister16("PC") == 0x8003 && r.readRegister8("A") == 1);
  assert(m.modHost().region(region)[0] == 1);
  m.save_state(root / "mod.state");
  const auto fingerprint = m.deterministicStateFingerprint();
  m.modHost().region(region)[0] = 99;
  assert(m.deterministicStateFingerprint() != fingerprint);
  m.load_state(root / "mod.state");
  assert(m.modHost().region(region)[0] == 1);
  assert(m.deterministicStateFingerprint() == fingerprint);
  m.clearNativeTrampolines();
}
