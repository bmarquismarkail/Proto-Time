#pragma once

#include <cstdint>
#include <string_view>

namespace NES {

// One access per CPU cycle, including speculative, discarded and RMW accesses.
// The machine bus owns peripheral clocking and DMA stalls.
struct Bus {
    virtual ~Bus() = default;
    virtual uint8_t read(uint16_t address) = 0;
    virtual void write(uint16_t address, uint8_t value) = 0;
};

struct Instruction {
    std::string_view mnemonic;
    uint8_t bytes;
    std::string_view mode;
};

[[nodiscard]] Instruction decode(uint8_t opcode) noexcept;

struct Cpu {
    uint16_t pc = 0;
    uint8_t a = 0, x = 0, y = 0, s = 0, p = 0x24;
    bool jammed = false;
    // The IRQ poll precedes the change to I on CLI, SEI and PLP.
    uint8_t irqMaskDelay = 0; // 0 = use P, 1 = previously clear, 2 = previously set

    void reset(Bus&);
    unsigned step(Bus&, bool nmi, bool irq);
};

} // namespace NES
