#pragma once

#include <string_view>

namespace NES::encoding {

enum Mode { Imp, Acc, Imm, Zp, Zpx, Zpy, Abs, Abx, Aby, Izx, Izy, Rel, Ind };
enum Op {
    BRK, ORA, JAM, SLO, NOP, ASL, PHP, ANC, BPL, CLC, JSR, AND, RLA, BIT, ROL, PLP, BMI,
    SEC, RTI, EOR, SRE, LSR, PHA, ALR, JMP, BVC, CLI, RTS, ADC, RRA, ROR, PLA, ARR, BVS,
    SEI, STA, SAX, STY, STX, DEY, TXA, XAA, BCC, AHX, TYA, TXS, TAS, SHY, SHX, LDY, LDA,
    LDX, LAX, TAY, TAX, BCS, CLV, TSX, LAS, CPY, CMP, DCP, DEC, INY, DEX, AXS, BNE, CLD,
    CPX, SBC, ISC, INC, INX, BEQ, SED
};

struct Encoding {
    Op op;
    Mode mode;
    std::string_view name;
};

#define ENC(op, mode) {op, mode, #op}
inline constexpr Encoding table[] = {
    /* 00 */ ENC(BRK, Imp), ENC(ORA, Izx), ENC(JAM, Imp), ENC(SLO, Izx), ENC(NOP, Zp), ENC(ORA, Zp), ENC(ASL, Zp), ENC(SLO, Zp),
    /* 08 */ ENC(PHP, Imp), ENC(ORA, Imm), ENC(ASL, Acc), ENC(ANC, Imm), ENC(NOP, Abs), ENC(ORA, Abs), ENC(ASL, Abs), ENC(SLO, Abs),
    /* 10 */ ENC(BPL, Rel), ENC(ORA, Izy), ENC(JAM, Imp), ENC(SLO, Izy), ENC(NOP, Zpx), ENC(ORA, Zpx), ENC(ASL, Zpx), ENC(SLO, Zpx),
    /* 18 */ ENC(CLC, Imp), ENC(ORA, Aby), ENC(NOP, Imp), ENC(SLO, Aby), ENC(NOP, Abx), ENC(ORA, Abx), ENC(ASL, Abx), ENC(SLO, Abx),
    /* 20 */ ENC(JSR, Abs), ENC(AND, Izx), ENC(JAM, Imp), ENC(RLA, Izx), ENC(BIT, Zp), ENC(AND, Zp), ENC(ROL, Zp), ENC(RLA, Zp),
    /* 28 */ ENC(PLP, Imp), ENC(AND, Imm), ENC(ROL, Acc), ENC(ANC, Imm), ENC(BIT, Abs), ENC(AND, Abs), ENC(ROL, Abs), ENC(RLA, Abs),
    /* 30 */ ENC(BMI, Rel), ENC(AND, Izy), ENC(JAM, Imp), ENC(RLA, Izy), ENC(NOP, Zpx), ENC(AND, Zpx), ENC(ROL, Zpx), ENC(RLA, Zpx),
    /* 38 */ ENC(SEC, Imp), ENC(AND, Aby), ENC(NOP, Imp), ENC(RLA, Aby), ENC(NOP, Abx), ENC(AND, Abx), ENC(ROL, Abx), ENC(RLA, Abx),
    /* 40 */ ENC(RTI, Imp), ENC(EOR, Izx), ENC(JAM, Imp), ENC(SRE, Izx), ENC(NOP, Zp), ENC(EOR, Zp), ENC(LSR, Zp), ENC(SRE, Zp),
    /* 48 */ ENC(PHA, Imp), ENC(EOR, Imm), ENC(LSR, Acc), ENC(ALR, Imm), ENC(JMP, Abs), ENC(EOR, Abs), ENC(LSR, Abs), ENC(SRE, Abs),
    /* 50 */ ENC(BVC, Rel), ENC(EOR, Izy), ENC(JAM, Imp), ENC(SRE, Izy), ENC(NOP, Zpx), ENC(EOR, Zpx), ENC(LSR, Zpx), ENC(SRE, Zpx),
    /* 58 */ ENC(CLI, Imp), ENC(EOR, Aby), ENC(NOP, Imp), ENC(SRE, Aby), ENC(NOP, Abx), ENC(EOR, Abx), ENC(LSR, Abx), ENC(SRE, Abx),
    /* 60 */ ENC(RTS, Imp), ENC(ADC, Izx), ENC(JAM, Imp), ENC(RRA, Izx), ENC(NOP, Zp), ENC(ADC, Zp), ENC(ROR, Zp), ENC(RRA, Zp),
    /* 68 */ ENC(PLA, Imp), ENC(ADC, Imm), ENC(ROR, Acc), ENC(ARR, Imm), ENC(JMP, Ind), ENC(ADC, Abs), ENC(ROR, Abs), ENC(RRA, Abs),
    /* 70 */ ENC(BVS, Rel), ENC(ADC, Izy), ENC(JAM, Imp), ENC(RRA, Izy), ENC(NOP, Zpx), ENC(ADC, Zpx), ENC(ROR, Zpx), ENC(RRA, Zpx),
    /* 78 */ ENC(SEI, Imp), ENC(ADC, Aby), ENC(NOP, Imp), ENC(RRA, Aby), ENC(NOP, Abx), ENC(ADC, Abx), ENC(ROR, Abx), ENC(RRA, Abx),
    /* 80 */ ENC(NOP, Imm), ENC(STA, Izx), ENC(NOP, Imm), ENC(SAX, Izx), ENC(STY, Zp), ENC(STA, Zp), ENC(STX, Zp), ENC(SAX, Zp),
    /* 88 */ ENC(DEY, Imp), ENC(NOP, Imm), ENC(TXA, Imp), ENC(XAA, Imm), ENC(STY, Abs), ENC(STA, Abs), ENC(STX, Abs), ENC(SAX, Abs),
    /* 90 */ ENC(BCC, Rel), ENC(STA, Izy), ENC(JAM, Imp), ENC(AHX, Izy), ENC(STY, Zpx), ENC(STA, Zpx), ENC(STX, Zpy), ENC(SAX, Zpy),
    /* 98 */ ENC(TYA, Imp), ENC(STA, Aby), ENC(TXS, Imp), ENC(TAS, Aby), ENC(SHY, Abx), ENC(STA, Abx), ENC(SHX, Aby), ENC(AHX, Aby),
    /* A0 */ ENC(LDY, Imm), ENC(LDA, Izx), ENC(LDX, Imm), ENC(LAX, Izx), ENC(LDY, Zp), ENC(LDA, Zp), ENC(LDX, Zp), ENC(LAX, Zp),
    /* A8 */ ENC(TAY, Imp), ENC(LDA, Imm), ENC(TAX, Imp), ENC(LAX, Imm), ENC(LDY, Abs), ENC(LDA, Abs), ENC(LDX, Abs), ENC(LAX, Abs),
    /* B0 */ ENC(BCS, Rel), ENC(LDA, Izy), ENC(JAM, Imp), ENC(LAX, Izy), ENC(LDY, Zpx), ENC(LDA, Zpx), ENC(LDX, Zpy), ENC(LAX, Zpy),
    /* B8 */ ENC(CLV, Imp), ENC(LDA, Aby), ENC(TSX, Imp), ENC(LAS, Aby), ENC(LDY, Abx), ENC(LDA, Abx), ENC(LDX, Aby), ENC(LAX, Aby),
    /* C0 */ ENC(CPY, Imm), ENC(CMP, Izx), ENC(NOP, Imm), ENC(DCP, Izx), ENC(CPY, Zp), ENC(CMP, Zp), ENC(DEC, Zp), ENC(DCP, Zp),
    /* C8 */ ENC(INY, Imp), ENC(CMP, Imm), ENC(DEX, Imp), ENC(AXS, Imm), ENC(CPY, Abs), ENC(CMP, Abs), ENC(DEC, Abs), ENC(DCP, Abs),
    /* D0 */ ENC(BNE, Rel), ENC(CMP, Izy), ENC(JAM, Imp), ENC(DCP, Izy), ENC(NOP, Zpx), ENC(CMP, Zpx), ENC(DEC, Zpx), ENC(DCP, Zpx),
    /* D8 */ ENC(CLD, Imp), ENC(CMP, Aby), ENC(NOP, Imp), ENC(DCP, Aby), ENC(NOP, Abx), ENC(CMP, Abx), ENC(DEC, Abx), ENC(DCP, Abx),
    /* E0 */ ENC(CPX, Imm), ENC(SBC, Izx), ENC(NOP, Imm), ENC(ISC, Izx), ENC(CPX, Zp), ENC(SBC, Zp), ENC(INC, Zp), ENC(ISC, Zp),
    /* E8 */ ENC(INX, Imp), ENC(SBC, Imm), ENC(NOP, Imp), ENC(SBC, Imm), ENC(CPX, Abs), ENC(SBC, Abs), ENC(INC, Abs), ENC(ISC, Abs),
    /* F0 */ ENC(BEQ, Rel), ENC(SBC, Izy), ENC(JAM, Imp), ENC(ISC, Izy), ENC(NOP, Zpx), ENC(SBC, Zpx), ENC(INC, Zpx), ENC(ISC, Zpx),
    /* F8 */ ENC(SED, Imp), ENC(SBC, Aby), ENC(NOP, Imp), ENC(ISC, Aby), ENC(NOP, Abx), ENC(SBC, Abx), ENC(INC, Abx), ENC(ISC, Abx),
};
#undef ENC
static_assert(sizeof(table) / sizeof(table[0]) == 256);

} // namespace NES::encoding
