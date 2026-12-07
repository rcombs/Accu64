# Boot and runtime checks

Accu64 captures the application's ELF entry, then captures the beginning of `main`. The first point shows the state that the cartridge loader hands to the application. The second shows the state after libdragon's startup code and constructors have run. Both records describe the original boot when a test is rerun from the results screen. [Entry observer](../src/boot_entry.S) · [Runtime checks](../src/boot.c)

ID 182 (`boot.flashcart`) records the family reported by libdragon's USB
cart detector. Values are 0 for no supported cart detected, 1 for
64drive, 2 for EverDrive, and 3 for SummerCart64. The first RAM export,
which is available before optional USB initialization, reports
`FFFFFFFF` until detection runs. The next export and subsequent
reruns report the detected value. The detector can miss a cartridge
whose USB interface is unavailable. [Pinned libdragon USB detection](https://github.com/DragonMinded/libdragon/blob/e356bf3f56f7afbf7e5246329562f145965cfdfc/src/usb.c#L509-L549)

On a cold NTSC EverDrive X7 boot, 182 reported 2 in the 762-row startup
batch and after `RUN 182`. The cartridge ROM write check still ran
before USB initialization and matched. ROM SHA-256
`4e61d2bece5658b509ac9226b63deb8b99e2c1879502d0fa87b03af94ea3618c`.

## Read the boot rows

The first instruction of the ELF observer reads CP0 Count. The observer uses the reserved kernel scratch registers and saves its words to the uncached alias of its own initialized data. After the Count bracket and register snapshot, it reads the entire linker-defined BSS through its uncached alias and records the bitwise OR of the original words. If any word was nonzero, it clears that range before tail-jumping to libdragon's `_start` without a stack frame. `_start` imports the loader flags from SP DMEM and calls the constructors. The second observer runs at the beginning of `main`, before Accu64 initializes its USB or display paths. Its Count includes the BSS scan and any repair. [Pinned ELF loader](https://github.com/n64brew/libdragon/blob/e356bf3f56f7afbf7e5246329562f145965cfdfc/boot/loader.c) · [Pinned runtime entry](https://github.com/n64brew/libdragon/blob/e356bf3f56f7afbf7e5246329562f145965cfdfc/src/entrypoint.S)

| IDs | What the result measures |
| --- | --- |
| 100 | ELF-entry marker `41434254` |
| 101–138, 140 | ELF-entry Count bounds, CP0 and selected device registers, low words of SP and RA, and the loader flags |
| 139 | VI_CONTROL bits 1:0 at ELF entry. A reset-style launch leaves pixel output disabled |
| 140 | BadVAddr at ELF entry |
| 141–146 | Raw ELF-entry VI_H_SYNC, VI_LEAP, VI_BURST, VI_V_BURST, VI_X_SCALE and VI_Y_SCALE |
| 150 | Main snapshot marker `4D41494E` |
| 151–162 | Main Count bounds, selected CP0 and device registers, and libdragon's memory size, TV type and reset type |
| 163–165 | Initialized data cookie, zero-filled BSS sample and constructor cookie |
| 166–168 | Equality of the runtime memory size, TV type and reset type with the loader flags read at ELF entry |
| 169 | Bitwise OR of every BSS word at ELF entry, before repair. The expectation is zero |
| 183 | VI_V_SYNC at ELF entry. The reset-style expectation is zero. ID 124 retains the raw observation |
| 184–185 | VI_H_SYNC equals `0x7ff` and VI_LEAP equals zero at ELF entry |
| 186–187 | CP0 Status is in kernel mode with IE, EXL and ERL clear. Config.K0 selects cacheable KSEG0 |
| 188–190 | MI interrupt sources are masked, SP is halted with its DMA queue empty, and DPC has no queued ranges, command activity or DMA |
| 191–194 | AI DMA is idle, PI and SI have no busy or error flags, and automatic RDRAM refresh is enabled |

The register assertions use the captured ELF-entry words. Raw rows retain the complete status words, pending interrupts, PI cartridge timings and changing values such as the RI refresh bank bit. Compute elapsed Count with unsigned 32-bit subtraction. The device reads occur in sequence, so Count, VI_CURRENT, pending interrupts and DMA status can advance within a snapshot. [Field order and addresses](../src/boot_fields.inc) · [Result formats](results.md)

## Cold DPC START without END

The regular ELF-entry rows 115–118 capture DPC START, END,
CURRENT and STATUS before constructors. The runtime
[range tests #300–304](rdp.md#start-end-and-fullsync) check
START_VALID before they submit END after claiming DPC.
The standalone probe measures the transition at ELF entry
and never writes END.

Its stackless hook records Count, STATUS, START, END,
CURRENT, CLOCK, raw MI, SP_STATUS and SP_PC, followed by
the CPU and loader flags. It proceeds only with CPU
interrupt delivery disabled, DPC idle with both pending
latches clear, and SP halted with DMA idle. It stages three
original RSP instructions and records the joint DPC/SP
state at BREAK and again at least 4,096 Count later.

The three builds use a canonical RSP MTC0 DPC START, the
reported `44814000` alias, and a matched NOP. The only
changed loaded word is the RSP instruction. Both START
arms offer `42C80000`, whose DPC address is `C80000`. The
matching NOP runs through the same BREAK. The probe leaves
the pending START unconsumed and exports the fixed packet
through libdragon USB after the ELF-entry snapshot.

```sh
gmake -C tests/boot_dpc_start N64_INST=/path/to/pinned/libdragon
python3 tools/check_dpc_start_entry.py report.bin --check-sc64-direct
```

Boot each of `dpc-start.z64`, `dpc-start-alias.z64` and
`dpc-start-sham.z64` separately. Use `--check` for the
relative latch, cursor, and IRQ checks on other loaders.
The direct-SC64 check also grades the measured cold NTSC
status tuple. Raw addresses, CLOCK, and Count brackets
are retained as observations. The profile applies to
the measured libdragon ELF launch through SummerCart64
direct mode. [Console qualification](qualification.md#cold-dpc-start-without-end)

## Cold boot phase and drift

The standalone `boot-phase.z64` starts its Count bracket at the first
ELF instruction. The hook records inherited VI programming and CURRENT
before entering libdragon. The guest then records the beginning of
`main`, the writes that program a fixed progressive NTSC mode, and
CURRENT immediately before and after VI_CONTROL enables it. The first
beam step, first field wrap and first raw MI.VI assertion each retain
the last and first samples around the event. CPU interrupt delivery is
deliberately masked through that raw assertion, then enabled for the
first libdragon VI callback. The callback is a software timestamp.

A private PIF packet identifies port 1 with `0xFF` after the first wrap.
The next five fields with scheduled reads provide an early cadence
witness. Additional neutral reads act as cross-clock anchors through
field 4,336. Each transfer retains its WR64B and RD64B writes, first raw
MI.SI bounds, ACK and returned data. The guest records 4,352 VI callbacks
and brackets a late field wrap. The decoder separates startup Count
intervals, including phase relative to VI enable, from the later Count
per field computed over 256-field spans.

```sh
gmake -C tests/boot_phase N64_INST=/path/to/pinned/libdragon
python3 tools/check_boot_phase.py report.bin --board-log board.txt --summary
```

The optional board input contains an LMH1980 GPIO callback series and
Joybus dispatch brackets on one free-running Teensy cycle counter. The
decoder retains the 32-bit stamps, unwraps the board counter and aligns
the clocks using the matched Joybus transactions. It separates the
first GPIO service from the first run of eight consecutive spacings
within 5% of the late period. Both the leading records and later
spacing outliers stay in the trace. The per-poll count comparison
uses only a phase range and the observed late-period spread. Omit `--summary` for all per-boot samples.
A GPIO callback can run late when Joybus occupies the shared handler.
The acquisition records callback work and possible proximity to a
Joybus dispatch. It measures service of the external signal, with the
electrical edge time and relay switching delay outside its bounds.

Use the same ROM and controller setup across cold boots. For the
TAS-Mini capture, the board image and launch sequence are fixed and the
sham disarms only timestamp recording. Timing is observational.
[Console qualification](qualification.md#cold-boot-phase-and-drift)

### Timing from the relay command through IPL3

The optional development header replaces three existing USB debug messages
with tagged Count samples. It reads Count at the first C entry after the
signed trampoline and sends that value over the cart's normal early
USB path, before RDRAM setup. It uses the development loader's DMEM stack
and ROM routines, so the first marker needs no RDRAM or Joybus traffic.
The RDRAM message carries the last Count before the loader's explicit zero
write, the first sampled Count after it and the Count after RDRAM setup.
The third Count is after the Stage 2 ROM address and length are known and
before the loader's wait and first Stage 2 PI DMA. The existing Stage 2
entry and boot-flags messages provide two additional external checkpoints.

```sh
python3 tools/prepare_boot_probe.py prepare-ipl3-timing /path/to/libdragon-source work/ipl3 \
    --n64-inst /path/to/pinned/libdragon
# Use a fresh build directory or clean tests/boot_phase between headers.
gmake -C tests/boot_phase N64_INST=/path/to/pinned/libdragon \
    N64_ROM_HEADER="$PWD/work/ipl3/boot/bin/ipl3_dev.z64"
python3 tools/check_boot_ipl3_timing.py work/capture-5 work/capture-30
```

For the same-layout control use `work/ipl3/ipl3-timing-control.z64`
as the header and keep the same ELF. The four-byte selector changes
the debug payloads back to the normal development messages. Build the
same phase guest with the production header as a separate control for
development-loader effects.

The capture timestamps each SC64 USB frame on arrival at the host. It
periodically asks the Teensy to snapshot the DWT cycle counter used for
the relay command and Joybus/video observations. Each reply places the
snapshot within its host request/response interval. The decoder intersects
nearby clock bounds and reports the transfer as an arrival on the Teensy
clock. The reported aperture covers clock translation and host readout.
The time for a guest write to arrive at the host is part of the
relay-to-USB measurement. The pre-marker interval includes relay and
power behavior, reset, earlier boot code and the signed trampoline.
The two Count epochs measure the intervening IPL3 work around the reset.
The phase guest's own first-instruction Count sample anchors the later
ELF-to-video interval. These measurements are specific to the measured
direct-boot configuration.
[Physical runs](qualification.md#cold-boot-relay-to-ipl3)


## Cold VI mailbox and first Joybus reads

The optional `boot-retrace-si.z64` starts with the same first-instruction
ELF snapshot as the boot-phase fixture. It then programs NTSC progressive
RGBA16 at 320 pixels per line, with visible scanout and the interrupt
compare at half-line 2. SP remains halted and the guest keeps graphics
and audio idle. The first register sequence and controller request
start from fixed Count deadlines. Beam phase and IRQ arrival are
observations.

The guest leaves VI and SI unmasked at MI and masks CPU interrupt
delivery during the trials. A polling dispatcher records raw MI bits,
acknowledgement, software route registration, and each nonblocking
post to a private one-slot mailbox. Acknowledgement and posting have
separate Count brackets. The guest also records first line advance
and wrap, both SI DMA edges and their acknowledgements, all four PIF
reply slots, queue occupancy at each request and receive, and the
identity of the consumed VI tokens. The second Joybus READ is issued
after both receives. The first READ is the guest's first Joybus transaction.

The first arm uses the cold entry. It registers about 1,024 Count
after VI enable and requests input at +260,000 Count. The two warm
controls repeat the VI mode after a short off interval. One advances
the request to +2,048 Count with unchanged registration. The other
keeps the +260,000 request and registers at +24,000 Count, so a
raw edge observed before registration is acknowledged without
posting a token. The same software consume and PIF checks run in
every arm. The decoder exports signed Count deviations separately
from the reference queue-order checks.

```sh
gmake -C tests/boot_phase N64_INST=/path/to/pinned/libdragon boot-retrace-si.z64
python3 -B tools/check_boot_retrace_si.py report.bin \
    --reference cold-a/report.bin --reference cold-b/report.bin --check-reference
```

[Console qualification](qualification.md#cold-vi-mailbox-and-first-joybus-reads)


## NTSC boot Count and the half-second guard

The optional `boot-count.z64` measures the inherited Count separately
from an authored workload after ELF entry. It samples Count in the first
ELF instruction and brackets Compare, Cause, Status, VI CONTROL,
CURRENT, INTR and timing registers, along with MI and PI. The guest
leaves the inherited VI mode in place.

The development header adds an earlier Count read in the first
instruction of the unsigned IPL3 payload. The signed trampoline
loads that payload first. The probe stores the early Compare, Cause
and VI state in the unused DMEM words below its code, then records
both sides of the loader's usual Count reset, the Stage 2 PI offer
and Stage 2 entry. A same-layout control replaces the dev payload's
Count reset with a NOP. Both headers preserve the normal Compare
write and loader sequence. The ordinary production header has an
ELF-entry observation and its own reference.

The guest runs a fixed eight-instruction scalar loop for 2,097,152
iterations, then 32 serialized 16 KiB domain-1 ROM-to-RDRAM reads
from four private patterned blocks. It brackets each length write
and raw MI.PI observation, checks the acknowledgement, and records
the time after the data hash and guard checks. It samples absolute
Count and device state before a deliberate wait at 23,437,500 Count,
then records the release. The decoder keeps same-epoch intervals,
absolute margins and signed comparisons. Use separate references
for each loader and hardware transport.

```sh
python3 -B tools/prepare_boot_probe.py prepare-count /path/to/pinned/libdragon-source \
    "$PWD/work/count" --n64-inst /path/to/pinned/libdragon
gmake -C tests/boot_phase N64_INST=/path/to/pinned/libdragon boot-count.z64
gmake -B -C tests/boot_phase N64_INST=/path/to/pinned/libdragon \
    N64_ROM_HEADER="$PWD/work/count/ipl3-count-retain.z64" boot-count.z64
python3 -B tools/check_boot_count.py check retain report.bin \
    --reference retain-a/report.bin --reference retain-b/report.bin
```

Keep a copy of each cartridge before rebuilding with the next header.
Use `work/count/boot/bin/ipl3_dev.z64` and decoder profile `reset`
for the reset arm. Use `prod` with the production header.
The earliest sample is a raw Count value from the dev payload's
entry. An external power-to-boot interval needs a separate clock.
[Console qualification](qualification.md#ntsc-boot-count-and-the-half-second-guard)


## Investigate a mismatch

- **100 differs and 150 matches.** Check the ELF entry address and trace the actual boot jump. A fixed jump to libdragon's original `_start` can start `main` while bypassing the observer. Entry observation rows skip with reason 1 when its marker is absent. [ELF entry observer](../src/boot_entry.S)
- **150 differs.** Check the path into the runtime capture at the beginning of `main`. Its observation rows skip with reason 2 when the marker is absent. [Runtime capture](../src/main.c) · [Marker check](../src/boot.c)
- **139 differs.** Check ID 119 for the complete VI_CONTROL. An EverDrive menu can leave a 16-bit format active while displaying black. A documented EverDrive-only format mismatch can be excepted by its exact ID. The result measures inherited pixel format. Beam phase and RDRAM calibration still need their own measurements. [VI entry check](../src/boot.c)
- **183 differs.** Check ID 124 for the captured VI_V_SYNC. A cartridge menu can leave a vertical period programmed at ELF entry. A rerun still uses the original entry snapshot. [VI entry check](../src/boot.c)
- **184 or 185 differs.** Compare the raw horizontal timing in 141–142. Test #1232 separately reports timing before the harness parks scanout, after SDK startup. Workload tests that depend on the refresh cadence program their own horizontal timing. [VI entry checks](../src/boot.c) · [VI setup witness](../src/vi_setup.c)
- **163, 164 or 165 differs.** Check the ELF load range for initialized data, zeroing for the BSS sample, or the constructor list and the SDK's startup call. The checks report the actual values so a trace can identify the missing store or affected region. [Initialization checks](../src/boot.c)
- **166–168 differs.** Compare the ELF snapshot's DMEM word with the runtime value. Check the memory-size word, the byte lanes of the TV and reset flags, and their reads during startup before tracing later game or device state. [Boot flag reads](../src/boot_fields.inc) · [Pinned runtime entry](https://github.com/n64brew/libdragon/blob/e356bf3f56f7afbf7e5246329562f145965cfdfc/src/entrypoint.S)

For an unexpected register or timing observation, capture the same ROM under both launch paths and record the SDK and ROM hashes, launcher and firmware, reset method, region, installed memory and any supplied state. Include the Count bounds and adjacent device rows. VI_CURRENT can advance while the picture appears black, and the reference point for Count can change during IPL3. These two snapshot points support comparisons of the handoff and startup state. A cold-retail baseline requires a separately measured launch.

## Earlier hardware measurements

These measurements used separate diagnostic guests on an EverDrive-64 X7 with OS 3.11. They supply context for choosing a launch comparison. Accu64's boot rows use no fixed pass band from these guests.

| Comparison | Observed result |
| --- | --- |
| Ordinary SD versus staged RAM clear at US game entry | The ordinary launch retained 479,946 bytes in 184 pages that differed from an emulated zero-filled cold reference. The staged launch matched that reference across the 8 MiB comparison. Each physical image was read twice. The stage also drained preceding RDP work and moved the command cursor. |
| Ordinary SD menu jump before cartridge startup | VI_CONTROL was `00013002` with black output and an advancing beam. MI had SI pending and only DP enabled. SP was halted at PC zero. DPC STATUS was `A8`, with CURRENT zero and inherited START and END. |
| First-to-second P1 reply on one N64 with the same JP input prefix | The original cartridge took 17,985–17,989 µs over two boots. Ordinary SD took 10,055–10,056 µs over two boots. A staged X7 path with refresh suspended before repeat calibration took 17,997–18,010 µs over two boots. The earlier cartridge save and controller firmware were only partly authenticated. |

The earlier RAM comparison receipt `physical-pair-02.json` has SHA-256 `0cc270c3fe07236d516f2dcae64785864134d3bae225c32739792f3653e6c5ac`. The menu-jump observations come from `sd-peripherals-n64-01.json` and `sd-phase-n64-01.json`, SHA-256 `13894da23f4157555f23eeb4c0b27ca0a87fc39c4aa2c8b8b445b655c26bdc0a` and `2ce504c49318622aa11a158ad9728334b967f2e454a18febbf23de070681ff7e`. [Research coverage and scope](coverage.md)

## Observe the beginning of IPL3

Before the regular ELF-entry observer runs, libdragon restarts Count, clears Cause, chooses an RDRAM initialization path from RI_SELECT, clears memory, and resets several RCP registers. Its reset routine masks MI interrupts and leaves VI programming and PI domain timing registers available for later observation. To see incoming state before those initialization steps, build the optional open libdragon development header. [Stage 1](https://github.com/n64brew/libdragon/blob/e356bf3f56f7afbf7e5246329562f145965cfdfc/boot/ipl3.c) · [RCP reset routine](https://github.com/n64brew/libdragon/blob/e356bf3f56f7afbf7e5246329562f145965cfdfc/boot/minidragon.h)

The optional observer runs after the development trampoline loads
the IPL3 payload, before Stage 1 sets up its stack and devices.
It leaves a 60-byte record at SP DMEM `0x10..0x4B`. Its last
three words overlap instructions that have already executed in
the IPL3 prologue and observer. Stage 3 clears from `0x50`, the next
eight-byte boundary, and the application copies the retained
record at startup. The staged app also runs the ordinary ELF-entry
observer. Both sets of measurements come from one boot.
[Dev trampoline](https://github.com/n64brew/libdragon/blob/e356bf3f56f7afbf7e5246329562f145965cfdfc/boot/boot_trampoline.S)

| Optional ID | Observation |
| --- | --- |
| 195 | Record marker `41495032` |
| 171–181 | Original Count bracket and raw Status, Cause, RI_SELECT, VI_CONTROL, VI_CURRENT, MI, DPC and PI fields |
| 196 | VI_H_SYNC before Stage 1 |
| 197 | VI_BURST before Stage 1 |
| 198 | BadVAddr before Stage 1 |

The raw rows skip with reason 3 if the marker is absent. Compare
196 and 197 with the ordinary ELF rows 141 and 143, and 198 with
140. The ELF snapshot also has V_SYNC and LEAP controls. Each
Count span belongs to its own snapshot because Stage 1 restarts
Count. The earlier bracket includes the reads of the three new
fields. The earliest observation is after the trampoline and
preceding boot code have run.
[Console qualification](qualification.md#vi-startup-before-stage-1-and-at-elf-entry)

From the Accu64 checkout, set `LIBDRAGON_CHECKOUT` to the pinned
SDK source, `N64_INST` to the installed SDK and
`BOOT_PROBE_OUTPUT` to a new build directory.

```sh
python3 -B tools/prepare_boot_probe.py prepare "$LIBDRAGON_CHECKOUT" "$BOOT_PROBE_OUTPUT" \
  --n64-inst "$N64_INST" --project . --make make
make -C "$BOOT_PROBE_OUTPUT/app" N64_INST="$N64_INST" \
  N64_ROM_HEADER="$BOOT_PROBE_OUTPUT/boot/bin/ipl3_dev.z64"
python3 -B tools/prepare_boot_probe.py report console.txt
```

The build verifies the upstream signed trampoline byte for byte.
Use the same diagnostic ROM for each matched launch path. The
`report` command checks both markers in one USB batch and returns
both sets of words and their individual Count spans.
`python3 -B tools/prepare_boot_probe.py decode RAW_PACKET` reads
a raw record or a DMEM dump starting at offset zero. It also
supports the older 48-byte record.
[Probe builder and decoder](../tools/prepare_boot_probe.py)

The historical direct ares PIF test booted the same minimal
witness ELF under both development headers. The original header
yielded zeroed record words. The instrumented header preserved
the marker and eleven words, including a 430-Count bracket.
[Historical native packets and identities](boot-stage1-ares-smoke.json)

## RDRAM before the Stage 1 clear

The standalone boot RDRAM probe samples four 4 KiB pages through KSEG1
at physical `181000`, `367000`, `36A000` and `36C000`. It preserves
every word and a Count bracket per page. Before the page copies,
it reads the three physical words at `3675F4`, `3695EC` and
`36B5E4` in one compact Count bracket. Version 2 adds 32 bytes
for that bracket, the three samples and their post-clear controls.
The original page regions and reserved range are the same.

The decoder lists the compact samples and the page words
`36AD74` and `36CD34` under `observed_words`. The compact
`3675F4` read comes first. The later read from the `367000`
page remains available as `donor_sample.later_page_word_3675f4`.
Version 1 packets expose their page-based reading of `3675F4`
and omit the two addresses outside those pages.

Version 3 appends a summary for each page containing `362E40` or
`376D74`. Each uncached scan records the requested word, the number
of nonzero halfwords out of 2,048, and a Count bracket. The two
summaries add 48 bytes and use the existing reserved range. The
decoder exposes the words under `observed_words` and the counts
under `page_summaries`. It still reads version 1 and 2 packets.
Pre-clear values and counts are observations. The summary's
post-clear OR covers the entire page.

Version 4 captures two additional 4 KiB Expansion Pak windows,
`5345A0–53559F` and `5355A0–53659F`. The observer reads them first
through KSEG1 when 8 MiB are mapped. On a 4 MiB boot, their records
are explicitly absent and the guest skips all upper-memory accesses.
The decoder reports nonzero bytes, set bits, window hashes, and the
number of differing bits at matching offsets. It keeps older packet
versions readable. None of the pre-clear bits are pass criteria.
The SDK-clear check covers the same unaligned windows byte for byte.

The development trampoline runs first and loads Stage 1 into SP DMEM.
If RDRAM still needs calibration, the diagnostic lets the SDK map and
calibrate each chip and postpones the per-chip SDK clears. Calibration
writes to the first two words of each chip, outside the sampled pages.
For an inherited mapping, the diagnostic reads after the SDK's
capacity probe at chip bases. It reports incoming RI_SELECT and
RI_SELECT at capture so the reader can distinguish these paths.

The observer writes the snapshot only to the reserved physical range
`3E0000–3E6FFF`. Only after reading all windows does it write and read a
known pair at disjoint `36D000`. The normal SDK zero sources and
bulk-clear routine then clear around the snapshot. The application
reads back all six cleared base-memory pages, the Expansion Pak
windows when present, the three cleared words and the cleared pair. It checks two words from the loaded ELF image and
adds those controls to the packet. The early packet also retains
two words from the trampoline-loaded DMEM image. The ELF links below the first page and starts with at least
4 MiB of usable memory.

Build with the pinned libdragon source and installed SDK.

```sh
make -C tests/boot_rdram N64_INST="$N64_INST" LIBDRAGON_CHECKOUT="$LIBDRAGON_CHECKOUT"
python3 -B tools/check_boot_rdram.py report.bin --check
```

The standalone ROM sends a 24,828-byte raw USB packet. A debugger
can also read it at physical `3E0000` once the ready word at
`3E0008` is 1. The decoder checks mapping, image, initialization and
post-clear controls. The raw packet contains all four original pages
and both Expansion Pak windows when sampled. An
alternative loader can reuse the capture layout after it maps
RDRAM by keeping its code, stack and writes outside the sample
windows and preserving the report until readout.

The measurement follows the development trampoline and whichever
RDRAM setup runs on that launch path. An independent retail IPL3
handoff can leave different memory contents. The console receipt
includes flashcart, launch mode and measured power-off interval.
[Expansion Pak qualification](qualification.md#untouched-expansion-pak-windows)

[Console qualification](qualification.md#cold-rdram-before-the-stage-1-clear)

## Check PI readback used by compressed loading

ID 600 starts a 512-byte cartridge-to-RDRAM DMA into private scratch memory
and gives the PI the destination's KSEG0 address, as IPL3 does. It polls
`PI_DRAM_ADDR` during the transfer and reports the bitwise OR of the upper
bytes from all reads bracketed by busy status. The expected upper byte is zero.
If the transfer times out the result includes bit 0. A PI error or a mismatch
in either endpoint word sets bit 1. Before claiming PI, the test disables CPU
interrupts and waits for earlier DMA and I/O work to finish, with a bounded
poll loop. Skip reason 1 means PI did not become idle or held an error.
An idle pending completion interrupt does not prevent
the test from running; cleanup preserves that interrupt and restores the PI
interrupt mask and address registers. CPU interrupts remain disabled through
the test and cleanup so SDK handlers cannot race its PI accesses.
Skip reason 2 means the DMA completed
without a bracketed busy sample. The case also runs with uncompressed loading.

MAME 0.289 can echo the written high bits while DMA is busy. Libdragon's
loader uses the cursor to decide when compressed input is available, so
these bits can make it begin reading before the transfer has delivered data.
[PI test](../src/pi.c) · [MAME PI readback](https://github.com/mamedev/mame/blob/mame0289/src/mame/nintendo/n64_m.cpp#L1427)
