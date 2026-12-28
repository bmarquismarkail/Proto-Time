# S.P.A.C.E. controller counter

The fixture provides three original, standalone test cartridges and four
directed ledgers. Each pairs NES with Game Boy or Game Gear. Run it from the
repository root with a fresh destination.

```sh
cmake --build build-working --target time-space -j4
python3 tests/smoke_space_port_nes.py build-working/time-space --output build-working/counter-proof
```

Omit `--output` for a temporary run. No external assembler or game data is
required. The generator writes machine code directly. Every array element in
`INIT` and `LOOP` represents one instruction. The NES image uses a 16 KiB
NROM board with CHR RAM. The Game Boy test starts at $0100 after boot and
omits the boot ROM logo. These programs run with interrupts disabled and
produce their result in memory.

| Core | Button 1 sampling | Counter |
|---|---|---|
| NES | $4016 with strobe held high, bit 0 active high | $0020 |
| Game Boy | JOYP button group, bit 0 active low | $C000 |
| Game Gear | Port $DC, bit 4 active low | $C000 |

Each iteration samples the controller once. A held button increments the
counter. Idle, press, hold, release, button 2 and press should yield
`[0,1,2,2,2,3]`. The harness checks each value through the captured physical RAM
history. Baseline and snapshot fingerprints must match after each poll within
each core. The runner also checks full instruction coverage, malformed PRG
metadata rejection, immutable source/target byte ranges, behavioral evidence
hashes, analysis and HTML export.

The output includes `counter-results.json`, source and target images, build
metadata, captures, directed ledgers, verification records and offline HTML
reports. For example, inspect one binding with

```sh
cd build-working/counter-proof
../time-space port check --project nes-to-gg.json --rom counter.nes --target counter.gg
```

A complete ledger here covers the counter contract only. This test has no
graphics or audio obligations. It records only behavioral evidence and leaves
independent-core verification and live acceptance open. The stage 5 gate must
remain false.
