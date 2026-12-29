#include "Visual.hpp"
#include "Ppu.hpp"
#include "Cartridge.hpp"
#include "machine/Machine.hpp"

#include <algorithm>
#include <unordered_map>

namespace NES {
namespace {
using namespace BMMQ;

constexpr unsigned width = 256, height = 240;
constexpr unsigned pixelCount = width * height;
constexpr unsigned chrStart = 4 + pixelCount * 8;

template<class Frame>
void describe(Frame& frame, uint8_t mask, unsigned line, VideoDebugRenderRequest request)
{
    frame.width = std::clamp(request.frameWidth, 1, static_cast<int>(width));
    frame.height = std::clamp(request.frameHeight, 1, static_cast<int>(height));
    frame.inVBlank = line >= 241 && line < 261;
    frame.displayEnabled = (mask & 0x18) != 0;
    frame.scanlineIndex = line;
}

// Snapshot pixels are independent of the live PPU. In particular, do not
// reconstruct RGB from end-of-frame scroll or palette registers.
uint32_t word(const std::vector<uint8_t>& bytes, unsigned offset)
{
    return bytes[offset] | (uint32_t(bytes[offset + 1]) << 8)
        | (uint32_t(bytes[offset + 2]) << 16) | (uint32_t(bytes[offset + 3]) << 24);
}

class Adapter final : public IVisualDebugAdapter {
public:
    std::optional<DecodedVisualResource> decodeTile(
        const std::vector<uint8_t>& vram, uint8_t, uint8_t, uint8_t,
        const VisualTileDecodeRequest& request) const override
    {
        const unsigned base = request.tileAddress ? request.tileAddress : request.tileIndex * 16u;
        if (request.tileIndex >= 512 || base > 0x1ff0 || vram.size() < base + 16) return std::nullopt;
        return decodePattern(std::span(vram).subspan(base,16), request, base);
    }

    static DecodedVisualResource decodePattern(std::span<const uint8_t> pattern,
                                                const VisualTileDecodeRequest& request, unsigned base)
    {
        DecodedVisualResource resource;
        auto& desc = resource.descriptor;
        desc.machineId = "nes";
        desc.kind = request.kind == VisualResourceKind::Unknown ? VisualResourceKind::Tile : request.kind;
        desc.width = desc.height = 8;
        desc.decodedFormat = VisualPixelFormat::Indexed2;
        desc.source.index = request.tileIndex;
        desc.source.address = base;
        desc.source.paletteValue = request.paletteValue;
        desc.source.paletteRegister = request.paletteRegister;
        desc.source.label = request.semanticContext.semanticLabel;
        resource.stride = 8;
        resource.pixels.resize(64);
        for (unsigned y = 0; y < 8; ++y) {
            for (unsigned x = 0; x < 8; ++x) {
                const auto bit = 0x80 >> x;
                resource.pixels[y * 8 + x] = (pattern[y] & bit ? 1 : 0)
                    | (pattern[8 + y] & bit ? 2 : 0);
            }
        }
        desc.sourceHash = hashVisualSourceBytes(pattern);
        desc.contentHash = hashDecodedVisualContent(resource);
        return resource;
    }

    std::optional<VideoDebugFrameModel> buildFrameModel(
        const Machine& machine, const VideoDebugRenderRequest& request) const override
    {
        auto state = machine.videoStateSnapshot();
        return state ? buildFrameModelFromState(*state, request) : std::nullopt;
    }

    std::optional<VideoDebugFrameModel> buildFrameModelFromState(
        const VideoStateView& state, const VideoDebugRenderRequest& request) const override
    {
        const auto& bytes = state.deviceState;
        if (state.machineId != "nes" || bytes.size() < chrStart + 8192 ||
            bytes.size() > chrStart + 256 * 8192 || (bytes.size() - chrStart) % 8192 ||
            word(bytes, 0) >= 262 || state.deviceRegisters.size() < 2 ||
            state.vram.size() != 0x4000) return std::nullopt;
        VideoDebugFrameModel out;
        describe(out, state.deviceRegisters[1], word(bytes, 0), request);
        out.argbPixels.resize(out.width * out.height);
        out.semantics.resize(out.pixelCount());
        std::unordered_map<uint32_t, uint32_t> lookup;
        for (unsigned i = 0; i < out.pixelCount(); ++i) {
            const auto src = (i / out.width * width + i % out.width) * 8 + 4;
            out.argbPixels[i] = word(bytes, src);
            const auto tag = word(bytes, src + 4);
            if (!(tag & 0x80000)) continue;
            const auto tile = (tag >> 4) & 511;
            const auto subpalette = (tag >> 16) & 7;
            const auto page = tag >> 20;
            const auto offset = chrStart + page * 1024 + (tag & 0x3f0);
            if (offset + 16 > bytes.size()) return std::nullopt;
            // Distinguish identical pattern addresses on different mapper banks.
            const auto key = tag & 0xfff71ff0u;
            auto found = lookup.find(key);
            if (found == lookup.end()) {
                if (out.resources.size() >= 4096) continue;
                const bool sprite = subpalette >= 4;
                VisualTileDecodeRequest decode;
                decode.tileIndex = tile;
                decode.kind = sprite ? VisualResourceKind::Sprite : VisualResourceKind::BackgroundTile;
                decode.paletteValue = subpalette;
                decode.paletteRegister = "PPU palette";
                decode.semanticContext.semanticLabel = sprite ? "sprite_tile" : "background_tile";
                auto resource = decodePattern(std::span(bytes).subspan(offset, 16), decode, tile * 16);
                resource.descriptor.source.bank = page;
                found = lookup.emplace(key, static_cast<uint32_t>(out.resources.size())).first;
                out.resources.push_back(std::move(resource));
            }
            out.semantics[i] = {found->second, uint8_t((tag >> 13) & 7), uint8_t(tag & 7)};
        }
        return out;
    }
};
} // namespace

const BMMQ::IVisualDebugAdapter& visualAdapter()
{
    static const Adapter adapter;
    return adapter;
}

BMMQ::VideoStateView snapshot(const Ppu& ppu, const Cartridge& cart)
{
    BMMQ::VideoStateView state;
    state.machineId = "nes";
    state.vramRegion = {BMMQ::PluginCategory::Video, 0, 0x4000, "PPU memory", true, true};
    state.oamRegion = {BMMQ::PluginCategory::Video, 0, 256, "Object attributes", true, true};
    state.registerRegion = {BMMQ::PluginCategory::Video, 0x2000, 8, "PPU registers", true, true};
    state.vram.resize(0x4000);
    for (unsigned i = 0; i < 0x3f00; ++i) state.vram[i] = cart.ppuPeek(i);
    for (unsigned i = 0x3f00; i < 0x4000; ++i) {
        state.vram[i] = ppu.palette[(i & 0x13) == 0x10 ? i & 15 : i & 31];
    }
    state.oam.assign(ppu.oam.begin(), ppu.oam.end());
    state.deviceRegisters = {ppu.ctrl, ppu.mask, ppu.status, ppu.oamAddr,
                             ppu.peek(cart, 4), ppu.fineX, uint8_t(ppu.v), ppu.peek(cart, 7)};
    const auto chr = cart.chrRom.empty() ? std::span<const uint8_t>(cart.chrRam) : std::span<const uint8_t>(cart.chrRom);
    state.deviceState.reserve(chrStart + chr.size() + (cart.mapper == 19 ? 8192 : 0));
    const auto append = [&](uint32_t value) {
        for (int bit = 0; bit < 32; bit += 8) state.deviceState.push_back(uint8_t(value >> bit));
    };
    append(ppu.scanline);
    for (unsigned i = 0; i < pixelCount; ++i) {
        append(ppu.pixels[i]);
        append(ppu.provenance[i]);
    }
    state.deviceState.insert(state.deviceState.end(), chr.begin(), chr.end());
    if (cart.mapper == 119)
        state.deviceState.insert(state.deviceState.end(), cart.chrRam.begin(), cart.chrRam.end());
    if (cart.mapper == 19) {
        // Preserve both physical CIRAM pages even if the mapper switched back
        // to CHR before capture. The snapshot stores complete 8 KiB blocks.
        const auto ciramStart = (chr.size() + 1023) / 1024 * 1024;
        state.deviceState.resize(chrStart + (ciramStart + 2048 + 8191) / 8192 * 8192);
        std::copy_n(cart.nametables.begin(), 2048, state.deviceState.begin() + chrStart + ciramStart);
    }
    return state;
}

BMMQ::RealtimeVideoSubmission videoPacket(const Ppu& ppu, const BMMQ::VideoDebugRenderRequest& request)
{
    BMMQ::RealtimeVideoSubmission out;
    auto& packet = out.packet;
    describe(packet, ppu.mask, ppu.scanline, request);
    describe(out.diagnostics, ppu.mask, ppu.scanline, request);
    packet.generation = ppu.frame;
    std::vector<uint32_t> pixels(packet.width * packet.height);
    for (int y = 0; y < packet.height; ++y) {
        std::copy_n(ppu.pixels.begin() + y * width, packet.width, pixels.begin() + y * packet.width);
    }
    packet.surface = BMMQ::makeArgbVideoSurface(std::move(pixels), packet.width, packet.height);
    packet.uploadHints[0] = {0, 0, uint16_t(packet.width), uint16_t(packet.height)};
    packet.uploadHintCount = 1;
    return out;
}

} // namespace NES
