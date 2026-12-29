#include "cores/nes/Ir.hpp"

#include <array>
#include <cassert>
#include <vector>

namespace {

struct Memory final : NES::Bus {
    std::array<uint8_t, 65536> bytes{};
    std::vector<uint16_t> reads;
    uint8_t read(uint16_t address) override
    {
        reads.push_back(address);
        return bytes[address];
    }
    void write(uint16_t, uint8_t) override { assert(false); }
};

struct Backend final : BMMQ::IR::IIrExecutionBackend {
    BMMQ::IR::PortableIrExecutionBackend portable;
    bool decline = false;
    bool fail = false;
    int calls = 0;
    bool supports(uint32_t id, uint32_t abi) const noexcept override
    {
        return id == NES::Ir::kArchitectureId && abi == BMMQ::IR::kIrAbiVersion;
    }
    BMMQ::BlockBackendArtifactPtr compile(const BMMQ::IR::BlockPtr& block, std::string* error) override
    {
        return decline ? nullptr : portable.compile(block, error);
    }
    bool execute(const BMMQ::BlockBackendArtifact& artifact, std::size_t index,
                 BMMQ::IR::InterpreterHost& host, BMMQ::IR::InterpreterResult* out) override
    {
        ++calls;
        return !fail && portable.execute(artifact, index, host, out);
    }
};

struct NopAdapter final : BMMQ::IR::IIrCoreAdapter {
    bool wrongBytes = false;
    uint32_t architectureId() const noexcept override { return NES::Ir::kArchitectureId; }
    uint32_t irAbiVersion() const noexcept override { return BMMQ::IR::kIrAbiVersion; }
    BMMQ::IR::BlockPtr lower(const BMMQ::IR::LoweringRequest& request, std::string*) override
    {
        using namespace BMMQ::IR;
        const auto pc = request.instructions.front().address;
        BlockBuilder builder(pc, request.mappingGeneration);
        builder.addGuard({.kind = GuardKind::MappingGeneration, .expected = request.mappingGeneration});
        builder.addGuard({.kind = GuardKind::HelperAbi, .expected = 1});
        builder.addGuard({.kind = GuardKind::ExecutionState, .mask = 7});
        builder.addGuard({.kind = GuardKind::CodeBytes, .subject = pc,
                          .bytes = {uint8_t(wrongBytes ? 0 : 0xea)}});
        builder.beginInstruction(pc, 1, 2);
        builder.emit(Opcode::SetProgramCounter, {Operand::immediate(pc + 1, ValueType::I16)});
        builder.endInstruction();
        return builder.finish();
    }
    BMMQ::IR::ValidationResult validateBlock(const BMMQ::IR::Block&) const override { return {}; }
    std::optional<std::string> validateExecutionState(const BMMQ::IR::Block&) const override { return {}; }
};

void differential()
{
    NES::Ir ir;
    Memory actual, reference;
    for (uint8_t opcode : {0xea, 0xa9, 0xa2, 0xa0, 0xaa, 0xa8, 0x8a, 0x98, 0xba,
                           0x9a, 0xe8, 0xc8, 0xca, 0x88, 0x09, 0x29, 0x49}) {
        for (uint8_t operand : {0, 1, 127, 128, 255}) {
            NES::Cpu cpu{0x8000, operand, operand, operand, operand, 0xa7};
            auto expected = cpu;
            reference.reads.clear();
            actual.reads.clear();
            reference.bytes[0x8000] = actual.bytes[0x8000] = opcode;
            reference.bytes[0x8001] = actual.bytes[0x8001] = operand;
            const auto cycles = expected.step(reference, false, false);
            assert(ir.step(cpu, actual, false, false, opcode, operand) == cycles);
            assert(cpu.pc == expected.pc && cpu.p == expected.p && cpu.a == expected.a);
            assert(cpu.x == expected.x && cpu.y == expected.y && cpu.s == expected.s);
            assert(actual.reads == reference.reads);
        }
    }
    assert(ir.stats().executed == 85 && ir.stats().fallbacks == 0);
    assert(ir.stats().executeNanoseconds == 0 && ir.stats().prepareNanoseconds == 0);
}

void guardsAndComponents()
{
    NES::Ir ir;
    ir.setDetailedTimingEnabled(true);
    auto backend = std::make_unique<Backend>();
    auto* tracker = backend.get();
    ir.setComponents(nullptr, std::move(backend));
    Memory bus;
    NES::Cpu cpu;
    bus.bytes[0] = 0xa9;
    auto run = [&](uint8_t operand, uint64_t mapping) {
        bus.bytes[1] = operand;
        cpu.pc = 0;
        assert(ir.step(cpu, bus, false, false, bus.bytes[0], operand, mapping) == 2);
        assert(cpu.a == operand && cpu.pc == 2);
    };
    run(1, 0);
    run(1, 0);
    run(2, 0);
    run(2, 1);
    assert(ir.stats().hits == 1 && ir.stats().misses == 3 && tracker->calls == 4);
    assert(ir.stats().detailedTimingEnabled);
    cpu.irqMaskDelay = 2;
    run(2, 1);
    assert(cpu.irqMaskDelay == 0 && ir.stats().fallbacks == 1 && tracker->calls == 4);
    tracker->decline = true;
    run(3, 1);
    assert(ir.stats().fallbacks == 2 && tracker->calls == 4);
    tracker->decline = false;
    tracker->fail = true;
    bus.reads.clear();
    bool failed = false;
    try {
        run(3, 1);
    } catch (const std::runtime_error&) {
        failed = true;
    }
    assert(failed && tracker->calls == 5 && bus.reads.empty() && cpu.pc == 0);
    ir.invalidate();
    assert(ir.stats().executed == 4 && ir.stats().hits == 1);
    tracker->fail = false;
    const auto misses = ir.stats().misses;
    run(3, 1);
    assert(ir.stats().misses == misses + 1 && tracker->calls == 6);
    bus.reads.clear();
    cpu.pc = 0;
    ir.clear();
    assert(ir.stats().executed == 0 && ir.stats().hits == 0);

    // The host validates the copied bytes even if a selected adapter accepts its own block.
    auto adapter = std::make_unique<NopAdapter>();
    auto* selected = adapter.get();
    ir.setComponents(std::move(adapter), nullptr);
    bus.bytes[0] = bus.bytes[1] = 0xea;
    assert(ir.step(cpu, bus, false, false, 0xea, 0xea) == 2);
    assert(ir.stats().executed == 1 && cpu.pc == 1);
    selected->wrongBytes = true;
    assert(ir.step(cpu, bus, false, false, 0xea, 0) == 2);
    assert(ir.stats().fallbacks == 1 && cpu.pc == 2 && bus.reads.size() == 4);
}

} // namespace

int main()
{
    differential();
    guardsAndComponents();
}
