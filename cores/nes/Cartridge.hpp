#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace NES {
struct Mapper;

// Only mutable board data is part of a save. Flags use bytes so malformed
// values can be validated before they are accepted from a save file.
struct CartridgeState {
  std::vector<uint8_t> prgRam = std::vector<uint8_t>(8192);
  std::vector<uint8_t> chrRam = std::vector<uint8_t>(8192);
  std::array<uint8_t, 4096> nametables{};
  uint64_t lastSerialCycle{};
  uint8_t serialWritten{};
  uint8_t shift = 0x10;
  uint8_t control = 0x0c;
  uint8_t chr0{}, chr1{}, bank{};
  uint8_t vertical{};
  uint8_t ramControl = 0x80;
  uint8_t select{};
  std::array<uint8_t, 8> banks{};
  uint8_t irqLatch{}, irqCounter{}, irqReload{}, irqEnabled{}, irqPending{};
  uint8_t a12{}, lowClocks{}, dotPhase{}, irqPollDelay{};

  std::array<uint8_t, 512> regs{};
  std::array<uint32_t, 128> counters{};
  std::array<int32_t, 128> audio{};
  template <class Archive> void visitBase(Archive &ar) {
    ar(prgRam, chrRam, nametables, lastSerialCycle, serialWritten, shift,
       control, chr0, chr1, bank, vertical, ramControl, select, banks, irqLatch,
       irqCounter, irqReload, irqEnabled, irqPending, a12, lowClocks, dotPhase,
       irqPollDelay);
  }
  template <class Archive> void visit(Archive &ar) {
    visitBase(ar);
    ar(regs, counters, audio);
  }
};

struct Cartridge : CartridgeState {
  std::vector<uint8_t> prgRom;
  std::vector<uint8_t> chrRom;
  uint16_t mapper{};
  uint8_t submapper{};
  bool nes2{}, fourScreen{}, headerVertical{};
  size_t nvramSize{}, chrNvramSize{};
  // cpuRead is the side-effect-free view. Only cpuBusRead advances ports
  // or acknowledges status flags on a real read cycle.
  uint8_t cpuBusRead(uint16_t address, uint8_t bus = 255) noexcept;
  void cpuTick() noexcept;
  int16_t expansionSample() const noexcept;
  size_t ramOffset(uint16_t address, bool write) const noexcept;
  bool battery{};
  bool legacyState() const noexcept {
    return !nes2 && mapper <= 4 && prgRam.size() == 8192 &&
           chrRam.size() == 8192;
  }
  std::vector<uint8_t> persistentData() const {
    std::vector<uint8_t> bytes(prgRam.begin(), prgRam.begin() + nvramSize);
    bytes.insert(bytes.end(), chrRam.begin(), chrRam.begin() + chrNvramSize);
    return bytes;
  }

  void load(const std::vector<uint8_t> &image);
  [[nodiscard]] uint8_t cpuRead(uint16_t address,
                                uint8_t bus = 255) const noexcept;
  [[nodiscard]] std::size_t prgOffset(uint16_t address) const noexcept;
  // True when this write can have changed persistent storage.
  bool cpuWrite(uint16_t address, uint8_t value, uint64_t cpuCycle) noexcept;
  [[nodiscard]] uint8_t ppuPeek(uint16_t address) const noexcept;
  [[nodiscard]] uint16_t chrPage(uint16_t address) const noexcept {
    return uint16_t(chrOffset(address & 0x1fff) >> 10);
  }
  [[nodiscard]] uint8_t ppuRead(uint16_t address) noexcept;
  void ppuWrite(uint16_t address, uint8_t value) noexcept;
  void ppuAddress(uint16_t address) noexcept;
  void ppuTick(uint16_t line = 0, uint16_t dot = 0, uint8_t ctrl = 0,
               uint8_t mask = 0) noexcept;
  // The mapper interrupt pin asserts immediately. The CPU sees only levels
  // that have reached the poll point of the retiring instruction.
  [[nodiscard]] bool cpuIrq() const noexcept {
    return irqPending && !irqPollDelay;
  }

  [[nodiscard]] const CartridgeState &state() const noexcept { return *this; }
  [[nodiscard]] bool validState(const CartridgeState &candidate) const noexcept;
  void restore(const CartridgeState &candidate);

private:
  const Mapper *board_{};
  [[nodiscard]] std::size_t nametableOffset(uint16_t address) const noexcept;
  [[nodiscard]] std::size_t chrOffset(uint16_t address) const noexcept;
};

} // namespace NES
