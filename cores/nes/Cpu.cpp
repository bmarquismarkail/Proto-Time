#include "Cpu.hpp"
#include "Encoding.hpp"

namespace NES {
using namespace encoding;
namespace {

constexpr uint8_t C = 1, Z = 2, I = 4, D = 8, B = 16, U = 32, V = 64, N = 128;

constexpr bool modifies(Op op)
{
    switch (op) {
    case ASL: case LSR: case ROL: case ROR: case INC: case DEC:
    case SLO: case SRE: case RLA: case RRA: case ISC: case DCP:
        return true;
    default: return false;
    }
}

constexpr bool stores(Op op)
{
    switch (op) {
    case STA: case STX: case STY: case SAX: case TAS: case SHX: case SHY: case AHX:
        return true;
    default: return false;
    }
}

constexpr uint16_t word(uint8_t low, uint8_t high)
{
    return low | (high << 8);
}

} // namespace

void Cpu::reset(Bus& bus)
{
    jammed = false;
    irqMaskDelay = 0;
    bus.read(pc);
    bus.read(pc);
    for (int i = 0; i < 3; ++i) bus.read(0x100 | s--);
    p = (p | I | U) & ~B;
    const auto low = bus.read(0xfffc);
    pc = word(low, bus.read(0xfffd));
}

unsigned Cpu::step(Bus& bus, bool nmi, bool irq)
{
    unsigned cycles = 0;
    auto read = [&](uint16_t addr) { ++cycles; return bus.read(addr); };
    auto write = [&](uint16_t addr, uint8_t value) { ++cycles; bus.write(addr, value); };
    auto fetch = [&]() { return read(pc++); };
    auto push = [&](uint8_t value) { write(0x100 | s--, value); };
    auto pull = [&]() { return read(0x100 | ++s); };
    auto interrupt = [&](uint16_t vector, bool software) {
        push(pc >> 8);
        push(pc);
        push((p & ~B) | U | (software ? B : 0));
        p |= I;
        const auto low = read(vector);
        pc = word(low, read(vector + 1));
    };

    if (jammed) {
        read(0xffff);
        return cycles;
    }
    const bool masked = irqMaskDelay ? irqMaskDelay == 2 : (p & I) != 0;
    irqMaskDelay = 0;
    if (nmi || (irq && !masked)) {
        read(pc);
        read(pc);
        interrupt(nmi ? 0xfffa : 0xfffe, false);
        return cycles;
    }

    auto flag = [&](uint8_t bit, bool set) { p = set ? p | bit : p & ~bit; };
    auto nz = [&](uint8_t value) {
        flag(Z, value == 0);
        flag(N, value & N);
        return value;
    };
    auto compare = [&](uint8_t lhs, uint8_t rhs) {
        flag(C, lhs >= rhs);
        nz(lhs - rhs);
    };
    // The 2A03 stores D but always performs binary addition/subtraction.
    auto adc = [&](uint8_t value) {
        const unsigned sum = a + value + (p & C);
        flag(V, (~(a ^ value) & (a ^ sum) & N) != 0);
        flag(C, sum > 255);
        a = nz(sum);
    };

    const auto opcode = fetch();
    const auto& ins = table[opcode];
    const auto op = ins.op;
    if (op == CLI || op == SEI || op == PLP) irqMaskDelay = (p & I) ? 2 : 1;

    // Stack and control-flow instructions interleave operand and stack reads.
    switch (op) {
    case BRK:
        fetch();
        interrupt(0xfffe, true);
        return cycles;
    case JAM:
        read(pc);
        read(0xffff);
        read(0xfffe);
        read(0xfffe);
        jammed = true;
        return cycles;
    case JSR: {
        const auto low = fetch();
        read(0x100 | s);
        push(pc >> 8);
        push(pc);
        pc = word(low, read(pc));
        return cycles;
    }
    case RTI: case RTS: {
        read(pc);
        read(0x100 | s);
        if (op == RTI) p = (pull() | U) & ~B;
        const auto low = pull();
        pc = word(low, pull());
        if (op == RTS) fetch();
        return cycles;
    }
    case PHP: case PHA:
        read(pc);
        push(op == PHP ? p | B | U : a);
        return cycles;
    case PLP: case PLA:
        read(pc);
        read(0x100 | s);
        if (op == PLP) p = (pull() | U) & ~B;
        else a = nz(pull());
        return cycles;
    default: break;
    }

    uint16_t address = 0;
    bool crossed = false;
    auto index = [&](uint16_t base, uint8_t offset) {
        address = base + offset;
        crossed = ((address ^ base) & 0xff00) != 0;
        // Indexed stores and RMW always perform the uncorrected address read.
        if (crossed || stores(op) || modifies(op))
            read((base & 0xff00) | (address & 255));
    };
    auto indirect = [&](uint16_t pointer) {
        const auto low = read(pointer);
        // Includes the original NMOS JMP ($xxFF) page-wrap bug.
        return word(low, read((pointer & 0xff00) | uint8_t(pointer + 1)));
    };
    switch (ins.mode) {
    case Imp: case Acc:
        read(pc);
        break;
    case Imm: address = pc++; break;
    case Zp: address = fetch(); break;
    case Zpx: case Zpy: {
        const auto base = fetch();
        read(base);
        address = uint8_t(base + (ins.mode == Zpx ? x : y));
        break;
    }
    case Izx: {
        const auto base = fetch();
        read(base);
        address = indirect(uint8_t(base + x));
        break;
    }
    case Izy: index(indirect(fetch()), y); break;
    case Abs: case Abx: case Aby: case Ind: {
        const auto low = fetch();
        const auto base = word(low, fetch());
        if (op == JMP) {
            pc = ins.mode == Ind ? indirect(base) : base;
            return cycles;
        }
        if (ins.mode == Abs) address = base;
        else index(base, ins.mode == Abx ? x : y);
        break;
    }
    case Rel: {
        constexpr uint8_t masks[] = {N, V, C, Z};
        const auto delta = static_cast<int8_t>(fetch());
        if (bool(p & masks[opcode >> 6]) == bool(opcode & 0x20)) {
            read(pc);
            const uint16_t target = pc + delta;
            if ((target ^ pc) & 0xff00) read((pc & 0xff00) | (target & 255));
            pc = target;
        }
        return cycles;
    }
    }

    if (stores(op)) {
        uint8_t value = a & x;
        switch (op) {
        case STA: value = a; break;
        case STX: value = x; break;
        case STY: value = y; break;
        case SAX: break;
        default:
            // Unstable high-byte stores: model the usual no-DMA bus behavior.
            if (op == TAS) s = value;
            if (op == SHY) value = y;
            if (op == SHX) value = x;
            value &= (address >> 8) + !crossed;
            if (crossed) address = word(address, value);
            break;
        }
        write(address, value);
        return cycles;
    }

    if (modifies(op)) {
        const bool acc = ins.mode == Acc;
        uint8_t value = acc ? a : read(address);
        if (!acc) write(address, value);
        const auto carry = p & C;
        switch (op) {
        case ASL: case SLO: case ROL: case RLA:
            flag(C, value & N);
            value = (value << 1) | ((op == ROL || op == RLA) ? carry : 0);
            break;
        case LSR: case SRE: case ROR: case RRA:
            flag(C, value & 1);
            value = (value >> 1) | ((op == ROR || op == RRA) ? carry << 7 : 0);
            break;
        case INC: case ISC: ++value; break;
        default: --value; break;
        }
        if (acc) a = value;
        else write(address, value);
        switch (op) {
        case SLO: a = nz(a | value); break;
        case RLA: a = nz(a & value); break;
        case SRE: a = nz(a ^ value); break;
        case RRA: adc(value); break;
        case ISC: adc(~value); break;
        case DCP: compare(a, value); break;
        default: nz(value); break;
        }
        return cycles;
    }

    const uint8_t value = ins.mode == Imp ? 0 : read(address);
    switch (op) {
    case LDA: a = nz(value); break;
    case LDX: x = nz(value); break;
    case LDY: y = nz(value); break;
    case ORA: a = nz(a | value); break;
    case EOR: a = nz(a ^ value); break;
    case AND: a = nz(a & value); break;
    case ADC: adc(value); break;
    case SBC: adc(~value); break;
    case CMP: compare(a, value); break;
    case CPX: compare(x, value); break;
    case CPY: compare(y, value); break;
    case BIT:
        flag(Z, (a & value) == 0);
        p = (p & ~(N | V)) | (value & (N | V));
        break;
    case TAX: x = nz(a); break;
    case TAY: y = nz(a); break;
    case TYA: a = nz(y); break;
    case TXA: a = nz(x); break;
    case TSX: x = nz(s); break;
    case TXS: s = x; break;
    case INX: x = nz(x + 1); break;
    case INY: y = nz(y + 1); break;
    case DEX: x = nz(x - 1); break;
    case DEY: y = nz(y - 1); break;
    case CLI: case SEI: flag(I, op == SEI); break;
    case CLC: case SEC: flag(C, op == SEC); break;
    case CLD: case SED: flag(D, op == SED); break;
    case CLV: flag(V, false); break;
    case LAS: a = x = s = nz(value & s); break;
    // Immediate LAX ($AB, ATX) is analog-dependent. Use the $FF mask
    // observed by Blargg's NES instr_test-v5, not the generic NMOS $EE
    // convention in SingleStepTests. XAA has a separate unstable mask.
    case LAX: a = x = nz(value); break;
    case XAA: a = nz((a | 0xee) & x & value); break;
    case ANC:
        a = nz(a & value);
        flag(C, a & N);
        break;
    case ALR:
        flag(C, a & value & C);
        a = nz((a & value) >> 1);
        break;
    case ARR:
        a = nz(((a & value) >> 1) | ((p & C) << 7));
        flag(C, a & 0x40);
        flag(V, (a ^ (a << 1)) & 0x40);
        break;
    case AXS:
        flag(C, (a & x) >= value);
        x = nz((a & x) - value);
        break;
    default: break; // NOPs still perform all operand and data reads.
    }
    return cycles;
}

} // namespace NES
