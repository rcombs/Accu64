# Build and develop Accu64

## CI builds

The [Build ROM workflow](https://github.com/rcombs/Accu64/actions/workflows/build-rom.yml)
runs on pushes and pull requests and can be started manually. It runs the
host tests, verifies the toolchain package by SHA-256, builds the pinned SDK,
and packages the ROM. Signed-in GitHub users can download `accu64-rom` and
`accu64-debug-symbols` from a successful run. Artifacts are retained for 90
days. The debug symbols artifact contains `accu64.elf`.

## Build locally

Build and install [libdragon](https://github.com/DragonMinded/libdragon) and
its tools, then set `N64_INST` to the installed SDK prefix. The reference
SDK revision is `e356bf3f56f7afbf7e5246329562f145965cfdfc`. Its toolchain
recipe uses GCC 16.2.0, binutils 2.45, and Newlib 4.4.0.20231231.
Keep SDK downloads and build scratch outside this repository.

```sh
N64_INST=/path/to/libdragon-sdk make -j
make host-test
```

On macOS, use GNU Make (`gmake`) for both commands. The build produces
`accu64.z64` and the matching symbols in `build/accu64.elf`.

The build fills the legacy CIC-6102 CRC1/CRC2 header fields for flashcarts
and emulators that check them. Verify them with
`python3 tools/rom_crc.py --check accu64.z64`. The summary identifies the
build by its short Git hash, falling back to the ROM header's CRC1 when
Git metadata is unavailable.

The [fixture linker script](../linker/rdram_fixtures.ld.S) reserves exactly
1 MiB of base RDRAM at physical `0x1A0000–0x29FFFF`. Resident BSS precedes
the arena. Static report storage follows it at `0x2A0000`, and the SDK heap
starts at the end of BSS. The menu uses one 320×240 SDK framebuffer with
the Jumper Pak and two with the Expansion Pak.

Define timing-sensitive views in [rdram_fixtures.h](../src/rdram_fixtures.h)
and check their sizes and alignments with `ACCU_SCRATCH_CHECK`. Views can
overlap across tests. Keep simultaneously used views disjoint, including
buffers accessed by DMA or VI. Initialize the bytes a test uses and drain
device access in guarded cleanup. Keep results, trace exports and saved
device state outside the arena. Use `ACCU_TRACE_STORAGE` for report buffers
that must survive later tests. Preserve bank and page geometry where
tests compare specific RDRAM placements.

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

### Batch configuration

Set `ACCU64_FAST=1` to start in [fast mode](contention.md#full-and-fast-modes).
Set `ACCU64_SKIP_TESTS` to a space-separated list of test IDs to exclude
from automatic batches. The list defaults to empty. Excluded rows appear
as `SKIPPED` with reason `0x00010000` and can still be run individually.
See [emulator compatibility](emulators.md) for tested combinations of
emulator builds, test exclusions, and loading options.

## Add a test

Assign a permanent ID in the subsystem's `ACCU_TEST_TABLE`. The build
registers all compiled entries in ascending ID order and rejects duplicate
IDs. Terminate each table with a zero descriptor. Document the setup, the
physical observation or reference, what a discrepancy means, and the units
for any measurement.

Tests must not allocate from the heap, directly or through helpers.
Use the shared RDRAM arena for temporary work buffers and static storage
for data that must survive the test, such as report traces.

Every test must run independently. Set up all required hardware and
software state on each invocation. A test must never depend on state,
side effects, or results left by a previous test. Group dependent steps
in one test. Capture startup state during boot and use the saved sample
when reporting or rerunning a boot observation.

Register cleanup with `accu_on_cleanup` before changing shared hardware.
Restore the state the test changes, including pending faults or device
activity it leaves behind. The same test must give the same pass or fail
outcome on its own, on a rerun, and in a different batch order. If a timing
verdict varies, check the starting state and timing phase before adjusting
the bounds. Verify repeated and shuffled batches using the
[console run procedure](#check-a-console-run).

Bound polling loops and put timed instruction sequences in assembly.
Include a control when ordinary CPU phase, a stale latch, or a competing
bus master could explain the result.

See [exception recovery](recovery.md) for the runner's cleanup and fault
handling, [research coverage](coverage.md) for existing tests and separate
fixtures, and [boot measurements](boot.md) for startup capture boundaries.

## Check a console run

Use a cold SummerCart64 direct boot as the reference launch for Accu64.
Entry checks report the state captured during that launch on every
rerun. Workload tests program the device state they need before
measuring behavior.

Save the complete USB transcript and run
`python3 tools/check_text.py report.txt`. For a known EverDrive launch
difference, use `--allow-everdrive-boot ID` with that specific boot row.
See [console qualification](qualification.md) for recorded hardware runs.

To check repeatability, capture the startup report, send `ALL` at least
twice, then send `SHUFFLE 1`, `SHUFFLE 3735928559` and `SHUFFLE 1`, waiting
for each batch to finish. Save those full batches in one transcript and run
`python3 tools/check_text.py report.txt --compare-runs`. The comparison
checks exact results, faults, skips, timing bounds and timing verdicts by
ID. It also counts changed timing samples and observations across batches.
Every batch drains SDK Joybus traffic before executing its first test.
The runner suspends scanout and the SDK display interrupt for the duration
of a run. VI fixtures program their own scanout and stop it during vertical
blank. The runner restores the caller's display through a blank field
before publishing.
