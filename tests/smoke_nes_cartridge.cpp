#include "cores/nes/Cartridge.hpp"

#include <algorithm>
#include <cassert>
#include <stdexcept>

namespace {

using NES::Cartridge;

// Label PRG and CHR pages in the smallest windows used by any of these boards.
std::vector<uint8_t> image(uint8_t mapper, unsigned prg, unsigned chr, uint8_t flags = 0)
{
    const unsigned start = (flags & 4) ? 528 : 16;
    std::vector<uint8_t> bytes(start + prg * 16384 + chr * 8192);
    bytes[0] = 'N';
    bytes[1] = 'E';
    bytes[2] = 'S';
    bytes[3] = 0x1a;
    bytes[4] = prg;
    bytes[5] = chr;
    bytes[6] = (mapper << 4) | flags;
    bytes[7] = mapper & 0xf0;
    auto out = bytes.begin() + start;
    for (unsigned i = 0; i < prg * 2; ++i)
        out = std::fill_n(out, 8192, i);
    for (unsigned i = 0; i < chr * 8; ++i)
        out = std::fill_n(out, 1024, i);
    return bytes;
}

template<class F>
void expectInvalid(F f)
{
    try {
        f();
    } catch (const std::invalid_argument&) {
        return;
    }
    throw std::runtime_error("invalid NES cartridge or state accepted");
}

void testLoad()
{
    Cartridge cart;
    auto valid = image(0, 1, 1, 6);
    valid[16] = 0xbc;
    valid[527] = 0xde;
    cart.load(valid);
    assert(cart.battery && cart.cpuRead(0x7000) == 0xbc && cart.cpuRead(0x71ff) == 0xde);
    assert(cart.cpuRead(0x8000) == 0 && cart.cpuRead(0xbfff) == 1);
    assert(cart.cpuRead(0xc000) == 0 && cart.cpuRead(0xffff) == 1);
    cart.cpuWrite(0x8000, 2, 0);
    cart.ppuWrite(0x1fff, 55);
    assert(cart.ppuRead(0x1fff) == 7 && cart.validState(cart.state()));
    cart.ppuWrite(0x2005, 11);
    assert(cart.ppuRead(0x2405) == 11 && cart.ppuRead(0x3005) == 11);
    for (const auto length : {0u, 15u, 16u, 527u, 528u, 528u + 16384u, 528u + 24575u}) {
        auto copy = valid;
        copy.resize(length);
        expectInvalid([&] { cart.load(copy); });
    }
    for (const auto& bad : {image(0, 0, 1), image(0, 3, 1), image(4, 1, 2), image(19, 1, 1)})
        expectInvalid([&] { cart.load(bad); });
    for (const unsigned index : {0, 3, 7, 8}) {
        auto copy = valid;
        copy[index] = 8;
        expectInvalid([&] { cart.load(copy); });
    }
    assert(cart.battery && cart.cpuRead(0x7000) == 0xbc && cart.ppuRead(0x2405) == 11);

    cart.load(image(2, 4, 0, 1));
    assert(!cart.battery && cart.cpuRead(0x7000) == 0 && cart.ppuRead(0x2405) == 0);
    cart.cpuWrite(0xffff, 0xfe, 0);
    assert(cart.cpuRead(0x8000) == 4 && cart.cpuRead(0xc000) == 6);
    cart.ppuWrite(0x1fff, 0x9a);
    cart.ppuWrite(0x2000, 0x55);
    assert(cart.ppuRead(0x1fff) == 0x9a && cart.ppuRead(0x2800) == 0x55);
    assert(cart.ppuRead(0x2400) == 0);

    cart.load(image(3, 2, 4));
    cart.cpuWrite(0x8123, 3, 0);
    assert(cart.ppuRead(0) == 24 && cart.ppuRead(0x1fff) == 31);
    assert(cart.cpuRead(0xffff) == 3);
}

void testMmc1()
{
    Cartridge cart;
    cart.load(image(1, 8, 4));
    uint64_t cycle = 0;
    auto write = [&](uint16_t address, uint8_t value) {
        for (unsigned i = 0; i < 5; ++i)
            cart.cpuWrite(address, (value >> i) & 1, cycle += 2);
    };
    assert(cart.cpuRead(0xc000) == 14);
    cart.cpuWrite(0xe000, 1, cycle += 2);
    const auto partial = cart.state();
    cart.cpuWrite(0x8000, 0x80, cycle += 2);
    assert(cart.shift == 0x10);
    cart.restore(partial);
    cycle = partial.lastSerialCycle;
    cart.cpuWrite(0xe000, 0, ++cycle); // consecutive write is ignored
    for (auto bit : {1, 0, 0, 0})
        cart.cpuWrite(0xe000, bit, cycle += 2);
    assert(cart.cpuRead(0x8000) == 6 && cart.cpuRead(0xc000) == 14);
    write(0x8000, 0x0a);
    assert(cart.cpuRead(0x8000) == 0 && cart.cpuRead(0xc000) == 6);
    write(0x8000, 0);
    assert(cart.cpuRead(0x8000) == 4 && cart.cpuRead(0xc000) == 6);
    cart.ppuWrite(0x2000, 10);
    assert(cart.ppuRead(0x2c00) == 10);
    write(0x8000, 1);
    assert(cart.ppuRead(0x2c00) == 0);
    write(0xa000, 3);
    assert(cart.ppuRead(0) == 8);
    write(0x8000, 0x1c);
    write(0xc000, 4);
    assert(cart.ppuRead(0) == 12 && cart.ppuRead(0x1000) == 16);
    write(0xe000, 16);
    cart.cpuWrite(0x6000, 7, cycle += 2);
    assert(cart.cpuRead(0x6000) == 0xff);
    write(0xe000, 0);
    assert(cart.cpuRead(0x6000) == 0);
    auto invalid = cart.state();
    invalid.shift = 0;
    expectInvalid([&] { cart.restore(invalid); });
    assert(cart.shift == 0x10);

    cart.load(image(1, 32, 0));
    write(0xa000, 16);
    assert(cart.cpuRead(0x8000) == 32 && cart.cpuRead(0xffff) == 63);
}

void testMmc3()
{
    Cartridge cart;
    cart.load(image(4, 8, 4));
    auto select = [&](uint8_t reg, uint8_t value) {
        cart.cpuWrite(0x8000, reg, 0);
        cart.cpuWrite(0x8001, value, 0);
    };
    select(6, 0xc3);
    select(7, 9);
    assert(cart.cpuRead(0x8000) == 3 && cart.cpuRead(0xa000) == 9);
    assert(cart.cpuRead(0xc000) == 14 && cart.cpuRead(0xe000) == 15);
    select(0x40, 5);
    assert(cart.cpuRead(0x8000) == 14 && cart.cpuRead(0xc000) == 3);
    assert(cart.ppuPeek(0) == 4 && cart.ppuPeek(1024) == 5);
    select(0x82, 7);
    assert(cart.ppuPeek(0) == 7 && cart.ppuPeek(0x1000) == 4);
    cart.cpuWrite(0xa000, 0, 0);
    cart.ppuWrite(0x2000, 2);
    assert(cart.ppuRead(0x2800) == 2);
    cart.cpuWrite(0x6000, 1, 0);
    cart.cpuWrite(0xa001, 0xc0, 0);
    cart.cpuWrite(0x6000, 2, 0);
    assert(cart.cpuRead(0x6000) == 1);
    cart.cpuWrite(0xa001, 0, 0);
    assert(cart.cpuRead(0x6000) == 0xff);

    auto tick = [&](unsigned n) { while (n--) cart.ppuTick(); };
    cart.cpuWrite(0xc000, 1, 0);
    cart.cpuWrite(0xc001, 0, 0);
    cart.cpuWrite(0xe001, 0, 0);
    tick(9);
    (void)cart.ppuPeek(0x1000);
    assert(cart.irqReload);
    (void)cart.ppuRead(0x1000);
    assert(!cart.irqPending && cart.irqCounter == 1);
    cart.ppuAddress(0);
    tick(6);
    cart.ppuAddress(0x1000);
    assert(!cart.irqPending && cart.irqCounter == 1);
    cart.ppuAddress(0);
    tick(8);
    const auto partial = cart.state();
    tick(1);
    cart.ppuAddress(0x1000);
    assert(cart.irqPending && !cart.cpuIrq());
    tick(4);
    assert(!cart.cpuIrq());
    const auto beforePoll = cart.state();
    tick(1);
    assert(cart.cpuIrq());
    cart.restore(beforePoll);
    assert(!cart.cpuIrq());
    tick(1);
    assert(cart.cpuIrq());
    cart.restore(partial);
    assert(!cart.irqPending);
    tick(1);
    cart.ppuAddress(0x1000);
    assert(cart.irqPending);
    cart.cpuWrite(0xe000, 0, 0);
    tick(5);
    assert(!cart.irqPending && !cart.cpuIrq());
    auto invalid = cart.state();
    invalid.irqPollDelay = 1;
    expectInvalid([&] { cart.restore(invalid); });
    invalid = cart.state();
    invalid.dotPhase = 3;
    expectInvalid([&] { cart.restore(invalid); });

    cart.load(image(4, 2, 0, 8));
    for (int i = 0; i < 4; ++i)
        cart.ppuWrite(0x2000 + i * 1024, i + 1);
    cart.cpuWrite(0xa000, 1, 0);
    for (int i = 0; i < 4; ++i)
        assert(cart.ppuRead(0x2000 + i * 1024) == i + 1);
}

} // namespace

int main()
{
    testLoad();
    testMmc1();
    testMmc3();
}
