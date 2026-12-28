# S.P.A.C.E. on Game Boy, Game Gear and NES

S.P.A.C.E. captures Game Boy, Game Gear or NES baseline execution into a ROM-bound analysis project.
It provides a control-flow graph, current sparse block snapshots, observed
register/memory dependencies, writer provenance, and paired exploration
checkpoints. Exploration defaults to baseline execution; stage 3 adds an explicit
snapshot execution mode with canonical write-through.

Deterministic hardware-role analysis, frozen queries, source/symbol imports,
evidence-linked purpose claims and bounded checkpoint exploration support all
three cores. Game Boy and Game Gear have fixture-specific standalone port proofs
in both directions. The [NES controller counter](../tests/fixtures/space/port-nes/README.md)
checks four additional directions with a smaller behavioral contract.

## Build and try the original fixture

From the repository root:

```sh
cmake -S . -B build-working
cmake --build build-working -j4
python3 tests/fixtures/space/create_rom.py build-working/space-fixture.gb
build-working/time-space explore --rom build-working/space-fixture.gb --project build-working/space-project.json
```

The CLI reads one JSON command per line and returns one JSON result per command.
It is paused between commands. Example session:

```json
{"op":"run","count":24}
{"op":"input","mask":1}
{"op":"checkpoint","path":"build-working/space-checkpoint"}
{"op":"run","count":8}
{"op":"restore","path":"build-working/space-checkpoint"}
{"op":"export","html":"build-working/space-graph.html"}
{"op":"quit"}
```

The same commands are checked in as `tests/fixtures/space/example.jsonl`:

```sh
build-working/time-space explore --rom build-working/space-fixture.gb --project build-working/space-project.json --commands tests/fixtures/space/example.jsonl
```

Use a fresh checkpoint destination for each run.

Open the exported HTML in your browser. It is self-contained and makes no network
requests. Select nodes to inspect instructions, snapshots, dependencies and
hardware facts. Pan/zoom, drag blocks, search, and follow neighbor buttons. The
capture remains fixed until you select a new JSON file with **Load capture**.
Selections and surviving node positions are retained. Unknown destinations and
capture gaps stay visible.

Add an annotation as an inference, confirmation, or correction, then use **Save
annotations** to download the edited project. Merge it with:

```sh
build-working/time-space merge --project build-working/space-project.json --input /path/to/space-annotated.json
```

This changes the analysis project, not execution state. Conversion and verification
are separate reserved fields, both displayed as **not assessed**.

## Commands

`time-space explore --rom ROM --project PROJECT [--commands FILE.jsonl] [--execution baseline|snapshot]`

| Command | Behavior |
| --- | --- |
| `step` / `run`, optional `count` | Advance 1–1,000,000 machine steps (default 1); boundary/stall steps can retire no opcode. |
| `input`, `mask` | Hold logical buttons until changed; bits: right 1, left 2, up 4, down 8, A 16, B 32, select 64, start 128. |
| `checkpoint`, `path` | Create a new paired bundle; existing destinations are rejected. |
| `restore`, `path` | Validate and restore a paired bundle; retain discoveries and create a new history branch. |
| `export`, optional `path` and `html` | Save JSON, optionally a self-contained viewer; default JSON destination is `--project`. |
| `execution`, `mode` | Select `baseline` or `snapshot` at the paused boundary; entering snapshot mode starts a fresh epoch. |
| `status` | Return revision, block count, gaps, history, machine fingerprint and execution counters. |
| `quit` | Save project and exit. EOF also saves the project. |

Errors are JSON results. Batch input stops on its first failed command and exits
nonzero; interactive input allows corrections. All step counts are bounded.

Other subcommands:

```sh
build-working/time-space export --project PROJECT.json --html GRAPH.html
build-working/time-space merge --project PROJECT.json --input OTHER.json
```

Capture ordinary manual play with:

```sh
build-working/timeEmulator --core gameboy --rom GAME.gb --space-project GAME.space.json
```

The project saves on orderly shutdown. The frontend's save-state request creates
`GAME.space.json.checkpoint-STEPS` while capture is active. Capture rejects
accelerated modes, mods, and executor plugins. Use paired checkpoint restore,
not raw machine restore, during a capture session. Detach capture before replacing
the ROM or boot ROM.

## Evidence, state and limits

Projects use schema 1 UTF-8 JSON with exact ROM SHA-256. Counters are decimal
strings to preserve 64-bit precision in browser tools. Existing block-script,
`SNAP`, machine-state formats and plugin ABIs are unchanged.

Instruction identity includes mapped backing location and bytes. Different ROM
banks and changed RAM code remain separate. Static edges can remain unresolved;
observed edges retain exact target instruction identities. Code discovery is
execution-driven in this milestone, not a whole-ROM static reachability proof.

Each captured CFG block has one current `MemorySnapshot`, materialized from the
active history's sparse observations and registers. Graph splits remap those
views from instruction evidence. Dependencies retain compact historical values
and writer sequences. Read captures do not become writes. The history retains
supplier values even if the originating block runs again.

Loading a project for inspection shows its captured views. Starting a new
exploration session retains its discoveries but starts new active history;
execution resumes only through explicit checkpoint restore. Restored snapshots
come from the checkpoint; abandoned-branch observations remain analysis evidence.

The emulation lane pushes fixed records into an 8,192-record SPSC queue. A worker
constructs the analysis state; inspection on other lanes does not enter that
queue. Callbacks do not allocate, perform file I/O, or wait for the worker.
CPU access, fetch, device changes, DMA, mappings and boundary effects have separate
record kinds. Analysis snapshots are shadow state; device reads still use the actual bus.
Execution snapshots are separate and owned by the emulation lane.

Analysis has a conservative 64 MiB allocation budget and imports are limited to
128 MiB and nesting depth 64. Exhaustion or trace overflow stops capture and adds
an explicit gap while baseline emulation continues. Snapshot exploration pauses at
the next completed instruction boundary. An incomplete instruction is not
published as complete evidence. Checkpoints of a gapped capture still carry those
limitations; they cannot recover observations that were never recorded.

No completeness claim follows from a gap-free capture: unvisited paths, unknown
mappings, code revisions and unresolved transfers remain visible. Hardware labels
are address-space observations, not claims about a routine's gameplay purpose.

## Snapshot execution through the CLI

Use the original fixture without downloading a ROM:

```sh
build-working/time-space explore --rom build-working/space-fixture.gb --project build-working/space-execution.json --execution snapshot --commands tests/fixtures/space/execution-example.jsonl
```

Use a fresh `build-working/space-execution-checkpoint` destination. The example
captures 24 steps, holds right, checkpoints, replays eight steps, exports the
viewer, and explicitly returns to baseline. At an interactive paused boundary:

```json
{"op":"execution","mode":"snapshot"}
{"op":"run","count":24}
{"op":"status"}
{"op":"execution","mode":"baseline"}
```

WRAM, echo aliases and HRAM data reads use the active block's sparse
`MemorySnapshot`. Unseen operands initialize from canonical RAM; later reads
refresh the local bytes from compact latest-writer values without becoming
writers. AF/BC/DE/HL aliases and SP/PC execute through the snapshot register file.
Writes reach canonical RAM once, and registers publish before bus/device effects
and hardware retirement. Device reads, instruction fetch, interrupt entry, DMA,
stalls and timer/APU/PPU advancement stay on the authoritative machine path.
Mixed-region spans preserve the baseline bus/interceptor contract.

Execution blocks use backing/bank, entry and actual instruction bytes within the
session's exact ROM identity. Interior entries split instruction ownership;
rewritten RAM code creates distinct identities. Runtime suppliers survive local
view replacement. Fetch from ROM, boot ROM, WRAM/echo or HRAM is supported; other
code backing and unsupported opcodes pause before fetch effects. Snapshot mode
requires the captured built-in baseline interpreter. Native mods and accelerated
execution remain rejected. Frontend manual play stays baseline.

`status.execution` reports `requestedMode`, `activeMode`, `pauseReason`, `epoch`,
`snapshotInstructions`, `baselineInstructions`, `authoritativeBoundarySteps`,
`snapshotReads`, `busReads` and `executionBytes`. Counters are decimal strings.
Read counts refer to CPU memory data reads, excluding instruction fetch and
register lanes. Instruction and boundary counters accumulate over mode switches;
entering snapshot mode clears execution suppliers and starts a new epoch.

A run that pauses returns its completed step count, `paused: true` and execution
status. Unsupported contracts and storage exhaustion pause before the affected
instruction; evidence loss pauses after completed effects. No automatic fallback
occurs. Use an explicit baseline command to continue. Capture that has stopped
cannot be restarted in the same session; a fresh session is required for fresh
complete evidence.

Runtime storage shares the 64 MiB analysis budget. Conservative reservations are
3 MiB for supplier state and 512 KiB per execution block (including capacity for
8,320 sparse bytes/pools and 2,048 instructions). A possible new block is reserved
before every step, even if that step ultimately reuses a block. Budget or block
instruction limits therefore can pause conservatively. This milestone makes no
acceleration claim.

Execution read evidence is optional in schema-1 projects. The inspector shows
snapshot, initialization or bus source and epoch/block/write-sequence stamps.
These execution block stamps are separate from CFG block IDs. Older captures
remain loadable; importing projects merges evidence and never activates runtime
snapshots.

Paired checkpoint manifest version 2 includes checksummed `execution.json` with
mode, epoch, local views, supplier values and counters. Save validates the complete
pair before directory publication; restore stages and validates all metadata
before changing the current session. Restore replaces execution history, starts a
new epoch and retains prior discoveries. The requested mode must match the saved
mode. Legacy version-1 bundles restore in baseline only; select baseline before
loading one. Existing `SNAP` and external plugin interfaces are unchanged.

## Validation

`smoke-space` checks state parity, register operands, bank/code identity, CFG
splitting, DMA provenance, persistence/merge, restored writers and retained
analysis, corruption rejection, queue handoff and limits. `smoke-space-cli`
exercises input/checkpoint replay, HTML export, manual capture and mode rejection.
`smoke-space-execution` compares independent baseline and snapshot machines after
every tested instruction/boundary, including ordered effects, 252 supported base
opcodes and all 256 CB operations. It also checks sparse supplier history,
revisions, pauses and paired execution checkpoints. `smoke-snapshot` covers
sparse writes in descending/overlapping address order and uncaptured read gaps.
Use the full repository CTest suite and TSAN for changes to capture handoff.

Visual/browser acceptance is recorded separately in the internal validation
report. Automated HTML generation or syntax checking is not a visual acceptance
claim.

## Stage 4: analyze and query a frozen capture

Generate the separate original DMG fixture variant. It waits for a fresh HBlank
before each tile-data write and exercises audio setup, polling, shared tails,
finite recursion, conditional calls and an interrupt handler:

```sh
python3 tests/fixtures/space/create_analysis_rom.py build-working/space-analysis-fixture.gb
build-working/time-space explore --rom build-working/space-analysis-fixture.gb --project build-working/space-analysis.json --commands tests/fixtures/space/analysis-example.jsonl
```

The original stages 1–3 fixture remains unchanged. Both baseline and snapshot
execution modes support the stage-4 commands. Offline analysis needs no emulator:

```sh
build-working/time-space analyze --project build-working/space-analysis.json --output build-working/space-analyzed.json
build-working/time-space query --project build-working/space-analyzed.json --commands tests/fixtures/space/query-example.jsonl
build-working/time-space export --project build-working/space-analyzed.json --html build-working/space-analyzed.html
```

Exploration commands:

```json
{"op":"analyze","path":"build-working/space-analyzed.json"}
{"op":"query","type":"routines","limit":10}
{"op":"query","type":"hardware","category":"audio.channel"}
{"op":"run_until","event":{"category":"audio.channel","access":"write"},"count":10000}
```

`analyze` explicitly replaces the session's pinned capture and reports its identity
and counts. The analysis runs on a background lane while exploration remains
paused. Queries keep that identity until another `analyze`, even if the machine
runs or restores checkpoints meanwhile. `export` with `analyzed: true` saves the
pinned project, optionally with HTML; ordinary export saves the current capture.

Query types: `summary`, `routines` (optional `id`), `blocks`, `loops`, `findings`
(optional `role`), `hardware` (optional `category`), `dependencies` (optional
instruction/dependency `id`), `instructions`, `transfers`, `data_transfers`, `callers`/`callees` (routine `id`),
`predecessors`/`successors` (block `id`), and `dependency_path` (dependency `id`).
Paths accept `direction: suppliers|consumers`, depth 2 by default, maximum 16.
Queries default to 256 items, maximum 1,024, with `offset`/`nextOffset` pagination.
An optional `analysisId` rejects accidental queries against another revision.
Responses distinguish source incompleteness, pagination, depth and resource limits.

`run_until` requires exactly one `instruction` identity or `event`. Instruction
identities must exist in the pinned capture; matching checks backing, address and
actual code bytes and stops before executing that instruction. Device/unresolved
code backing, including operands that cross into hardware, is rejected rather
than rereading hardware for a predicate. Hardware events
use either a `category` or numeric `address`, and `access: read|write`, stopping
at the completed instruction boundary. Predicates only match accepted CPU
accesses, excluding autonomous hardware updates and DMA. Held inputs remain held.
The default bound is 10,000 steps and the maximum is 1,000,000. Reasons are
`target_reached`, `event_observed`, `step_limit`, `execution_pause`, or
`evidence_loss`. Matching observes captured values; it never rereads a device.

Annotations use stable instruction identities; use a routine's `entry` for a
routine note. Link a finding only to its own instruction:

```json
{"op":"annotate","instruction":"INSTRUCTION_ID","annotation":{"kind":"correction","text":"My interpretation","finding":"FINDING_ID"}}
```

The finding is optional. Confirmation/correction retains the generated inference
and its facts; linked notes carry the originating analysis identity. Merges retain
notes and raw evidence, refining a transfer's later-discovered successor without
duplicating its ID. Changed merged evidence discards derived analysis and requires
explicit recomputation. Derived results never become runtime suppliers.

The viewer has routine and role selectors, cycle highlighting, direct effects
versus effects through callees, and clickable access/supplier evidence. Annotation
targets include instructions and routine entries, with optional finding links.
Loading another capture is explicit; selection/layout survive for matching IDs.
The inspector and CLI use the same persisted analysis identities and evidence.

Analysis labels describe hardware roles, not gameplay meaning. Accepted CPU
accesses are distinct from device retirement, DMA and boundaries; legacy accesses
without origin metadata remain unknown. Structural cycles and repetition are
observations, not complete loop semantics or optimization contracts. Shared
routine membership and recursion are permitted. Missing mappings/targets and
capture gaps remain limitations.

Load-only paths support the LR35902's byte register/memory load forms. Arithmetic,
unsupported transformations, ambiguous suppliers and path limits terminate the
chain; equal values alone never establish copying. Masked hardware results break copy
paths, and paths longer than 64 accesses are explicitly marked truncated. Hardware categories distinguish
tile data/maps, sprite memory, display controls, audio channels/wave RAM, input,
timer, interrupt, DMA, serial and mapping controls. Configuration-register reads
remain facts and do not establish configuration writes.
CGB-only controls remain unassessed facts when captured by the DMG core.

Schema-1 projects have optional `transfers`, dependency `origin`, and a versioned
`analysis` section. Analysis identity binds ROM/core, analyzer version, source
revision and evidence digest. Imports validate references and reject stale
analysis. Older projects still load; ambiguous origins cannot support CPU-purpose
findings. Mapper-control requests may be accepted access facts without acquiring
ROM-byte write ownership.

Offline analysis uses a conservative 64 MiB work budget; pinned exploration
analysis shares the existing 64 MiB capture/execution budget. Replacement releases the old pin before building the new frozen capture.
Source-storage preflight rejection retains the old pin; a later work-budget
exhaustion publishes an explicitly incomplete new assessment. Transient workspace
and retained capture storage are accounted separately.
An exhausted assessment explicitly publishes no partial findings. Query responses
and dependency traversals are bounded. No analysis/query command changes guest
state or resumes execution.

The CLI regression also checks viewer JavaScript syntax and canonical analysis
hashes when Node is available. For an exported capture, run the pure check with:

```sh
node tests/smoke_space_viewer.mjs build-working/space-analyzed.html
```

This check does not inspect the rendered browser interface.

## Stage 5: offline conversion accounting

The optional schema-1 `porting` section is independent of hardware-role analysis.
It binds the exact source/target ROMs, build/source/art digests, reviewed inventory,
static instruction identities, typed translations/replacements, contracts and
hardware/control-flow obligations. Imports validate before atomic publication.
Inventory partitions physical bytes, including FF padding and explicit unknown
regions. Unknown/unreviewed classifications and unaccounted code/data block
completeness; annotations never count as conversion. Executable regions need
complete instruction boundaries and stable bank-aware identities.

```sh
time-space port init --project project.json --rom source.gb --target target.gg --input ledger.json
time-space port import --project project.json --rom source.gb --target target.gg --input other-ledger.json
time-space port check --project project.json --rom source.gb --target target.gg
time-space port record-verification --project project.json --rom source.gb --target target.gg --input verification.json
time-space query --project project.json --commands port-queries.jsonl
```

Port operations consume UTF-8 JSON files and emit JSON results. `init` explicitly
replaces the ledger; `import` merges matching ledgers idempotently and rejects
conflicts. Both require exact ROM/build/supplemental bytes. Verification recording
also checks cited artifact files; current records must bind the current ledger.
Revised artifact/contract/model evidence makes prior records stale. A check
against modified files fails explicitly rather than passing old evidence.
Evidence paths resolve from the source ROM directory. Offline JSON queries may
inspect archived evidence without requiring its original files.

Queries use `type`: `port`, `inventory`, `conversions`, `obligations`, or
`verification`, with integer `offset` and `limit` (default 256, maximum 1024).
They work without a stage-4 analysis section, retain a frozen ledger identity and
revision, and report truncation/incompleteness. Accounting never owns, resumes,
imports execution state into, or modifies a guest machine.

Verification records contain `id`, `binding`, `type` (`behavioral`, `independent`,
`live`, `viewer`), `status` (`passed`, `failed`, `not run`), contract IDs, scenario
names, exact artifact hashes, tool names/versions/hashes and evidence. IDs cannot
be overwritten with conflicting evidence. Completion and verification are
separate. Acceptance requires complete accounting plus current passing behavioral,
independent and live records covering all declared contracts/scenarios; a partial
scenario record cannot pass that gate. Viewer sign-off is tracked separately.
No live record is created by the proof runner.

See [the fixture workflow](../tests/fixtures/space/port-game/README.md) for builds,
ROM-first discovery, 16 bounded fresh-history capture windows, independent-core
checks, exact `.gg` artifacts and private live RetroArch instructions. Intentional
untraced intervals persist in optional version-1 `captureWindows` metadata;
evidence loss remains in `gaps`. The offline viewer overlays captured instruction
conversion and exposes full-ROM inventory and source/target contracts. Replacing
a displayed revision remains explicit.

## Core selection and capture

`time-space explore --core gameboy|gamegear|nes` selects the machine family; omission
retains Game Boy compatibility. New captures use project schema 2. Game Boy
schema-1 projects and schema-1/2 paired checkpoints remain readable. New paired
checkpoints use manifest schema 3 and bind core, ROM, machine, analysis history
and execution state before publication. Cross-core restore is rejected before
mutating the machine.

Game Gear captures fixed fetch chunks, full Z80 architectural registers (including
index/shadow registers, I/R, interrupt mode/enables, HALT and deferred EI), RAM
mirror identities, mapper accesses and effective ports. Ports retain the full
16-bit CPU address while their physical device identity uses the decoded low
byte. VDP VRAM, CRAM, control registers and internal state have separate backing
identities. Inspection reads do not become execution evidence. In snapshot mode,
RAM/register execution retains canonical port/device and retirement behavior;
unsupported code backing, evidence loss and exhaustion explicitly pause.

On NES, the project digest covers the full iNES or NES 2.0 image. The register lanes are
PC, S, A, X, Y and P. An instruction's fetch runs identify the actual PRG
bytes after mapping. PRG backing locations use space 1, 16 KiB bank and
in-bank offset measured from the first PRG byte. CPU RAM mirrors share the
same 2 KiB in space 3. PRG RAM locations in space 3 identify a physical 8 KiB bank and
an offset in the $6000–$7FFF range, even for RAM mapped above $8000. Snapshot reads use these physical suppliers while CPU bus accesses
still drive peripheral timing. The hardware analysis distinguishes the PPU
ports, APU, sprite DMA, mapper writes and controller reads. In particular,
$4017 reads sample controller 2 and writes configure the APU frame counter.

Port ledgers accept distinct source and target families. For NES descriptors,
set `prgOffset` to `"16"` or `"528"` depending on trainer presence and
`prgBytes` to the decimal PRG byte count as a string. Inventory offsets refer
to the full file. Split header/trainer and CHR ranges from PRG ranges, with
bank and address zero for these non-CPU ranges. PRG ranges identify a
bank and CPU address. The build manifest key is `roms.nes`. Artifact checks
validate this layout against the header, ROM digest and instruction bytes.
Ledger acceptance alone does not establish a standalone conversion.

### Bounded automatic exploration

Paused CLI control accepts:

```json
{"op":"auto_explore","maxSteps":10000000,"maxAttempts":128,"stagnantAttempts":16,"stepsPerAttempt":10000,"masks":[0,1,2,4,8,16,32,64,128]}
```

The controller creates a temporary paired checkpoint, restores it (or supplied
`checkpoints`) for each branch, navigates toward known sources of unresolved
transfers, then varies input. Missing scenario schedules take priority when
provided as `scenarios: [{"id":"name","actions":[{"mask":1,"steps":100}]}]`.
Limits, applied actions, selected targets, per-attempt fingerprints, new evidence,
termination and unresolved/scenario obligations are returned in a reproducible
report. Temporary checkpoints are removed by the controller. Reaching a limit or
stagnation does not prove unobserved paths unreachable; completing an input
schedule does not independently verify a gameplay obligation.

### Symbols, source and gameplay-purpose claims

Import ROM-matched metadata with
`time-space symbols --project PROJECT --rom ROM --input SYMBOLS.json`.
The import contains `schemaVersion: 1`, `core`, `romSha256`, `sources` and
`symbols`. A source has `path`, exact text `content` and its `sha256`; a symbol
has `name`, physical cartridge `location` as a decimal string, and optionally
`source` and one-based `line`. The importer validates ROM identity, physical
extent, source digests and line bounds transactionally. Text is metadata;
importing it executes no source code.

`time-space purpose --project PROJECT --input CLAIM.json` adds a separate claim
with `instruction`, `purpose`, `status` (`inferred`, `reviewed`, or `unresolved`)
and captured dependency IDs in `dependencies`. Reviewed claims additionally
require `reviewer` and `rationale`. Inferred/reviewed claims require evidence.
After explicit reanalysis, queries `type: "symbols"` and `type: "purposes"` and
the viewer expose these metadata separately from observed hardware effects.
Neither a label nor a reviewed meaning closes port completeness.

The [versioned completion contract](../.internal/docs/time-feature-completion.md)
tracks the remaining automated and live framework obligations for each core.
# Physical RAM snapshot identity

Execution schema 3 keeps suppliers by physical storage. Work RAM/HRAM retains
its canonical CPU address. Banked cartridge storage uses indices starting at 65536.
NES PRG RAM uses its fixed 8 KiB CPU window.
The core adapter binds those indices to bank and offset identities. Game Boy
MBC2 mirrors share their 512-byte backing and retain the fixed upper read bits;
RAM enable and RTC selection remain authoritative. Game Gear SRAM banks and
Codemasters' additional 8 KiB backing have distinct identities. Compatibility
MMIO remains on the bus even when its address overlaps a RAM mirror.

Instruction ownership includes a SHA-256 digest of every fetched byte and its
physical backing, including operands crossing banks and long Z80 prefixes.
The identity buffer and all physical suppliers are reserved before execution.
Captured local block views refresh from the current physical supplier and do
not acquire writer ownership on reads. Each canonical write publishes once.

Schema-1 Game Boy and schema-2 Game Gear execution readers remain available.
New captures write schema 3 with the loaded physical RAM capacity. Restore
validates all suppliers against a disposable restored machine, including banks
not currently mapped, before publishing guest or execution state. Older
snapshots may need more storage under the new conservative accounting; budget
exhaustion remains an explicit failure. Project schema-1 compatibility is
unchanged. `smoke-space-cartridge-ram` checks both-core instruction/effect
parity, MBC2 mirrors, RTC/device authority, Codemasters write precedence, physical
bank identity and coordinated/legacy restore.
