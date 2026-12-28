#include "cores/nes/Cpu.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <initializer_list>
#include <type_traits>
#include <vector>

namespace {

struct Access {
    uint16_t address;
    uint8_t value;
    bool write = false;
    bool operator==(const Access&) const = default;
};

struct Memory final : NES::Bus {
    std::array<uint8_t, 65536> ram{};
    std::vector<Access> trace;

    uint8_t read(uint16_t address) override
    {
        trace.push_back({address, ram[address]});
        return ram[address];
    }
    void write(uint16_t address, uint8_t value) override
    {
        trace.push_back({address, value, true});
        ram[address] = value;
    }
    void load(uint16_t address, std::initializer_list<uint8_t> data)
    {
        std::copy(data.begin(), data.end(), ram.begin() + address);
    }
    void expect(std::initializer_list<Access> expected)
    {
        assert(std::ranges::equal(trace, expected));
        trace.clear();
    }
};

void resetAndInterrupts()
{
    Memory bus;
    NES::Cpu cpu;
    bus.load(0xfffa, {0x00, 0x90, 0x00, 0x80, 0x00, 0xa0});
    bus.load(0x8000, {0x58, 0xea, 0x00, 0xea}); // CLI, NOP, BRK, padding
    bus.ram[0xa000] = 0x40; // RTI
    cpu.reset(bus);
    assert(cpu.pc == 0x8000 && cpu.s == 0xfd && cpu.p == 0x24);
    bus.expect({{0, 0}, {0, 0}, {0x100, 0}, {0x1ff, 0}, {0x1fe, 0}, {0xfffc, 0}, {0xfffd, 0x80}});

    assert(cpu.step(bus, false, true) == 2);
    assert(cpu.step(bus, false, true) == 2); // I is sampled before CLI changes it.
    bus.trace.clear();
    assert(cpu.step(bus, false, true) == 7 && cpu.pc == 0xa000);
    bus.expect({{0x8002, 0}, {0x8002, 0}, {0x1fd, 0x80, true}, {0x1fc, 2, true},
                {0x1fb, 0x20, true}, {0xfffe, 0}, {0xffff, 0xa0}});
    assert(cpu.step(bus, false, false) == 6 && cpu.pc == 0x8002);
    assert(cpu.step(bus, false, false) == 7 && cpu.pc == 0xa000);
    assert(bus.ram[0x1fb] == 0x30 && bus.ram[0x1fc] == 4); // BRK pushes B and PC+2.
    assert(cpu.step(bus, false, false) == 6 && cpu.pc == 0x8004);
    assert(cpu.step(bus, true, true) == 7 && cpu.pc == 0x9000);
}

void indexedBusCycles()
{
    Memory bus;
    NES::Cpu cpu;
    cpu.pc = 0x8000;
    cpu.x = 1;
    bus.load(0x8000, {0xbd, 0xff, 0x20, 0x1f, 0xff, 0x20}); // LDA abs,X then SLO abs,X
    bus.ram[0x2100] = 0x81;
    assert(cpu.step(bus, false, false) == 5);
    bus.expect({{0x8000, 0xbd}, {0x8001, 0xff}, {0x8002, 0x20}, {0x2000, 0}, {0x2100, 0x81}});
    assert(cpu.step(bus, false, false) == 7);
    bus.expect({{0x8003, 0x1f}, {0x8004, 0xff}, {0x8005, 0x20}, {0x2000, 0},
                {0x2100, 0x81}, {0x2100, 0x81, true}, {0x2100, 2, true}});
    assert(cpu.a == 0x83 && cpu.p == 0xa5);

    cpu.pc = 0x80fd;
    bus.load(cpu.pc, {0xd0, 0x02}); // BNE across page boundary
    assert(cpu.step(bus, false, false) == 4 && cpu.pc == 0x8101);
    bus.expect({{0x80fd, 0xd0}, {0x80fe, 2}, {0x80ff, 0}, {0x8001, 0xff}});
    bus.load(cpu.pc, {0x6c, 0xff, 0x02});
    bus.ram[0x02ff] = 0x34;
    bus.ram[0x0200] = 0x12;
    assert(cpu.step(bus, false, false) == 5 && cpu.pc == 0x1234);
}

void binaryArithmetic()
{
    Memory bus;
    NES::Cpu cpu;
    // ATX #$11 distinguishes the chosen Ricoh behavior from (A | $EE) & imm.
    bus.load(0, {0xab, 0x11});
    assert(cpu.step(bus, false, false) == 2);
    assert(cpu.a == 0x11 && cpu.x == 0x11 && cpu.p == 0x24);
    cpu = NES::Cpu{};
    bus.load(0, {0xf8, 0xa9, 0x79, 0x69, 0x07, 0xe9, 0x00, 0x02});
    for (int i = 0; i < 3; ++i) assert(cpu.step(bus, false, false) == 2);
    assert(cpu.a == 0x80 && cpu.p == 0xec); // Decimal flag stored, BCD disabled.
    assert(cpu.step(bus, false, false) == 2 && cpu.a == 0x7f && cpu.p == 0x6d);
    assert(cpu.step(bus, false, false) == 5 && cpu.jammed);
    assert(cpu.step(bus, true, true) == 1 && cpu.jammed && cpu.pc == 8);
    cpu.reset(bus);
    assert(!cpu.jammed && cpu.pc == 0);
}

void opcodeCoverage()
{
    unsigned jams = 0;
    for (unsigned code = 0; code < 256; ++code) {
        Memory bus;
        NES::Cpu cpu;
        const auto info = NES::decode(code);
        assert(!info.mnemonic.empty() && info.bytes >= 1 && info.bytes <= 3);
        bus.ram[0] = code;
        const unsigned cycles = cpu.step(bus, false, false);
        assert(cycles >= 2 && cycles <= 8 && cycles == bus.trace.size());
        assert(cpu.jammed == (info.mnemonic == "JAM"));
        jams += cpu.jammed;
    }
    assert(jams == 12);
}

} // namespace

int main()
{
    static_assert(std::is_trivially_copyable_v<NES::Cpu>);
    resetAndInterrupts();
    indexedBusCycles();
    binaryArithmetic();
    opcodeCoverage();
}
