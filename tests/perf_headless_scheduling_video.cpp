#include "perf_scheduling_video.hpp"
#include "cores/gameboy/GameBoyMachine.hpp"

namespace {
[[nodiscard]] std::vector<std::uint8_t> inputResponseRom()
{
    std::vector<std::uint8_t> rom(0x8000u, 0x00u);
    // Select the directional JOYP lines, then continuously map Right to the
    // background palette. With the zero-filled tile data this makes every
    // subsequently rendered pixel switch between the lightest and darkest
    // DMG shades through guest CPU/JOYP/PPU execution.
    constexpr std::uint8_t program[] = {
        0x3Eu, 0x20u,       // LD A,$20
        0xE0u, 0x00u,       // LDH ($FF00),A
        0xF0u, 0x00u,       // loop: LDH A,($FF00)
        0xE6u, 0x01u,       // AND $01 (Right is active-low)
        0x20u, 0x04u,       // JR NZ,unpressed
        0x3Eu, 0xFFu,       // LD A,$FF (color 0 -> darkest)
        0x18u, 0x02u,       // JR write_palette
        0x3Eu, 0xFCu,       // unpressed: LD A,$FC (color 0 -> lightest)
        0xE0u, 0x47u,       // write_palette: LDH ($FF47),A
        0x18u, 0xF0u,       // JR loop
    };
    std::copy(std::begin(program), std::end(program), rom.begin() + 0x0100u);
    return rom;
}

} // namespace

int main()
{
    return runSchedulingVideo<GB::GameBoyMachine>({
        160, 144, 4'194'304.0, 4.0, 65'664.0, 70'224.0,
        0xFFE0F8D0u, 0xFF081820u, BMMQ::InputButton::Right
    }, inputResponseRom());
}
