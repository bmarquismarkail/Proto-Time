# NES core

The built-in `nes` machine runs NTSC iNES and NES 2.0 cartridges. Use a local image
that you have permission to run.

```sh
./build-working/timeEmulator --core nes --rom example.nes
./build-working/timeEmulator --core nes --rom example.nes --headless \
  --steps 25000 --unthrottled --cpu-mode ir --diagnostics-report report.json
```

## Cartridge and controls

The CPU boots from the reset vector at `$FFFC`. No external BIOS is needed.
The loader handles 36 mapper IDs, including [board variants](https://www.nesdev.org/wiki/NES_2.0_submappers).
It validates the file layout before replacing the current cartridge.
An unknown mapper, unsupported submapper or incompatible storage layout
raises an error. The [NES 2.0 header](https://www.nesdev.org/wiki/NES_2.0)
supplies a 12-bit mapper number, submapper, ROM lengths (including
exponent/multiplier notation), RAM and nonvolatile memory sizes. A trainer
is loaded into the CPU RAM window at `$7000` when present.

| Mapper IDs | Board families | Relevant behavior |
| --- | --- | --- |
| 0 | NROM | Fixed PRG and CHR |
| 1, 155 | MMC1, MMC1A | Serial writes, SUROM, SOROM, SXROM, fixed PRG and 2ME EEPROM |
| 2, 94, 180 | UxROM | Standard, shifted register and reversed PRG windows |
| 3, 185 | CNROM | CHR switching, chip select and protection reads |
| 4, 118, 119 | MMC3, MMC6, TxSROM, TQROM | A12 IRQs, split RAM protection, hard-wired mirroring, MC-ACC, NEC, T9552, CHR-selected mirroring or mixed CHR ROM/RAM |
| 5 | MMC5 | PRG and CHR modes, ExRAM, fill, split, attributes, scanline IRQ, multiply, pulse and PCM |
| 7, 11, 13, 66 | AxROM, Color Dreams, CPROM, GxROM | Discrete PRG or CHR banking, single-screen and writable CHR windows |
| 9, 10 | MMC2, MMC4 | Pattern fetch latches with distinct trigger addresses |
| 16, 153, 157, 159 | Bandai FCG, LZ93D50, Datach | IRQ, EEPROM or RAM according to board |
| 18 | Jaleco SS88006 | Nibble banking and variable-width IRQ counter |
| 19, 210 | Namco 163, 175, 340 | Nametable paging, N163 IRQ and multiplexed wavetable audio |
| 21, 22, 23, 25 | VRC2 and VRC4 | Pin routing, CHR banking, VRC4 IRQ |
| 24, 26, 85 | VRC6 and VRC7 | Address variants, IRQ, pulse and saw or FM audio |
| 34 | BNROM and NINA-001/002 | Submapper selection, legacy fallback by CHR size |
| 69 | FME-7 and Sunsoft 5B | Mapped ROM or RAM at `$6000`, IRQ and PSG |
| 71, 232 | Camerica and Quattro | Fire Hawk mirroring and Aladdin outer-bank wiring |

Battery cartridges use a sibling `.sav` file. The persistent PRG memory
comes first, followed by any CHR NVRAM. Depending on the board this can
include serial EEPROM or chip RAM. The original five iNES boards keep
their v1 checkpoint layout when both RAM arrays are 8 KiB. Expanded boards
use v2 with RAM sizes determined by the loaded ROM. Machine state includes
mapper registers, IRQ phase, oscillator state and serial transfers.

The standard directional inputs drive the first controller. Button 1 and
Button 2 drive A and B. Meta 1 and Meta 2 drive Select and Start. The guest
strobes `$4016` and reads A, B, Select, Start, Up, Down, Left, Right in order.
Port 2 is unconnected. The machine uses NTSC timing for dual-region files
and rejects PAL-only, Dendy, arcade and miscellaneous-ROM configurations.
The Datach barcode reader is idle and its EEPROM is stored per cartridge.
The 2ME storage model does not emulate the Network System host. EEPROM
writes complete immediately. External Jaleco speech samples are unavailable.
Legacy headers can require heuristics for missing wiring information, including
CNROM protection and VRC pin selection. Open bus, bus conflicts and analog
sound levels can differ from a physical board.

## Execution and inspection

`NesMachine` owns the 2A03 CPU, its bus, cartridge, 2C02 PPU and APU.
Each CPU bus cycle advances the audio unit once and the PPU three dots,
including cycles stolen by DMA. The PPU fetches CHR through the mapper,
routes nametables through mirroring and clocks the MMC3 IRQ counter from
filtered A12 edges. The renderer produces 256 × 240 frames. Two pulses,
triangle, noise and DMC feed the 48 kHz mono mix and separate voice stems.
The mapper clocks expansion audio on the emulation thread and contributes
to the mono mix. The five base-APU stems and MIDI voices stay separate.
VRC7 FM envelopes and rates are approximate, and register busy timing is
not modeled.

The [mapper interface](../cores/nes/mappers/Mapper.hpp) separates CPU
inspection from reads with side effects. PPU address notifications precede
the data transfer, and MMC2/MMC4 latch updates follow the read. The mapper
classes share no mutable state between machines. Each cartridge owns the
memory, registers and counters its mapper uses.

Use `baseline` for debugging and S.P.A.C.E. capture. The `ir` and `block`
policies use guarded, cached lowering for a subset of instructions and
fall back to CPU bus execution. Diagnostics expose `nes_ir` and a terminal
`deterministic_state` fingerprint. The frozen Game Boy native-code
experiment is separate from these policies. Native mod hooks are available
on all three cores through the [mod loader](../machine/modding/README.md).

| Framework area | NES integration and checks |
| --- | --- |
| Machine lifecycle | Registry, dynamic providers, state restore, ROM binding, host regions and native checkpoints |
| Audio and video | PCM, voice events, MIDI, video packets, visual packs, provenance, browser inspection and scheduling tests |
| Input | Shared digital snapshots, Linux controller adapter and lockstep netplay |
| Debugging and automation | PC, S, A, X, Y and P, RAM edits, DAP, file scripts, Python, Lua and JavaScript |
| [S.P.A.C.E.](../space/README.md) | Capture, sparse snapshots, replay, exploration, analysis and counter port fixtures in both directions with each other core |

## Reproducing checks

```sh
cmake -S . -B build-working -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build-working -j4
ctest --test-dir build-working --output-on-failure
python3 tools/check_feature_completion.py --summary
```

The `smoke-framework-parity` test runs all three machines through baseline,
cached block and portable IR execution. It compares state fingerprints
within each machine across modes and after replay from a checkpoint.
The regular NES tests build synthetic cartridges. Run them with
`ctest --test-dir build-working -R '^smoke-nes-' --output-on-failure`.
The variants test stresses CPU and PPU accesses across board configurations.
The mapper machine test executes a guest IRQ handler and checks audio,
checkpoint replay and battery reload through the public machine API. For independent
checks, supply local copies from [nes-test-roms](https://github.com/christopherpow/nes-test-roms).
The optional probe checks 8,991 register and cycle entries for nestest.
With no trace argument it reads Blargg's test status from cartridge RAM.

```sh
for mode in baseline ir block; do
  ./build-working/time-probe-nes "$mode" nestest.nes nestest.log
done
for test in official_only all_instrs instr_timing apu_test ppu_vbl_nmi; do
  ./build-working/time-probe-nes baseline "$test.nes"
done
# MMC3B/C behavior, using mmc3_test_2/rom_singles
for test in 1-clocking 2-details 3-A12_clocking 4-scanline_timing 5-MMC3; do
  ./build-working/time-probe-nes baseline "$test.nes"
done
```

The CPU uses a deterministic model for [unstable instructions](https://www.nesdev.org/wiki/Programming_with_unofficial_opcodes).
Opcode `$AB` follows the Blargg suite. In a sample of 40,679
[SingleStepTests](https://github.com/SingleStepTests/65x02) vectors,
95 differed on that opcode. Mid-interrupt NMI hijacking and exact DMA
collisions remain areas for hardware comparison. See also the NESdev
[frame timing](https://www.nesdev.org/wiki/PPU_frame_timing) and
[APU register](https://www.nesdev.org/wiki/APU_registers) references.

The three-core acceptance matrix in `.internal/docs/time-feature-completion.json`
tracks automated and live evidence separately for each host. Local tests
alone cannot certify physical presentation, controller latency, audible
output or execution on a second architecture.
