#pragma once

#include <array>
#include <cstdint>

namespace NES {

struct Cartridge;

// NTSC 2C02. Only the machine clock advances these latches. No host resources
// or pointers live here, including during a partially fetched scanline.
struct Ppu {
    struct Sprite {
        uint8_t y{}, tile{}, attributes{}, x{}, index{}, low{}, high{};
        uint32_t rowAddress{};
        template<class Archive> void visit(Archive& ar)
        {
            ar(y, tile, attributes, x, index, low, high, rowAddress);
        }
    };

    std::array<uint32_t, 256 * 240> pixels{};
    // Pixel provenance for capture: CHR row address [0:12], sample X [13:15],
    // subpalette with sprite flag [16:18], valid [19], physical CHR page [20:30].
    std::array<uint32_t, 256 * 240> provenance{};
    std::array<uint8_t, 256> oam{};
    std::array<uint8_t, 32> palette{};
    uint64_t frame{};
    uint16_t scanline{261}, dot{};
    uint8_t ctrl{}, mask{}, status{}, oamAddr{};
    uint16_t v{}, t{};
    uint8_t fineX{}, openBus{}, buffer{};
    bool secondWrite{}, nmiPending{}, suppressVblank{}, odd{};

    // Background shift registers and the next tile's fetch latches.
    uint16_t patternLo{}, patternHi{}, attributeLo{}, attributeHi{};
    uint8_t tile{}, attribute{}, low{}, high{};

    uint32_t previousRow{}, currentRow{}, nextRow{};
    std::array<Sprite, 8> active{}, secondary{};
    uint8_t activeCount{}, count{}, evalIndex{}, evalByte{}, oamBus{};

    uint8_t nmiDelay{};
    bool skipDot{};

    template<class Archive> void visit(Archive& ar)
    {
        ar(pixels, provenance, oam, palette, frame, scanline, dot, ctrl, mask, status,
           oamAddr, v, t, fineX, openBus, buffer, secondWrite, nmiPending, suppressVblank,
           odd, patternLo, patternHi, attributeLo, attributeHi, tile, attribute, low,
           high, previousRow, currentRow, nextRow, active, secondary, activeCount,
           count, evalIndex, evalByte, oamBus, nmiDelay, skipDot);
    }
    [[nodiscard]] bool valid() const;
    void tick(Cartridge& cart);
    uint8_t read(Cartridge& cart, uint16_t address);
    void write(Cartridge& cart, uint16_t address, uint8_t data);
    [[nodiscard]] uint8_t peek(const Cartridge&, uint16_t address) const;
    [[nodiscard]] uint32_t color(uint8_t paletteIndex) const;

private:
    [[nodiscard]] bool rendering() const;
    void releaseNmiLine();
    void incrementX();
    void incrementY();
    void incrementAddress(Cartridge& cart);
    void fetchBackground(Cartridge& cart);
    void evaluateSprites();
    void fetchSprite(Cartridge& cart);
    void drawPixel();
};

} // namespace NES
