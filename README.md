# Accu64

[Download the latest Accu64 ROM (ZIP)](https://nightly.link/rcombs/Accu64/workflows/build-rom/main/accu64-rom.zip)

Accu64 is a standalone Nintendo 64 accuracy cartridge. It runs its entire suite
at boot with no controller input, save file, commercial ROM, or game assets.
The test programs are original C and assembly. The cartridge uses the open
[libdragon SDK](https://github.com/DragonMinded/libdragon), including its IPL3.
The project takes inspiration from [AccuracyCoin](https://github.com/100thCoin/AccuracyCoin).

## Test families

- [Boot and runtime](docs/boot.md)
- [VR4300 CPU, cache, and coprocessor timing](docs/cpu.md)
- [Cached/uncached memory timing and bus contention](docs/memory.md)
- [Concurrent gameplay peripherals and fast mode](docs/contention.md)
- [Signal Processor, DMA, and interrupts](docs/rsp.md)
- [Display Processor command and status behavior](docs/rdp.md)
- [Audio Interface descriptor queue](docs/ai.md)
- [Serial Interface DMA and overlap](docs/si.md)
- [Exception recovery](docs/recovery.md)

The [coverage map](docs/coverage.md) connects the standalone tests to physical
fixtures and lists the research checks that still run separately.
See the [console qualification](docs/qualification.md) for the tested configurations.

## Console captures

![Accu64 summary on an N64](docs/screenshots/console-summary.png)

![Accu64 results page on an N64](docs/screenshots/console-results.png)

![Timing detail for a USB-selected test on an N64](docs/screenshots/console-timing.png)

![Photo-mode summary on an N64](docs/screenshots/console-photo-summary.png)

![Photo-mode results on an N64](docs/screenshots/console-photo-results.png)

The captures use square pixels after correcting the capture card's scaling.
Both the ordinary binary grids and the photo-mode Data Matrix codes decode
and match the USB reports. The ordinary-view summary includes only the
EverDrive VI-format difference. The earlier photo-mode summary also shows
the replay board's fast INFO timing under the previous acceptance bounds.
[Console qualification](docs/qualification.md)

## Build and run

Prebuilt ROMs are available from [GitHub Actions](https://github.com/rcombs/Accu64/actions/workflows/build-rom.yml).
Open a successful **Build ROM** run and download **accu64-rom** from its
**Artifacts** section, then extract `accu64.z64` from the ZIP. GitHub requires
you to sign in to download artifacts; builds are retained for 90 days.
The separate **accu64-debug-symbols** artifact contains `accu64.elf`.
CI runs on pushes and pull requests, and can also be started manually with
**Run workflow**. It builds the reference SDK revision below using the
libdragon GCC 16.2.0 Linux toolchain package (verified by SHA-256) and runs the
host tests before building the ROM.

Set `N64_INST` to a working libdragon SDK prefix. The reference SDK source is
`e356bf3f56f7afbf7e5246329562f145965cfdfc` from DragonMinded/libdragon and its
toolchain recipe uses GCC 16.2.0, binutils 2.45, and Newlib 4.4.0.20231231.
Build the SDK and install its tools before building Accu64. On macOS use GNU Make
(`gmake`). Keep SDK downloads and build scratch out of this repository.

```sh
N64_INST=/path/to/libdragon-sdk make -j
make host-test
```

The build fills the legacy CIC-6102 CRC1/CRC2 header fields for older
flashcarts and emulators that check them. Libdragon's IPL3 does not require
them. Verify them without changing the ROM with
`python3 tools/rom_crc.py --check accu64.z64`.
The summary identifies the build with its Git short hash, or the ROM header's
CRC1 when Git or repository metadata is unavailable at build time.

Load `accu64.z64` on the console or in an emulator. The companion
`build/accu64.elf` contains symbols. Each full run shows a four-second summary,
then automatically rotates through three-second result pages. Press A on the summary
to view the breakdown immediately. On the breakdown screen, P1 up/down select
a row, left/right change pages, A runs the
selected row, Z opens its details, B resumes auto-paging, and Start runs the
suite again. Startup results are frozen snapshots and remain tied to the actual
boot on reruns.

The normal ROM supports the base 4 MiB of RAM. With an Expansion Pak installed,
test 1130 (`ram.expansion-regions`) also checks private memory in each of the
four additional MiB regions. Its observation is `00` when absent and `F0`
when all four regions pass. The build reserves at least 512 KiB beyond the
static image for the stack, framebuffers and runtime allocations.

Press **C-right** to toggle photo mode on either the summary or results screen.
It keeps the header and replaces the text and binary strip with a large Data
Matrix code for the current page. Toggling pauses automatic paging so the code
stays still for a photograph. Left/right select result pages; B resumes paging.
Press C-right again to return to the human-readable view.

Libdragon sends the same text over any detected ISViewer-compatible debug
output and supported cartridge USB transport. The report is sent in buffered
bursts immediately after the run. On a bidirectional transport,
send UNFLoader text commands `LIST`, `REPORT`, `ALL`, `FAST`, `SHOW <id>` or
`RUN <id>`. ISViewer logging itself is an output channel. The screen and RAM
export also work with the debug transport absent.

`ALL` selects the full suite. `FAST` skips the four long-buffer audio
observations and dense combined PI/SI contention sweeps. It retains audio
descriptor/interrupt checks, queued audio, the four-rate divider check,
core gameplay combinations and refresh-anchored cases. Start repeats the
selected mode. Build with
`ACCU64_FAST=1` to start fast; skipped cases remain available through A or
`RUN <id>`. [Mode details](docs/contention.md#full-and-fast-modes)

### Exclude tests from full batches

Pass a space-separated list of test IDs as `ACCU64_SKIP_TESTS` when building.
The startup batch, Start, and the USB `ALL` command record those rows as
`SKIPPED` with reason `0x00010000`. The rows still appear in the breakdown.
Selecting a row and pressing A or sending `RUN <id>` executes that test
explicitly. Leave `ACCU64_SKIP_TESTS` empty for the full suite.

[IDs 306–308](docs/rdp.md#covered-copy-triangle-and-fullsync-stall)
run by individual selection. Select the row with A or send
`RUN 306`, `RUN 307` or `RUN 308`. Run the triangle case last
because its stall can persist until a cold restart. The two COPY32
rectangle controls can also leave the RDP blocked on emulators.
[IDs 1102–1105](docs/rdp.md#copy16-opcode-0d-and-edge-step)
also run by individual selection. Run the controls in 1102 before
a covered stall arm. Start each stall arm on a fresh boot.
[ID 1107](docs/rsp.md#queued-wrapping-imem-dma-across-halt) also
leaves the RDP blocked. Run it last on a fresh boot.
Batches report skip reason `0x00040000` for these rows.

On MAME 0.289, the ROM reaches the summary with uncompressed loading and
the RSP exclusions below. With the same exclusions, compressed loading
still fails during boot before any tests run. Running one of the excluded
rows explicitly can still abort MAME. [PI readback diagnosis](docs/boot.md#check-pi-readback-used-by-compressed-loading)

```sh
gmake -j N64_INST=/path/to/libdragon-sdk N64_ROM_ELFCOMPRESS=0 \
  ACCU64_SKIP_TESTS='210 211 213 215 216 217 219 220 221 222 223 224 225 226 227 228 229 231'
```

If you change only `N64_ROM_ELFCOMPRESS`, remove the generated ROM or run
`gmake clean` before rebuilding so libdragon repacks the ROM.

## Read results

- **Exact** compares the actual word with an expected word and reports a
  match or difference. For example, `boot.main.data` (163) checks that the
  loader copied the initialized word `0x1b37c9f2`.
- **Observed** records a value without comparing it to a reference. For
  example, `si.pif.info.p1` (510) records the controller identification reply
  or the no-response bytes from port 1. The summary counts recorded values
  and missing observations separately. An observation is missing if its test
  produced no value, for example because it was skipped or its setup failed.

A timing result shows the measurement and its inclusive physical range in
the detail screen. The signed offset is relative to the range midpoint
rounded toward the lower endpoint. The signed distance outside the range
is zero for any value within the inclusive range.

Every result page contains a checksummed binary grid beneath the text. Decode
an unscaled 320×240 screenshot using Pillow, or use the grid options to locate
a grid within a cropped or scaled capture.

```sh
python3 tools/decode.py screenshot.png
python3 tools/decode.py report.bin --ram-block
```

For photographs, switch to photo mode and keep the entire Data Matrix code,
including its white border, in the frame. Install the photo decoder dependencies
and pass `--datamatrix`; the decoder locates the code without grid coordinates.

```sh
python3 -m pip install -r tools/requirements-decode.txt
python3 tools/decode.py photograph.jpg --datamatrix
```

Photo mode carries the same ten-result pages, generation numbers and CRCs as
the other transports, with Data Matrix error correction added. The summary
code carries summary counts. Keep the display in focus and avoid glare or
capturing a page transition.

Decode a recording of the automatic result-page rotation with FFmpeg installed:

```sh
python3 tools/decode_video.py capture.mp4 -o results.json
```

The script locates the grid automatically, groups pages by batch generation,
and checks completeness and summary counts. See the
[video decoder options](docs/results.md#video-decoding) for manual geometry.

Take one screenshot per page of the same batch generation. A debugger can
read the RDRAM export from ELF symbol `accu_export` once its first word equals
`0x41433634`. The 16-byte header supplies page count, followed by 200 bytes
per page in guest byte order. See [results.md](docs/results.md) for the protocol.

For a console qualification, save the complete USB transcript and run
`python3 tools/check_text.py report.txt`. A known launch-only mismatch can
be accepted by adding `--allow-everdrive-boot ID` for its specific boot row.

## Add a test

Assign a permanent ID in the subsystem's `accu_test` table. Explain the setup,
the physical observation or reference, what a discrepancy means, and units for
any measurement. Set per-case cleanup with `accu_on_cleanup` before changing
shared hardware. Keep polling loops bounded and isolate their timed instruction
sequences in assembly. Include a control alongside checks that could be
explained by ordinary CPU phase, a stale latch, or a competing bus master.

The runner records synchronous exceptions that reach libdragon's critical
exception handler, then returns through ERET and runs per-case cleanup.
This can recover from a breakpoint or a mapped access fault with a functioning
handler. A damaged exception vector, bus deadlock, or broken emulator
interrupt return can prevent recovery. The CPU BREAK self-test records an
expected fault followed by its recovery sentinel.

See [coverage.md](docs/coverage.md) for the ported cases and outstanding
research fixtures, and [boot.md](docs/boot.md) for startup capture boundaries.

Accu64 is distributed under the [MIT License](LICENSE).
