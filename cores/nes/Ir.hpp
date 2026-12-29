#pragma once

#include "Cpu.hpp"
#include "inst_cycle/IrExecutionService.hpp"

namespace NES {

struct IrStats {
    uint64_t hits{}, misses{}, executed{}, fallbacks{};
    uint64_t prepareNanoseconds{}, executeNanoseconds{};
    bool detailedTimingEnabled{};
};

// Single-instruction blocks preserve the interrupt boundary and the two bus
// accesses of register-only and immediate instructions. Never decode from MMIO.
class Ir {
public:
    static constexpr uint32_t kArchitectureId = 0x2A030001u;

    Ir();
    ~Ir();
    void setComponents(std::unique_ptr<BMMQ::IR::IIrCoreAdapter> adapter,
                       std::unique_ptr<BMMQ::IR::IIrExecutionBackend> backend);
    void clear() noexcept;
    void invalidate() noexcept;
    void setDetailedTimingEnabled(bool enabled) noexcept;
    [[nodiscard]] const IrStats& stats() const noexcept;

    // opcode and operand are side-effect-free peeks from the current mapping.
    unsigned step(Cpu& cpu, Bus& bus, bool nmi, bool irq, uint8_t opcode,
                  uint8_t operand, uint64_t mappingGeneration = 0);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace NES
