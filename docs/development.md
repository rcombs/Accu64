# Build and develop Accu64

[Integrated ROM qualification](qualification/landing.md)

## CI builds

The [Build ROM workflow](https://github.com/rcombs/Accu64/actions/workflows/build-rom.yml)
runs the host tests and builds the ROM on x86-64 Linux for pushes and pull
requests. To compare ROMs byte for byte across x86-64 Linux, arm64 Linux,
and arm64 macOS, start the workflow manually with `cross_host` enabled.
Signed-in GitHub users can download `accu64-rom` and
`accu64-debug-symbols` from a successful run. Artifacts are retained for 90
days. The debug symbols artifact contains `accu64.elf`.

## Adding hardware tests

Add new hardware tests to the main Accu64 ROM. A separate ROM or a new
build-time configuration setting requires explicit approval from a human
maintainer.

Turn reproducible, console-visible findings into in-ROM regression checks
when adding or extending a hardware workload, including a diagnostic scope.
Score as much of the behavior as the fixture can qualify on original
hardware. This includes intermediate register and payload values, event
ordering, and timing, as well as the final state. A test must expose each
advertised check through a result row that an emulator can run and interpret
without a host decoder or reference capture. Carry failed arm checks into
the verdict even when the arm completed. A missing required sample, failed
control, or insufficient phase match must prevent a passing result.

Give each independently scored row one hardware behavior or one deliberate
interaction. Exercise the relevant inputs together, including placement,
phase, and matched shams. Treat the execution source as a possible
interaction and hold it fixed when it is incidental. When execution from
another source exposes an independently failing mechanism, give that
mechanism its own row or a first-class subgroup verdict counted by the
scorer. A trace with several groups and one worst-error verdict reports
only one result. Reuse the measurement fixture and decoder across rows.
When splitting a fixture, check that the union retains the existing cases
and perturb one group at a time to verify that only its verdict changes.

For timing, reproduce the result on independent original-console runs with
documented starting state, controls, and sample requirements. Score the
qualified absolute bands and signed contrasts that distinguish the behavior,
using the measured phase and uncertainty. Apply the rules after collecting
the retained samples so grading cannot perturb the measurement. Keep raw
samples, units, and arm identifiers available for diagnosis. Document the
evidence for each bound and any conditions still needed to grade a finding.
Exploratory measurements may remain observations where the evidence cannot
yet support a repeatable verdict. Score the checks that are already qualified
in the same workload or in a compact companion case.
Use the [timing precision standard](#set-the-timing-contract) when designing
the fixture and explaining its results. Before submission,
[challenge the scorer](#challenge-the-scorer) for each advertised effect.

Apply the same qualification standard to every scored case, including cases
selected outside Default. Default eligibility governs when a case runs
automatically. Each scored result must give emulator developers a dependable
comparison with original hardware in the documented configuration. Report an
invalid fixture setup distinctly from a mismatch observed in a valid sample.

Before the first hardware run, check the relevant processor manual and
errata. Cite the applicable sections in the test documentation and beside
the timing or scheduling assumptions in code. Where the manual specifies
timing, use it to predict the first scored run and use hardware to confirm
the prediction. Reserve exploratory runs for behavior or observation
overhead that the documentation leaves open.

### Deterministic verdicts

Tests must never be probabilistic. Every test must be guaranteed to pass
on correctly functioning original hardware in its documented supported
configuration, on every run. This applies to Default, explicitly selected
tests, and scored diagnostic scopes. A finite set of passing console runs
or a high observed pass rate does not establish this guarantee.

Do not score a mean or median across repeated trials, require only M of N
successes, use majority voting, discard valid failing samples, or retry
until a passing sample appears. Repeated measurements must each satisfy
their applicable checks. Means, medians, distributions, and success counts
may be retained as diagnostics, but must not determine acceptance or hide
an individual failure.

Construct the fixture and checks to control or account for every valid
hardware phase and starting state in the supported configuration, including
measurement uncertainty. Setup and sample admission must also be dependable:
a chance of obtaining an eligible sample within a retry budget is not a
guarantee. Keep findings observational until they support a guaranteed
verdict. Existing statistical scorers violate this requirement and need
repair; their presence does not authorize new or extended uses.

When measuring instruction performance, use independent operations to
measure sustained issue throughput and a separate producer-to-dependent-use
case to measure latency. Hold instruction placement fixed within each pair.
Use an independent result or an arithmetic-free body to measure observation
overhead, vary the number of intervening slots, and drain the final result.
Report the measured issue-to-use interval and identify any latency component
that the available dependency or timer cannot resolve.

### Challenge the scorer

For each new or changed hardware check, answer these questions in the
scoped qualification record. Cover the compact Default and expanded paths
separately wherever their sampling or grading differs. A single sentence
can cover a simple exact check.

1. **What could a plausible implementation get wrong and still pass?**
   Before the first run, name a counterexample for each claimed effect.
   Consider a missing stall, instantaneous completion, constant latency,
   a shifted phase, a lost whole period or two errors that cancel by the
   final sample. Use a known emulator discrepancy when available.
2. **Does the ROM reject it for the right reason?** Check a passing hardware
   input and a failing counterpart. Use an existing same-ROM emulator result
   or replay the ROM's grading logic offline with a changed copy of the
   captured inputs. Keep independent phase witnesses and controls intact.
   Change dependent taps and totals consistently. Identify the rejecting
   visit and check that its failure reaches the final result row. A broken
   guard, malformed packet or host-only mismatch cannot establish this.
3. **How much of the effect is enforced?** Give the denominator for the
   relevant visits. Separate exact results, bounded results, ambiguous
   cases admitting multiple explanations, and unscored observations.
   State how many visits actually exclude the counterexample. For example,
   a check allowing either zero or three extra clocks at every crossing
   would accept a machine that never stalls. Counts describe coverage only.
4. **What limits the remaining checks?** Derive the legal outcomes for
   each visit from the witnesses and precision available to the ROM.
   Score exact subsets and reject impossible outcomes even in ambiguous
   cases. If the wrong behavior still passes, try a tighter reference or
   move a tap into an unambiguous interval. Record what you tried and the
   remaining uncertainty. Limit the claim to what the verdict enforces
   and keep unresolved distinctions observational.

For example, [SMT1](qualification/memory-map.md#closed-slot-score-and-shifted-lw-pair)
substituted quiet timing and the corresponding interior tap at the scorer
input. Of 576 visits, exactly the 31 crossings that required a three-clock
stall failed the aperture check.

Summarize the counterexample, rejecting check, coverage and limits in the
submission notes and link the evidence. Reuse scoped captures where possible.

### Default suite eligibility

Every new test or added validation case that completes in **under 200 ms**
and is safe to run automatically must run in **Default** with the standard
catalog settings whenever its required hardware is present. The default
path must execute the new checks without a parameter or catalog opt-in.
For redundant sweeps, the requirement applies to the representative subset
described below.
Measure the complete case on original hardware in the suite, including overlay
load, setup, retries, grading, and cleanup. For shared measurements, measure
the whole cohort run by Default. Startup countdown and diagnostic export are
outside the case. Check cold Default and warm and reordered runs. Document
the measured time, required hardware or region, and recovery behavior in the
qualification record.

When a full sweep exceeds the budget and its individually fast variants
mostly repeat the same behavior and timing, Default may run a small
representative subset. Choose cases using the measured results so the subset
covers each distinct qualified behavior and timing regime that can be
exercised safely, including the controls and boundary cases needed to
distinguish them. Measure the selected subset as a whole against the 200 ms
budget. Document what the selected variants cover and keep the full sweep
available through explicit selection.

Safe cases must have bounded waits and recover without leaving active DMA,
wedged devices, or altered state for the next test. Review whether a single
bus transaction, a device command, or a failure during cleanup can hang the
console even with a bounded CPU polling loop. Keep genuinely unsafe cases
under explicit selection. If a workload starts out too slow for Default,
construct a shorter version that exercises and scores the core behavior
whenever a safe, repeatable case can fit the budget. Run that version in
Default even when the broader sweep is worth keeping on demand. Apply the
same rule to core behavior that can be isolated from a risky operation or
an external fixture.
Document the concrete reason for any case that requires explicit selection.
See [batch configuration](#batch-configuration) for the runner's suite policies.

### Reporting and diagnostics

Keep behavior and timing verdicts distinct. A test that checks both must
report an exact mismatch only when a functional check fails. When behavior
passes, report a timing result with a measured value and its qualified bounds,
even when timing fails. An exact pass plus timing is represented by
`ACCU_TIMING_MATCH` and contributes to both summary sections. Functional
failures retain their exact failure details; timing from an invalid
functional run is not scored. Do not combine timing failure bits into an exact
comparison mask or report a timing bitmap as a measurement. Preserve the
size and direction of the miss in the documented measurement unit. For
multiple checks in the same unit, initialize the behavior result with
`accu_exact`, then use `accu_timing_check` to retain the sample furthest
outside its inclusive bounds (first sample on ties). Keep all raw checks
in diagnostic output. Checks in different units need separate result rows
or an explicitly documented common scale.
See [Behavior and timing scoring](timing-scoring.md) for nested graders,
shared diagnostic flags, deterministic verdict requirements, units and the
suite-wide conversion audit.

Tests that catch synchronous exceptions internally must validate their delivery,
exception frame and recovery, then call `accu_record_handled_exception()` outside
the measurement path. The shared semantic CPU runner records synchronous catches
for its owning row to validate. The guard also retains expected exceptions whose
cleanup grades them into an exact result. Interrupt delivery does not count.
After cleanup and timing grading, a passing exact result becomes
`ACCU_MATCH_EXPECTED`, or `ACCU_TIMING_MATCH_EXPECTED` when timing also passes.
These rows contribute once to Expected and Exact, and to Timing when present;
they count once toward the total and passes. Repeated subcases do not inflate
Expected. Failures, skips and observations receive no additional credit, and
reporting state resets for each invocation. A top-level `ACCU_EXPECTED_FAULT`
continues to carry Cause/EPC/BadVAddr and contributes once to Expected.

Every test and diagnostic variant must be selectable through controller
menus as well as USB. Every retained data export must be available over
both USB and the optical trace viewer, with the same samples and precision.
This includes on-demand tests, optional catalog settings, named profiles,
address sweeps, numeric scopes and large binary captures. Controller access
uses menus; do not require typing commands or parameter text.
Expose independent parameters as separate named controls, with units and
valid ranges. Do not flatten multiple bit fields into a list of packed
integers that users must decode or traverse.

Export raw packets for diagnostics and comparisons between independent
captures. When migrating or changing a fixture, review any existing
`--check` and `--check-timing` modes for checks the ROM can perform. Replay
relevant captures and qualify the integrated measurement on original hardware
before adopting standalone timing bands. Use host-side assertions for
transport integrity, comparisons between independent captures, and signals
outside the console's view, such as the bytes actually sent by an external
controller fixture.
For controller tests, document the expected input and have the ROM
verify that it detected that input before scoring the behavior under test.
See the [in-ROM validation audit](validation-audit.md) for existing gaps
and compact cases to qualify.

### Keep console captures reproducible

For every checked-in image captured from a console, the code that produces
the pictured output must remain reachable in a **standard Accu64 build**.
This includes physical video captures and exported framebuffers. A separate
ROM, a local patch or a special build flag alone is insufficient. Use an
on-demand variant or a boot menu entry for displays that would slow down
the automatic suite.

Document how to reproduce the image alongside it. Give the menu selection
and any applicable test ID, parameter, prior display state and capture
timing. Identify whether to capture the video output or export the
framebuffer. See the [retained-band examples](vi-replicate.md) and
[paired video and framebuffer samples](vi-output-samples.md).

## Build locally

Builds require Python 3.11 or later, GNU Make 4.3 or later, Git, curl, and a
native C and C++ compiler for the ROM packaging tools. On macOS, install the
Xcode Command Line Tools and the following Homebrew dependencies.

```sh
brew install gmp mpfr libmpc isl gnu-sed make texinfo
```

On Linux, use a Debian-based arm64 or x86-64 system with `dpkg-deb` and
the GNU C and C++ compiler. Initialize the pinned submodule after cloning
Accu64 and update it after the recorded commit changes.
[Reality Development Kit (RDK)](https://github.com/n64brew/realitydevkit)

```sh
git submodule update --init --checkout rdk
make
make host-test
```

When switching from a checkout with a flat `src` directory, run
`make clean` before the first build. Existing dependency files refer to
the old paths.

Local builds and CI use the [toolchain lock](../tools/rom-toolchain.json).
It pins MIPS GCC 16.2.0, binutils 2.45, and Newlib 4.4.0.20231231.
Linux downloads the native compiler package. macOS builds the native cross
compiler from verified sources on the first run. Both use identical MIPS
runtime archives and build the SDK from the recorded submodule commit.
The compiler packages are pinned to the releases published before the SDK move.

Setup runs automatically and can be run separately with `make toolchain`.
Toolchain and SDK installs are shared across checkouts under `~/.cache/accu64`.
Set `ACCU64_CACHE_DIR` to use another cache location with a whitespace-free
path. Builds run directly on the host and produce `accu64.z64` and the
matching symbols in `build/accu64.elf`.
Byte-for-byte reproduction applies to the same clean Git revision with the
same ROM options.

Build with `make N64_ROM_ELFCOMPRESS=0` to boot from an uncompressed resident
ELF. The build puts it after the overlays and keeps the PI fixtures and
overlay directory at their usual cartridge offsets. The default is RDK's
level 1 (LZ4). Level 3 (Shrinkler) compresses the resident ELF further.
The cartridge image has a fixed size. Changing the level repacks the ROM
on the next build.

Accu64 exports the submodule's pinned boot sources into the build directory,
applies the [IPL3 instrumentation patch](../patches/rdk-ipl3.patch), and
builds `build/accu64-ipl3.z64`.

The build fills the legacy CIC-6102 CRC1/CRC2 header fields for flashcarts
and emulators that check them. Verify them with
`python3 tools/rom_crc.py --check accu64.z64`. The summary identifies the
build by its short Git hash, falling back to the ROM header's CRC1 when
Git metadata is unavailable.

The EverDrive homebrew header declares region-free boot and 4 Kbit EEPROM,
so the default EEPROM tests can run on a flashcart that honors the header.

The [fixture linker script](../linker/rdram_fixtures.ld.S) reserves exactly
1 MiB of base RDRAM at physical `0x1A0000–0x29FFFF`. Resident BSS precedes
the arena. Static report storage follows it at `0x2A0000`, and the SDK heap
starts at the end of BSS. The menu uses one 320×240 SDK framebuffer with
the Jumper Pak and two with the Expansion Pak.

Every [guarded test call](../src/fault.c) starts on a shared 32 KiB stack
at physical `0x198000–0x19FFFF` in base RDRAM. Each test starts at
`0x8019FFE0` after startup, a warm suite, or an individual selection.
The upper 32 bytes of the reservation hold the caller's argument slots.
The runner keeps the fault checkpoint, cleanup callbacks and result
publication on the caller's stack. A handled exception restores the
caller's SP before recovery. Tests that need particular D-cache indices
can still switch to a dedicated scratch stack around their measurement.
Include that stack in the fixture's cache-index and buffer overlap checks.

The [guarded trampoline](../src/fault_entry.S) prepares one fixed baseline
after resolving the overlay and switching stacks. With CPU interrupts
masked, it disables watchpoints, clears HI/LO and LLAddr, sets FCSR to
round-to-nearest with exceptions disabled, and clears the load-linked
reservation through ERET in normal kernel mode. It writes back and
invalidates D-cache and leaves only its warmed tail valid in I-cache.
It clears CP0 TagLo after the final cache operation.

### Choose test-entry flags

Use the ordinary guarded entry when the fixture can establish its own
starting state from the runner baseline. Set a descriptor flag for
each additional entry condition the fixture needs.

| Fixture needs | Flag | Runner behavior |
| --- | --- | --- |
| SDK Joybus drained even when selected individually | `ACCU_TEST_QUIET` | Drains the queue before the test. The four preparation flags below also request that drain. |
| A specific refresh row group as well as a BANK edge | `ACCU_TEST_REFRESH_GROUP_ENTRY` | Acquires REF_ROW group 4 before priming the baseline rows. |
| An empty VI field to clear inherited scanout activity | `ACCU_TEST_QUIET_FIELD_ENTRY` | Crosses an empty field, stops scanout, then restores the programmed VI registers before calling the test. |
| Idle AI when the prior path may leave a busy zero-length descriptor | `ACCU_TEST_IDLE_AI_ENTRY` | Retires that descriptor and verifies idle status while preserving a pending AI interrupt. |
| A physical CPU/RCP phase reference | `ACCU_TEST_RCP_PHASE_ENTRY` | Aligns the call to the DPC reference and makes the origin available to the [fixture's own gate](#select-a-physical-phase-reference). |
| Inherited RDP state, such as boot TMEM | `ACCU_TEST_PRESERVE_RDP_ENTRY` | Bypasses the runner's FullSync preparation. Choose this for observations that require the inherited state. RCP phase entry expects the settled RDP prelude. |
| A clear PI interrupt latch before the fixture starts its own work | `ACCU_TEST_CLEAR_PI` | Acknowledges the idle PI interrupt. |

The runner acknowledges a pending PI interrupt after a USB operation
only when PI was idle and both PI and MI reported a clear interrupt
before that operation. A fixture can still request the existing idle PI
acknowledgment with `ACCU_TEST_CLEAR_PI`.

When the bus is idle and refresh is enabled, the trampoline observes a
rising RI BANK edge with a bounded read-only poll. It reads offset
`0x800` followed by offset `0` through KSEG1 in each installed MiB. On
the qualified NEC layout the first read [displaces an open row](refresh.md#cpusp-handoff)
in the same bank, including a modified baseline row. The second read
selects the baseline row. The trampoline checks BANK at +512 Count and
gates at +576 Count from the closing stamp of the first high read.
If the bus is busy or the short aperture is unavailable, ordinary entry
still primes the rows and selects a [Count half-tick](timing-state.md#recovering-the-sub-count-phase)
before restoring the caller's interrupt policy. The callee's code fetch,
refresh and other bus traffic can advance the state after handoff. Fixtures
acquire their own phase again after setup when their verdict depends on it.

`ACCU_TEST_REFRESH_GROUP_ENTRY` waits for REF_ROW group 4 before the rising
BANK edge. The trampoline reads the addressed refresh cursors across the
installed devices in the preceding low half and restores MI mode before
priming the baseline rows. The fixed group sits outside the baseline row
zero. The bounded acquisition can wait a full cursor circuit. A timeout,
busy master, or missed aperture fails the setup for an opted-in test.

`ACCU_TEST_QUIET_FIELD_ENTRY` crosses an empty VI field, stops scanout, and
restores the programmed VI registers before the ordinary handoff. Both
flags use the runner's Joybus drain. #2427 uses the fixed refresh group
and #2482 uses the empty field. Both retain their internal phase gates.

`ACCU_TEST_IDLE_AI_ENTRY` retires a stable, busy zero-length AI
descriptor before the refresh-phase acquisition. An idle AI receives no
configuration writes. The runner rejects nonzero remaining length, a
second queued descriptor, or an unstable status sample. The drain
checks a full millisecond of idle status and preserves a pending AI
interrupt. #2438 and the PI delivery service train use this preparation
with the runner's Joybus drain.

On an idle bus, the runner submits a one-command FullSync from a fixed
RDRAM address. It checks that the cursor reached the end and that command
fetch, TMEM, the pipe and the graphics clock are idle. It acknowledges
its own DP interrupt, clears all four DPC counters, and restores the DPC
control bits and DP interrupt mask. Active DPC work and pending DP
interrupts bypass this preparation. The boot TMEM snapshot uses
`ACCU_TEST_PRESERVE_RDP_ENTRY` to acquire its boot state directly.
The trampoline acquires refresh phase after the RDP preparation.

`ACCU_TEST_RCP_PHASE_ENTRY` uses the Joybus drain and requires the settled
RDP prelude and enabled refresh. Six warmed DPC_STATUS reads find the
28-clock residue. After the cache sweep, row priming and RI gate, the
trampoline issues the test call at that residue on the even Count half.
The [phase reference guide](#select-a-physical-phase-reference) describes
how to use the saved origin in a test's own gate.
#2429 and #2482 request this phase and reacquire their references ahead
of their own timed accesses. #2482 uses the sampler installed during
entry and programs its stopped VI geometry after the guarded empty field.
#2438 uses the guarded origin for the six opening phases of its warmed
sampler and anchors again to RI before each PI transfer.

The shared RSP claim starts a halted, DMA-idle RSP with its signal,
single-step and interrupt-on-break bits clear. Cleanup restores the
captured settings. The claim checks for a pending SP interrupt and
requires the previous BREAK to have been cleared.

Give timing-sensitive buffers fixed addresses in the scratch arena. Use
[rdram_fixtures.h](../src/rdram_fixtures.h) for their views and check their
sizes and alignments with `ACCU_SCRATCH_CHECK`. Account for cache indices as
well as RDRAM bank and page geometry. This applies to CPU polling state and
live trace writes as well as buffers accessed by DMA or VI. Views can overlap
across tests. Keep views used together disjoint, initialize the bytes each
test uses, and drain device access in guarded cleanup. Copy live traces out
after measurement. Keep retained results and saved device state outside the
arena. Use `ACCU_TRACE_STORAGE` for report buffers that must survive later tests.

Register workloads that require more than 1 MiB with
`ACCU_EXPANSION_TEST`. They report `SKIPPED` with reason `0x00200000`
on 4 MiB. The heap ends at physical `0x3B6000` with either memory
configuration. Fixed-address tests share `0x3B6000–0x7EFFFF` with an
Expansion Pak. The base-RDRAM tail allows transfers across the 4 MiB
boundary. With an Expansion Pak, Newlib also skips
`0x335000–0x336FFF` for fixed CPU reads. The 64-row beam transfer keeps
all three of its buffers in Expansion Pak RAM.
The upper 64 KiB belongs to the stack. Maximal IMEM tests start their
workspaces at `0x400000`. The two-device opaque test uses the reserved
interval `0x3B6800–0x3E47FF` with either memory configuration. The original
opaque-placement case uses `0x0D6800–0x1047FF` before resident BSS.
Its boundary-crossing counterpart uses the shared arena.

ID 1046 runs the same early and late IMEM next-fetch checks as ID 387 with
64 full-width rows in place of 256. IDs 277–278 and 1021–1023 provide
compact DMA progress and contention coverage.

Accu64 compiles its C sources with `-Os` to keep code within
the RAM budget. Selected files also set function alignment or inlining
flags for timing-sensitive routines.

### Test overlays

The compiled catalog includes configuration-only rows omitted from the
ordinary catalog.
The ELF entry and early `main` capture launch state before the first overlay load.
The boot overlay evaluates those snapshots. The overlays share a 256 KiB
window at cached addresses `0x8008C000–0x800CBFFF`.
The linker places the window between the initialized startup image and
the original opaque fixture. Its base retains the original cache indices.
Memtest64 loads from the idle fixture scratch at `0x801C0000` before
starting its independent destructive sweep. All addresses below are cached aliases.

| Range | Use |
| --- | --- |
| `0x8008C000–0x800CBFFF` | One overlay at a time |
| `0x800D6800–0x801047FF` | Original opaque RDP fixture |
| `0x80106000–0x80197FFF` | Resident BSS followed by the aligned boot probe packet |
| `0x80198000–0x8019FFFF` | Guarded test stack |
| `0x801A0000–0x8029FFFF` | Shared fixture scratch |
| `0x802A0000–0x80333167` | Retained test traces |
| `0x80333168–0x803B5FFF` | SDK heap address range |

RDP is the largest overlay. The overlay directory occupies the alignment
gap between the opaque fixture and resident BSS so adding groups leaves
the boot packet in place. The SDK's contiguous heap starts after the traces.
[Heap capacity control](qualification/landing.md#lower-heap-extent-control)

Assign each new `ACCU_TEST_TABLE` to one group in
[`linker/test_overlays.def`](../linker/test_overlays.def). Prefix the table
name with `?` only if some builds omit the table. An enabled table still
needs exactly one owner. A missing or duplicate assignment fails the build.

The build reads the compiled tables and generates the resident catalog
of IDs, names, flags and overlay IDs. The numeric registry points to that
catalog in ascending test ID order. The build generates the placement script from the
object relocations. Groups get their executable sections and private
constants. Shared helpers, mutable state, and everything reached by
resident code stay resident. Each overlay starts with its callable test
tables. The link checks the window size and rejects cross-overlay
references or calls from resident code into an overlay.

The runner checks the resident flags before resolving a test. It finds each
group in the `A64O` directory at the fixed `test_overlays.bin` cartridge
offset. It reuses the active group and loads a different one using PI DMA
and instruction cache invalidation. Cleanup finishes before a test's
overlay can be replaced. The resident summary and USB report show the first load error.
The runner preserves results already recorded in the batch and marks the
remaining eligible rows as unexpectedly skipped. For debugging, select the
active overlay's section in `accu64.elf`. The ROM's symbol table covers the
resident image.

An overlay test's `emit` callback stays with its callable descriptor.
The resident catalog records whether a test has a reporter. Detailed USB
and optical output resolve the callback from the owning overlay at the
point of use, after measurement and cleanup. Summary rows can be displayed
from the saved result and catalog entry. Reporter callbacks consume the
retained result data and must return before another overlay is loaded.

### Batch configuration

The countdown runs the Default suite. Press B at startup to open the menu,
then C-left to choose Default or Fast. Use C-down on a test to toggle its batch
exclusion. Start repeats the last suite.

Build with `make ACCU64_SKIP_TESTS='412 413'` to seed the batch exclusion list
at boot. The build checks the IDs against the test registry. The controller
and USB commands can change those defaults for the current session.
Re-excluding a test with the controller after including it creates a runtime
exclusion. `CONFIG SKIP` replaces the list with runtime exclusions.

Send these commands over a supported cartridge USB debug link. Settings
apply until reset. Send the configuration commands before starting a batch.

| Command | Effect |
| --- | --- |
| `CONFIG` | Show the current diagnostic settings and batch exclusions. |
| `CONFIG SKIP 412 413` | Replace the batch exclusion list with the supplied test IDs. Send `CONFIG SKIP` to clear the list. |
| `CONFIG AI_SETUP 1` | Add AI setup diagnostics 418 and 419. |
| `CONFIG CPU_TRAVERSAL 1` | Add CPU traversal diagnostic 1018. |
| `CONFIG RDP_LATE_SP 1` | Replace test 1157 with the late-SP retirement diagnostic 1162. Use `2` to add its Z-update control. |
| `CONFIG RDP_TERMINAL_OWNER 0` | Hide terminal ownership test 1163 for this session. Use `1` to restore it. |
| `SCREENSHOT` | Send the current menu or results framebuffer as a [USB screenshot](results.md#capture-the-framebuffer-over-usb). |

The controller's **C-left Test sets** menu also exposes AI setup, CPU
traversal, late-SP mode (0–2), and terminal ownership. Highlight a setting
and press A to cycle it. These settings use the same catalog update path
as `CONFIG`.

The Default catalog enables terminal ownership and leaves AI setup, CPU
traversal and late-SP diagnostics disabled. `LIST` shows the active catalog.
Use `ALL` or `FAST` to run a batch with the current settings.
Excluded rows appear as `SKIPPED` with reason `0x00010000` for build-time
exclusions or `0x08000000` for runtime exclusions. Use A or
`RUN <id>` to run one individually. See [emulator compatibility](emulators.md)
for tested combinations of emulator builds, test exclusions, and loading options.


### Cold-run scope mailbox

Build the regular ROM once, then make a configured copy for an existing
numeric `RUN` scope. The ID is decimal and the optional parameter is
hexadecimal. Selecting a scope patches a 16-byte record in ROM padding
at the end of the image without rebuilding code or changing its cache
placement. The ROM uses a 16 MiB cartridge payload in both compression
modes. With `N64_ROM_ELFCOMPRESS=0` the ELF follows the overlays.
The selector also accepts archived ROMs with 4 and 8 MiB payloads.

```sh
python3 tools/scope_mailbox.py select accu64.z64 eeprom-irq.z64 589 00000008
python3 tools/scope_mailbox.py select accu64.z64 sp-break.z64 1508 00000003
python3 tools/scope_mailbox.py select accu64.z64 sp-break-width.z64 1508 00000004
python3 tools/scope_mailbox.py select accu64.z64 sp-pc.z64 1508 00000005
```

Let the normal cold startup countdown finish. The ROM runs that one scope
through the individual-test runner, publishes its mailbox over USB and
opens the same mailbox in the optical trace viewer. A plays or pauses;
D-left/right selects a screen. Reset to leave the cold-scope viewer.
Selection ID zero restores the regular startup batch. The EEPROM scope
needs a 4 Kbit EEPROM attached, with the same saved bytes in compared runs.

Read up to `0x40040` bytes from physical RDRAM `0x25FFC0`. The first
big-endian word becomes `0x41534D42` (`ASMB`) when the mailbox is ready.
Its 64-byte header identifies the scope and parameter, records its result
and transport status, and gives the payload length and CRC-32. The original
scope packet starts at `0x260000`. On a supported cartridge USB link the
ROM also sends the completed mailbox as framed ASCII hex records, recoverable
from an ordinary terminal log. See [USB raw captures](results.md#usb-raw-captures).

```sh
python3 tools/scope_mailbox.py extract mailbox.bin scope.bin --rom sp-break-width.z64
python3 tools/check_sp_dma_break.py scope.bin
```

The extractor validates the selected scope and payload and reports the
guest verdict separately from transport status. A timing mismatch still
exports its raw packet. A scope without a raw capture reports a transport
error. Use `tools/check_si_eeprom_irq.py` to decode SED1.

## Add a test

Use the [test source index](test-index.md) to find related cases by ID
or name. Keep a test, its assembly and its local headers together in a
[source group](../src/README.md). The ROM build discovers C and assembly
files directly under `src` and one directory below it, with a separate
build for Memtest64. Give each compiled file a unique basename across
all groups. Include adjacent files by name and qualify cross-group
includes from `src`, for example `#include "cpu/count_phase.h"`.

Make the [experiment readable in the source](#explain-the-experiment-inline)
starting at the callback linked from the index.

After editing tests, [build the ROM](#build-locally) and run
`python3 tools/test_index.py` from the repository root. Commit any
changes to [the generated index](test-index.md) with the source.
Line links can change even when only comments move. The generator joins
the build manifest with the preprocessed tables and callbacks. CI checks
the result with `python3 tools/test_index.py --check`.

Assign a permanent ID in the subsystem's `ACCU_TEST_TABLE`. The build
registers all compiled entries in ascending ID order and rejects duplicate
IDs. Terminate each table with a zero descriptor. Document the setup, the
physical observation or reference, what a discrepancy means, and the units
for any measurement.

Allocate ordinary IDs below 65280, including on-demand tests. The range
65280–65535 (`0xff00–0xffff`) is reserved for intentional end-of-suite work.
Mark a row in that range with `ACCU_TEST_SUITE_TERMINAL`. The registry
requires the flag in that range and rejects it elsewhere. Plain Default
and `ALL` dispatch in ascending ID order. The
late CPU/VI observation owns the final ID, #65535. Leave its former ID,
#3999, retired so archived reports retain their meaning. Shuffles and
explicit replays follow their requested schedules.

### Explain the experiment inline

Start with the hardware question and the observable difference between
the possible answers. For a family of cases, explain the shared fixture
once. At each variant, explain how its parameters change the prediction.
If the callback just dispatches, point readers to the code that runs the
experiment and the code that grades it.

Use blank lines to separate setup, launch, observation, restoration and
scoring. Within a long function, start each non-obvious step with a short
comment explaining why it is needed. Keep a comment beside the code it
explains. Keep tightly coupled operations together, including a branch
and its delay slot. Apply the same conventions to assembly and macros.

* Identify the starting state and how the test establishes it. Explain
  what the control holds fixed and what changes between cases.
* Mark where measurement starts and stops. Explain which work falls
  inside the interval, including polling and any deliberate padding.
  In generated instruction streams, identify the instructions under test
  and what the surrounding instructions make observable.
* Explain how observations become a verdict. Give units for timing
  arithmetic and explain subtractions, masks and failure bits where the
  reason is unclear. Distinguish diagnostic samples from scored checks.
  Point out any remaining checks in cleanup or a later grading pass.

For example, in [the SP DMA queue test](../src/sp/sp_cpu_queue.inc),
the CPU starts a transfer into IMEM and the RSP queues one into DMEM.
Correct data in both destinations could also result from two serial
transfers. Follow the comments into the [measurement code](../src/sp/sp_cpu_queue_work.inc)
to see which observations distinguish those histories. Use that same
question in review. Could another sequence of events produce the same
final state, and where does the test tell them apart?

### One registration point

The test table is the **only** place where global common code interfaces
with individual test IDs. Common code must not keep a separate list,
registry, allowlist, ID range or switch of test IDs for a feature. Find the
test through the generated table and use its descriptor. If the harness
needs test-specific behavior or metadata, add a nullable callback or data
pointer to `struct accu_test` and populate it in the owning test's table.
Keep the implementation and declarations in that test or test-group file.
This applies to controller menus, parameter schemas, dispatch, diagnostics
and exports, runner preparation, batch eligibility, catalog settings,
startup hooks and linker placement. Adding a test must not require adding
its ID to common code. Generated indexes may derive these policies from
the compiled tables; never maintain a second registration list by hand.

Keep code and data dedicated to an individual test in its test overlay.
Adding new dedicated test code or data to the main resident image requires
explicit human maintainer approval. For an approved resident test, use a
separate table outside the overlay groups and set `ACCU_TEST_RESIDENT` on
**each row**. The build rejects this flag on an overlay table. A startup
hook alone does not require this exception. For example, the flashcart
service captures state at boot and the boot overlay evaluates it later.

If the owning overlay is full, create or split an overlay while preserving
the fixture's timed code and data placement.

Use descriptor `flags` for the shared runner policies defined in
[`accu64.h`](../src/accu64.h), including quiet preparation, cold-start
requirements and targeted-only batch behavior. Use the nullable `meta`
pointer for the structures in [`test_policy.h`](../src/test_policy.h):

- `parameters` supplies numeric ranges, discrete addresses, filters and
  named aliases to both USB and controller menus. A custom selector owns
  validation and must reset its state when called with zero.
- `catalog` and `catalog_modes` expose an optional test set through the
  generic **Test sets** menu and `CONFIG` command. Tests sharing a setting
  reference the same setting object.
- `begin`, `before_park`, `capture`, `detail` and `trace` supply preparation,
  retained capture access, result formatting and additional trace actions.
- `service` registers group lifecycle callbacks. The build deduplicates
  shared service pointers and orders them by their declared priority.
  Register a service through an owning table entry rather than calling a
  group initializer directly from common startup, batch or fault code.
- `stack_bytes` and `stack_init` declare storage needed in the main stack
  frame. The build computes the total from unique metadata objects; do
  not add per-group capacity arithmetic to the runner.
- `placements` declares qualified object/section ordering or alignment
  requirements. Keep these rules with their owning tests rather than
  naming test objects in the common overlay generator. Executable overlay
  sections are always word-aligned.
- `prefills` declares build-time contracts for complete warmed code paths:
  the owning object, body and absolute capacity symbol, cache-line alignment,
  maximum size and forbidden outlined-helper patterns. The overlay generator
  checks these contracts without naming individual tests or test objects.
  See [`rdp_load_pipe_pair.c`](../src/rdp/rdp_load_pipe_pair.c).

Metadata may be shared within a test group. Give metadata referenced by
the resident catalog external linkage. The linker follows its references
to retain callback code, labels and state after an overlay is unloaded;
consider those dependencies when placing timing-sensitive code or data.
The generated registry, lifecycle index, stack-size header and host policy
export all come from these same descriptors. Regenerate
[`tools/data/test_policy.json`](../tools/data/test_policy.json) after changing
registration policy; do not edit that generated export manually.

The result rows and suite-management skip/replay lists live for main's
entire invocation. Keep growing management arrays in that stack storage
alongside the rows, outside scratch and the resident fixture window.
The lists reserve whole 8 KiB allocation units. Individual tests keep their
working state in their own overlay or named scratch views.

### Test callbacks and metadata

The runner must invoke test code through `struct accu_test` callbacks.
Never expose a test-specific function for a direct call from `main.c`.
Register the entry point in `run` and optional diagnostic output in the
nullable `emit` member. The emitter receives the test ID, result, opaque
text chunk and line writer; it formats retained samples without measuring
hardware or altering the result. The same emitter supplies USB text and
optical **Text diagnostics**. It must be deterministic and side-effect-free:
the optical viewer replays it to read byte windows without allocating a
full transcript buffer. Keep each formatted line within
`ACCU_TEXT_LINE_BYTES`, including its terminating NUL. Handle skipped, pending
and incomplete runs without exporting stale samples. Emitters for overlay tests
remain in their owning overlay; the runner resolves the callback after loading
that overlay. Give them external linkage. Keep retained samples in named scratch
or the trace archive, since loading another overlay replaces its private data.
Shared reporter helpers may remain resident.

Use `accu_probe_capture` for binary data; the generic optical viewer exports
the same bytes as USB `RAW`, including captures larger than 64 KiB. Trace
viewers must default to Hue and expose Hue, Mono and Data Matrix through
C-right. Compress complete exports before packetization, retaining the
dictionary across records and screens. Keep optical raw packets binary, and
encode USB and ISViewer raw captures as [framed text](results.md#usb-raw-captures)
so an ordinary terminal log preserves every byte. Verify decoded optical output
against the recovered USB packet and CRC. Perform
compression and allocate its bounded working memory only after measurement,
and release it before the next test. Preserve a complete raw fallback when
compression cannot help. Keep live records in the fixture's scratch. The
fixture must save the raw observations behind a failing verdict before
cleanup can overwrite them. The runner copies failures and explicitly
requested captures into the shared trace archive before the next test
reuses scratch. The archive gives requested captures priority over
automatically retained failures. The **C-up Options** menu exposes text,
raw exports and per-test variants.
Keep variant labels, numeric selectors, named profiles and address ranges
with the owning test or group, referenced through its descriptor. Share
that data between USB validation and controller selection. Extend the
descriptor when a new kind of hook is needed; do not add a test-ID case
to the common RUN parser or maintain a parallel variant registry.
Add new optional catalog controls to both `CONFIG` and **Test sets**. Do not gate optical
exports on a test-ID allowlist or silently shorten a transcript to fit a
capture buffer. Special exports such as refresh A/B comparisons also need
a USB entry point (`TRACE <id> cadence`).

For packed selectors, define a `struct accu_run_schema` and its choices,
ranges and profiles in the owning test or test-group file, using the shared
types in [`run_options.h`](../src/run_options.h). Set `.options = &schema`
in its `ACCU_TEST_TABLE` entry. Do not create a separate schema registry or
ID lookup in common code. [`rdp_load_pipe_status.c`](../src/rdp/rdp_load_pipe_status.c)
provides an example. A schema declares named choices,
bounded numeric fields with units, optional range overrides controlled by
another field, and profiles specifying a base selector and enabled fields.
Each field specifies its selector shift; encoding combines only the active
fields with the profile base. Keep simultaneously active fields disjoint
from each other and the base, inside the existing USB validator's accepted
domain. Use up to `ACCU_RUN_FIELDS` fields, choose
valid initial values, and keep dependent numeric range controls acyclic.
Place controlling fields before their dependents. The generic form handles
selection, decimal-place editing, cancellation and dispatch through the
normal RUN parser. Adding a schema must not require test-specific rendering
or input code in `main.c`. Check every supported combination against the
USB validator and cover range changes and inactive fields.
For overlay tests, give the schema object external linkage so the generated
resident catalog can reference it. The build keeps that schema and all its
referenced choices, labels and limits resident after measurement code is
unloaded. The generic engine in `run_options.c` contains no test IDs or
test-specific declarations.

Verify each new or changed path through controller selection and USB, then
compare decoded optical bytes against its USB output. Include a failed or
incomplete run, a rerun after another test, and captures spanning packet
boundaries. Keep host coverage for large captures and old packet versions.

Tests must not allocate from the heap, directly or through helpers.
Use the shared RDRAM arena for temporary work buffers and static storage
for data that must survive the test, such as report traces.

Every test must run independently. Set up all required hardware and
software state on each invocation. A test must never depend on state,
side effects, or results left by a previous test. Group dependent steps
in one test. Capture startup state during boot and use the saved sample
when reporting or rerunning a boot observation.

Register cleanup with `accu_on_cleanup` before changing shared hardware.
The guard has one cleanup callback: a later registration replaces the
previous one. When combining fixtures, register one test-owned callback
that invokes every required restore in the appropriate hardware order.
Include additional interrupt masks and signal state in that callback;
registering a mask-only restore must not discard device or video cleanup.
Restore the state the test changes, including pending faults or device
activity it leaves behind. The same test must give the same pass or fail
outcome on its own, on a rerun, and in a different batch order. If a timing
verdict varies, check the starting state and timing phase. Follow the
[calibration rules](../AGENTS.md#original-console-calibration) for draft
and established bounds. Verify repeated and shuffled batches using the
[console run procedure](#check-a-console-run).

Bound polling loops and put timed instruction sequences in assembly.
Include a control when ordinary CPU phase, a stale latch, or a competing
bus master could explain the result.

### Set the timing contract

Define the opening and closing events and the clock domain. For work timed
in CPU clocks, aim to require an exact cycle count for each controlled or
observed hardware state. Start with that expectation for CPU work, cache
fills and quiet RDRAM access. A one-clock spread still warrants a phase
check. In [#1710 TPC1](qualification/boot.md#tpc1-exact-opening-phases),
the cold fill takes 44 clocks at one request phase modulo three and 43
at the others. Each visit must match its phase's exact prediction. On
the path with two cold fills, the first fill advances the request phase
of the second, so use the phase at the actual request for each cost.

Score timing at the finest granularity that preserves the workload's
behavior. Check individual operations or meaningful intermediate events as
well as the total whenever they are observable. An emulator can run one
stage two cycles late and another two cycles early and still match the
total. Independent checkpoint or interval checks catch those compensating
errors and identify where the timing first diverges.

For work within the system clock domains, a band wider than one CPU clock
requires a specific, demonstrated hardware behavior or unavoidable
observation limit. First look for a missing control or separate hardware
states that can be scored individually. Work that crosses an independent
clock boundary, such as VI timing or a Joybus peripheral's reply, can still
have an exact score when the relevant phase is controlled or observed.
Derive any remaining allowance from the event model and quantified
uncertainty. A minimum and maximum seen on the console describe the
capture. The score needs a reason to admit each value.

Keep separate the runtime of the work, the precision with which the
observer can date an event, and functional requirements such as a device
finishing before a deadline. A hardware event can have an exact predicted
time even when a poll only brackets it. Preserve the bracket and define
the narrower behavior the observation supports. When the measurement or
explanation cannot yet support a deterministic timing verdict, retain the
timing as an observation and score the qualified behavior independently.

#### Resolve individual CPU cycles

Measure, score, and report individual CPU cycles whenever the sampler
can resolve them without changing the workload. CP0 Count advances once
per two CPU cycles. Doubling a Count difference changes its units and
leaves its quantization intact. A one-cycle error can produce the same
Count difference even when the expected duration is even.

Recover the Count half at both endpoints with warmed, checked timestamp
instructions at known odd spacings. Reuse existing slots where possible,
verify the spacing, and retain the raw stamps. The [COP1 issue prefixes](qualification/cpu.md#single-cpu-clock-successor-alias-and-cop1-prefix-witnesses)
use triplets outside the register-only train and resolve odd durations
such as 14,489 CPU cycles. If a checkpoint can hold only a single Count
read, compare its prediction separately on both opening halves at the
same relative issue phase. Document the uncertainty of each sample and
keep true Count-only intervals labeled in Count.

### Calibrate a new timing check

Treat the first bounds as predictions to check on original hardware.
When a valid visit falls outside them, retain the packet and find the
earliest interval that differs from the closest passing visit. Change
the suspected phase, setup, or competing activity deliberately on the
next run to test whether it accounts for the variance. Revise provisional
bounds as the evidence warrants and verify the resulting check on
independent original-console runs.

1. [Resolve individual CPU cycles](#resolve-individual-cpu-cycles) before
   interpreting the spread. Use the [checked endpoint sequences](timing-state.md#recovering-the-sub-count-phase)
   and measure the observer's cost with a control that uses the same
   sampling path.
2. Control the starting state at the actual opening. Use the
   [guarded entry](#choose-test-entry-flags) and finish preparation with
   deliberate cache residency, access history and open DRAM rows. Settle
   other bus masters and interrupt state. Where the workload permits, park
   scanout after an empty field and use a [bounded refresh pause](cpu.md#refresh-free-memory-baselines)
   or a quiet aperture between refresh opportunities. Acquire the phase
   reference after the work that could invalidate it, and account for the
   final warming, priming and launch instructions.
3. Make each outcome occur on demand when possible. Hold the workload,
   layout and observation path fixed, then sweep the suspected phase or
   state across the earliest divergence. For a CPU/RCP phase effect,
   exercise all six opening residues when the fixture admits them. For a
   device boundary, step the actual offer across it in single-cycle steps
   where the fixture permits. Use real launch and completion brackets and
   repeat matched controls in reciprocal order and on independent boots.
4. Choose checkpoints that preserve the measured path. A matched prefix
   ladder measures progressively longer prefixes on separate visits. Use
   it when each cut preserves the full workload's execution up to that
   checkpoint. Match starting state, opening phase, and instruction
   placement. Grade each cumulative prefix, and use differences between
   matched adjacent prefixes to identify the cost of individual operations.
   The rest of the workload can run after the closing stamp to check the
   final state.

   If choosing the cut changes the execution being measured, keep the
   workload continuous. Use existing observation slots, retain timestamps
   in registers, and defer stores and grading. Move the witness window
   across matched visits if all timestamps cannot fit at once.

   Compare the instrumented path with a matched control to qualify its
   issue cadence, cache state and bus traffic. The
   [measurement path review](#review-the-measurement-path) covers effects
   such as a spill or an extra poll changing the schedule. Select
   phase-dependent predictions from independent phase or state evidence.
   Where practical, verify that offsetting timing errors fail the
   checkpoint checks even when the full span is correct.

Document the timing in a form another developer can reproduce. Give the
exact cost or envelope for each phase or condition, the intervention that
moves or removes the cost, and the first observed divergence. Include
representative passing and failing evidence, the console configuration,
and links to raw receipts. State which facts the controls establish,
which mechanism they suggest, and what they leave unresolved. An
unidentified internal circuit can still support an exact behavioral
check when the applicable timing model is independently qualified.

See the [timing window audit](timing-window-audit.md) for examples of
separating distinct openings and fixture states in existing checks.

### Check the scope of a timing repair

Once the first divergence identifies a bad assumption, find the other
observations that rely on it before declaring the repair complete. Follow
the setup, sampler, scorer and decoder across callers. Include adjacent
cuts and skews, both arm orders, and compact and parameterized paths.
Group them by how they acquire the reference and what they compare.
Different test IDs can use the same calculation.

- Check the first visit on a cold entry against later visits and warm
  entry. Reversing the schedule can put a different operation first.
  Check which setup or earlier visit establishes the state it needs.
- Check independent phase references together at the actual opening.
  Matching a VI scanline can still leave the two arms on opposite RI
  BANK phases. Retain both witnesses when both can affect the result.
- Check the meaning of each subtraction. Two loads can return together
  yet have different durations because they opened apart. For a return
  comparison, put both endpoints on the same physical clock and carry
  its uncertainty. Keep duration checks for the cost of each load.

Apply the correction to every affected path. Keep the original failure,
the closest passing control and the established bounds. Record which
related paths share the fix and why others are unaffected. Reuse existing
packets where they answer the question. For any remaining gap, choose a
focused control that distinguishes the suspected cause, then verify the
repaired path under the conditions that exposed it. A passing rerun alone
does not explain a miss.

### Qualify phase-dependent checks

Identify the hardware event that sets the phase for the result being scored.
Finish untimed setup that can move the offer, including tag preparation and
cache warming, before acquiring the phase anchor. Record the anchor and the
actual offer or observation with enclosing timestamps. Use the realized
interval to check that the visit falls within the qualified window. Equal
programmed delays or equal low CP0 Count bits alone do not establish equal
VI, refresh, or device phase.

#### Select a physical phase reference

The entry trampoline prepares a repeatable starting state. Ordinary
entry selects a CPU Count half and attempts to align RI refresh. Opt-in
RCP entry additionally measures a DPC response and aligns the test
call to it. Use that origin at the fixture's actual timed opening.
Setup and warming can consume cycles after the call. Refresh, VI and
device progress still need their own anchors when they affect the verdict.

- **CPU/RCP residue in quiet, settled fixtures.** When the entry
  preparation fits the test, set `ACCU_TEST_RCP_PHASE_ENTRY` and retrieve
  the calibrated Count origin with
  [`accu_guard_rcp_origin`](../src/fault.h). Use it in the
  [shared assembly gate](../src/cpu/count_phase_gate.inc) and retain it
  with the checked opening stamps. The
  [PI register return test](../src/pi/pi_address_return.c) uses the
  guarded origin for CPU openings and a separate RI edge for PI offers.
  This origin requires a free-running Count. Reacquire it after a Count
  write before using it for a physical phase grade.
- **A reference inside the fixture.** With compatible quiet video,
  settled DPC, and enabled refresh, reuse
  [`accu_rdp_entry_phase`](../src/rdp/rdp.c) before the tested traffic.
  It uses the shared scratch sampler and performs MMIO and RDRAM
  accesses. Schedule it before the final cache/row preparation if it
  would disturb those conditions, and gate the later opening from its
  saved origin. If the fixture needs its own bus reference, follow the
  [parked PI_STATUS pattern](../src/contention/mmio_sp_sample.inc).
  Take guarded quiet reads at known phases in the same fixed sampler.
  Require exactly one origin to fit all reference reads. Use the
  quiet observations to choose the gate or grade and keep the active
  reads independent. Qualify the reference clocks for the actual
  instruction path.
- **A refresh, beam or device boundary.** Bracket the relevant RI BANK
  or VI edge, or the device event itself, near the measured offer.
  An SP DMA cursor or data witness can distinguish two parcel positions
  admitted by the same CPU timing bracket. A CPU/RCP origin and a
  device-relative anchor can be used together.

In the first compact hardware capture, retain the reference, the chosen
phase and the realized opening. Use the existing reciprocal or warm
preflight to exercise a different relevant phase or predecessor state
when the entry context can affect the verdict. Two cold boots can
select the same phase. A small matched phase sweep can establish which
openings the scorer must distinguish. For an exact phase-dependent
verdict, treat an absent or ambiguous required reference as a setup
failure.

CP0 Count rolls over about every 92 seconds on the NTSC CPU. Unsigned
subtraction measures elapsed Count across a rollover. Reducing a raw
stamp modulo three or six can still rotate the device phase by two CPU
clocks. For a cohort shorter than one free-running Count lap, use the
same Count origin for each phase gate and for the grade. The shared
assembly Count phase gate accepts an origin, and `accu_count_phase_unwrap` in
`src/cpu/count_phase.h` applies the carry to phase labels reduced from raw
Count. For an origin-relative gate, use `accu_count_phase_elapsed` to reduce
the unsigned difference, which already accounts for rollover. Compare the
controls with Count near rollover when pairing visits by phase.

For paired grades, compare visits that satisfy the same qualified phase
window and propagate timestamp uncertainty through the contrast. When polling
for completion, retain the last negative and first positive reads. If a
check intentionally spans several phases, qualify the allowed results across
that range and use phase-specific bounds where the outcomes differ.
The [SP DMA and target-refill controls](qualification/contention.md#matched-refresh-phase-for-sp-dma-and-target-refill)
use a sampled RI BANK transition to match launches and bracket completion.

Compare the admitted spread in offer timing and setup dwell with the size
of the effect being scored. Overlapping launch brackets can still admit
visits on opposite sides of a service boundary. When launch variation
could change the verdict, use a matching phase sweep or deliberately move
the offer across the accepted window, including near its edges, with the
other controls fixed. If the observed variation can change the verdict,
tighten the anchor or accepted window, or score the phases in separate
arms. Qualify the final scored path, including compact variants with
different settling or observation code.

In [#2451 PDV1](memory.md#pi-delivery-across-vi-origin-and-vertical-window),
first-offer brackets fit a 32-Count envelope and the held first-transfer
contrast was about 20 Count. Both passing and failing visits met the
original launch check. The compact repair uses the VI compare interrupt
to obtain a tighter offer bracket in the scored path.

Keep missed apertures and valid samples that violate a bound separate in the
diagnostics. A bounded retake can replace a visit whose measured opening
missed the required window. Keep evidence of the miss and fail the acquisition
check if the required visits cannot be collected. Preserve and score a valid
out-of-range sample even if a later visit passes. If the anchor itself is
under test, check it separately so a missing hardware event can be
distinguished from a late sampler.

#### Bound an independent clock's phase

Bracket a nearby physical edge and carry the full bracket to the measured
interval. Budget the period error and relative drift accumulated over the
time since the anchor, along with timestamp rounding and any demonstrated
offset between the sampled signal and the event being scored. State the
clock and hardware configurations the budget covers, including variation
across consoles, boots and temperature where applicable. Exercise both ends
of the budget by shifting the phase or biasing the projection. Record
whether the experiment changed the physical clock or only its estimate.

For VI timing, support a **CPU/VI clock ratio within ±500 ppm of
nominal**. Use the [clock rows' convention](vi-fetch-timing.md#reading-the-clock-rows)
of CPU clocks per video clock and the nominal rate for the TV type.
Project a nominal span of `T` CPU clocks as `[T × 0.9995, T × 1.0005]`
before rounding outwards and accounting for observation uncertainty.
For example, 3,094 NTSC video clocks take about 5,958.33 CPU clocks.
The offset alone can move an edge by nearly three CPU clocks per line.

Each ratio sample constrains the average rate over its measurement
window. Record the window length and endpoint uncertainty. Short
windows can make timestamp rounding look like a large rate change.
Long windows can hide changes within a workload. Compare the full
intervals when checking for drift.

The ratio can change as the console warms. Record time since power-on
and the [thermal conditions](vi-fetch-timing.md#reading-the-clock-rows)
when comparing runs. Reacquire phase near the workload. A boot-time
calibration or the largest observed offset cannot establish short-term
stability. If a prediction depends on that stability, justify it over
the projection interval and include sampling jitter. Otherwise carry
the full supported range between observations and retain every
compatible outcome.

For a quiet-memory test, check the horizontal timing even with scanout
parked and automatic refresh paused. The [cache and refill controls](access-state.md#what-affected-the-measurements)
found H_SYNC-dependent spread with automatic refresh disabled. When possible,
fit the measurement between edges and score it exactly. For a workload that
must cross an edge, grade each operation against the applicable timeline.
Permit the extra local cost only for operations whose service interval can
overlap the projected edge window, and check the expected carry or recovery
at subsequent checkpoints. Include observer and service latency in the
projection where supported by the controls.

For an external device, condition on the verified device and activity, and
bracket its actual offer or reply when a witness is available. Keep the
external response allowance local to the portion of the timing it affects.
Score the system-clock portions and relative ordering independently when
the fixture can observe them.

See [exception recovery](recovery.md) for the runner's cleanup and fault
handling, [research coverage](coverage.md) for existing tests and separate
fixtures, and [boot measurements](boot.md) for startup capture boundaries.

## Timing-sensitive code and scratch

The Default Count phase control (#2364) runs the shared assembly phase gate
and six-stamp decoder through all six CPU/RCP phase labels. The warmed
register-only span is 25 CPU clocks. The ROM also translates the captured
stamps to exercise a wrap between the gate origin and opening and a wrap
inside the measured span. The translations preserve the live CP0 Count and
Compare state. See the VR4300 User's Manual §6.3.3 for Count's half-rate
increment.

Use an in-fixture dry control to measure the specific observer, cache
placement and predecessor costs of a device test. The shared row checks
the timing primitives used to interpret those controls.

#### Place the refresh disable

An RI_REFRESH read followed by a store clearing bit 17 can hang original
hardware near a BANK transition, even with VI stopped and no DMA in the
probe. Install fault recovery before the first write. A CPU blocked on
the bus may never reach that recovery.

Use the [shared guard](../src/refresh.h) and its pause/resume windows when
possible. For a fixture that must preserve the current horizontal timing
and owns recovery, see [the interior gate](../src/refresh_pause.h) in
#1295 and #1557. If the measurement needs a different gate, show where
the **store** can land relative to both adjacent opportunities. Include
the BANK sample bracket, clock tolerance, any variable search or priming,
cache activity, MMIO and posting time. Settle after the edge, then check
the remaining margin before committing the write. If the deadline has
passed, keep refresh enabled and report the setup error.

Check every path, including shams, warm repeats and early exits. Avoid
replaying a stale BANK value during cleanup. Gate deliberate collisions
behind an explicit cold-only selection with a visible warning and a
matched safe control. [RHE1](refresh.md#refresh-disable-at-the-bank-edge)
shows how to retain the last attempted target separately from completed
measurements.

### Review the measurement path

During implementation, trace each distinct timing path from final setup
through cache warming, the phase anchor, the hardware offer, every
observation, and return. Follow both outcomes of a poll and the work that
happens before the next one. Use this review to choose the code and data
that need fixed placement or warming.

- **After final setup**, identify the last calls, copies, and scratch writes
  that can displace the sampler or change the launch phase. Warm the required
  lines after those operations, then acquire the anchor. Include the code
  that returns from a warmed helper and reaches the offer.
- **Between observations**, include sample stores, record copies, and the
  decision to poll again. A closing stamp ends one read bracket while work
  after that stamp can still delay the next read. In #1140, assigning a
  sample struct emitted `memcpy` between polls and widened the NOP arm's
  completion bracket. The repaired sampler stores fields directly.
  [Bulk sampler](../src/rdp/rdp_end_extensions.c).
- **For each live cache line**, check the accesses that occur after it was
  warmed. Include the stack, spills, constants, schedules, and trace writes.
  Two disjoint buffers can share a D-cache index. In TMS1, writing a pre-offer
  snapshot evicted the CLOCK stamp line at index `0x440`. Warming that line
  after the snapshot restored the original timing at the same PCs.
  [CLOCK stamp qualification](qualification/rdp-texture.md#clock-stamp-cache-placement).
- **When C supplies any part of the path**, manually spot-check the linked
  instructions during development for generated calls, spills, copies, and
  loads from library or other externally placed data.
  If an operation's timing or cache footprint needs tighter control, use
  explicit stores, a fixed assembly path, or move the operation beyond the
  last observation it can affect.

### Allow video capture to settle

Stopping VI or changing its timing between measurements can make a capture
device lose sync. The PAL recording lost roughly half a second at several
trace transitions and about 1.5 seconds at the longest one.
The results summary gives video four seconds to settle before the fast grid
pass. Trace playback holds its first screen for two seconds after presenting
it, then advances every ten video fields in Hue or 250 ms in Mono/Data
Matrix. Apply settling delays to playback after the
test restores VI, outside the measured interval. When checking this path,
verify that the recording contains the first trace screen as well as the
later screens. Framebuffer screenshots bypass capture-device sync.

### Standard ways to contain a measurement

Timing-sensitive tests must tolerate changes to library function addresses
and performance characteristics, including instruction count, cache
footprint and memory-access order. A setup call to `memset` or `memcpy` can
evict a sampler before the timer starts. Finish library work before
warming the measurement path and taking the first timing anchor. Keep the
code through the last timed observation inside the controlled footprint,
then assemble the report. This includes calls the compiler emits for
structure copies and initialization.

Keep accesses to SDK and other unpinned data symbols out of the timed
path, including poll conditions and work between observations. Macros and
inline functions can introduce those loads. Read configuration values
before warming the sampler and carry them in registers or in the test's
fixed, warmed scratch. Use an immediate Count budget when the measurement
only needs a bounded wait. In #1576, evaluating `TICKS_FROM_MS(20)` on
each pass reloaded RDK's console-type word. Its D-cache index
overlapped a live edge flag after an unrelated layout change, so the poll
kept refilling from RDRAM during SP DMA. A fixed Count timeout removed
that dependency. [Wrapping DMA admission poll](../src/contention/dma_pair_admission.inc).

Use a fixed instruction sequence when a copy or other operation is a
scored part of the workload. A measurement of an SDK routine's performance
can be retained as a diagnostic observation independent of the verdict.

Use one of these approaches to control the complete executed path, including
alignment, launch, polling, closing timestamps and the return:

- **Copied assembly images.** Put a self-contained position-independent image
  in a named test scratch code view and install it with `accu_install_code`.
  Save the caller's state before measurement and warm the entire image after
  entering it, before alignment or the measurement epoch. Keep constants,
  local control flow and every measured operation inside the image. Use named,
  disjoint scratch views for live state and samples. The graphics wrap image
  in [`rdp_wrap_program.S`](../src/rdp/rdp_wrap_program.S) follows this pattern.
- **Complete routines in dedicated fixed sections.** When a routine executes
  in place, give its whole body and required constants a dedicated section
  with explicit linker placement and capacity. Include entry, preparation,
  every reachable measured path and return. Warm after entry when required.
  Any separately executed helper must also have complete, controlled placement
  and preserve the live cache footprint by construction.
- **Inline operations and assembler macros.** Expand tiny waits, MMIO samples,
  clock reads and acknowledgements at their use sites. In assembly, use macros
  to share the source while keeping emitted instructions inside the containing
  image or fixed routine. Small C helpers must be forced inline where required;
  inspect the emitted code during development for unexpected calls and spills.

Express concrete sizes, alignments and non-overlap with source, assembler and
linker assertions. Keep the whole path under control even when a short inner
loop appears to fit by itself.

Adding or extending binary-inspection validation passes for code shape, call
graphs, symbols or timing/cache placement requires **explicit human
authorization**. This includes object/ELF, disassembly, call-graph, symbol-pattern
and instruction-matching checkers, whether run before linking, after linking
or during packaging. Such passes are brittle and incomplete
solutions to uncontrolled placement or hidden execution paths. General
authorization to implement a test or repair a regression does not authorize
adding a binary checker. Manual inspection of linked instructions remains a
normal diagnostic step; obtain authorization before turning it into a new
recurring validation pass.

### Choose the placement the measurement needs

- If the timestamp and MMIO access need to fit in one I-cache line,
  align the **first timed instruction** with `.balign 32` or
  `.p2align 5`. Keep the closing Count read inside the same line and
  ahead of any exit into cold code. The [PI IRQ poll](../src/pi/pi_raw_irq.S)
  shows a complete one-line loop with an assembler size assertion.
- Capture a launch epoch before leaving the alignment helper. Even a
  saved return-address load can miss in D-cache and move a later Count
  read relative to the hardware edge. #1443 keeps its detecting VI read
  and Count in one asserted cache line, then stores the stamp and returns.
  See the [PI launch epoch](../src/pi/pi_line_epoch.S).
- If an out-of-line helper can evict part of a timed loop, inline the
  small wait or sample operation and inspect the emitted loop for calls
  and spills. #1153 recovered its original timing bounds when the slot
  loop inlined its waits and DPC samples. See
  [CPU work at paced END deadlines](rdp.md#cpu-work-at-paced-end-deadlines).
- If the measurement needs a stable instruction sequence and cache
  footprint, use a position-independent assembly image in a named
  scratch slot. #1157 puts prefill, the first END deadline and write,
  the opening cursor reads, and the return in one aligned block. It
  prefills after entering the block and before the pre-offer snapshot, so
  the caller can use arbitrary I-cache indices and the fill has time to
  finish before END. See the [RDP opening block](../src/rdp/rdp_fetch_program.S).
- If a warmed body must survive a transfer to another routine, place
  both live ranges in disjoint I-cache indices by construction. Include
  the launcher, branch delay slots and the return path in the ranges.
  The VR4300 I-cache uses 32-byte lines with indices repeating every
  `0x4000` bytes. #1505 places the copied body and runner in adjacent
  scratch slots within the same index window. See
  [fixed refill-stream instruction placement](qualification/memory-map.md#fixed-refill-stream-instruction-placement).

Keep the timed code and its live data under control together. Give the
learned schedule, polling state and sample buffers named scratch views
when their placement matters. Prepare the inputs before the measurement,
keep short MMIO brackets in registers, and write results after closing
each bracket. When the test needs warm sample storage, fill those lines
before the timed event. For overlay callbacks that run after measurement, use
`.text.accu64.after_timing.*` and `.rodata.accu64.after_timing.*` to
keep their code and tables after the probes. Use
`.text.accu64.aligned_tail.*` for an aligned wrapper whose padding
belongs at the end of the overlay.

Use `.text.accu64.after_scopes.*` and `.rodata.accu64.after_scopes.*`
for a new scope that must follow already qualified late code.
The `.text.accu64.after_scopes.tail.*` and matching rodata sections
follow existing scopes when their linked instruction positions must stay fixed.
Use the matching `.after_scopes.final.*` sections when the qualified code
already occupies the tail sections. The `.after_scopes.final.1.*`
sections follow code already placed in the unnumbered final sections. The matching
`.after_scopes.final.2.*` sections follow those numbered sections. The matching
`.after_scopes.final.3.*` sections follow the final.2 sections. The matching
`.after_scopes.final.4.*` sections follow the final.3 sections.
The final.4 sections follow final.3 code and data together, keeping
existing scratch-image source addresses and constant tables in place.
The final.5 sections append code and data after those final.4 images and tables.

### Install a scratch instruction image

Use [`accu_install_code`](../src/scratch_code.h) for a complete image of
32-bit instruction words. Declare the slot in
[`rdram_fixtures.h`](../src/rdram_fixtures.h), use `ACCU_SCRATCH(slot)` for
its cached address, and give the slot the alignment required by the
assembly. Use `ACCU_SCRATCH_CHECK` for size and alignment and
`ACCU_SCRATCH_BEFORE` for ranges that are live together. Derive adjacent
offsets from the preceding slot's size where possible.

Pass the cached entry address, the source image and its byte count to
`accu_install_code` before the timed work. It writes back and invalidates
destination data-cache lines, copies instruction words through the
uncached alias, synchronizes the stores, and invalidates the cached
instruction range. Call the cached entry using the image's declared
function type. If the measurement requires a warm I-cache, prefill it
after entering the image, before alignment or the measurement epoch. Cover
the complete path through the final timestamp and return, including local
helpers, instead of warming only the inner polling loop.

The image must execute correctly at the scratch destination. Use local
PC-relative control flow and pass data pointers as arguments, or link the
image for its destination. Check any absolute references against the
destination, especially calls and references to labels inside the image.
Keep the image and scratch slot sizes paired, as in
[`rdp_fetch_program.S`](../src/rdp/rdp_fetch_program.S) and
[`rdp_fetch_program.h`](../src/rdp/rdp_fetch_program.h). The fixed refill
runner in [`refill_stream.c`](../src/memory/refill_stream.c) uses the same
installer with its own ABI.

### Diagnose and qualify a layout change

Compare the linked instructions and actual cache indices of the complete
path in the baseline and candidate. Use the pinned SDK's
`mips64-elf-objdump -d` on the linked ELF for code addresses and
`mips64-elf-objdump -Dr` on the copied image's object for instructions
and relocations. Look at both code and data working sets. A single entry
address can match while helpers have shifted within a cache line.

For a layout regression, relink a control that moves surrounding code or
grows the descriptor area while leaving the fix in place. Compare raw
launch and read brackets, measured results, and the ROM verdict on
original hardware with the existing limits. In #1157's relocation
control, the linked helpers moved by 112 bytes and the observer by 128
bytes. The copied image stayed identical and the original bounds held.
Use the [matched-END report decoder](../tools/check_rdp_sp_fetch.py) to
check those traces, then follow the [console run procedure](#check-a-console-run)
for the default suite. A neighboring probe can be the first one to expose
a layout regression.

## Check a console run

Use a cold SummerCart64 direct boot as the reference launch for Accu64.
Entry checks report the state captured during that launch on every
rerun. Workload tests program the device state they need before
measuring behavior.
Use the standard launcher's power-off timing for routine direct boots.
Record the reason for any longer delay required by the experiment.

Save the complete USB transcript and run
`python3 tools/check_text.py report.txt`. For a known EverDrive launch
difference, use `--allow-everdrive-boot ID` with that specific boot row.
See [console qualification](qualification.md) for recorded hardware runs.

Treat unexpected skips as failures in regression and repeatability checks.
Report an unexpected skip that occurs in both the baseline and candidate as a
pre-existing failure. Report passing test rows separately from the verdict for
the batch.

Before landing, the rebased candidate must pass a warm `ALL` rerun of the
full default suite on original hardware. Run it after the cold startup batch
without resetting the console or changing the test selection.
Compare the corresponding cold and warm verdicts by test ID with a passing
receipt for current `main` built with equivalent code and build settings
and measured under the same relevant setup. Documentation, screenshots,
and a changed display revision can reuse the recorded ROM when execution
is equivalent. Keep the receipt, tested ROM identity, and reason it
applies. When a failure or unexpected skip leaves a specific question the
receipt cannot answer, run a matching control on `main` that addresses it.
Use a full baseline when the question needs the full suite. Resolve and
requalify the candidate's issues before landing. For timing failures,
[check the scope of the repair](#check-the-scope-of-a-timing-repair)
before rebuilding the candidate.

To check repeatability, capture the startup report, send `ALL` at least
twice, then send `SHUFFLE 1`, `SHUFFLE 3735928559` and `SHUFFLE 1`, waiting
for each batch to finish. Save those full batches in one transcript and run
`python3 tools/check_text.py report.txt --compare-runs`. The comparison
checks exact results, faults, skips, timing bounds and timing verdicts by
ID. It also counts changed timing samples and observations across batches.

Those seeds exercise order dependence on one ROM. The shuffle operates
on the ROM's ordered test table. A row added, removed or reordered can
change the permutation for the same seed. `SHUFFLE OVERLAYS` also depends
on overlay membership. Runtime skips can change which tests execute.
The result rows are emitted in table order.

For an order-sensitive failure, replay the original ROM with the saved
selection, shuffle mode and starting conditions. Verify the test order
before queuing a cross-build replay and skip the replay if the order changes.
If a cross-build comparison is needed, use a focused predecessor-and-target
control or [explicit batch replay](results.md#replay-a-batch-order) that
preserves the relevant setup and execution sequence.
Run a different shuffle order only when independent order coverage is the goal.
USB progress can help identify the executed sequence in a diagnostic run.
Leave it off for timing qualification as described in the
[USB results guide](results.md#text).

Every batch drains SDK Joybus traffic before executing its first test.
The runner suspends scanout and the SDK display interrupt for the duration
of a run. VI fixtures program their own scanout and stop it during vertical
blank. The runner restores the caller's display through a blank field
before publishing.

### Known controller-fixture defect

The local J2 path can lose a HIGH pulse between the console and the
receiver. A suite failure adequately explained by this known defect does
not block qualification if a matched replay cannot reproduce it. Compare
the failed data or timing signature with the documented fixture evidence
and replay the same ROM and test under the relevant original conditions.
Use the full order when preceding tests affect the setup. A passing retry
alone does not establish that the fixture caused the failure.

Preserve the failed row, raw capture, and matched replay. Record which
observations support the fixture attribution, any remaining uncertainty,
and the decision to treat that incident as nonblocking. Keep the in-ROM
checks, timing limits, and automated report intact. Complete the cold
Default and warm ALL gate and resolve all other failures and unexpected
skips under the usual rules.
