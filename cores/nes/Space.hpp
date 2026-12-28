#pragma once

#include "Cartridge.hpp"
#include "Cpu.hpp"
#include "space/ExecutionContract.hpp"

namespace NES {

// Producer-lane adapter. MMIO and bus timing always run on the real machine.
// The SPACE execution overlay may supply RAM operands, never device reads.
class Analysis {
public:
    void bind(Cpu&, Cartridge&, std::array<uint8_t, 2048>&);
    void capture(BMMQ::Space::Capture*);
    void execution(BMMQ::Space::ExecutionController*);
    [[nodiscard]] bool attached() const noexcept { return capture_ != nullptr; }
    void input(uint8_t mask);
    void dma(bool active) noexcept { dma_ = active; }
    void dmc(uint16_t address, uint8_t sample);
    void begin(bool boundary);
    void end(uint32_t cycles);
    uint8_t read(uint16_t address, uint8_t value);
    void write(uint16_t address, uint8_t value);
    [[nodiscard]] uint64_t location(uint16_t address, bool write = false) const;
    [[nodiscard]] size_t cartridgeRamSize() const noexcept { return cartridge_->prgRam.size(); }
    [[nodiscard]] bool physicalRamRead(size_t index, uint8_t& value) const noexcept;
    [[nodiscard]] uint8_t peek(uint16_t address) const;
    BMMQ::MemoryPool<uint16_t, uint8_t, uint16_t>& memory();

private:
    Cpu* cpu_{};
    Cartridge* cartridge_{};
    std::array<uint8_t, 2048>* ram_{};
    BMMQ::Space::Capture* capture_{};
    BMMQ::Space::ExecutionController* execution_{};
    BMMQ::IMemory<uint16_t, uint8_t, uint16_t>* overlay_{};
    // Inspection and snapshot callbacks must never repeat a CPU bus cycle.
    struct Canonical : BMMQ::MemoryPool<uint16_t, uint8_t, uint16_t> {
        explicit Canonical(Analysis& owner) : owner(owner) {}
        void read(std::span<uint8_t> bytes, uint16_t address) override;
        void write(std::span<const uint8_t> bytes, uint16_t address) override;
        Analysis& owner;
    } canonical_{*this};
    uint16_t pc_{};
    uint8_t length_{}, fetched_{};
    std::array<uint8_t, 3> bytes_{};
    bool dma_{};
    void sync(BMMQ::RegisterFile<uint16_t>&) const;
    BMMQ::Space::Record record(BMMQ::Space::Kind kind) const;
};

} // namespace NES
