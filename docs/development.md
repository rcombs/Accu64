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

Timing tests that depend on RDRAM placement declare their zero-initialized
buffers with `ACCU_FIXED_RDRAM(name)`. The [fixture linker script](../linker/rdram_fixtures.ld.S)
sets each cached address and checks the buffer's size and alignment. These
slots count toward the base-RAM image budget and are cleared with the rest
of BSS. Keep a fixture's address and size tied to its console calibration.
The optional AI setup, CPU traversal, and frozen RDP queue diagnostics
retain their own fixed layout. The link fails if
code or other static storage grows into a reserved slot. Ordinary BSS
follows the fixture region and has its own room to grow up to the RAM
budget. The audio tests borrow part of the contention test's RDP target
for silent PCM. This makes the former 264 KiB PCM slot available for
code and early static data while keeping the heap at its calibrated
address. Accu64 compiles its C sources with `-Os` to keep code within
the RAM budget. Selected files also set function alignment or inlining
flags for timing-sensitive routines.

### Batch configuration

Set `ACCU64_FAST=1` to start in [fast mode](contention.md#full-and-fast-modes).
Set `ACCU64_SKIP_TESTS` to a space-separated list of test IDs to exclude
from automatic batches. The list defaults to empty. Excluded rows appear
as `SKIPPED` with reason `0x00010000` and can still be run individually.

### MAME 0.289 workaround

MAME 0.289 reaches the summary with uncompressed loading and the RSP
exclusions below. Compressed loading fails before the tests run. Running
an excluded row individually can still abort MAME.
[PI readback diagnosis](boot.md#check-pi-readback-used-by-compressed-loading)

```sh
gmake -j N64_INST=/path/to/libdragon-sdk N64_ROM_ELFCOMPRESS=0 \
  ACCU64_SKIP_TESTS='210 211 213 215 216 217 219 220 221 222 223 224 225 226 227 228 229 231'
```

If you change only `N64_ROM_ELFCOMPRESS`, remove the generated ROM or run
`gmake clean` before rebuilding so libdragon repacks the ROM.

## Add a test

Assign a permanent ID in the subsystem's `accu_test` table. Document the
setup, the physical observation or reference, what a discrepancy means,
and the units for any measurement.

Every new test must give the same pass or fail outcome when run on its own,
rerun in the same session, or run in a different order. Establish the
required hardware and software state at the start of each invocation so
the test can run after any other test. Register cleanup with
`accu_on_cleanup` before changing shared hardware. If a timing verdict
varies across runs, check the starting state and timing phase before
adjusting the bounds. Verify repeated and shuffled batches using the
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
