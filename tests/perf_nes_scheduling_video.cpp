#include "perf_scheduling_video.hpp"
#include "cores/nes/NesMachine.hpp"

int main()
{
    std::vector<std::uint8_t> rom(16 + 16384);
    constexpr std::uint8_t header[] = {'N','E','S',0x1a,1};
    std::copy(std::begin(header), std::end(header), rom.begin());
    // Set the universal background to $01 and enable background rendering.
    // Keep controller strobe high so $4016 bit 0 continuously samples A.
    // The guest maps it to PPUMASK grayscale, changing the last pixel from
    // blue ($01) to gray ($00) without touching the palette during rendering.
    constexpr std::uint8_t program[] = {
        0xa9, 0x3f, 0x8d, 0x06, 0x20, // PPUADDR high
        0xa9, 0x00, 0x8d, 0x06, 0x20, // PPUADDR low
        0xa9, 0x01, 0x8d, 0x07, 0x20, // PPUDATA
        0x8d, 0x16, 0x40,             // STA $4016
        0xad, 0x16, 0x40,             // $8012: LDA $4016
        0x29, 0x01, 0x09, 0x0a,       // AND #1, ORA #$0a
        0x8d, 0x01, 0x20,             // STA PPUMASK
        0x4c, 0x12, 0x80              // JMP $8012
    };
    std::copy(std::begin(program), std::end(program), rom.begin() + 16);
    rom[rom.size() - 3] = 0x80;
    // Pre-render plus lines 0..240 and vblank dot 1, less seven reset cycles
    // already charged on ROM load. Odd NTSC frames skip one pre-render dot.
    return runSchedulingVideo<BMMQ::NesMachine>({
        256, 240, 1'789'773.0, 2.0, (242 * 341 + 2) / 3.0 - 7, 89341.5 / 3,
        0xff001fb2u, 0xff626262u, BMMQ::InputButton::Button1
    }, rom);
}
