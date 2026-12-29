#include "Image.hpp"
#include "mappers/Mapper.hpp"
#include <algorithm>
namespace NES {
namespace {
const Mapper *resolve(uint16_t id, uint8_t sub, size_t chrSize) {
  if (auto board = originalMapper(id, sub))
    return board;
  if (auto board = discreteMapper(id, sub, chrSize))
    return board;
  for (auto factory :
       {latchMapper, advancedMapper, namcoMapper, konamiMapper, mmc5Mapper})
    if (auto board = factory(id))
      return board;
  throw std::invalid_argument("Unsupported NES mapper " + std::to_string(id));
}
} // namespace
void Cartridge::load(const std::vector<uint8_t> &image) {
  const Image header(image);
  Cartridge next;
  next.nes2 = header.nes2;
  next.mapper = header.mapper;
  next.submapper = header.submapper;
  next.board_ = resolve(next.mapper, next.submapper, header.chr);
  next.battery = image[6] & 2;
  next.fourScreen = image[6] & 8;
  next.headerVertical = image[6] & 1;
  next.vertical = next.headerVertical;
  const auto first = image.begin() + header.start;
  next.prgRom.assign(first, first + header.prg);
  next.chrRom.assign(first + header.prg, first + header.prg + header.chr);
  next.prgRam.resize(header.ram + header.nvram);
  next.chrRam.resize(header.chrRam + header.chrNvram);
  next.nvramSize = header.nvram;
  next.chrNvramSize = header.chrNvram;
  next.board_->init(next);
  Mapper::require(next.nvramSize <= next.prgRam.size() &&
                  next.chrNvramSize <= next.chrRam.size());
  next.battery = next.nvramSize || next.chrNvramSize;
  if (header.start > 16) {
    auto offset = next.ramOffset(0x7000, false);
    Mapper::require(offset + 512 <= next.prgRam.size());
    std::copy_n(image.begin() + 16, 512, next.prgRam.begin() + offset);
  }
  *this = std::move(next);
}
size_t Cartridge::prgOffset(uint16_t a) const noexcept {
  auto off = board_ ? board_->prg(*this, a) : Mapper::unmapped;
  return off == Mapper::unmapped || prgRom.empty() ? prgRom.size()
                                                   : off % prgRom.size();
}
size_t Cartridge::ramOffset(uint16_t a, bool write) const noexcept {
  auto off = board_ ? board_->ram(*this, a, write) : Mapper::unmapped;
  return off == Mapper::unmapped || prgRam.empty() ? prgRam.size()
                                                   : off % prgRam.size();
}
uint8_t Cartridge::cpuRead(uint16_t a, uint8_t bus) const noexcept {
  if (board_)
    if (auto value = board_->peek(*this, a))
      return *value;
  if (auto off = prgOffset(a); off < prgRom.size())
    return prgRom[off];
  if (auto off = ramOffset(a, false); off < prgRam.size())
    return prgRam[off];
  return a < 0x6000 ? bus : 255;
}
uint8_t Cartridge::cpuBusRead(uint16_t a, uint8_t bus) noexcept {
  auto v = cpuRead(a, bus);
  if (board_)
    board_->read(*this, a, v);
  return v;
}
bool Cartridge::cpuWrite(uint16_t a, uint8_t v, uint64_t cycle) noexcept {
  if (!board_)
    return false;
  bool dirty = nvramSize && board_->storagePort(*this, a);
  if (!board_->write(*this, a, v, cycle)) {
    if (auto off = ramOffset(a, true); off < prgRam.size()) {
      dirty |= off < nvramSize && prgRam[off] != v;
      prgRam[off] = v;
    }
  }
  return dirty;
}
size_t Cartridge::nametableOffset(uint16_t a) const noexcept {
  if (fourScreen)
    return a & 4095;
  unsigned table = board_ ? board_->nt(*this, a) : 0;
  return (table & 3) * 1024 + (a & 1023);
}
size_t Cartridge::chrOffset(uint16_t a) const noexcept {
  auto size = mapper == 119    ? chrRom.size() + chrRam.size()
              : chrRom.empty() ? chrRam.size()
                               : chrRom.size();
  if (!size)
    return 0;
  const auto offset = board_ ? board_->chr(*this, a) : a;
  // Namco 163 can disconnect CHR and supply a pattern from CIRAM.
  // Its two physical pages follow CHR in the visual snapshot.
  if (board_ && offset == Mapper::unmapped)
    return ((size + 1023) / 1024 + board_->nt(*this, a)) * 1024 + (a & 1023);
  return offset % size;
}
uint8_t Cartridge::ppuPeek(uint16_t a) const noexcept {
  a &= 0x3fff;
  if (board_)
    if (auto value = board_->ppuPeek(*this, a))
      return *value;
  if (a >= 8192)
    return nametables[nametableOffset(a)];
  auto &data = chrRom.empty() ? chrRam : chrRom;
  return data.empty() ? 0 : data[chrOffset(a) % data.size()];
}
uint8_t Cartridge::ppuRead(uint16_t a) noexcept {
  ppuAddress(a);
  auto v = ppuPeek(a);
  if (board_)
    board_->afterRead(*this, a, v);
  return v;
}
void Cartridge::ppuWrite(uint16_t a, uint8_t v) noexcept {
  ppuAddress(a);
  a &= 0x3fff;
  if (board_ && board_->ppuWrite(*this, a, v))
    return;
  if (a >= 8192)
    nametables[nametableOffset(a)] = v;
  else if (chrRom.empty() && !chrRam.empty())
    chrRam[chrOffset(a)] = v;
}
void Cartridge::ppuTick(uint16_t line, uint16_t dot, uint8_t ctrl,
                        uint8_t mask) noexcept {
  if (board_)
    board_->ppuTick(*this, line, dot, ctrl, mask);
}
void Cartridge::ppuAddress(uint16_t a) noexcept {
  if (board_)
    board_->address(*this, a);
}
void Cartridge::cpuTick() noexcept {
  if (board_)
    board_->cpuTick(*this);
}
int16_t Cartridge::expansionSample() const noexcept {
  return board_ ? board_->sample(*this) : 0;
}
bool Cartridge::validState(const CartridgeState &c) const noexcept {
  // Preserve the original five boards' stricter checkpoint invariants.
  if (mapper <= 4) {
    if ((mapper != 4 || fourScreen || submapper == 2) &&
        c.vertical != headerVertical)
      return false;
    if (mapper != 1 && (c.shift != 16 || c.control != 12 || c.chr0 || c.chr1 ||
                        c.serialWritten || c.lastSerialCycle ||
                        ((mapper == 0 || mapper == 4) && c.bank)))
      return false;
    if (mapper != 4 &&
        ((mapper != 1 && c.ramControl != 128) || c.select ||
         c.banks != std::array<uint8_t, 8>{} || c.irqLatch || c.irqCounter ||
         c.irqReload || c.irqEnabled || c.irqPending || c.a12 || c.lowClocks ||
         c.dotPhase || c.irqPollDelay))
      return false;
  }
  return board_ && c.prgRam.size() == prgRam.size() &&
         c.chrRam.size() == chrRam.size() && c.vertical <= 1 &&
         c.irqPending <= 1 && board_->valid(*this, c);
}
void Cartridge::restore(const CartridgeState &c) {
  if (!validState(c))
    throw std::invalid_argument("Invalid NES cartridge state");
  static_cast<CartridgeState &>(*this) = c;
}
} // namespace NES
