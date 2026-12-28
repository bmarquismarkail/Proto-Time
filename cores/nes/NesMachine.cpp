#include "NesMachine.hpp"
#include "Apu.hpp"
#include "Archive.hpp"
#include "Ir.hpp"
#include "Ppu.hpp"
#include "Space.hpp"
#include "Visual.hpp"
#include "inst_cycle/executor/PluginContract.hpp"
#include "machine/BackgroundTaskService.hpp"
#include "machine/SaveState.hpp"
#include "machine/plugins/PluginManager.hpp"
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <fstream>
#include <future>
#include <map>
#include <openssl/sha.h>
#include <sstream>
#include <system_error>
#include <unistd.h>

namespace BMMQ {
namespace {
constexpr std::array<IoRegionDescriptor, 6> regions{
    {{PluginCategory::System, 0, 0x800, "RAM", true, true},
     {PluginCategory::Video, 0x2000, 8, "PPU", true, true},
     {PluginCategory::Audio, 0x4000, 0x18, "APU", true, true},
     {PluginCategory::DigitalInput, 0x4016, 2, "Controllers", true, true},
     {PluginCategory::System, 0x6000, 0x2000, "PRG RAM", true, true},
     {PluginCategory::System, 0x8000, 0x8000, "PRG / mapper", true, true}}};
constexpr std::array<const char *, 6> names{"PC", "S", "A", "X", "Y", "P"};
struct State {
  NES::Cpu cpu;
  NES::Ppu ppu;
  NES::Apu apu;
  std::array<uint8_t, 2048> ram{};
  uint64_t instructions{};
  uint8_t mask{}, shift{}, shift2{}, bus{}, dmaPage{};
  bool strobe{}, dma{}, sampled{};
  template <class A> void visit(A &ar) {
    ar(cpu.pc, cpu.a, cpu.x, cpu.y, cpu.s, cpu.p, cpu.jammed, cpu.irqMaskDelay,
       ram, instructions, mask, shift, shift2, bus, dmaPage, strobe, dma,
       sampled, apu, ppu);
  }
  bool irq() const { return apu.dmcIrq || apu.frameIrq; }
  uint8_t buttons() const {
    // Host order: Right Left Up Down A B Select Start.
    return (mask >> 4) | ((mask & 12) << 2) | ((mask & 2) << 5) |
           ((mask & 1) << 7);
  }
};
struct Hook {
  uint8_t bank;
  uint32_t id;
  std::unique_ptr<Modding::NativeMod> module;
};

void writeBattery(const std::filesystem::path &path,
                  std::span<const uint8_t> bytes) {
  if (path.has_parent_path())
    std::filesystem::create_directories(path.parent_path());
  // Exclusive creation in the destination directory makes publication atomic
  // without following or truncating a pre-existing temporary file.
  auto tmp = path.string() + ".tmp.XXXXXX";
  const int fd = ::mkstemp(tmp.data());
  if (fd < 0)
    throw std::system_error(errno, std::generic_category(),
                            "NES battery create");
  int error = 0;
  while (!bytes.empty()) {
    const auto n = ::write(fd, bytes.data(), bytes.size());
    if (n < 0 && errno == EINTR)
      continue;
    if (n <= 0) {
      error = n < 0 ? errno : EIO;
      break;
    }
    bytes = bytes.subspan(static_cast<size_t>(n));
  }
  if (::close(fd) != 0 && !error)
    error = errno;
  if (!error && std::rename(tmp.c_str(), path.c_str()) == 0)
    return;
  if (!error)
    error = errno;
  ::unlink(tmp.c_str());
  throw std::system_error(error, std::generic_category(), "NES battery save");
}
} // namespace

struct NesMachine::Impl final : RuntimeContext,
                                NES::Bus,
                                ITranslationCapability,
                                IInvalidationCapability {
  // RuntimeContext::read8 is logically const but includes hardware read side
  // effects. peek8 is the side-effect-free inspection interface.
  mutable State state;
  mutable NES::Cartridge cart;
  NES::Analysis analysis;
  NES::Ir ir;
  std::vector<uint8_t> rom;
  std::optional<std::filesystem::path> source, savePath;
  bool dirty{};
  BackgroundTaskService *background{};
  std::future<void> pendingSave;

  // Only one writer per machine. New RAM writes set dirty independently of
  // the immutable snapshot, so completion cannot clear a newer edit.
  void flushBattery(bool drain) {
    if (pendingSave.valid()) {
      if (!drain && pendingSave.wait_for(std::chrono::seconds(0)) !=
                        std::future_status::ready)
        return;
      try {
        pendingSave.get();
      } catch (...) {
        // Failed I/O and cancellation (broken promise) both require a retry.
        dirty = true;
      }
    }
    if (!dirty || !savePath)
      return;
    if (drain || !background) {
      writeBattery(*savePath, cart.persistentData());
      dirty = false;
      return;
    }
    auto done = std::make_shared<std::promise<void>>();
    auto result = done->get_future();
    if (background->submit(
            BackgroundJobCategory::SaveFlush,
            [done, path = *savePath, bytes = cart.persistentData()] {
              try {
                writeBattery(path, bytes);
                done->set_value();
              } catch (...) {
                done->set_exception(std::current_exception());
                throw; // retain the pool's failure accounting
              }
            })) {
      pendingSave = std::move(result);
      dirty = false;
    }
  }
  PluginManager plugins;
  std::unique_ptr<Plugin::IExecutorPolicyPlugin> policy =
      std::make_unique<Plugin::DefaultStepPolicy>();
  Debug::DebugEngine *debug{};
  std::map<uint16_t, Hook> hooks;
  uint64_t generation{}, mapping{}, lastFrame{}, lastAudio{};
  uint16_t lastLine{};
  CpuFeedback feedback{};
  Impl() { analysis.bind(state.cpu, cart, state.ram); }
  bool boundary() const {
    const auto &c = state.cpu;
    const bool masked = c.irqMaskDelay ? c.irqMaskDelay == 2 : (c.p & 4) != 0;
    return c.jammed || state.ppu.nmiPending ||
           (!masked && (cart.cpuIrq() || state.irq()));
  }
  uint8_t peek8(uint16_t a) const override {
    if (a < 0x2000)
      return state.ram[a & 2047];
    if (a < 0x4000)
      return state.ppu.peek(cart, a);
    if (a == 0x4015)
      return state.apu.status() | (state.bus & 32);
    if (a == 0x4016 || a == 0x4017) {
      const auto bits = a == 0x4016
                            ? (state.strobe ? state.buttons() : state.shift)
                            : state.shift2;
      return (state.bus & 0xe0) | (bits & 1);
    }
    return a >= 0x4020 ? cart.cpuRead(a, state.bus) : state.bus;
  }
  uint8_t read8(uint16_t a) const override {
    auto &s = state;
    uint8_t value = a >= 0x2000 && a < 0x4000 ? s.ppu.read(cart, a)
                    : a >= 0x4020             ? cart.cpuBusRead(a, s.bus)
                                              : peek8(a);
    if (a == 0x4015)
      s.apu.frameIrq = false;
    if ((a == 0x4016 || a == 0x4017) && !s.strobe) {
      auto &bits = a == 0x4016 ? s.shift : s.shift2;
      bits = (bits >> 1) | 128;
    }
    s.bus = value;
    return value;
  }
  void write8(uint16_t a, uint8_t v) override {
    state.bus = v;
    if (a < 0x2000)
      state.ram[a & 2047] = v;
    else if (a < 0x4000) {
      state.ppu.write(cart, a, v);
      if (cart.chrNvramSize && (a & 7) == 7)
        dirty = true;
    } else if (a == 0x4014) {
      cart.cpuWrite(a, v, state.apu.cycles);
      state.dma = true;
      state.dmaPage = v;
    } else if (a == 0x4016) {
      if (state.strobe || (v & 1)) {
        state.shift = state.buttons();
        state.shift2 = 0;
      }
      state.strobe = v & 1;
    } else if (a <= 0x4017)
      state.apu.write(a, v);
    else if (a >= 0x4020) {
      dirty |= cart.cpuWrite(a, v, state.apu.cycles);
      // Writes below $8000 can update PRG mapping too (e.g. NINA-001).
      ++mapping;
    }
  }
  // Only CPU bus cycles and DMA steals advance the NTSC master clock.
  void tick() {
    cart.cpuTick();
    state.apu.tick(cart.expansionSample());
    for (int dot = 0; dot < 3; ++dot)
      state.ppu.tick(cart);
  }
  uint8_t read(uint16_t a) override {
    if (state.apu.needsSample()) {
      // DMC halts a read, waits for the next get cycle, then fetches PRG.
      tick();
      tick();
      if (state.apu.cycles & 1)
        tick();
      const auto sample = cart.cpuBusRead(state.apu.address);
      if (analysis.attached())
        analysis.dmc(state.apu.address, sample);
      state.apu.acceptSample(sample);
      tick();
    }
    auto v = read8(a);
    if (analysis.attached())
      v = analysis.read(a, v);
    if (debug)
      debug->access(Debug::Access::Read, a, v, analysis.location(a));
    tick();
    return v;
  }
  void write(uint16_t a, uint8_t v) override {
    if (debug)
      debug->access(Debug::Access::Write, a, v, analysis.location(a, true));
    write8(a, v);
    if (analysis.attached())
      analysis.write(a, v);
    tick();
  }
  void transfer() {
    analysis.dma(true);
    state.dma = false;
    if (state.apu.cycles & 1)
      tick();
    tick();
    for (unsigned i = 0; i < 256; ++i) {
      auto value = read((state.dmaPage << 8) | i);
      write(0x2004, value);
    }
    analysis.dma(false);
  }
  FetchBlock fetch() override {
    FetchBlock b;
    auto pc = state.cpu.pc;
    b.setbaseAddress(pc);
    b.getblockData().push_back(
        fetchBlockData<AddressType, DataType>{pc, {peek8(pc)}});
    return b;
  }
  ExecutionBlock decode(FetchBlock &) override { return {}; }
  void execute(const ExecutionBlock &, FetchBlock &) override { step(); }
  CpuFeedback step(FetchBlock &) override { return step(); }
  CpuFeedback step() override {
    if (rom.empty())
      throw std::logic_error("NES has no cartridge");
    auto &c = state.cpu;
    const auto start = state.apu.cycles;
    const bool interrupt = boundary();
    if (analysis.attached())
      analysis.begin(interrupt);
    const auto pc = c.pc;
    const auto op = peek8(pc);
    if (!interrupt && !hooks.empty() && op == 0x60) {
      auto it = hooks.find(pc);
      if (it != hooks.end() && cart.prgOffset(pc) < cart.prgRom.size() &&
          it->second.bank == cart.prgOffset(pc) / 16384) {
        TimeModCallV1 call{sizeof(TimeModCallV1), it->second.id, pc, c.a, 0};
        if (!it->second.module->invoke(call) || call.result > 255)
          throw std::runtime_error("NES trampoline failed");
        c.a = uint8_t(call.result);
      }
    }
    const bool nmi = std::exchange(state.ppu.nmiPending, false);
    const bool irq = cart.cpuIrq() || state.irq();
    auto path = ExecutionPathHint::CanonicalFetchDecodeExecute;
    if ((policy->backend() == ExecutionBackend::PortableIr ||
         policy->backend() == ExecutionBackend::CachedBlock) &&
        pc >= 0x8000 && pc < 0xffff && hooks.empty() &&
        cart.prgOffset(pc) < cart.prgRom.size()) {
      const auto executions = ir.stats().executed;
      ir.step(c, *this, nmi, irq && interrupt, op, peek8(pc + 1), mapping);
      if (ir.stats().executed != executions)
        path = policy->backend() == ExecutionBackend::CachedBlock
                   ? ExecutionPathHint::CachedBlock
                   : ExecutionPathHint::PortableIr;
    } else
      c.step(*this, nmi, irq);
    if (state.dma)
      transfer();
    ++state.instructions;
    feedback = {.segmentBoundaryHint = boundary(),
                .isControlFlow =
                    interrupt || c.pc != uint16_t(pc + NES::decode(op).bytes),
                .pcBefore = pc,
                .pcAfter = c.pc,
                .retiredCycles = uint32_t(state.apu.cycles - start),
                .executionPath = path};
    if (analysis.attached())
      analysis.end(feedback.retiredCycles);
    return feedback;
  }
  uint8_t readRegister8(std::string_view id) const override {
    const auto &c = state.cpu;
    if (id == "A")
      return c.a;
    if (id == "X")
      return c.x;
    if (id == "Y")
      return c.y;
    if (id == "P")
      return c.p;
    if (id == "S" || id == "SP")
      return c.s;
    throw std::invalid_argument("Unknown NES register");
  }
  void writeRegister8(std::string_view id, uint8_t v) override {
    auto &c = state.cpu;
    if (id == "A")
      c.a = v;
    else if (id == "X")
      c.x = v;
    else if (id == "Y")
      c.y = v;
    else if (id == "P")
      c.p = (v & 0xef) | 0x20;
    else if (id == "S" || id == "SP")
      c.s = v;
    else
      throw std::invalid_argument("Unknown NES register");
  }
  uint16_t readRegister16(std::string_view id) const override {
    if (id == "PC")
      return state.cpu.pc;
    if (id == "SP")
      return 0x100 | state.cpu.s;
    return readRegister8(id);
  }
  void writeRegister16(std::string_view id, uint16_t v) override {
    if (id == "PC")
      state.cpu.pc = v;
    else if (id == "SP" && (v >> 8) == 1)
      state.cpu.s = uint8_t(v);
    else if (v <= 255)
      writeRegister8(id, uint8_t(v));
    else
      throw std::invalid_argument("NES register overflow");
  }
  const CpuFeedback &getLastFeedback() const override { return feedback; }
  uint32_t clockHz() const override { return NES::Apu::clock; }
  ExecutionGuarantee guarantee() const override { return policy->guarantee(); }
  const Plugin::PluginMetadata *attachedPolicyMetadata() const override {
    return &policy->metadata();
  }
  const Plugin::IExecutorPolicyPlugin &attachedExecutorPolicy() const override {
    return *policy;
  }
  ITranslationCapability *translationCapability() override { return this; }
  IInvalidationCapability *invalidationCapability() override { return this; }
  const ITranslationCapability *translationCapability() const override {
    return this;
  }
  const IInvalidationCapability *invalidationCapability() const override {
    return this;
  }
  void resetDerived() {
    lastFrame = state.ppu.frame;
    lastAudio = state.apu.frames;
    lastLine = state.ppu.scanline;
    ir.clear();
    mapping = 0;
    feedback = {};
  }
  std::vector<uint8_t> encode() {
    NES::Encoder encoder;
    encoder.bytes.reserve(sizeof(State) + sizeof(NES::CartridgeState));
    encoder(state);
    if (cart.legacyState())
      cart.visitBase(encoder);
    else
      cart.visit(encoder);
    return std::move(encoder.bytes);
  }
};
NesMachine::NesMachine() : impl(std::make_unique<Impl>()) {
  if (!videoService().configure({.frameWidth = 256, .frameHeight = 240}))
    throw std::runtime_error("NES video initialization failed");
  videoService().setVisualDebugAdapter(visualDebugAdapter());
  if (!audioService().configureEngine({.sourceSampleRate = 48000,
                                       .deviceSampleRate = 48000,
                                       .channelCount = 1,
                                       .ringBufferCapacitySamples = 4096,
                                       .frameChunkSamples = NES::Apu::chunk}))
    throw std::runtime_error("NES audio initialization failed");
}
NesMachine::~NesMachine() {
  try {
    flushPendingBackgroundWork();
  } catch (...) { /* Explicit flush reports failures. */
  }
}
void NesMachine::setRomSourcePath(
    const std::optional<std::filesystem::path> &path) {
  impl->source = path;
}
std::span<const uint8_t> NesMachine::romData() const { return impl->rom; }
void NesMachine::setBackgroundTaskService(
    BackgroundTaskService *service) noexcept {
  impl->background = service;
}
void NesMachine::flushPendingBackgroundWork() { impl->flushBattery(true); }
void NesMachine::loadRom(const std::vector<uint8_t> &bytes) {
  if (impl->analysis.attached())
    throw std::logic_error("Detach NES capture before replacing cartridge");
  NES::Cartridge next;
  next.load(bytes);
  auto image = bytes;
  flushPendingBackgroundWork();
  std::optional<std::filesystem::path> path;
  if (next.battery && impl->source && !impl->source->empty()) {
    path = *impl->source;
    path->replace_extension(".sav");
    if (*path == *impl->source)
      throw std::invalid_argument("Battery path aliases ROM");
    if (std::filesystem::exists(*path)) {
      std::ifstream f(*path, std::ios::binary);
      if ((next.nvramSize &&
           !f.read(reinterpret_cast<char *>(next.prgRam.data()),
                   next.nvramSize)) ||
          (next.chrNvramSize &&
           !f.read(reinterpret_cast<char *>(next.chrRam.data()),
                   next.chrNvramSize)) ||
          f.peek() != EOF)
        throw std::runtime_error("Invalid NES battery save");
    }
  }
  auto fresh = std::make_unique<State>();
  auto reset = Modding::NativeMod::prepareReset(modHost());
  reset.commit();
  clearNativeTrampolines();
  modHost().reset();
  impl->cart = std::move(next);
  impl->state = std::move(*fresh);
  impl->rom = std::move(image);
  impl->savePath = std::move(path);
  impl->source.reset();
  impl->dirty = false;
  impl->state.cpu.reset(*impl);
  impl->resetDerived();
  advanceObservationGeneration();
  inputService().advanceGeneration(++impl->generation);
  if (impl->plugins.size())
    impl->plugins.emit(view(),
                       {MachineEventType::RomLoaded, PluginCategory::System, 0,
                        0, 0, nullptr, "ROM loaded"});
}
void NesMachine::save_state(const std::filesystem::path &path) {
  if (impl->rom.empty())
    throw std::logic_error("NES has no cartridge");
  SaveStateFile file;
  file.header.core_id = kCoreId_Nes;
  file.header.checksum = SaveStateChecksum::Crc32;
  file.header.rom_hash = crc32(impl->rom.data(), impl->rom.size());
  auto append = [&](std::string name, std::vector<uint8_t> bytes) {
    file.chunks.push_back(
        {std::move(name), uint32_t(bytes.size()), std::move(bytes)});
  };
  append(impl->cart.legacyState() ? "nes.ntsc.v1" : "nes.ntsc.v2",
         impl->encode());
  append("time.host-regions", modHost().exportState());
  append("time.native-mods", Modding::NativeMod::saveCohort(modHost()));
  SaveStateReader::write(file, path);
}
void NesMachine::load_state(const std::filesystem::path &path) {
  if (impl->rom.empty() || impl->analysis.attached())
    throw std::logic_error(
        "NES restore requires a cartridge and detached capture");
  auto file = SaveStateReader::readForCore(path, kCoreId_Nes, impl->rom);
  if (file.header.checksum != SaveStateChecksum::Crc32 ||
      file.header.rom_hash != crc32(impl->rom.data(), impl->rom.size()) ||
      file.chunks.size() != 3 ||
      file.chunks[0].name !=
          (impl->cart.legacyState() ? "nes.ntsc.v1" : "nes.ntsc.v2") ||
      file.chunks[1].name != "time.host-regions" ||
      file.chunks[2].name != "time.native-mods")
    throw std::invalid_argument("Invalid NES checkpoint");
  auto next = std::make_unique<State>();
  NES::CartridgeState board;
  NES::Decoder reader(file.chunks[0].data);
  board.prgRam.resize(impl->cart.prgRam.size());
  board.chrRam.resize(impl->cart.chrRam.size());
  reader(*next);
  if (impl->cart.legacyState())
    board.visitBase(reader);
  else
    board.visit(reader);
  reader.finish();
  if (!impl->cart.validState(board) || !next->ppu.valid() ||
      !next->apu.valid() || next->cpu.irqMaskDelay > 2 ||
      (next->cpu.p & 0x30) != 0x20)
    throw std::invalid_argument("Invalid NES device state");
  auto cohort = Modding::NativeMod::prepareCohort(
      modHost(), std::span(file.chunks[2].data),
      std::span(file.chunks[1].data));
  cohort.commit();
  static_cast<NES::CartridgeState &>(impl->cart) = std::move(board);
  impl->state = std::move(*next);
  impl->dirty = impl->cart.battery;
  impl->resetDerived();
  advanceObservationGeneration();
  inputService().advanceGeneration(++impl->generation);
}
std::string NesMachine::deterministicStateFingerprint() const {
  auto bytes = impl->encode();
  const auto id = crc32(impl->rom.data(), impl->rom.size());
  for (unsigned shift = 0; shift < 32; shift += 8)
    bytes.push_back(uint8_t(id >> shift));
  const auto append = [&](const std::vector<uint8_t> &payload) {
    for (unsigned shift = 0; shift < 64; shift += 8)
      bytes.push_back(uint8_t(uint64_t(payload.size()) >> shift));
    bytes.insert(bytes.end(), payload.begin(), payload.end());
  };
  if (modHost().hasRegions())
    append(modHost().exportState());
  const auto native = Modding::NativeMod::saveCohort(modHost());
  if (native.size() > 8)
    append(native);
  unsigned char digest[SHA256_DIGEST_LENGTH];
  SHA256(bytes.data(), bytes.size(), digest);
  std::string out;
  constexpr char hex[] = "0123456789abcdef";
  for (auto x : digest) {
    out += hex[x >> 4];
    out += hex[x & 15];
  }
  return out;
}
RuntimeContext &NesMachine::runtimeContext() { return *impl; }
const RuntimeContext &NesMachine::runtimeContext() const { return *impl; }
PluginManager &NesMachine::pluginManager() { return impl->plugins; }
const PluginManager &NesMachine::pluginManager() const { return impl->plugins; }
std::span<const IoRegionDescriptor> NesMachine::describeIoRegions() const {
  return regions;
}
void NesMachine::attachExecutorPolicy(
    const Plugin::IExecutorPolicyPlugin &policy) {
  if (policy.backend() == ExecutionBackend::NativeExperimental ||
      ((impl->debug || impl->analysis.attached()) &&
       policy.backend() != ExecutionBackend::Baseline))
    throw std::invalid_argument("Unsupported NES policy for active runtime");
  Plugin::validateExecutorPolicyForRuntime(policy, *impl);
  auto clone = policy.clone();
  if (!clone || clone->backend() != policy.backend())
    throw std::invalid_argument("Invalid NES policy clone");
  Plugin::validateExecutorPolicyForRuntime(*clone, *impl);
  impl->policy = std::move(clone);
  impl->ir.clear();
}
const Plugin::IExecutorPolicyPlugin &
NesMachine::attachedExecutorPolicy() const {
  return *impl->policy;
}
uint32_t NesMachine::irArchitectureId() const noexcept {
  return NES::Ir::kArchitectureId;
}
void NesMachine::setIrComponents(
    std::unique_ptr<IR::IIrCoreAdapter> adapter,
    std::unique_ptr<IR::IIrExecutionBackend> backend) {
  impl->ir.setComponents(std::move(adapter), std::move(backend));
}
const NES::IrStats &NesMachine::irStats() const { return impl->ir.stats(); }
void NesMachine::setDetailedIrTimingEnabled(bool enabled) {
  impl->ir.setDetailedTimingEnabled(enabled);
}
ExecutionSliceResult NesMachine::runSlice(const ExecutionBudget &budget,
                                          InstructionRetirementSink *sink) {
  if (impl->debug && (!impl->debug->active() || budget.maxInstructions != 1))
    throw std::logic_error("NES debugger owns execution");
  if (impl->rom.empty())
    return {.exitReason = ExecutionSliceExitReason::MachineBoundary};
  return Machine::runSlice(budget, sink);
}
uint16_t NesMachine::readRegisterPair(std::string_view id) const {
  return impl->readRegister16(id);
}
std::string NesMachine::stopSummary() const {
  std::ostringstream out;
  out << "NES mapper=" << unsigned(impl->cart.mapper)
      << " submapper=" << unsigned(impl->cart.submapper) << " PC=0x" << std::hex
      << impl->state.cpu.pc << std::dec << " cycles=" << impl->state.apu.cycles
      << " frames=" << impl->state.ppu.frame
      << " jammed=" << impl->state.cpu.jammed
      << " IR executions=" << impl->ir.stats().executed
      << " fallbacks=" << impl->ir.stats().fallbacks;
  return out.str();
}
NES::Analysis &NesMachine::spaceAnalysis() { return impl->analysis; }
bool NesMachine::snapshotBoundaryOnly() const { return impl->boundary(); }
void NesMachine::setAnalysisInput(uint8_t mask) {
  auto &s = impl->state;
  bool changed = !s.sampled || s.mask != mask;
  s.mask = mask;
  s.sampled = true;
  impl->analysis.input(mask);
  if (changed && impl->plugins.size())
    impl->plugins.emit(view(), {MachineEventType::DigitalInputChanged,
                                PluginCategory::DigitalInput, s.instructions,
                                0x4016, mask, nullptr, "NES input"});
}
void NesMachine::serviceInput() {
  if (inputService().state() == InputLifecycleState::Active) {
    (void)inputService().pollActiveAdapter(impl->generation);
    if (auto mask = inputService().committedDigitalMask()) {
      setAnalysisInput(*mask);
      return;
    }
  }
  if (impl->plugins.size())
    if (auto mask = impl->plugins.sampleDigitalInput(view()))
      setAnalysisInput(*mask);
}
std::optional<uint32_t> NesMachine::currentDigitalInputMask() const {
  if (!impl->state.sampled)
    return std::nullopt;
  return impl->state.mask;
}
uint64_t NesMachine::audioFrameCounter() const {
  return impl->state.apu.frames;
}
std::vector<int16_t> NesMachine::recentAudioSamples() const {
  if (!audioFrameCounter())
    return {};
  const auto &samples = impl->state.apu.recent[0];
  return {samples.begin(), samples.end()};
}
std::optional<RealtimeAudioPacket> NesMachine::realtimeAudioPacket() const {
  const auto &a = impl->state.apu;
  RealtimeAudioPacket packet;
  packet.frameCounter = packet.psgChunksEmitted = a.frames;
  packet.pcmSamples = recentAudioSamples();
  packet.psgPendingSamples = a.count;
  packet.psgSamplesGeneratedTotal = a.frames * a.chunk + a.count;
  if (a.frames) {
    packet.psgChunkSamplesLast = packet.psgChunkSamplesMin =
        packet.psgChunkSamplesMax = a.chunk;
    packet.firstSampleFrame = (a.frames - 1) * a.chunk;
    packet.voices = {{0, PsgVoiceKind::Pulse},
                     {1, PsgVoiceKind::Pulse},
                     {2, PsgVoiceKind::Tone},
                     {3, PsgVoiceKind::Noise},
                     {4, PsgVoiceKind::Wave}};
    packet.psgEventDropCount = a.dropped;
    for (unsigned i = 0; i < a.published.size; ++i) {
      const auto &event = a.published.entries[i];
      packet.events.push_back(
          {.sampleFrameOffset = event.offset,
           .sequence = event.sequence,
           .voiceId = event.voice,
           .voiceKind = packet.voices[event.voice].kind,
           .kind = event.voice == 4    ? PsgEventKind::RawWrite
                   : event.gateChange  ? (event.gate ? PsgEventKind::GateOn
                                                     : PsgEventKind::GateOff)
                   : event.retrigger   ? PsgEventKind::Retrigger
                   : event.pitchChange ? PsgEventKind::PitchChange
                                       : PsgEventKind::LevelChange,
           .frequencyMilliHz = event.frequency,
           .levelQ15 = event.volume,
           .routingMask = 3,
           .timbre = event.timbre,
           .rawAddress = event.address,
           .rawValue = event.value,
           .gate = event.gate,
           .hasRawWrite = event.address != 0});
    }
    for (unsigned i = 1; i <= 5; i++)
      packet.voiceStems.insert(packet.voiceStems.end(), a.recent[i].begin(),
                               a.recent[i].end());
  }
  return packet;
}
const IVisualDebugAdapter *NesMachine::visualDebugAdapter() const noexcept {
  return &NES::visualAdapter();
}
std::optional<VideoStateView> NesMachine::videoStateSnapshot() const {
  return NES::snapshot(impl->state.ppu, impl->cart);
}
std::optional<RealtimeVideoSubmission>
NesMachine::realtimeVideoPacket(const VideoDebugRenderRequest &request) const {
  return NES::videoPacket(impl->state.ppu, request);
}
InstructionRetirementDecision
NesMachine::onInstructionRetired(const CpuFeedback &f,
                                 const ExecutionSliceProgress &) {
  const auto &s = impl->state;
  auto emit = [&](MachineEventType type, PluginCategory category,
                  uint16_t address, uint8_t value, const char *msg) {
    if (impl->plugins.size())
      impl->plugins.emit(
          view(), {type, category, s.instructions, address, value, &f, msg});
  };
  // A single OAM DMA can span several scanlines.
  while (impl->lastLine != s.ppu.scanline) {
    auto line = impl->lastLine;
    impl->lastLine = (line + 1) % 262;
    if (line < 240)
      emit(MachineEventType::VideoScanlineReady, PluginCategory::Video, 0x2002,
           line, "NES scanline");
  }
  if (impl->lastFrame != s.ppu.frame) {
    impl->lastFrame = s.ppu.frame;
    impl->flushBattery(false);
    emit(MachineEventType::VBlank, PluginCategory::Video, 0x2002, s.ppu.status,
         "NES vblank");
  }
  if (impl->lastAudio != s.apu.frames) {
    impl->lastAudio = s.apu.frames;
    emit(MachineEventType::AudioFrameReady, PluginCategory::Audio, 0x4015,
         s.apu.status(), "NES APU chunk");
  }
  return f.segmentBoundaryHint ? InstructionRetirementDecision::exitSlice(
                                     ExecutionSliceExitReason::MachineBoundary)
                               : InstructionRetirementDecision::continueSlice();
}
bool NesMachine::canCapture() const noexcept {
  return !impl->debug && impl->hooks.empty() &&
         impl->policy->backend() == ExecutionBackend::Baseline;
}
void NesMachine::connectDebugEngine(Debug::DebugEngine *engine) {
  if (engine && (!canCapture() || impl->analysis.attached()))
    throw std::invalid_argument(
        "NES debugger requires exclusive baseline execution");
  impl->debug = engine;
}
std::span<const char *const> NesMachine::debugRegisterNames() const noexcept {
  return names;
}
std::array<uint16_t, 20> NesMachine::debugRegisters() const {
  const auto &c = impl->state.cpu;
  return {c.pc, c.s, c.a, c.x, c.y, c.p};
}
bool NesMachine::debugValidateRegisters(
    const std::array<uint16_t, 20> &r) const noexcept {
  return std::all_of(r.begin() + 1, r.begin() + 6,
                     [](auto v) { return v <= 255; }) &&
         (r[5] & 0x30) == 0x20;
}
void NesMachine::debugCommitRegisters(
    const std::array<uint16_t, 20> &r) noexcept {
  auto &c = impl->state.cpu;
  c.pc = r[0];
  c.s = r[1];
  c.a = r[2];
  c.x = r[3];
  c.y = r[4];
  c.p = r[5];
  impl->ir.invalidate();
}
bool NesMachine::debugPeek(uint16_t a, uint8_t &value) const noexcept {
  if (impl->rom.empty())
    return false;
  value = impl->peek8(a);
  return true;
}
bool NesMachine::debugWritable(uint16_t a) const noexcept {
  return a < 0x2000 || impl->cart.ramOffset(a, true) < impl->cart.prgRam.size();
}
void NesMachine::debugCommitByte(uint16_t a, uint8_t v) noexcept {
  if (!debugWritable(a))
    return;
  if (a < 0x2000)
    impl->state.ram[a & 2047] = v;
  else {
    impl->cart.prgRam[impl->cart.ramOffset(a, true)] = v;
    impl->dirty = impl->cart.battery;
  }
  impl->ir.invalidate();
}
uint64_t NesMachine::debugBacking(uint16_t a) const noexcept {
  return impl->rom.empty() ? 0 : impl->analysis.location(a);
}
void NesMachine::debugEdited() noexcept { advanceObservationGeneration(); }
bool NesMachine::installNativeTrampoline(
    uint16_t pc, uint8_t bank, std::unique_ptr<Modding::NativeMod> module,
    uint32_t id) {
  if (!module || !module->attachedTo(modHost()) || !id || impl->rom.empty() ||
      impl->debug || impl->analysis.attached() || pc < 0x8000 ||
      impl->cart.prgOffset(pc) >= impl->cart.prgRom.size() ||
      impl->cart.prgOffset(pc) / 16384 != bank || impl->peek8(pc) != 0x60 ||
      impl->hooks.contains(pc))
    return false;
  module->setExecutionBinding("nes:" + std::to_string(bank) + ":" +
                              std::to_string(pc) + ":" + std::to_string(id));
  impl->hooks.emplace(pc, Hook{bank, id, std::move(module)});
  impl->ir.invalidate();
  return true;
}
void NesMachine::clearNativeTrampolines() noexcept {
  impl->hooks.clear();
  impl->ir.invalidate();
}
} // namespace BMMQ
