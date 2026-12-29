#pragma once

#include "machine/VisualDebugAdapter.hpp"
#include "machine/plugins/IoPlugin.hpp"

namespace NES {
struct Ppu;
struct Cartridge;
const BMMQ::IVisualDebugAdapter& visualAdapter();
BMMQ::VideoStateView snapshot(const Ppu&, const Cartridge&);
BMMQ::RealtimeVideoSubmission videoPacket(const Ppu&, const BMMQ::VideoDebugRenderRequest&);
} // namespace NES
