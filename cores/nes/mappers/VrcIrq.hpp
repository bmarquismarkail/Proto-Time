#pragma once
#include "../Cartridge.hpp"

namespace NES {
// Shared by VRC4, VRC6 and VRC7. Prescale CPU clocks, including DMA and
// blanking, independently of the renderer
// (https://www.nesdev.org/wiki/VRC_IRQ).
struct VrcIrq {
  static constexpr size_t mode = 511;
  static constexpr size_t phase = 127;

  static void control(Cartridge &c, uint8_t data) noexcept {
    c.regs[mode] = data & 7;
    c.irqPending = 0;
    c.irqEnabled = (data >> 1) & 1;
    c.counters[phase] = 0;
    if (c.irqEnabled)
      c.irqCounter = c.irqLatch;
  }

  static void ack(Cartridge &c) noexcept {
    c.irqPending = 0;
    c.irqEnabled = c.regs[mode] & 1;
  }

  static void tick(Cartridge &c) noexcept {
    if (!c.irqEnabled)
      return;
    if (!(c.regs[mode] & 4)) {
      auto &p = c.counters[phase];
      p += 3;
      if (p < 341)
        return;
      p -= 341;
    }
    if (++c.irqCounter == 0) {
      c.irqCounter = c.irqLatch;
      c.irqPending = 1;
    }
  }

  static bool valid(const CartridgeState &s) noexcept {
    return s.irqEnabled <= 1 && s.irqPending <= 1 && s.regs[mode] <= 7 &&
           s.counters[phase] < 341;
  }
};
} // namespace NES
