#include "Cpu.hpp"
#include "Encoding.hpp"

namespace NES {

Instruction decode(uint8_t opcode) noexcept
{
    const auto& entry = encoding::table[opcode];
    constexpr uint8_t bytes[] = {1, 1, 2, 2, 2, 2, 3, 3, 3, 2, 2, 2, 3};
    constexpr std::string_view modes[] = {"Imp", "Acc", "Imm", "Zp", "Zpx", "Zpy", "Abs",
                                          "Abx", "Aby", "Izx", "Izy", "Rel", "Ind"};
    return {entry.name, bytes[entry.mode], modes[entry.mode]};
}

} // namespace NES
