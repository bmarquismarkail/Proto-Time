#pragma once
#include "machine/Machine.hpp"
#include "machine/modding/NativeMod.hpp"
#include "machine/plugins/debug/DebugMachine.hpp"

namespace NES {
struct IrStats;
class Analysis;
} // namespace NES
namespace BMMQ {
class BackgroundTaskService;
class NesMachine final : public Machine,
                         public IRomPathAwareMachine,
                         public IIrComponentAwareMachine,
                         public Debug::IDebugMachineV1 {
public:
  NesMachine();
  ~NesMachine() override;
  void loadRom(const std::vector<uint8_t> &) override;
  void setRomSourcePath(const std::optional<std::filesystem::path> &) override;
  std::span<const uint8_t> romData() const;
  void setBackgroundTaskService(BackgroundTaskService *) noexcept;
  void flushPendingBackgroundWork() override;
  void save_state(const std::filesystem::path &) override;
  void load_state(const std::filesystem::path &) override;
  std::string deterministicStateFingerprint() const override;
  RuntimeContext &runtimeContext() override;
  const RuntimeContext &runtimeContext() const override;
  PluginManager &pluginManager() override;
  const PluginManager &pluginManager() const override;
  std::span<const IoRegionDescriptor> describeIoRegions() const override;
  void attachExecutorPolicy(const Plugin::IExecutorPolicyPlugin &) override;
  const Plugin::IExecutorPolicyPlugin &attachedExecutorPolicy() const override;
  uint32_t irArchitectureId() const noexcept override;
  void setIrComponents(std::unique_ptr<IR::IIrCoreAdapter>,
                       std::unique_ptr<IR::IIrExecutionBackend>) override;
  const NES::IrStats &irStats() const;
  void setDetailedIrTimingEnabled(bool);
  ExecutionSliceResult runSlice(const ExecutionBudget &,
                                InstructionRetirementSink * = nullptr) override;
  uint16_t readRegisterPair(std::string_view) const override;
  std::string stopSummary() const override;
  void serviceInput() override;
  std::optional<uint32_t> currentDigitalInputMask() const override;
  uint64_t audioFrameCounter() const override;
  std::vector<int16_t> recentAudioSamples() const override;
  std::optional<RealtimeAudioPacket> realtimeAudioPacket() const override;
  std::string_view visualTargetId() const noexcept override { return "nes"; }
  const IVisualDebugAdapter *visualDebugAdapter() const noexcept override;
  std::optional<VideoStateView> videoStateSnapshot() const override;
  std::optional<RealtimeVideoSubmission>
  realtimeVideoPacket(const VideoDebugRenderRequest &) const override;
  void connectDebugEngine(Debug::DebugEngine *) override;
  std::span<const char *const> debugRegisterNames() const noexcept override;
  std::array<uint16_t, 20> debugRegisters() const override;
  bool debugValidateRegisters(
      const std::array<uint16_t, 20> &) const noexcept override;
  void debugCommitRegisters(const std::array<uint16_t, 20> &) noexcept override;
  bool debugPeek(uint16_t, uint8_t &) const noexcept override;
  bool debugWritable(uint16_t) const noexcept override;
  void debugCommitByte(uint16_t, uint8_t) noexcept override;
  uint64_t debugBacking(uint16_t) const noexcept override;
  void debugEdited() noexcept override;
  bool installNativeTrampoline(uint16_t, uint8_t,
                               std::unique_ptr<Modding::NativeMod>, uint32_t);
  void clearNativeTrampolines() noexcept;
  NES::Analysis &spaceAnalysis();
  void setAnalysisInput(uint8_t);
  bool canCapture() const noexcept;
  bool snapshotBoundaryOnly() const;

protected:
  InstructionRetirementDecision
  onInstructionRetired(const CpuFeedback &,
                       const ExecutionSliceProgress &) override;

private:
  struct Impl;
  std::unique_ptr<Impl> impl;
};
} // namespace BMMQ
