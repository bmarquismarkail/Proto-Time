#include "Ir.hpp"

#include <array>
#include <chrono>
#include <stdexcept>

namespace NES {
namespace {

using namespace BMMQ::IR;
using Clock = std::chrono::steady_clock;
constexpr uint32_t A = 0, X = 1, Y = 2, S = 3;
constexpr uint32_t updateNZ = 0;
constexpr uint64_t helperAbi = 1;
constexpr uint64_t stateMask = 7; // JAM, pending interrupt, deferred IRQ mask

bool supported(uint8_t opcode)
{
    switch (opcode) {
    case 0xea: case 0xa9: case 0xa2: case 0xa0: // NOP and immediate loads
    case 0xaa: case 0xa8: case 0x8a: case 0x98: case 0xba: case 0x9a: // transfers
    case 0xe8: case 0xc8: case 0xca: case 0x88: // increment/decrement
    case 0x09: case 0x29: case 0x49: // ORA, AND, EOR
        return true;
    default: return false;
    }
}

BlockPtr lowerOne(const LoweringRequest& request)
{
    if (request.instructions.size() != 1 || request.executionState != 0) return {};
    const auto& source = request.instructions.front();
    const uint8_t code = source.bytes[0];
    if (!supported(code) || source.length != decode(code).bytes ||
        source.address > 0xffffu - source.length) return {};

    BlockBuilder builder(source.address, request.mappingGeneration);
    builder.addGuard({.kind = GuardKind::MappingGeneration, .expected = request.mappingGeneration});
    builder.addGuard({.kind = GuardKind::HelperAbi, .expected = helperAbi});
    builder.addGuard({.kind = GuardKind::ExecutionState, .expected = 0, .mask = stateMask});
    builder.addGuard({.kind = GuardKind::CodeBytes, .subject = source.address,
                      .bytes = {source.bytes.begin(), source.bytes.begin() + source.length}});
    builder.beginInstruction(source.address, source.length, 2);
    constexpr auto byte = ValueType::I8;
    auto reg = [](uint32_t id) { return Operand::guestRegister(id, ValueType::I8); };
    auto read = [&](uint32_t id) {
        return Operand::value(builder.emitValue(Opcode::ReadRegister, byte, {reg(id)}), byte);
    };
    auto write = [&](uint32_t id, Operand value) {
        builder.emit(Opcode::WriteRegister, {reg(id), value});
        if (id != S) builder.emit(Opcode::CallHelper, {Operand::helper(updateNZ), value});
    };
    auto binary = [&](uint32_t id, Opcode op, uint8_t rhs) {
        const auto result = builder.emitValue(op, byte, {read(id), Operand::immediate(rhs, byte)});
        write(id, Operand::value(result, byte));
    };
    switch (code) {
    case 0xa9: case 0xa2: case 0xa0: {
        const auto value = builder.emitValue(Opcode::Constant, byte,
                                             {Operand::immediate(source.bytes[1], byte)});
        write(code == 0xa9 ? A : code == 0xa2 ? X : Y, Operand::value(value, byte));
        break;
    }
    case 0xaa: write(X, read(A)); break;
    case 0xa8: write(Y, read(A)); break;
    case 0x8a: write(A, read(X)); break;
    case 0x98: write(A, read(Y)); break;
    case 0xba: write(X, read(S)); break;
    case 0x9a: write(S, read(X)); break;
    case 0xe8: binary(X, Opcode::Add, 1); break;
    case 0xc8: binary(Y, Opcode::Add, 1); break;
    case 0xca: binary(X, Opcode::Subtract, 1); break;
    case 0x88: binary(Y, Opcode::Subtract, 1); break;
    case 0x09: binary(A, Opcode::BitOr, source.bytes[1]); break;
    case 0x29: binary(A, Opcode::BitAnd, source.bytes[1]); break;
    case 0x49: binary(A, Opcode::BitXor, source.bytes[1]); break;
    default: break; // NOP
    }
    builder.emit(Opcode::SetProgramCounter,
                 {Operand::immediate(source.address + source.length, ValueType::I16)});
    builder.endInstruction();
    return builder.finish();
}

class Adapter final : public IIrCoreAdapter {
public:
    uint32_t architectureId() const noexcept override { return Ir::kArchitectureId; }
    uint32_t irAbiVersion() const noexcept override { return kIrAbiVersion; }
    BlockPtr lower(const LoweringRequest& request, std::string*) override { return lowerOne(request); }
    ValidationResult validateBlock(const Block& block) const override { return validate(block); }
    ValidationResult validateLoweredBlock(const LoweringRequest& request, const Block& block) const override
    {
        auto guards = validateRequiredGuardProfile(request, block, helperAbi, stateMask, 0xffff);
        if (!guards) return guards;
        const auto& ins = block.instructions.front();
        if (ins.cyclesTaken != 2 || ins.cyclesNotTaken != 2 || ins.controlFlow ||
            ins.interruptSensitive || ins.takenCondition || block.exit != BlockExit::Sequential)
            return detail::invalid("invalid NES IR retirement");
        for (const auto& op : ins.operations) {
            switch (op.opcode) {
            case Opcode::LoadMemory: case Opcode::StoreMemory: case Opcode::Exit:
            case Opcode::Branch: case Opcode::BranchIf:
                return detail::invalid("NES register IR cannot access memory or branch");
            case Opcode::CallHelper:
                if (op.operands.size() != 2 || op.operands[0].payload != updateNZ ||
                    op.operands[1].type != ValueType::I8 || op.resultType != ValueType::Void)
                    return detail::invalid("invalid NES IR helper");
                break;
            default: break;
            }
            for (const auto& operand : op.operands)
                if (operand.kind == OperandKind::GuestRegister &&
                    (operand.type != ValueType::I8 || operand.payload > S))
                    return detail::invalid("invalid NES IR register");
        }
        return {};
    }
    std::optional<std::string> validateExecutionState(const Block&) const override
    {
        // Ir::step checks interrupt/JAM state against the live CPU on every entry.
        return {};
    }
};

// Stage changes until retirement. A rejected guard performs no bus accesses.
struct Host final : InterpreterHost {
    explicit Host(const Cpu& input) : next(input) {}
    Cpu next;
    bool pcSet = false;

    uint8_t& reg(uint32_t id, ValueType type)
    {
        if (type != ValueType::I8) throw std::invalid_argument("invalid NES register width");
        switch (id) {
        case A: return next.a;
        case X: return next.x;
        case Y: return next.y;
        case S: return next.s;
        default: throw std::invalid_argument("invalid NES register");
        }
    }
    uint64_t readRegister(uint32_t id, ValueType type) override { return reg(id, type); }
    void writeRegister(uint32_t id, ValueType type, uint64_t value) override { reg(id, type) = value; }
    uint64_t loadMemory(uint64_t, ValueType, MemoryClass) override
    {
        throw std::logic_error("NES register IR cannot read memory");
    }
    void storeMemory(uint64_t, ValueType, MemoryClass, uint64_t) override
    {
        throw std::logic_error("NES register IR cannot write memory");
    }
    uint64_t callHelper(uint32_t id, ValueType type, std::span<const uint64_t> args) override
    {
        if (id != updateNZ || type != ValueType::Void || args.size() != 1 || args[0] > 255)
            throw std::invalid_argument("invalid NES IR helper");
        next.p = (next.p & ~0x82) | (args[0] & 0x80) | (args[0] == 0 ? 2 : 0);
        return 0;
    }
    void setProgramCounter(uint64_t address) override
    {
        if (address > 0xffff || pcSet) throw std::invalid_argument("invalid NES IR PC update");
        next.pc = address;
        pcSet = true;
    }
};

struct Entry {
    BlockPtr block;
    BMMQ::BlockBackendArtifactPtr artifact;
    uint8_t opcode{}, operand{};
};

uint64_t elapsed(Clock::time_point start)
{
    return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count();
}

} // namespace

struct Ir::Impl {
    Adapter validator;
    PortableIrExecutionBackend portable;
    std::unique_ptr<IIrCoreAdapter> externalAdapter;
    std::unique_ptr<IIrExecutionBackend> externalBackend;
    IIrCoreAdapter& adapter;
    IrExecutionService service;
    std::array<Entry, 256> cache{};
    IrStats stats{};

    Impl(std::unique_ptr<IIrCoreAdapter> custom, std::unique_ptr<IIrExecutionBackend> backend)
        : externalAdapter(std::move(custom)), externalBackend(std::move(backend)),
          adapter(externalAdapter ? *externalAdapter : validator),
          service(adapter, externalBackend ? *externalBackend : portable, validator)
    {
        if (adapter.architectureId() != kArchitectureId || adapter.irAbiVersion() != kIrAbiVersion ||
            (externalBackend && !externalBackend->supports(kArchitectureId, kIrAbiVersion)))
            throw std::invalid_argument("incompatible NES IR components");
    }
};

Ir::Ir() : impl_(std::make_unique<Impl>(nullptr, nullptr)) {}
Ir::~Ir() = default;
const IrStats& Ir::stats() const noexcept { return impl_->stats; }
void Ir::setDetailedTimingEnabled(bool enabled) noexcept { impl_->stats.detailedTimingEnabled = enabled; }

void Ir::invalidate() noexcept { impl_->cache = {}; }

void Ir::clear() noexcept
{
    invalidate();
    impl_->stats = {.detailedTimingEnabled = stats().detailedTimingEnabled};
}

void Ir::setComponents(std::unique_ptr<IIrCoreAdapter> adapter,
                       std::unique_ptr<IIrExecutionBackend> backend)
{
    auto replacement = std::make_unique<Impl>(std::move(adapter), std::move(backend));
    replacement->stats.detailedTimingEnabled = stats().detailedTimingEnabled;
    impl_.swap(replacement);
}

unsigned Ir::step(Cpu& cpu, Bus& bus, bool nmi, bool irq, uint8_t opcode,
                  uint8_t operand, uint64_t generation)
{
    auto& metrics = impl_->stats;
    auto fallback = [&]() {
        ++metrics.fallbacks;
        return cpu.step(bus, nmi, irq);
    };
    const uint8_t length = decode(opcode).bytes;
    if (nmi || irq || cpu.jammed || cpu.irqMaskDelay || !supported(opcode) ||
        cpu.pc > 0xffffu - length) return fallback();

    if (length == 1) operand = 0;
    auto& entry = impl_->cache[cpu.pc % impl_->cache.size()];
    if (entry.block && entry.block->guestStart == cpu.pc &&
        entry.block->mappingGeneration == generation && entry.opcode == opcode &&
        entry.operand == operand) {
        ++metrics.hits;
    } else {
        ++metrics.misses;
        const auto start = metrics.detailedTimingEnabled ? Clock::now() : Clock::time_point{};
        const SourceInstruction source{cpu.pc, {opcode, operand}, length};
        const LoweringRequest request{{&source, 1}, generation, 0};
        BlockPtr block;
        std::string error;
        try {
            block = impl_->adapter.lower(request, &error);
        } catch (const std::exception&) {
            return fallback();
        }
        const auto result = impl_->service.prepare(request, block);
        if (metrics.detailedTimingEnabled) metrics.prepareNanoseconds += elapsed(start);
        if (!result.prepared) return fallback();
        entry = {block, result.artifact, opcode, operand};
    }

    Host host(cpu);
    const auto start = metrics.detailedTimingEnabled ? Clock::now() : Clock::time_point{};
    if (!impl_->service.tryExecute(*entry.block, *entry.artifact, 0, host)) return fallback();
    if (!host.pcSet || host.next.pc != cpu.pc + length)
        throw std::runtime_error("NES IR did not retire at the expected PC");
    if (metrics.detailedTimingEnabled) metrics.executeNanoseconds += elapsed(start);
    // Preserve both real reads (including the 1-byte instruction's dummy read).
    const auto fetched = bus.read(cpu.pc++);
    const auto second = bus.read(length == 2 ? cpu.pc++ : cpu.pc);
    if (fetched != opcode || (length == 2 && second != operand))
        throw std::runtime_error("NES IR instruction changed after code guard");
    cpu = host.next;
    ++metrics.executed;
    return 2;
}

} // namespace NES
