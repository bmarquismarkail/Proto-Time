#include "perf_scheduling_video.hpp"
#include "cores/gamegear/GameGearMachine.hpp"

int main()
{
    std::vector<std::uint8_t> rom(32768);
    // Mode 4, 192 active lines. Map active-low Right to the low byte of
    // CRAM entry zero. Blue stays zero, so even an intervening VBlank can
    // only observe one of the two expected colors.
    constexpr std::uint8_t program[] = {
        0x3e,0x04,0xd3,0xbf,0x3e,0x80,0xd3,0xbf, // register 0: mode 4
        0x3e,0x40,0xd3,0xbf,0x3e,0x81,0xd3,0xbf, // register 1: display on
        0xaf,0xd3,0xbf,0x3e,0xc0,0xd3,0xbf,      // $0010: CRAM address 0
        0xdb,0xdc,0xe6,0x08,0xd3,0xbe,           // IN A,($DC), AND 8, OUT ($BE),A
        0xaf,0xd3,0xbe,                          // clear high byte
        0xc3,0x10,0x00                           // JP $0010
    };
    std::copy(std::begin(program), std::end(program), rom.begin());
    return runSchedulingVideo<BMMQ::GameGearMachine>({
        160, 144, 3'579'545.0, 4.0, 193 * 228.0, 262 * 228.0,
        0xff880000u, 0xff000000u, BMMQ::InputButton::Right
    }, rom);
}
