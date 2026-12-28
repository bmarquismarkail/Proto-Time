#include "Ppu.hpp"
#include "Cartridge.hpp"

namespace NES {
namespace {

// The CPU consumes nmiPending at instruction boundaries. Its interrupt poll
// precedes the last cycle, and a VBlank pulse shorter than two PPU clocks
// does not reach the edge detector. Preserve both phases across CPU steps.
constexpr uint8_t nmiPropagationDots = 2 + 3;

// Approximate NTSC RGB at each luminance and hue, before color emphasis.
constexpr uint32_t rgb[64] = {
    0x626262,0x001fb2,0x2404c8,0x5200b2,0x730076,0x800024,0x730b00,0x522800,
    0x244400,0x005700,0x005c00,0x005324,0x003c76,0x000000,0x000000,0x000000,
    0xababab,0x0d57ff,0x4b30ff,0x8a13ff,0xbc08d6,0xd21269,0xc72e00,0x9d5400,
    0x607b00,0x209800,0x00a300,0x009942,0x007db4,0x000000,0x000000,0x000000,
    0xffffff,0x53aeff,0x9085ff,0xd365ff,0xff57ff,0xff5dcf,0xff7757,0xfa9e00,
    0xbdc700,0x7ae700,0x43f611,0x26ef7e,0x2cd5f6,0x4e4e4e,0x000000,0x000000,
    0xffffff,0xb6e1ff,0xced1ff,0xe9c3ff,0xffbcff,0xffbdf4,0xffc6c3,0xffd59a,
    0xe9e681,0xcef481,0xb6fb9a,0xa9fac3,0xa9f0f4,0xb8b8b8,0x000000,0x000000
};

constexpr unsigned paletteSlot(uint16_t address)
{
    // The four sprite backdrop slots alias the background backdrop slots.
    return (address & 0x13) == 0x10 ? address & 15 : address & 31;
}
} // namespace

uint32_t Ppu::color(uint8_t paletteIndex) const
{
    const auto base = rgb[palette[paletteSlot(paletteIndex)] & ((mask & 1) ? 0x30 : 0x3f)];
    if (!(mask & 0xe0)) return 0xff000000u | base;
    const auto attenuate = [&](unsigned c, unsigned otherChannels) {
        return (mask & otherChannels) ? (c * 3 / 4) : c;
    };
    return 0xff000000u | (attenuate(base >> 16, 0xc0) << 16)
        | (attenuate((base >> 8) & 255, 0xa0) << 8) | attenuate(base & 255, 0x60);
}

bool Ppu::valid() const
{
    if (nmiDelay > nmiPropagationDots || scanline > 261 || dot > 340 || v > 0x7fff || t > 0x7fff || fineX > 7 ||
        activeCount > 8 || count > 8 || evalByte > 3 || evalIndex > 64 ||
        (status & 31) || attribute > 3 || ((previousRow | currentRow | nextRow) & 0x800fe000u)) return false;
    for (auto c : palette) if (c > 63) return false;
    for (auto s : active) if (s.rowAddress & 0x800fe000u) return false;
    for (auto s : secondary) if (s.rowAddress & 0x800fe000u) return false;
    for (auto code : provenance) if (code & 0x80000000u) return false;
    return true;
}

bool Ppu::rendering() const
{
    return (mask & 0x18) && (scanline < 240 || scanline == 261);
}

uint8_t Ppu::peek(const Cartridge&, uint16_t address) const
{
    switch (address & 7) {
    case 2: return (status & 0xe0) | (openBus & 31);
    case 4:
        if (rendering()) return oamBus;
        return oam[oamAddr] & ((oamAddr & 3) == 2 ? 0xe3 : 0xff);
    case 7:
        if ((v & 0x3fff) < 0x3f00) return buffer;
        return (openBus & 0xc0) | (palette[paletteSlot(v)] & ((mask & 1) ? 0x30 : 0x3f));
    default: return openBus;
    }
}

void Ppu::releaseNmiLine()
{
    // A sampled edge remains pending even if the line subsequently rises.
    if (nmiDelay > nmiPropagationDots - 2) nmiDelay = 0;
}

uint8_t Ppu::read(Cartridge& cart, uint16_t address)
{
    openBus = peek(cart, address);
    switch (address & 7) {
    case 2:
        // dot is the next dot to run. Only the immediately preceding read
        // suppresses the flag itself; the next two reads can still cancel NMI.
        if (scanline == 241 && dot == 1) suppressVblank = true;
        releaseNmiLine();
        status &= ~0x80;
        secondWrite = false;
        break;
    case 7: {
        const auto a = v & 0x3fff;
        buffer = cart.ppuRead(a >= 0x3f00 ? a - 0x1000 : a);
        incrementAddress(cart);
        break;
    }
    }
    return openBus;
}

void Ppu::write(Cartridge& cart, uint16_t address, uint8_t data)
{
    openBus = data;
    switch (address & 7) {
    case 0:
        if ((data & 0x80) && !(ctrl & 0x80) && (status & 0x80)) nmiDelay = nmiPropagationDots;
        if (!(data & 0x80)) releaseNmiLine();
        ctrl = data;
        t = (t & ~0x0c00) | ((data & 3) << 10);
        break;
    case 1: mask = data; break;
    case 3: oamAddr = data; break;
    case 4:
        if (rendering()) oamAddr += 4;
        else oam[oamAddr++] = data;
        break;
    case 5:
        if (!secondWrite) {
            fineX = data & 7;
            t = (t & ~31) | (data >> 3);
        } else {
            t = (t & 0x0c1f) | ((data & 7) << 12) | ((data & 0xf8) << 2);
        }
        secondWrite = !secondWrite;
        break;
    case 6:
        if (!secondWrite) t = (t & 255) | ((data & 0x3f) << 8);
        else {
            v = t = (t & 0x7f00) | data;
            if (!rendering()) cart.ppuAddress(v & 0x3fff);
        }
        secondWrite = !secondWrite;
        break;
    case 7:
        if ((v & 0x3fff) >= 0x3f00) palette[paletteSlot(v)] = data & 63;
        else cart.ppuWrite(v & 0x3fff, data);
        incrementAddress(cart);
        break;
    }
}

void Ppu::incrementAddress(Cartridge& cart)
{
    if (rendering()) {
        incrementX();
        incrementY();
    } else {
        v = (v + ((ctrl & 4) ? 32 : 1)) & 0x7fff;
        cart.ppuAddress(v & 0x3fff);
    }
}

void Ppu::incrementX()
{
    if ((v & 31) == 31) v ^= 0x041f;
    else ++v;
}

void Ppu::incrementY()
{
    if ((v & 0x7000) != 0x7000) {
        v += 0x1000;
        return;
    }
    v &= 0x0fff;
    const auto row = (v >> 5) & 31;
    if (row == 29) v ^= 0x0800;
    v = (v & ~0x03e0) | ((row == 29 || row == 31 ? 0 : row + 1) << 5);
}

void Ppu::fetchBackground(Cartridge& cart)
{
    patternLo <<= 1;
    patternHi <<= 1;
    attributeLo <<= 1;
    attributeHi <<= 1;
    const auto pattern = ((ctrl & 0x10) << 8) | (tile << 4) | ((v >> 12) & 7);
    switch (dot & 7) {
    case 1: tile = cart.ppuRead(0x2000 | (v & 0x0fff)); break;
    case 3: {
        const auto a = 0x23c0 | (v & 0x0c00) | ((v >> 4) & 0x38) | ((v >> 2) & 7);
        attribute = (cart.ppuRead(a) >> (((v >> 4) & 4) | (v & 2))) & 3;
        break;
    }
    case 5:
        nextRow = pattern | (uint32_t(cart.chrPage(pattern)) << 20);
        low = cart.ppuRead(pattern);
        break;
    case 7: high = cart.ppuRead(pattern | 8); break;
    case 0:
        previousRow = currentRow;
        currentRow = nextRow;
        patternLo |= low;
        patternHi |= high;
        if (attribute & 1) attributeLo |= 255;
        if (attribute & 2) attributeHi |= 255;
        incrementX();
        break;
    }
}

void Ppu::evaluateSprites()
{
    // One primary OAM read on odd dots, one compare or copy on even dots.
    if (dot == 1) count = evalIndex = evalByte = 0;
    if (dot <= 64 || scanline == 261 || evalIndex >= 64) {
        oamBus = 0xff;
        return;
    }
    if (dot & 1) {
        oamBus = oam[evalIndex * 4 + (evalByte & 3)];
        return;
    }
    const bool inRange = scanline >= oamBus && scanline - oamBus < ((ctrl & 32) ? 16 : 8);
    if (count >= 8) {
        // Full secondary OAM causes diagonal comparisons instead of Y-only reads.
        if (inRange) status |= 0x20;
        else evalByte = (evalByte + 1) & 3;
        ++evalIndex;
        return;
    }
    auto& sprite = secondary[count];
    switch (evalByte) {
    case 0:
        if (!inRange) {
            ++evalIndex;
            return;
        }
        sprite.y = oamBus;
        sprite.index = evalIndex;
        break;
    case 1: sprite.tile = oamBus; break;
    case 2: sprite.attributes = oamBus; break;
    case 3:
        sprite.x = oamBus;
        ++count;
        ++evalIndex;
        break;
    }
    evalByte = (evalByte + 1) & 3;
}

void Ppu::fetchSprite(Cartridge& cart)
{
    oamAddr = 0;
    const auto i = (dot - 257u) / 8;
    auto& sprite = active[i];
    if ((dot & 7) == 1) {
        sprite = i < count ? secondary[i] : Sprite{255,255,255,255,255,0,0};
    }
    switch (dot & 7) {
    case 1: case 3: (void)cart.ppuRead(0x2000 | (v & 0x0fff)); break;
    case 5: case 7: {
        const bool tall = ctrl & 32;
        auto row = (scanline - sprite.y) & (tall ? 15 : 7);
        if (sprite.attributes & 0x80) row ^= tall ? 15 : 7;
        const auto address = tall
            ? ((sprite.tile & 1) << 12) | ((sprite.tile & 0xfe) << 4) | ((row & 8) << 1)
            : ((ctrl & 8) << 9) | (sprite.tile << 4);
        if ((dot & 7) == 5) {
            sprite.rowAddress = address | (row & 7) | (uint32_t(cart.chrPage(address)) << 20);
            sprite.low = cart.ppuRead(address | (row & 7));
        }
        else sprite.high = cart.ppuRead(address | (row & 7) | 8);
        break;
    }
    }
}

void Ppu::drawPixel()
{
    const unsigned x = dot - 1;
    unsigned index = 0;
    auto& source = provenance[scanline * 256 + x];
    source = 0;
    if ((mask & 8) && (x >= 8 || (mask & 2))) {
        const auto bit = 0x8000u >> (fineX & 7);
        index = (patternLo & bit ? 1 : 0) | (patternHi & bit ? 2 : 0);
        const unsigned subpalette = (attributeLo & bit ? 1 : 0) | (attributeHi & bit ? 2 : 0);
        if (index) index |= subpalette << 2;
        const auto sample = (x & 7) + fineX;
        source = 0x80000 | (subpalette << 16) | ((sample & 7) << 13)
            | (sample >= 8 ? currentRow : previousRow);
    }
    if ((mask & 16) && (x >= 8 || (mask & 4))) {
        for (unsigned i = 0; i < activeCount && i < active.size(); ++i) {
            const auto& sprite = active[i];
            const auto dx = x - sprite.x;
            if (dx >= 8) continue;
            const auto bit = 1u << ((sprite.attributes & 64) ? dx : 7 - dx);
            const auto pixel = (sprite.low & bit ? 1 : 0) | (sprite.high & bit ? 2 : 0);
            if (!pixel) continue;
            if (sprite.index == 0 && index && x != 255) status |= 0x40;
            if (!index || !(sprite.attributes & 32)) {
                const auto sample = (sprite.attributes & 64) ? 7 - dx : dx;
                source = 0xc0000 | ((sprite.attributes & 3) << 16) | (sample << 13) | sprite.rowAddress;
                index = 16 | ((sprite.attributes & 3) << 2) | pixel;
            }
            break;
        }
    }
    if (!(mask & 0x18) && (v & 0x3fff) >= 0x3f00) index = v & 31;
    pixels[scanline * 256 + x] = color(index);
}

void Ppu::tick(Cartridge& cart)
{
    cart.ppuTick(scanline, dot, ctrl, mask);
    if (nmiDelay && --nmiDelay == 0) nmiPending = true;
    if (scanline == 241 && dot == 1) {
        ++frame;
        if (!suppressVblank) {
            status |= 0x80;
            if (ctrl & 0x80) nmiDelay = nmiPropagationDots;
        }
        suppressVblank = false;
    }
    if (scanline == 261 && dot == 1) {
        status &= 31;
        releaseNmiLine();
    }
    if (scanline < 240 && dot >= 1 && dot <= 256) drawPixel();
    if (rendering()) {
        // On the idle dot the PPU drives the background pattern address,
        // without fetching data. Leaving the final dummy nametable address
        // on the bus instead extends A12 low across the scanline boundary.
        if (dot == 0 && scanline < 240)
            cart.ppuAddress(((ctrl & 0x10) << 8) | (tile << 4) | ((v >> 12) & 7));
        if (dot >= 1 && dot <= 256) evaluateSprites();
        if ((dot >= 1 && dot <= 256) || (dot >= 321 && dot <= 336)) fetchBackground(cart);
        if (dot == 256) incrementY();
        if (dot == 257) {
            v = (v & ~0x041f) | (t & 0x041f);
            activeCount = count;
        }
        if (scanline == 261 && dot >= 280 && dot <= 304) v = (v & ~0x7be0) | (t & 0x7be0);
        if (dot >= 257 && dot <= 320) fetchSprite(cart);
        if (dot == 337 || dot == 339) (void)cart.ppuRead(0x2000 | (v & 0x0fff));
    }
    // The odd-frame decision is latched before the final nametable fetch.
    if (scanline == 261 && dot == 338) skipDot = rendering();
    const bool shortLine = scanline == 261 && odd && skipDot;
    if (++dot >= (shortLine ? 340 : 341)) {
        dot = 0;
        if (++scanline == 262) {
            scanline = 0;
            odd = !odd;
        }
    }
}

} // namespace NES
