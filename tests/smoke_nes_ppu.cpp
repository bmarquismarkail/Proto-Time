#include "cores/nes/Cartridge.hpp"
#include "cores/nes/Ppu.hpp"
#include "cores/nes/Visual.hpp"

#include <algorithm>
#include <cassert>
#include <type_traits>

namespace {
using namespace NES;
static_assert(std::is_trivially_copyable_v<Ppu>);

Cartridge board(bool mmc3 = false)
{
    std::vector<uint8_t> rom(16 + 32768);
    rom[0] = 'N'; rom[1] = 'E'; rom[2] = 'S'; rom[3] = 26;
    rom[4] = 2;
    rom[6] = mmc3 ? 0x40 : 0;
    Cartridge cart;
    cart.load(rom);
    return cart;
}

void registers()
{
    Ppu p;
    auto c = board();
    const auto address = [&](uint16_t a) {
        p.write(c, 0x2006, a >> 8);
        p.write(c, 0x2006, a & 255);
    };
    p.write(c, 0x2005, 0x13);
    assert(p.secondWrite && p.fineX == 3 && p.t == 2);
    p.read(c, 0x3ffa);
    assert(!p.secondWrite);
    p.write(c, 0x2000, 4);
    address(0x2000);
    p.write(c, 0x2007, 0xab);
    p.write(c, 0x2007, 0xcd);
    address(0x2000);
    assert(p.read(c, 0x2007) == 0);
    assert(p.read(c, 0x2007) == 0xab);
    assert(p.read(c, 0x2007) == 0xcd);
    c.ppuWrite(0x2f00, 0x51);
    address(0x3f10);
    p.write(c, 0x2007, 0xa4);
    address(0x3f00);
    assert(p.read(c, 0x2007) == 0x24);
    address(0x1000);
    assert(p.read(c, 0x2007) == 0x51);
    p.write(c, 0x2003, 255);
    p.write(c, 0x2004, 47);
    assert(p.oamAddr == 0 && p.oam[255] == 47);
    p.write(c, 0x2001, 8);
    p.v = 0x7000 | (29 << 5) | 31;
    p.read(c, 0x2007);
    assert(p.v == 0x0c00);
    p.dot = 341;
    assert(!p.valid());
}

void timing()
{
    Ppu p;
    p.oam.fill(255);
    auto c = board();
    p.write(c, 0x2001, 8);
    for (int i = 0; i < 341; ++i) p.tick(c);
    assert(p.scanline == 0 && p.dot == 0);
    for (int i = 0; i < 341 * 241 + 2; ++i) p.tick(c);
    assert(p.frame == 1 && !p.nmiPending && p.status == 128);
    p.write(c, 0x2000, 0x80);
    for (int i = 0; i < 4; ++i) p.tick(c);
    assert(!p.nmiPending);
    p.tick(c);
    assert(p.nmiPending);
    p.nmiPending = false;
    assert(p.peek(c, 2) == 128 && p.read(c, 2) == 128 && p.status == 0);
    for (int i = 0; i < 89341; ++i) p.tick(c);
    assert(p.frame == 2 && p.nmiPending && p.dot == 7);
    p.nmiPending = false;
    for (int i = 0; i < 89341 - 5; ++i) p.tick(c);
    assert(p.scanline == 241 && p.dot == 1 && p.frame == 2);
    p.read(c, 2);
    p.tick(c);
    assert(p.frame == 3 && !p.nmiPending && !(p.status & 128));
}

void vblankRace()
{
    auto c = board();
    // Dot 0 reads normally, dot 1 suppresses VBlank, dots 2-3 acknowledge
    // the flag before NMI is sampled, dot 4 is too late to cancel the edge.
    for (unsigned readDot = 0; readDot <= 4; ++readDot) {
        Ppu p;
        p.scanline = 241;
        p.write(c, 0x2000, 0x80);
        while (p.dot < readDot) p.tick(c);
        assert(bool(p.read(c, 0x2002) & 0x80) == (readDot >= 2));
        while (p.dot < 10) p.tick(c);
        assert(bool(p.status & 0x80) == (readDot == 0));
        assert(p.nmiPending == (readDot == 0 || readDot == 4));
    }
    for (bool enabled : {false, true}) {
        Ppu p;
        p.odd = true;
        p.dot = 338;
        p.write(c, 0x2001, enabled ? 8 : 0);
        p.tick(c);
        p.write(c, 0x2001, enabled ? 0 : 8);
        p.tick(c);
        assert(p.scanline == (enabled ? 0 : 261));
        assert(p.dot == (enabled ? 0 : 340));
    }
}

void rendering()
{
    Ppu p;
    auto c = board();
    p.palette[1] = 0x20;
    p.palette[18] = 0x17;
    for (int row = 0; row < 8; ++row) c.ppuWrite(row, 0x80);
    c.ppuWrite(0x18, 0x01);
    p.oam[1] = 1;
    p.oam[2] = 0x40;
    p.oam[3] = 8;
    p.write(c, 0x2001, 0x1e);
    for (int i = 0; i < 2 * 341 + 9; ++i) p.tick(c);
    assert(p.valid() && p.pixels[0] == p.color(1) && p.pixels[1] == p.color(0));
    assert((p.status & 0x60) == 0x20);
    p.tick(c);
    assert((p.status & 0x60) == 0x60 && p.pixels[264] == p.color(18));
    const auto state = snapshot(p, c);
    const auto model = visualAdapter().buildFrameModelFromState(state, {256,240});
    assert(model && model->argbPixels[264] == p.pixels[264]);
    const auto& pixel = model->semantics[264];
    assert(pixel.hasResource() && pixel.sampleX == 7 && pixel.sampleY == 0);
    const auto& sprite = model->resources.at(pixel.resourceIndex);
    assert(sprite.descriptor.kind == BMMQ::VisualResourceKind::Sprite);
    assert(sprite.descriptor.source.address == 16 && sprite.pixels[7] == 2);
    assert(model->resources.at(model->semantics[0].resourceIndex).pixels[0] == 1);
    assert(videoPacket(p, {256,240}).packet.pixelCount() == 256 * 240);
}

void scrollingAndPriority()
{
    Ppu p;
    auto c = board();
    c.ppuWrite(0x2001, 3);
    c.ppuWrite(0x23c0, 2);
    c.ppuWrite(0x30, 0x80);
    c.ppuWrite(0x31, 0x80);
    p.palette[9] = 0x20;
    p.palette[18] = 0x16;
    p.oam.fill(0xff);
    // A vertically flipped, behind-background 8x16 sprite. An odd tile
    // number selects pattern table 1. The first output row comes from tile 1.
    p.oam[0] = 0; p.oam[1] = 1; p.oam[2] = 0xa0; p.oam[3] = 5;
    c.ppuWrite(0x101f, 0xc0);
    p.write(c, 0x2000, 0x20);
    p.write(c, 0x2005, 3);
    p.write(c, 0x2005, 0);
    p.write(c, 0x2001, 0x1e);
    for (int i = 0; i < 341 * 2 + 8; ++i) p.tick(c);
    assert(p.pixels[4] == p.color(0));
    assert(p.pixels[5] == p.color(9));
    assert(p.status & 0x40);
    assert(p.pixels[261] == p.color(9));
    assert(p.pixels[262] == p.color(18));
    auto model = visualAdapter().buildFrameModelFromState(snapshot(p,c), {256,240});
    assert(model && model->semantics[5].sampleX == 0);
    assert(model->resources.at(model->semantics[5].resourceIndex).descriptor.source.index == 3);
    assert(model->semantics[262].sampleX == 1 && model->semantics[262].sampleY == 7);
}

void captureBankSwitch()
{
    std::vector<uint8_t> rom(16 + 16384 + 2 * 8192);
    rom[0]='N'; rom[1]='E'; rom[2]='S'; rom[3]=26;
    rom[4]=1; rom[5]=2; rom[6]=0x30;
    rom[16+16384] = 0x80;
    rom[16+16384+8192+8] = 0x80;
    Cartridge c;
    c.load(rom);
    Ppu p;
    p.write(c, 1, 10);
    for (int i = 0; i < 343; ++i) p.tick(c);
    c.cpuWrite(0x8000, 1, 123);
    const auto state = snapshot(p, c);
    assert(state.vram.at(0) == 0);
    const auto model = visualAdapter().buildFrameModelFromState(state, {256,240});
    assert(model);
    const auto& tile = model->resources.at(model->semantics.at(0).resourceIndex);
    assert(tile.pixels.at(0) == 1 && tile.descriptor.source.bank == 0);
}

void captureCiram()
{
    std::vector<uint8_t> rom(16 + 32768 + 8192);
    const uint8_t header[] = {'N','E','S',26,2,1,0x30,0x10};
    std::copy_n(header, sizeof(header), rom.begin());
    rom[16 + 32768 + 1024 + 8] = 0x80;
    Cartridge c;
    c.load(rom);
    c.cpuWrite(0x8000, 0xe1, 0); // pattern table uses CIRAM page 1
    c.ppuWrite(0, 0x80);
    Ppu p;
    p.write(c, 1, 10);
    for (int i = 0; i < 343; ++i) p.tick(c);
    // Disable CIRAM without changing the page register. $e1 wraps to
    // CHR ROM page 1, which must stay distinct from CIRAM page 1.
    c.cpuWrite(0xe800, 0x40, 123);
    for (int i = 0; i < 32; ++i) p.tick(c);
    const auto state = snapshot(p, c);
    c.ppuWrite(0x2800, 0);
    const auto model = visualAdapter().buildFrameModelFromState(state, {256,240});
    assert(model && p.valid());
    const auto& ram = model->resources.at(model->semantics.at(0).resourceIndex);
    const auto& chr = model->resources.at(model->semantics.at(24).resourceIndex);
    assert(ram.pixels.at(0) == 1 && chr.pixels.at(0) == 2);
    assert(ram.descriptor.source.bank != chr.descriptor.source.bank);
    assert(ram.descriptor.sourceHash != chr.descriptor.sourceHash);
}

void mapperEdges()
{
    Ppu p;
    auto c = board(true);
    c.cpuWrite(0xc000, 2, 0);
    c.cpuWrite(0xe001, 0, 1);
    p.write(c, 0x2000, 8);
    p.write(c, 0x2001, 0x18);
    for (int i = 0; i < 341; ++i) p.tick(c);
    assert(c.irqCounter == 2);
    for (int i = 0; i < 341; ++i) p.tick(c);
    assert(c.irqCounter == 1 && !c.irqPending);
    for (int i = 0; i < 341; ++i) p.tick(c);
    assert(c.irqPending && c.cpuIrq());

    // With background at $1000 the first fetch and prefetch each count on
    // the pre-render line. A visible line has only the prefetch edge.
    p = Ppu{};
    c = board(true);
    p.scanline = 260; // Include the low A12 interval before the pre-render line.
    for (int i = 0; i < 341; ++i) p.tick(c);
    c.cpuWrite(0xc000, 239, 0);
    c.cpuWrite(0xe001, 0, 1);
    p.write(c, 0x2000, 0x10);
    p.write(c, 0x2001, 0x18);
    for (int i = 0; i < 341; ++i) p.tick(c);
    assert(c.irqCounter == 238);
    for (int line = 0; line < 238; ++line) {
        for (int i = 0; i < 325; ++i) p.tick(c);
        assert(!c.irqPending && c.irqCounter == 238 - line);
        for (int i = 325; i < 341; ++i) p.tick(c);
    }
    assert(c.cpuIrq());
}
} // namespace

int main()
{
    registers();
    timing();
    vblankRace();
    rendering();
    scrollingAndPriority();
    captureBankSwitch();
    captureCiram();
    mapperEdges();
}
