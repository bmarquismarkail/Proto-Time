#include "Space.hpp"
#include "space/CoreModel.hpp"

namespace NES {

using namespace BMMQ::Space;

void Analysis::Canonical::read(std::span<uint8_t> bytes, uint16_t address)
{
    for (auto& b : bytes)
        b = owner.peek(address++);
}

void Analysis::Canonical::write(std::span<const uint8_t> bytes, uint16_t address)
{
    // The machine has already performed the bus write. Publish the stored
    // byte to the overlay's supplier map before it refreshes its local copy.
    if (!owner.execution_)
        return;
    for (auto b : bytes)
        owner.execution_->canonicalWrite(address++, b);
}

void Analysis::bind(Cpu& cpu, Cartridge& cartridge, std::array<uint8_t, 2048>& ram)
{
    cpu_ = &cpu;
    cartridge_ = &cartridge;
    ram_ = &ram;
    for (auto name : coreModel("nes").pairs)
        if (!canonical_.file.findRegister(name))
            canonical_.file.addRegister(name, false);
}

void Analysis::capture(Capture* c)
{
    if (c != capture_)
        execution(nullptr);
    capture_ = c;
    if (c)
        c->core = "nes";
}

void Analysis::execution(ExecutionController* controller)
{
    if (controller && !capture_)
        throw std::invalid_argument("snapshot execution requires NES capture");
    execution_ = controller;
    overlay_ = nullptr;
}

void Analysis::input(uint8_t mask)
{
    if (capture_) {
        Record r;
        r.kind = Kind::Input;
        r.value = mask;
        capture_->push(r);
    }
}

void Analysis::dmc(uint16_t address, uint8_t sample)
{
    if (!capture_ || capture_->phase == Kind::Inspection)
        return;
    Record r;
    r.kind = Kind::Dma;
    r.address = address;
    r.location = location(address);
    r.value = sample;
    capture_->push(r);
}

uint64_t Analysis::location(uint16_t address, bool write) const
{
    if (address >= 0x4020) {
        const auto offset = cartridge_->prgOffset(address);
        if (offset < cartridge_->prgRom.size())
            return BMMQ::Space::location(1, offset >> 14, offset & 0x3fff);
        const auto ram = cartridge_->ramOffset(address, write);
        if (ram < cartridge_->prgRam.size())
            return BMMQ::Space::location(3, ram >> 13, 0x6000 + (ram & 0x1fff));
    }
    if (address < 0x2000)
        return BMMQ::Space::location(3, 0, address & 0x7ff);
    return BMMQ::Space::location(5, 0, address < 0x4000 ? address & 0x2007 : address);
}

bool Analysis::physicalRamRead(size_t index, uint8_t& value) const noexcept
{
    if (index < 2048)
        value = (*ram_)[index];
    else if (index >= 0x6000 && index - 0x6000 < cartridge_->prgRam.size())
        value = cartridge_->prgRam[index - 0x6000];
    else
        return false;
    return true;
}

uint8_t Analysis::peek(uint16_t address) const
{
    return address < 0x2000 ? (*ram_)[address & 2047] : cartridge_->cpuRead(address);
}

Record Analysis::record(Kind kind) const
{
    Record r;
    r.kind = kind;
    r.registers = {cpu_->pc, cpu_->s, cpu_->a, cpu_->x, cpu_->y, cpu_->p};
    r.location = location(cpu_->pc);
    return r;
}

void Analysis::sync(BMMQ::RegisterFile<uint16_t>& file) const
{
    const auto r = record(Kind::Inspection);
    size_t i = 0;
    for (auto name : coreModel("nes").pairs)
        file.findRegister(name)->reg->value = r.registers[i++];
}

BMMQ::MemoryPool<uint16_t, uint8_t, uint16_t>& Analysis::memory()
{
    sync(canonical_.file);
    return canonical_;
}

void Analysis::begin(bool boundary)
{
    if (!capture_)
        return;
    capture_->bindProducer();
    dma_ = false;
    overlay_ = nullptr;
    fetched_ = 0;
    bytes_ = {};
    pc_ = cpu_->pc;
    length_ = boundary ? 0 : decode(peek(pc_)).bytes;
    sync(canonical_.file);
    if (execution_) {
        execution_->preflight();
        if (!boundary && execution_->enabled()) {
            std::array<uint8_t, 3> code{};
            for (unsigned i = 0; i < length_; ++i) {
                const auto a = uint16_t(pc_ + i);
                if ((location(a) >> 32) == 5)
                    throw ExecutionPaused("NES instruction crosses device backing");
                code[i] = peek(a);
            }
            overlay_ = execution_->begin(std::span(code).first(length_), location(pc_), canonical_, false);
        }
    }
    capture_->push(record(Kind::Begin));
    capture_->phase = boundary ? Kind::Begin : Kind::Read;
}

uint8_t Analysis::read(uint16_t address, uint8_t value)
{
    if (!capture_ || capture_->phase == Kind::Inspection)
        return value;
    Record r;
    r.address = address;
    r.location = location(address);
    r.value = value;
    if (dma_) {
        r.kind = Kind::Dma;
    } else if (fetched_ < length_ && address == uint16_t(pc_ + fetched_)) {
        if (fetched_ == 0)
            length_ = decode(value).bytes;
        bytes_[fetched_++] = value;
        r.kind = Kind::Fetch;
        r.fetchBytes[0] = value;
        r.fetchLength = 1;
    } else if (overlay_ && (r.location >> 32) == 3) {
        overlay_->read(std::span(&value, 1), address);
        return value;
    } else {
        r.kind = Kind::Read;
    }
    capture_->push(r);
    return value;
}

void Analysis::write(uint16_t address, uint8_t value)
{
    if (!capture_ || capture_->phase == Kind::Inspection)
        return;
    Record r;
    r.address = address;
    r.location = location(address, true);
    r.kind = dma_ ? Kind::Dma : (r.location >> 32) == 1 ? Kind::Mapping : Kind::Write;
    r.value = value;
    r.isWrite = true;
    r.accepted = address < 0x6000 || address >= 0x8000 || (r.location >> 32) == 3;
    if (execution_ && (r.location >> 32) == 3) {
        if (overlay_)
            overlay_->write(std::span(&value, 1), address);
        else
            execution_->canonicalWrite(address, value);
    }
    capture_->push(r);
}

void Analysis::end(uint32_t cycles)
{
    if (!capture_)
        return;
    auto r = record(Kind::End);
    r.length = length_;
    r.bytes = bytes_;
    r.cycles = cycles;
    // BRK pushes the PC after its padding byte, but only $00 is the opcode.
    const bool brk = length_ == 1 && bytes_[0] == 0x00;
    r.fallthroughLocation = location(uint16_t(pc_ + (brk ? 2 : length_)));
    if (length_ == 2)
        r.targetLocation = location(uint16_t(pc_ + 2 + int8_t(bytes_[1])));
    else if (length_ == 3)
        r.targetLocation = location(bytes_[1] | (bytes_[2] << 8));
    sync(canonical_.file);
    if (execution_) {
        if (auto* view = dynamic_cast<RegisterExecutionView*>(execution_); overlay_ && view)
            sync(view->executionRegisters());
        execution_->retired(r);
    }
    capture_->push(r);
    capture_->phase = Kind::Inspection;
    overlay_ = nullptr;
}

} // namespace NES
