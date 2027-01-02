# Boot and runtime checks

[Boot and startup qualification](qualification/boot.md)

Accu64 captures the application's ELF entry, then captures the beginning of `main`. The first point shows the state that the cartridge loader hands to the application. The second shows the state after RDK's startup code and constructors have run. Both records describe the original boot when a test is rerun from the results screen. [Entry observer](../src/boot/boot_entry.S) · [Runtime checks](../src/boot/boot.c)

### Processor and FPU revision

ID 171 (`boot.cpu.prid`) observes the raw read-only CP0 PRId register.
Bits 15–8 identify the processor implementation and bits 7–0 identify
its stepping. A targeted rerun reads the register again. These fields
describe the processor revision and are shared across consoles with the
same CPU stepping. ID 172 (`boot.cpu.fcr0`) observes the raw COP1
implementation and revision register. Bits 15–8 identify the FPU
implementation and bits 7–0 identify its revision. Both raw words are
also included in capture identity.

### Flashcart identification

The startup batch includes RDK's USB cart family and Accu64's
hardware signature. Accu64 samples the cart registers immediately after
USB initialization and retains those values across test reruns. It reads
the EverDrive version register even when RDK found no USB cart. For
a V3 or X-series signature it also reads the EverDrive USB status.

| ID | Observation |
| --- | --- |
| 182 | RDK USB cart family. Values are 0 for no configured USB cart, 1 for 64drive, 2 for EverDrive, and 3 for SummerCart64. |
| 195 | Hardware signature. `ED640007` identifies EverDrive-64 V2.5, `ED640008` identifies V3, and `ED640013` is shared by X5 and X7. `55444556` (`UDEV`) identifies 64drive in regular addressing mode. `53437632` (`SCv2`) identifies the SummerCart64 interface. Zero means the detector did not recognize a signature. |
| 196 | EverDrive USB status at detection. Bit `0x1000` indicates USB power. `FFFFFFFF` means the detector did not read this status. |

An EverDrive V3 can report `ED640008` at ID 195 and zero at ID 182 when
USB is unplugged. The X5 and X7 share a version word, and an unpowered
USB interface cannot distinguish them. [Pinned RDK USB detection](https://github.com/n64brew/realitydevkit/blob/db6698d2dcf744353053bdfde152761b6e0e3275/src/usb.c#L508-L562)

Default reports the same revision fields in USB and optical results for
every cart. Interpret the raw values using the signature in row 195.
Accu64 queries them once at startup. `FFFFFFFF` means a field is unavailable.

| ID | Field | EverDrive | 64drive | SummerCart64 |
| --- | --- | --- | --- | --- |
| 197 | Hardware revision | Low 16 bits of the version register, such as `0x0008` for V3 | Hardware variant, such as `0x4100` for HW1 Rev A or `0x4200` for HW2 Rev B | Unavailable |
| 198 | Firmware version | Unavailable | FPGA configuration revision, such as decimal 203 for version 2.03 | `VERSION_GET` major/minor word, 16 bits each |
| 199 | Firmware revision | Unavailable | Unavailable | `VERSION_GET` revision word |

The queries here do not expose the loaded menu or OS version. Record it
from the cart's Device Info or About screen along with the launch method.
[64drive hardware guide](https://64drive.retroactive.be/64drive_hardware_spec.pdf#page=10) ·
[SummerCart64 N64 commands](https://github.com/Polprzewodnikowy/SummerCart64/blob/a1e7996d2cbece686820a5c785029c68514f17b0/docs/02_n64_commands.md)

On a cold NTSC EverDrive X7 boot, 182 reported 2 in the 762-row startup
batch and after `RUN 182`. The cartridge ROM write check still ran
before USB initialization and matched. ROM SHA-256
`4e61d2bece5658b509ac9226b63deb8b99e2c1879502d0fa87b03af94ea3618c`.

## Startup captures in the default ROM

The default ROM uses an instrumented RDK IPL3 with the existing signed
trampoline. The loader saves Count around its reset, each device's last
calibrated MODE command, and the contents of the sampled RDRAM pages before
zeroing. The regular ELF snapshot remains the source of inherited register
state. Startup tests consume those records before the usual device setup.
One VI sequence measures the first retraces and performs the first controller
read, then records eight callbacks from the same running VI.

| IDs | Capture or exercise | Checker for `RAW <id>` |
| --- | --- | --- |
| 1350–1352 | Canonical DPC START, alias, and NOP control, run NOP first | `check_dpc_start_entry.py --check` |
| 1353 | Shared first VI/SI capture, eight VI callbacks and six Joybus anchors | `check_boot_phase.py` |
| 1354 | First controller read, VI mailbox and both recreated warm controls | `check_boot_retrace_si.py` |
| 1355 | Runtime CP0 Count write-zero and retain arms, with saved boot observations | `check_boot_count.py` |
| 1356 | Pre-clear memory and post-clear controls | `check_boot_rdram.py --check` |
| 1357–1359 | Automatic MODE sweep, settling and alternate-access tests | `check_rdram_mode_auto.py` |
| 1360 | On-demand capture of 4,352 VI callbacks and twelve Joybus anchors | `check_boot_phase.py` |
| 2501 | Manual and automatic current trials from cold IPL3 (CRT1) | `check_boot_current.py` |

`RUN <id>` re-evaluates a saved startup result or runs #1355 again.
`RAW <id>` retrieves its packet. Select #1360 or send `RUN 1360` for the
roughly 73-second trace. It recreates the VI setup after boot, with the
menu display paused, and retains sparse Joybus anchors for measuring drift
over 256-field spans. Send `RAW 1360` before running another test. The saved
#1353 startup packet remains available. On a launcher that inherits RDRAM
already calibrated, IPL3 has no new MODE command to record, so #1357–1359
skip. If the ledger is present and the inherited device state prevents a
probe from starting, it records an unexpected skip and retains the raw
packet. A device-state error during the measurement or restoration is
scored as a failure.

The [#1504 manual current probe](memory-map.md#manual-rdram-current-and-bit-survival)
uses the retained restore command during a separate on-demand measurement
with RI refresh running after normal boot.

### Cold RDRAM current trials

#2501 reports one record per mapped 2 MiB device. The four fixed slots
identify device IDs 0, 2, 4 and 6. RDK's pinned
[`boot/rdram.c`](https://github.com/n64brew/realitydevkit/blob/db6698d2dcf744353053bdfde152761b6e0e3275/boot/rdram.c)
performs one calibration pass per device before enabling RI refresh.
Inside that pass, the manual loop counts ten byte reads at each setting
(80 possible surviving bits) and stops at the first full score or after
64 trials. The automatic loop stops at the first readback strictly greater
than the weighted target or after 64 trials. It keeps the earliest seed
with the smallest error encountered. The final automatic setting performs
its own existing readback after the sweep.

CRT1 retains the final three manual scores, including unavailable preceding
settings as null in the decoder, the target, both AUTO readbacks around the
exit, the winning seed, and the restored command and readback. The producer
saves only values computed by the original transaction sequence. Stage 1
keeps the records in its DMEM stack until it copies the mapped slots to
the reserved boot snapshot before memory clear. The existing Count,
pre-clear memory and saved MODE records keep their packet formats. The
startup service copies CRT1 before the normal tests run, so generating a
later report has no device side effects.

The result scores the installed-slot mask and memory size, probe count and
exit consistency, and agreement between the winning seed and the existing
MODE restore command. Raw scores and current codes can vary by slot and
boot. Warm launches that inherit calibrated RDRAM skip the check.

## Read the boot rows

The first instruction of the ELF observer reads CP0 Count. The observer uses the reserved kernel scratch registers and saves its words to the uncached alias of its own initialized data. After the Count bracket and register snapshot, it reads the entire linker-defined BSS through its uncached alias and records the bitwise OR of the original words. If any word was nonzero, it clears that range before tail-jumping to RDK's `_start` without a stack frame. `_start` imports the loader flags from SP DMEM and calls the constructors. The second observer runs at the beginning of `main`, before Accu64 initializes its USB or display paths. Its Count includes the BSS scan and any repair. [Pinned ELF loader](https://github.com/n64brew/realitydevkit/blob/db6698d2dcf744353053bdfde152761b6e0e3275/boot/loader.c) · [Pinned runtime entry](https://github.com/n64brew/realitydevkit/blob/db6698d2dcf744353053bdfde152761b6e0e3275/src/entrypoint.S)

| IDs | What the result measures |
| --- | --- |
| 100 | ELF-entry marker `41434254` |
| 101–138, 140 | ELF-entry Count bounds, CP0 and selected device registers, low words of SP and RA, and the loader flags |
| 139 | VI_CONTROL bits 1:0 at ELF entry. A reset-style launch leaves pixel output disabled |
| 140 | BadVAddr at ELF entry |
| 141–146 | Raw ELF-entry VI_H_SYNC, VI_LEAP, VI_BURST, VI_V_BURST, VI_X_SCALE and VI_Y_SCALE |
| 150 | Main snapshot marker `4D41494E` |
| 151–162 | Main Count bounds, selected CP0 and device registers, and RDK's memory size, TV type and reset type |
| 163–165 | Initialized data cookie, zero-filled BSS sample and constructor cookie |
| 166–168 | Equality of the runtime memory size, TV type and reset type with the loader flags read at ELF entry |
| 169 | Bitwise OR of every BSS word at ELF entry, before repair. The expectation is zero |
| 183–185 | Inherited VI_V_SYNC, VI_H_SYNC and VI_LEAP at ELF entry, also available in IDs 124 and 141–142 |
| 186–187 | CP0 Status is in kernel mode with IE, EXL and ERL clear. Config.K0 selects cacheable KSEG0 |
| 188–190 | MI interrupt sources are masked, SP is halted with its DMA queue empty, and DPC has no queued ranges, command activity or DMA |
| 191–194 | AI DMA is idle, PI and SI have no busy or error flags, and automatic RDRAM refresh is enabled |

The register assertions use the captured ELF-entry words. Raw rows retain the complete status words, pending interrupts, PI cartridge timings and changing values such as the RI refresh bank bit. Compute elapsed Count with unsigned 32-bit subtraction. The device reads occur in sequence, so Count, VI_CURRENT, pending interrupts and DMA status can advance within a snapshot. [Field order and addresses](../src/boot/boot_fields.inc) · [Result formats](results.md)

## Cartridge ROM header observations

The default suite reads the boot cartridge's ROM header over PI. The
following rows are observations in the standard text and binary reports.
Each row reads the field independently, including when run from the test menu.

| Test ID | Value |
| --- | --- |
| 601–605 | The 20-byte title, in order, as five big-endian four-byte words |
| 606 | The four-byte product code at offset `0x3B`, packed big-endian |
| 607 | The raw region byte at offset `0x3E` |
| 608 | The raw revision byte at offset `0x3F` |
| 609–610 | The CRC1 and CRC2 words stored in the header |

The title and product code retain their original padding bytes in the
exports. The detail screen shows the text alongside the raw value.
An unreadable header is reported as a skip with reason `0x04000000`.

## Cold DPC START without END

ELF-entry rows 115–118 sample DPC START, END, CURRENT and STATUS before
constructors. During early startup, the suite establishes the same idle DPC
range for each test arm. It runs a NOP, the canonical RSP MTC0 DPC START,
and the `44814000` alias in that order. Both START arms offer `42C80000`,
whose DPC address is `C80000`.

The probe records Count, STATUS, START, END, CURRENT, CLOCK, raw MI,
SP_STATUS and SP_PC before launch, at BREAK, and at least 4,096 Count later.
It checks that either START opcode sets START_VALID while END, CURRENT, and
raw interrupt bits remain steady. The NOP checks the same interval without
a START write. The suite drains the pending START after sampling each arm.
Retrieve the packets with `RAW 1350`, `RAW 1351`, or `RAW 1352` and pass the
files to `python3 tools/check_dpc_start_entry.py report.bin --check`.
[Earlier isolated cold measurements](qualification/boot.md#cold-dpc-start-without-end)

## Boot time and CPU/VI drift

Open the detail view for these observations, or run
`python3 tools/check_vi_clock.py --suite console.txt` on a Default or
`ALL` transcript. In measurement order, the four rows are

| ID | Quantity | When sampled |
| ---: | --- | --- |
| 174 | Boot CPU/VI offset, ppm | First progressive VI run, before USB and the splash screen |
| 175 | Milliseconds from IPL3 Count reset | At batch dispatch, before parking VI and running any test |
| 19 | Early CPU/VI offset, ppm | After the initial CPU and COP1 rows in ascending order |
| 65535 | Late CPU/VI offset, ppm | After the ordinary tests in ascending Default and `ALL` |

The late observation moved from #3999 to #65535. Current ROMs use
`RUN 65535` and `RAW 65535`. Archived #3999 reports and packets still
decode with their original ID and signed units.
[Suite-terminal ID allocation](development.md#add-a-test)

**#174** on NTSC and PAL uses the first and last field wraps already recorded by
[#1353 and #1354](#cold-boot-phase-and-drift). Count the VI line-2
interrupts acknowledged after the first wrap in the mailbox arm, then
add eight SDK callbacks. Each marks a field closed by the next wrap.
The original NTSC direct-boot capture spanned nine fields. The ROM counts
the actual events on each boot. The calculation adds no polling, VI
writes or wait beyond the startup probes themselves. Its wider
brackets include the boot observer's other work. The saved reading survives
`RUN 1360`, warm batches and individual reruns until reset.

**#175** includes memory setup, loading, boot probes, the splash countdown
and time spent in the menu. The origin is the instrumented IPL3 write of
zero to CP0 Count, before RDRAM setup. Earlier power-on and flashcart
delays are outside the measurement. Each batch, including a replay, takes
a fresh timestamp. An individual `RUN 175` returns the latest batch start,
or the time of that request if no batch has run.

The ROM converts nominal CPU Count ticks to whole milliseconds.
[RDK's extended counter](https://github.com/n64brew/realitydevkit/blob/db6698d2dcf744353053bdfde152761b6e0e3275/src/n64sys.c)
tracks wraps as Accu64 samples it in the menus and between tests. An
uninterrupted operation longer than 91.6 seconds between samples can
lose a wrap. Intervals when a test borrows and restores Count depend on
its accounting. The 32-bit millisecond result wraps after about 49.7 days.

See [clock units, uncertainty and drift](vi-fetch-timing.md#reading-the-clock-rows)
and [original-console results](qualification/boot.md#cpuvi-offset-and-suite-start).

## Cold boot phase and drift

On NTSC and PAL, #1353 shares its first VI setup and Joybus reads with
#1354. It records inherited VI registers at ELF entry and brackets VI
enable, the first beam step, field wrap, and raw MI.VI assertion.
It captures eight VI callbacks
and six Joybus anchors. Each anchor records the SI writes, raw MI.SI, ACK,
and the controller reply.

`RUN 1360` repeats this VI setup on either system and captures 4,352
callbacks and twelve Joybus anchors through field 4,336. The full packet supports cadence
measurements over 256-field spans. Decode either packet with
`python3 tools/check_boot_phase.py report.bin --summary`.
[Earlier phase measurements](qualification/boot.md#cold-boot-phase-and-drift)

### Timing from the relay command through IPL3

An earlier experiment used USB markers in libdragon IPL3 and Teensy clock
samples to bracket the relay-to-boot interval. The recorded intervals
include relay actuation, pre-marker boot code, and USB transport. The
experiment compared measurements with a matched libdragon development
header and applies to that launch setup.
[Historical relay-to-IPL3 measurements](qualification/boot.md#cold-boot-relay-to-ipl3)

## Cold VI mailbox and first Joybus reads

#1354 uses the same startup snapshot and VI setup as #1353. Both regions
use progressive RGBA16 at 320 pixels per line, with visible scanout and
the interrupt compare at half-line 2. The fixture fixes V_SYNC at 525
and H_SYNC and both LEAP halves at 3,093. The resulting 263-line field
takes about 783,521 nominal Count ticks on NTSC and 768,141 on PAL.
Use same-region references for timing comparisons. MPAL skips #1353,
#1354 and #1360.

SP remains halted and graphics and audio stay idle. Registration and
the first controller request start at
fixed Count offsets. Beam phase and IRQ arrival are observations.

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

Retrieve the packet with `RAW 1354` and pass it to
`python3 tools/check_boot_retrace_si.py report.bin`. For a timing comparison,
use reference packets with the same VI setup.
[Earlier cold-retrace measurements](qualification/boot.md#cold-vi-mailbox-and-first-joybus-reads)

## CP0 Count writes and deadlines

#1355 runs two arms with Count seeded at 8,192. The write-zero arm must
read back below the deadline and wait for Count to reach 4,096. The retain
arm must observe the seeded Count above the deadline and continue without
waiting. The packet also records independent Count observations from IPL3
and ELF entry. On cold NTSC boots with a valid instrumented IPL3 ledger,
#1355 requires zero in the word stored by the MTC0 Count, MFC0 Count,
SW sequence in uncached SP DMEM. A separate failure bit identifies
that observation. The runtime deadline arms and the SI cadence have
their own checks. See [SCR1](memory-map.md#count-write-visibility-during-uncached-sp-fetch)
for matched runtime probes of the same instruction sequence.
Retrieve the packet with `RAW 1355` and decode it with
`python3 tools/check_boot_count.py report.bin`.
[Earlier half-second guard measurements](qualification/boot.md#ntsc-boot-count-and-the-half-second-guard)

### Pre-field jump into cold RAM

The BCF1 follow-up uses cold #2497 selectors `0x1c` and `0x1d`.
It retains the ordinary RDK entry Count and PI status, then exercises a
controlled last read and jump before the first video field. The stock
loader, its SC64 or ISViewer initialization, and its console output run
outside the timed window. The test uses the inherited stopped VI and
pre-field refresh geometry. It leaves the oscillator and Count running.

The last dependent uncached LW reads `0xa01b2b00`. The warmed caller
waits in registers, then jumps through either cached RAM at `0x801b2c80`
or halted SP DMEM at `0xa4000800`. Both paths execute the same two
departure instructions. Their target at `0x801b2c00` stamps Count at
its first instruction and issues a cached SW to `0x801b2a00`, in the
same 2 KiB page as the primer and target. In the cold instruction arm
only the target's first 32-byte I-cache line is invalidated. The
second and third target lines and the cached caller are prefilled
in every arm. The D-cache index starts empty in every visit.

Three Count triplets retain the opening phase and Count halves,
the first target sample, and the close immediately after the allocating
store. The first sample bounds execution after the jump and initial
fetch. It gives no separate internal grant timestamp. The uncached
backing word, dirty cache tag, and unchanged adjacent words are checked
after the timed return. The raw packet also retains the PI state and
the opening and return bracket of the last LW.

The unchanged ROS1 register sampler visits separate refresh
opportunities between jump trials. The guest and decoder fit a
common period and cutoff from the marker return times and BANK values,
with separate marker visits held out. The warm-RAM landing and
phase-conditioned quiet controls remain exact checks.

The version 2 sweep on Expansion Pak systems adds two RAM-only arms
around both hinges, with warm and cold instruction-cache controls.
Systems with 4 MiB run the version 1 sweep. Before the last dependent LW,
the sampler evicts dirty RDRAM rows and reads RI's dirty mask. The mask
must be clear. The two arms exchange the first SW with a NOP three CPU
clocks later in the same warm line. They keep the target, all Count
taps and the rest of the code at the same addresses.

The grade uses the settled DPC origin to put the jump on the CPU/RCP
lattice. It rounds the DPC-aligned jump age down to a slot of 1.5 CPU
clocks. Negative age precedes the independently fitted cutoff. At slot
−2 the four-beat instruction refill begins losing admission to refresh.
The first
Count then slips by a phase-dependent whole-slot wait, and its actual
predicted residue sets the quiet store cost. In the winning I-fill arm,
the store wait stops shortening as the strobe approaches the jump. Its
hinge is at slot −14, 12 RCP slots from the admission hinge. This is
consistent with a 12-slot precharge exclusion that includes the four
beats. The first Count bracket provides the measured witness for
which path won admission.

Each visit accepts only a complete first-Count and store-duration
pair predicted at one slot allowed by the independent marker fit.
In the interior, the store bracket is 88 CPU clocks at the original
SW location and 85 when the SW is moved three clocks later. The
decoder lists each compatible slot at a boundary and retains
signed contrasts and all raw observations. It also decodes the
version 1 packet for comparison.
[VR4300 Count](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[D-cache and I-cache line replacement](https://hack64.net/docs/VR43XX.pdf#page=280)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 boot-fetch.z64 2497 1c
python3 -B tools/check_boot_fetch_phase.py mailbox.bin --check
```

[Original-console qualification](qualification/boot.md#pre-field-jump-into-cold-ram)

### Cold instruction return during an SP write

BSR1 adds #2497 selectors `0x1e` and `0x1f` for direct cold NTSC
Expansion Pak boots. The sampler primes the SP destination at physical
`0x532c80` and then the landing page at `0x432c00`. The two addresses
are in separate 1 MiB banks on the same device. The two transfer sizes
exercise 128+128+64 and 128+48 byte parcels at the same destination.
Each size has a warm and cold landing. The cold idle control replaces
the SP `WR_LEN` store with a NOP. Only the first target line changes
residency, and the neighboring instruction tag is checked in both cases.

The sampler uses the guarded DPC origin and a fresh rising RI BANK
bracket. It crosses an empty VI field before stopping scanout and
checks the unchanged DPC cursor. The primer gate opens 256 Count
after the upper BANK stamp. The launch gate opens after 512 Count
and aligns the launch triplet. A jump into the warmed NOP sled sets the
launch-to-`JALR` spacing one CPU clock at a time. Each window covers all
three jump residues. The first instruction at the target reads Count.
The launch store is the only data access from the opening triplet
through that first target read.

The guest scores the landing time and the following SP busy and
completion brackets together. The first status read follows the target
triplet and return. The sampler keeps the last busy and first idle
brackets and reads the cursor after the first idle response. The packet
also keeps the three Count triplets and their halves, the two RI
observations, and the initial cursor for the no-DMA control. Source,
destination, untouched suffix and guard checks run after the window.
The landing and SP brackets constrain the order of observable events.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 forward.z64 2497 0x1e
python3 -B tools/scope_mailbox.py select accu64.z64 reverse.z64 2497 0x1f
python3 -B tools/check_boot_fetch_sp_return.py forward.bin --reciprocal reverse.bin --check
```

[Console qualification](qualification/boot.md#cold-instruction-return-during-an-sp-write)

### First automatic refresh after the IPL3 Count reset

Build with `ACCU64_BOOT_REFRESH_ORIGIN=1` for the diagnostic IPL3.
Use a direct cold NTSC boot with the scoped ROM selection set to #1355
parameter 1 or 2. Parameter 1 adds no wait. Parameter 2 waits for
900 Count in a register-only loop before the existing Count reset.
The exact wait through the pre-reset stamp is in the packet. The
selector is in the final ROM word, outside the loader.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 refresh-a.z64 1355 1
python3 -B tools/scope_mailbox.py select accu64.z64 refresh-b.z64 1355 2
```

Stage 1 records the original automatic refresh enable store and its
posted-write readback, then reads RI_REFRESH 191 more times. It uses
the inherited H_SYNC and V_SYNC and requires stopped VI, halted SP
and idle SP DMA. It buffers the short sequence in IMEM before copying
it to the reserved loader snapshot in RDRAM. RDRAM calibration and the
refresh control word use the ordinary loader settings. The cold scope
includes the standard Count report and scores its existing reset and
deadline checks, the loader ledger, timestamp order and register
readbacks. Absolute boot times, BANK phase and the observed number of
transitions are diagnostic.

Extract the BCR1 payload from each boot and pass them in capture order
to `tools/analyze_boot_refresh.py --period LOWER UPPER`, with period
bounds in Count taken from a separate line-rate measurement. The
decoder keeps both read brackets and complete RI words. It tests for a
common period and phase on the post-reset clock, with the measured wait
restored, and with the full pre-reset Count restored. The enable-relative
comparison also allows the full enable-store/readback uncertainty.
Gaps may span multiple opportunities. A read can suppress a BANK
toggle, and the first read by itself gives no transition bracket.
[RI polling controls](refresh.md#isolated-bank-observer) ·
[Original-console qualification](qualification/boot.md#cold-ipl3-automatic-refresh-origin)

### Early refresh-divider ledger

The diagnostic IPL3 also accepts #1355 selectors 5 and 6 on direct
cold NTSC boots. They share a Stage 1 binary and use the immediate and
900-Count DMEM wait, respectively. The first Count stamp precedes
transport setup. This path omits the first banner and per-chip prints.
USB initialization follows the early measurement.
Ordinary boot uses the stock loader.

Before RDRAM is mapped, two Compare controls and the Count reset
execute at the same halted SP IMEM address. Each cut keeps two raw
Count taps on either side of the timer write. Stage 1 writes Compare
again after reset and records overall and per-chip calibration
boundaries and trial counts. The next SP IMEM leaf brackets the AUTO
write and initial readback. It preserves the inherited VI timing and
the configured RI word.

After AUTO is live, the IMEM copy leaf stages the marker code at
`0x8036d400`. The first rising BANK bracket anchors 60 visits across
three groups separated by 512 nominal horizontal periods. The warmed
marker uses fixed Count taps around a dependent RI_REFRESH read.
Each row retains the old BANK, the read result and the later BANK
confirmation. Trace stores go to halted SP IMEM, and the intervening
runways use only registers. The packet also brackets the later memory
clear and keeps the Stage 2 and ELF entry stamps. The guest checks
ledger order, Count half, device state and register values.

BCD1 version 3 appends the original CRT1 calibration record from the
same power-on. The four physical chip slots retain the manual probe
count and final bit counts, weighted target, automatic probe count and
terminal results, winning seed, and restored current command and
readback. Each attempted chip has a Count stamp after manual target
selection and before the automatic search. The stamp splits the
existing per-chip bracket into manual and automatic portions, including
their surrounding setup and restore work.

For automatic commands 29 through stop, the diagnostic saves the six
current bits already returned to the search by each MODE read. It uses
halted SP IMEM for the trial log and packs the record after the divider
markers and before startup clear. The guest checks the saved suffix
against CRT1 and the per-chip Count brackets. Observed trial counts,
currents and elapsed Count are free to vary. Compare timings within
the same physical slot and at equal trial counts, and inspect the
recorded paths before treating those measurements as equal work.

BCD1 version 4 saves the ten bytes that the manual loop already read
at each attempted code from 11 through 13. All codes execute the same
extra word stores to halted SP IMEM. Codes outside that range use a
discard slot. The boot ROM compares the retained popcount with the
original accumulator and with any overlapping CRT1 totals. It records
the first zero, first nonzero, and terminal code. A first nonzero code
above 10 confirms that codes 0–10 were zero, when all eleven ran.

The three retained cuts start before the MODE path, immediately before
the ten-sample burst, and just after its final shift loop. The last cut
excludes the conditional entropy load. These are CPU Count intervals
around the programmed path and the complete read-and-shift block,
including the diagnostic stores. The fixed observer permits comparisons
on the exact same diagnostic loader. Report each raw pattern, its bit
count and its shift iterations. The original Count reset, automatic
path, and refresh observations remain separate. The ROM grades
internal consistency and leaves the elapsed time observational.
[VR4300 User’s Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

The host fits a rate per boot from the first two groups. The last group
checks the prediction. Raw visibility, the ROS1 read-return aperture,
and BANK parity constrain the integer ordinals separately. Suppressed
toggles remain in the record. The analysis keeps both timer-tap offsets
when their pacing differs. Projections to reset, the original Count
clock and clear entry assume a constant local rate over those spans.
The ROM's guest verdict does not depend on these projections.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 divider-a.z64 1355 5
python3 -B tools/scope_mailbox.py select accu64.z64 divider-b.z64 1355 6
python3 -B tools/analyze_boot_divider.py a1.bin b1.bin b2.bin a2.bin --check
```

[Original-console and emulator qualification](qualification/boot.md#early-refresh-divider-ledger)

### IPL3 automatic MODE search cuts

On the same opt-in diagnostic loader, #1355 selectors `0b` and `0c`
produce a compact BCD1 v5 record. The ROM trains each chip using its
actual manual calibration target. It retains CRT1's manual counts,
chosen seed and restored MODE word, and the automatic search's full
sequence of six-bit decisions. Each retained sample is the second of
the two original reads. The other read still runs as settling work.
The v4 manual-byte and BANK captures remain on selectors `5` and `6`.

The automatic search and restoration use a fixed halted-IMEM image.
The selectors retain an interior cut at command 8 or 24, respectively,
at the same PCs. Count brackets cover command preparation, the MODE
store, the programmed spin, the two original reads and decode, and the
path from that return to the next iteration. Separate stamps cover
search launch, the terminal read, the decision and restoration. The
packet includes chip IDs, manufacturer and device codes, and the Count
write boundary from the original IPL3 timer cut.

The ROM checks the ordered response sequence against the actual target,
including a strict greater-than stop or exhaustion at code 63. Equal
error keeps the earliest command. The check also matches the terminal,
previous and restored readbacks against CRT1. Count stamps are checked
for order. The durations include the observer and remain measurements.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 auto-a.z64 1355 0b
python3 -B tools/scope_mailbox.py select accu64.z64 auto-b.z64 1355 0c
python3 -B tools/check_boot_auto_mode.py mailbox.bin --check
```

[Original-console qualification](qualification/boot.md#automatic-mode-search-cuts)

#### IPL3 MODE publication boundaries

#1355 selectors `0d` through `1a` append the AUB1 boundary record to
BCD1 v6. The existing opt-in loader computes the same per-chip
training targets and searches and restores the same AUTO commands.
The bracketed leaf runs from halted IMEM. It uses the original
`wait(0x100)` instruction loop in DMEM and calls the original
MI-gated MODE read routine twice. It saves both returned words
after the closing Count tap. The second word supplies the six-bit
decision, just as it does in v5.

Every selector runs the same linked leaf. Before calibration the
loader selects at most one matched slot to hold a Count read. No
slot moves the store, the wait, either read, or a consumer. The fixed
brackets mark the opening before the store, the end of the store
region, the return from the wait and the close after the second
read's decode. Only code 8 is retained for each installed chip
that reaches it.

| Selectors | Slot |
| --- | --- |
| `0d`, `0e` | Untapped and register sham before the MODE store |
| `0f`, `10`, `11`, `12` | Two and one instructions before, then one and two after the store |
| `13`, `14` | Wait call delay slot and first optional slot after the wait return |
| `15`, `16` | Before and after saving the first gated read's return |
| `17`, `18`, `19`, `1a` | Three adjacent slots at the second gated read's return, then after saving its word |

The ROM checks the halted SP setup, the selected tap's enclosing
interval, the original ordered search, the second raw word's
six-bit decision and the restoration. The marks share the early
IPL3 Count reset epoch. They retain Count resolution and the
elapsed durations remain observations. Part of each elapsed
interval includes the fixed instructions reserved for the tap sweep.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 auto-untapped.z64 1355 0d
python3 -B tools/scope_mailbox.py select accu64.z64 auto-return.z64 1355 17
python3 -B tools/check_boot_auto_mode.py mailbox.bin --check
```

[VR4300 Count, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[Original-console qualification](qualification/boot.md#automatic-mode-publication-boundaries)

### Application-side refresh budget

On the diagnostic loader, cold NTSC #1355 selectors `20` and `21`
export BCD1 v7. They retain the first loader Count, the paired
Compare controls, the Count reset and the post-reset Compare
write. The same boot contributes each chip's manual start,
automatic launch, stop and restored readback. Each manual code
records its original population and the number of shifts implied
by the ten bytes actually read. The automatic trace retains the
full v5 response stream and the weighted target. The guest checks
the path arithmetic using those inputs.

The timeline brackets refresh enable, scratch installation, bulk
clear initialization, each SP clear offer and the final drain.
Separate PI cuts mark the Stage 2 copy, program header read,
segment offers, decompressor returns and DMA waits. Decompression
may overlap the PI transfer. Stage 3 records the two cleanup
offers and the exit from the shared SP/SI drain. Optional page and
TLB snapshots are omitted in these selectors. The one boot-flags
line required by the capture runner has its own USB initialization
and print cuts after the ELF transfers.

Both selectors keep the inherited blank VI geometry and record
CONTROL, V_SYNC, H_SYNC and LEAP before reset, at refresh enable
and at the diagnostic application landing. The last wait uses
the same cached register loop in both arms, with zero or 900
additional Count ticks. The landing cut precedes the first BANK
poll. The unchanged ELF entry records a second Count after the
diagnostic landing has sampled and published the independent
ROS1 sequence. This separates the measured startup budget from
the observer cost.

The host fits fractional divider period and phase in the
application clock. It retains feasible relative ordinals between
the sparse groups and checks interleaved withheld markers against
each candidate region. The console-visible BANK fit and the
ROS1 read-return fit are reported separately. Back-projection
carries the Count-reset bounds and all feasible period boundaries,
including a wrap between adjacent opportunities.
[VR4300 User’s Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 budget-a.z64 1355 20
python3 -B tools/scope_mailbox.py select accu64.z64 budget-b.z64 1355 21
python3 -B tools/check_boot_application_budget.py a1.bin b1.bin b2.bin a2.bin --check
```

[Original-console qualification](qualification/boot.md#application-side-refresh-budget)

### Forward prediction across the loader clear

Cold NTSC #1355 selectors `22` and `23` append two pre-clear BANK
groups to the application-budget ledger as BCD1 v8. Selectors `20`
and `21` retain the uninterrupted v7 path. The loader installs the
pre-clear ROS1-shaped sampler after refresh enable and after
publishing the calibration state. It runs from warmed RDRAM and
writes 20 markers per group into the dead SP IMEM ledger. The
groups are 512 nominal 2,048-video-clock periods apart. The loader
copies the taps into the preserved snapshot before its standard
IMEM zero fill. The forward scope requires at least two complete
periods of recovery before the first clear offer.

The reset bridge and offer, drain, PI, and USB cuts stay in the
packet. The early and late samples record the same blank VI
geometry, refresh configuration and Compare value. The loader
marks its last timer write after the reset and before refresh
enable.

The ROM freezes the phase and rate constraints from the early
taps and the independent #174 horizontal-period interval. It
projects from the exact half at the wait opening, the zero or
900-Count delay, and a fixed three-Count tail to the cached
landing tap. The existing stage-landing timestamp measures the
additional loader tail. The three late BANK groups are held out
of the forecast. The ROM checks joint raw BANK compatibility and
parity between the quiet groups. The parity relationship across
the active loader interval is recorded for each feasible anchor
ordinal. The decoder also exports the ROS1 return-shape
polygons, residuals, and effective SP DMA row configuration.

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 preclear-a.z64 1355 22
python3 -B tools/scope_mailbox.py select accu64.z64 preclear-b.z64 1355 23
python3 -B tools/check_boot_preclear.py --check a1.bin b1.bin b2.bin a2.bin
~~~

[VR4300 Count, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[Original-console qualification](qualification/boot.md#forward-prediction-across-the-loader-clear)

#### Isolate the time to the wait opening

Use `analyze_boot_landing_budget.py` on independent boots of the same
loader build. It retains ordered per-code manual bit populations and
shift totals, automatic responses, selected MODE values, and separate
issue, return and drain cuts. The reset interval carries the paired
Compare bounds. Transfer overlaps stay visible in the raw timestamps.
The elapsed budget assigns each interval once, including the loader's
USB write and waits.

The comparison substitutes a separate boot's elapsed path when the
recorded search and transfer inputs match. It also substitutes the
measured enable-to-opening interval as a control for variation after
calibration. The exact inputs and signed differences are reported for
each pair. Equal manual and automatic iteration counts can still hide
different responses and different numbers of bit shifts.

For v8 and newer supported ledgers the tool also freezes the clock from
the pre-clear groups and predicts the cached landing from the observed
wait opening. The cached landing pair and the independent post-landing
BANK groups are holdouts. Report the fitting anchor ordinal and its
parity to distinguish clock agreement from BANK-polarity agreement.
An opening supplied from the measured visit establishes the fixed tail
of that launch. An opening estimated from a separate boot tests the
loader schedule. V7 supplies the timing budget and late BANK data, and
has no early BANK group to anchor that forward phase projection.

```sh
python3 -B tools/analyze_boot_landing_budget.py a1.bin a2.bin b1.bin b2.bin
```

### Cache work during the loader PI transfers

Build with `ACCU64_BOOT_REFRESH_ORIGIN=2` and select cold NTSC #1355
`24` or `25` for the cache drain ledger. Both selectors retain the
zero and 900-Count application waits and forward BANK check from v8.
Build with `ACCU64_BOOT_REFRESH_ORIGIN=1` and use `22` or `23` for the
original v8 loader.

The Stage 2 DMA starts at cartridge address `0x10001e38` and has 2,408
bytes on both IPL3 builds. The diagnostic keeps that transfer size and
RDRAM address by placing the loader's error path in cartridge ROM
after the Stage 2 image. Count separates the D-cache tag clear, the
I-cache tag clear, boot information stores, and the PI wait. Both tag
sweeps start at `0x80000000` and visit 512 tags. The D-cache covers 8 KiB
at 16 bytes per line and the I-cache covers 16 KiB at 32 bytes per line.
[VR4300 cache sizes and organization, §11.2](https://hack64.net/docs/VR43XX.pdf#page=275)

For the final compressed segment, the appendix keeps the output
address and decompressed byte count. It separates decode return, hit
writeback/invalidate, leftover compressed-range clearing, and the
existing PI wait. Both waits save the first PI_STATUS word from the
normal poll. A clear DMA_BUSY at that read bounds completion to before
the read. The remaining wall interval still includes the poll return
and any ordinary service around it. The ROM checks the transfer
geometry, timestamp order and existing phase witnesses. It exports
the intervals for comparison across independent boots.

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 cache-a.z64 1355 24
python3 -B tools/scope_mailbox.py select accu64.z64 cache-b.z64 1355 25
python3 -B tools/check_boot_preclear.py --check a1.bin b1.bin b2.bin a2.bin
~~~

#### BANK rate and PIF return phase on one boot

The current diagnostic selector `24` exports BCD1 v10, with the v9 cache
drain ledger followed by the settled SBP1 read train. Selector `25` still
exports v9. The loader records both BANK groups before the application's
startup services run. After the ELF register snapshot and the SDK's SI
acknowledgement, the warmed SBP1 sampler reads `0xbfc007fc` on 13 visits
before the boot probes or controller initialization. The normal Stage 3
boot-end operation precedes the train. Its age is bounded by Stage 3 entry
and the post-drain Count witness. The train uses read-only PIF and SI
accesses.

Use the same selected ROM on independent direct cold boots. The decoder
projects every later serial return residue through the interval from the
same-PC Compare controls. It preserves both old Count halves and reports
the first IPL3 Count only after computing those constraints. The video
rate is inferred from BANK markers in both groups. Expressing the rate in
Hz assumes the nominal master oscillator. The serial phase and signed
whole-period comparisons are observations. The guest checks the sampler
chronology, exact opening gates, idle SI and returned word.

~~~sh
python3 -B tools/analyze_boot_joint_phase.py a.bin b.bin c.bin d.bin
~~~

Selector `31` exports the same ledger and SBP1 train as BCD1 v11. It
uses the selector `24` loader path and replaces the write to CP0 Count
with a NOP at the same SP IMEM address. The loader reads back the opcode
and retains both preceding Compare controls and the following Compare
cut. The guest checks the elapsed Count across the NOP against both
preceding Compare cuts. The first IPL3 tap precedes selector dispatch.
See the [VR4300 User’s Manual, §§6.3.3–6.3.5](https://hack64.net/docs/VR43XX.pdf#page=164)
for the Count, Compare and Status registers.

Run `31` on independent cold boots with the same cartridge image and
EEPROM seed. Run `24` from the same diagnostic build as the Count-reset
control. For `31`, the decoder reports the late SBP1 residue directly in
the original IPL3 Count epoch. It computes that residue and both BANK
rate intervals before comparing the first Count tap. That tap still has
two possible Count halves. The measured residue locates the late reply
grid relative to Count. Relating that grid to an earlier reply depends
on the grid persisting across the intervening boot operations.

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 continuous.z64 1355 31
python3 -B tools/scope_mailbox.py select accu64.z64 reset-control.z64 1355 24
python3 -B tools/analyze_boot_joint_phase.py a.bin b.bin c.bin d.bin
~~~

#### Prepare interval before the Count wait

The #1355 diagnostic selectors `32` and `33` keep the continuous Count
epoch and append the prepare trace to BCD1 v12. Each leaf executes from
uncached cartridge ROM at offset zero within a 512-byte page. The two
leaves share a caller, branch layout, four observation slots, and all
memory operations. They clear the same 58-word IMEM header, set its
profile and first stamp, execute the four original VI read/store pairs,
and copy the same 38-word timer image followed by `SYNC`. Selector `32`
reads Count at entry, after the header, after the VI pairs, and after
`SYNC`. Selector `33` substitutes register-only zero writes for the two
inner Count reads. Both leaves publish the stamps after the last tap.

The first IPL3 stamp to entry includes the selector and shared dispatch.
The last tap to the existing wait includes the new trace publication
and return. The leaf fixes the store sequence. The compiler-generated
baseline and the two cartridge leaves use different absolute fetch
addresses, and the trace adds work outside the leaf. Use the original
`31` cartridge to measure the uninterrupted interval. The guest checks
the trace's geometry and order, its existing Compare controls, both BANK
groups and the settled SBP1 reads. It leaves segment costs observational.
For a delta of `d` Count, the conservative interval is `2d−1` through
`2d+1` CPU clocks because each tap leaves its Count half unresolved.
[VR4300 User’s Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 prepare-taps.z64 1355 32
python3 -B tools/scope_mailbox.py select accu64.z64 prepare-sham.z64 1355 33
python3 -B tools/analyze_boot_joint_phase.py taps.bin sham.bin
~~~

### Cartridge word service on both sides of RDRAM training

BCW1 uses cold NTSC #1355 selectors `26` and `27` with the
existing `ACCU64_BOOT_REFRESH_ORIGIN=2` diagnostic build. The
first IPL3 Count has already been saved when Stage 1 reads the
selector. The early visit runs before USB setup, Count reset,
or RI programming. The late visit follows RDRAM training and
refresh enable, before the loader's first SP clear. The loader
publishes the trace to the preserved refresh slot.

Both epochs install the same CPU loop at `0xa4001800`. Its
seven instruction body, source and destination increments,
and delay slot follow SCS1. It runs ALU, cartridge LW,
independent local SW, and cartridge LW with dependent local
SW arms. The writes land within guarded SP IMEM at `0xa4001c10`.
The initial spans read 4, 16, or 64 words from one 512-byte
page. A second start is 128 bytes before a page boundary.
Its 64- and 192-word runs cross one and two boundaries.
The visits match source, layout and trip count within each
comparison. Both epochs record the SCS1 Domain 1 tuple
and the PI and SP idle guards before scoring the stored words,
checksum, intact instruction image, and drain.

The paired Count taps retain both sides of the terminal and
drain stamps without requiring an RDRAM-resident phase sampler.
Report a one-CPU-clock uncertainty on each elapsed interval
from the two unknown Count halves. Form per-word slopes and
page-boundary contrasts separately within each boot epoch.
The diagnostic observes elapsed loop service under this tuple.
The first Count occurs after the development trampoline,
whose original copy schedule is outside these apertures.
[VR4300 Count, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 cart-early-a.z64 1355 26
python3 -B tools/scope_mailbox.py select accu64.z64 cart-early-b.z64 1355 27
python3 -B tools/check_boot_cart_word.py --check a/raw.bin --compare b/raw.bin
~~~

[Original-console qualification](qualification/boot.md#bcw1-cartridge-word-service-before-and-after-rdram-training)

### PI header slope before the first IPL3 Count

The #1355 `24` BCD1 v9 diagnostic can measure the effect of changing the
cartridge timing in the header. Use the same unselected diagnostic
image throughout. The scoped wrapper makes a standard selection footer
and substitutes the exact PI timing word for each arm.

| Arm | Header word | Change |
| --- | --- | --- |
| `base` | `80371240` | Standard header |
| `lat` | `80371250` | LAT +16 |
| `pwd` | `80371a40` | PWD +8 |
| `both` | `80371a50` | Both changes |
| `odd` | `80371241` | LAT +1 |

All other bytes, including the IPL3 code and the selected footer, must
match the reference for the capture mode. The wrapper uses the ordinary
direct-boot upload with an explicit EEPROM seed. Before powering on it
reads the whole image back from cartridge memory and checks byte-for-byte
identity. Use one shared console lease per boot and keep the normal
receiver authentication and power-off interval.

`cold` captures the existing BCD1 mailbox. `entry` boots the matching
unselected image and reads the ELF-entry PI domain snapshot using rows
130–133. Treat those register values as a separate delivery control for
the header settings. The cold BCD1 packet supplies the first pre-reset
Count, the reset bracket, calibration and PI intervals, and independent
BANK witnesses.

Compare all four perturbations with each of the two baseline boots
that bracket their cohort. The first-tap model predicts 24,192 Count for
each large single change across the original 1,008-word copy and the
development trampoline's second 1,008-word copy. A fixed cost per
cartridge word cancels in these contrasts. The analyzer retains each
baseline comparison, the LAT-minus-PWD and combined interaction, and
the first-tap difference relative to the verified emulator matrix.
It also refits the BANK clock on each boot and reports the phase of
the anchor projected back to the original Count zero modulo one line.

~~~sh
python3 -B tools/capture_boot_pi_header_slope.py prepare diagnostic.z64 arms
python3 -B tools/analyze_boot_pi_header_slope.py base-before lat pwd both odd base-after
~~~

Run `python3 -B tools/capture_boot_pi_header_slope.py capture --help` for the
scoped runner arguments. Supply the local qualification runner,
deployer and explicit console port.

[Original-console qualification](qualification/boot.md#pi-header-slope-before-the-first-tap)

### PI LAT displacement with continuous Count

Use `--continuous` with the PI header capture tool and the unselected
counterpart of the archived #1355 selector `31` ROM. The baseline
retains PI domain 1 LAT `0x40` and the treatment uses `0x50`. The
remaining ROM bytes match within each capture mode. Read ELF-entry
PI domain 1 in separate unselected boots to verify these settings.
Run baseline, LAT, LAT, baseline as independent direct cold visits.

The SBP1 train resolves the serial residue before the first IPL3
Count stamp enters the analysis. The two Compare controls verify the
unchanged Count epoch. The decoder carries both first-tap halves
through the grid index, independently fits the early and late BANK
geometry, and retains the raw rate interval alongside the fit that
uses the ROS1 response shape. It also records the response rotation
relative to Count and the projected BANK epoch. The observed slot
is relative to the settled serial grid.

The 16-step LAT change adds a modeled 24 CPU clocks per cartridge
word. Both `0xfc0`-byte copies precede the first IPL3 stamp. The
trampoline's second copy follows the early serial transactions under
study, so the report removes its 12,096-Count contribution first.
It reports a separate residual after also removing the first copy.
These are modeled adjustments to the first stamp. The in-ROM
verdict continues to grade the original BCD1 checks.

~~~sh
python3 -B tools/capture_boot_pi_header_slope.py prepare --continuous diagnostic.z64 arms
python3 -B tools/analyze_boot_serial_lat.py diagnostic.z64 request.md seed.eep \
    01-base 02-lat 03-lat 04-base --entry entry-base entry-lat
~~~

[Original-console qualification](qualification/boot.md#continuous-count-pi-lat-displacement)

### First handoff and second cartridge copy

On a Mode 2 diagnostic, select cold #1355 `4D` or `4E` for reciprocal
BFH1. Keep `31` as the continuous-Count control. The approved loader's
first editable tap is at cartridge offset `0x1040`, after its second
copy. BFH1 retains that stamp, the original-epoch SBP1 train and the two
BANK groups. Neither the serial nor the BANK fit uses the stamp as a
training input.

After the original boot records have been saved, copied synthetic code
executes in uncached SP RAM. It places the 10-word worker in low DMEM,
redirects to that worker, and reads `0xfc0` bytes from the original
cartridge addresses into DMEM starting at `0x40`. The worker redirects
to a preinstalled stub at `0x28`. The transferred bytes are verified as
data. The replay uses the original transfer width, address sequence,
startup loop, and branch-delay shape. The final target, surrounding
machine state and the observer differ from cold handoff. Report the
inferred earlier slot and subslot age as conditional on this replay.
The synthetic tap immediately precedes the first setup instruction.
The decoder also projects that instruction's slot and age using a
one-fetch offset measured by the separate short leaf.

The first stub slot alternates between a Count tap and an equal-size
NOP. A second crossover independently replaces the exit `SYNC` with a
NOP. The reported SYNC interval includes instruction fetch and observer
time. The short DMEM leaf independently replaces its fourth instruction
with Count write, Compare write or NOP. It retains both Count epochs
and the interrupt and Compare guards. See VR4300 User's Manual
§§6.3.3–6.3.4. The timed SP paths stay in straight-line SP RAM or the
fixed DMEM loops without stack accesses, and restore the SP RAM image
afterward. PI Domain 1 is recorded at the ELF entry and on both sides
of the replay. Run `0x40, 0x50, 0x50, 0x40` as separate direct cold
boots with forward/reverse replay order crossed. Replay timing, inferred
slots, and phase variation are observational. The guest verdict checks
the copy, chronology, quiet devices and timer effects.

Use `tools/capture_boot_pi_header_slope.py` with `--handoff forward` or
`--handoff reverse` for the header arms and `--continuous` for the `31`
controls. The capture helper verifies the delivered cartridge against
the requested header, reference body and scope selector.

~~~sh
python3 -B tools/check_boot_first_handoff.py \
    base-forward/mailbox.bin lat-reverse/mailbox.bin \
    lat-forward/mailbox.bin base-reverse/mailbox.bin control/mailbox.bin
~~~

### Same-boot PI LAT copy contrasts

SCL1 (#4153) runs the BFH1 synthetic CPU copy from the ordinary ROM.
The source begins at cartridge offset `0x1040` and the destination
at DMEM `0x40`. The same startup, word loop, branch delay and terminal
transfer run for 504 and 1,008 words. The entry slot alternates between
a Count tap and a same-slot NOP. The ROM verifies all copied words,
the untouched destination suffix, the installed worker and the
terminal addresses.

With PI idle, the resident caller sets Domain 1 LAT to `0x40` or
`0x50`, reads back all four timing fields and restores the previous
LAT after each visit. Each invocation runs both LAT orders. The
warmed Count gate checks the launch against the DPC origin and a
bracketed rising BANK edge. The two Count triplets resolve enclosing
CPU clocks. The tap, exit and drain stamps retain the interior
Count observations. [N64 programming manual, PI registers §27.1](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro27/27-01.html)

The original SummerCart64 profile grades bounded same-length LAT
differences, length differences at each LAT, and their signed contrast.
Default runs both orders at phase zero. Parameters 1 and 2 run all six
launch phases starting in AB or BA order. On other carts the legacy
packet still shows its functional checks and timing observations, and
the guest verdict marks the timing ungraded.

Parameters 3 and 4 opt in to the portable check for a direct cartridge
with readback tuple `40/12/07/03` (hexadecimal). They use the same CPU
word loop at four and five words with fixed cart and DMEM alignment,
a common guard after the longest copy, and a closing RI sample in the
same BANK interval. They check both orders at all six DPC phases.
The ROM scores the two LAT differences, the one-word difference at
each LAT, and their difference of differences exactly. The timing
contract uses the PI tuple and measured opening and closing witnesses.
Absolute copy and internal drain times remain diagnostic.

[Original-console qualification](qualification/boot.md#scl1-same-boot-pi-lat-copy-contrasts) ·
[Portable qualification](qualification/boot.md#scl1-portable-one-word-lat-contrast)

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 scl1.z64 4153 1
python3 -B tools/scope_mailbox.py select accu64.z64 scl1-short.z64 4153 3
python3 -B tools/check_sp_copy_lat.py raw.bin --check
~~~

### Cold horizontal epoch from SP IMEM stalls

Build with `ACCU64_BOOT_REFRESH_ORIGIN=2` and select cold #1355 `41` or
`42` for BHE1. The companion keeps the continuous Count path of
selector `31`. The loader collects the extra data after its final DMA
and before the application configures VI. It retains the inherited
`H_SYNC=2047`, keeps the SP halted and leaves automatic refresh enabled.
The observer writes neither VI nor CP0 Count.

Both orders run 48 successive programmed CPU-clock openings and six
quiet openings per group. The copied SPA1 register-only body executes at
`0xa4001800` with the entry, interior, terminal and drain stamps at
fixed slots. The warmed caller opens using Count alone. Independently
timed DPC_STATUS reads identify the RCP rotation in each group. The
3/5-clock opening and 3/3-clock closing Count triplets recover both
Count halves (VR4300 User's Manual, §6.3.3). The packet also retains the
inherited VI and DMA-idle witnesses and the original BCD1 boot ledger.

~~~sh
python3 -B tools/check_boot_horizontal_epoch.py mailbox.bin
~~~

The three groups sit approximately 0, 16 million and 40 million Count
after installation. Read the reported phase in half CPU clocks on the
original Count axis. The decoder applies the SPA1 window shape with a
free intercept and keeps the possible line ordinals, phase aliases and
open boundaries. It freezes the fit from the first two groups before
checking the third. Raw BANK samples help place the sweeps and are
excluded from the fit. The fit measures an effective stall window and
can be compared to the same ROM in an emulator. It does not identify
the oscillator startup instant independently of the SP fetch path.

[Original-console qualification](qualification/boot.md#cold-horizontal-epoch-from-sp-imem-stalls)

### Local cold SP and BANK phase

In the Mode 2 diagnostic, #1355 selectors `43` and `44` run BLH1.
The early group runs after RDRAM calibration enables automatic refresh
and before the original BCD1 preclear sampler. The late group runs after
the original landing BANK samples. Both use the same reserved uncached
stack, the warmed SPA1 launcher and the same halted IMEM body as BHE1.
The boot retains its original Count and VI timing. Both groups check the
idle device state before and after sampling.

Each group starts and ends with a twenty-read BANK cluster using the
BCD1 ROS1 read shape. In between, a separate six-phase DPC reference
identifies the CPU/RCP rotation and an eight-line pitch carries the
48 phase positions and six quiet controls. Selector `44` reverses the SP
visit order. The Count triplets, interior taps, BANK words and sampling
brackets are retained for offline comparison. The read-only BANK aim
warms the complete launcher once. Validation follows both BANK clusters
and the SP visits, so decoding the taps cannot push the next opening late.

~~~sh
python3 -B tools/check_boot_local_horizontal.py mailbox.bin
~~~

The decoder freezes both local SP fits before using the adjacent BANK
cuts. It compares raw visibility and the ROS1 response model separately
at the first, middle and last active SP line. Signed values are SP minus
BANK in Count. Each alias and interval, including those that admit zero,
remains in the result. The cross-stage affine SP fit is diagnostic.

[Original-console qualification](qualification/boot.md#local-cold-sp-and-bank-phase)

### Cold Compare and NOP near a horizontal edge

Build with `ACCU64_BOOT_REFRESH_ORIGIN=2` and select cold #1355 `45`
or `46` for CCH1. The sampler runs after the original Compare,
Compare and NOP controls and before RDRAM calibration. It keeps
CP0 Count running (VR4300 User's Manual, §§6.3.3–6.3.4), holds SP
halted and leaves inherited VI and RI configuration untouched.
It calls the existing timer cut at `0xa4001c00`, alternating the
original Compare instruction and NOP.
The destination for the four Count words is common to both arms.

The caller aims at nominal multiples of 1972 Count from 7,852,506.
Each arm sweeps 30 openings, with two off-edge visits. Selector `46`
reverses the visit order. A separate sweep calls the register-only
SPA1 IMEM image. The saved packet reconstructs the actual launch
Count, both possible halves, the four inner and enclosing cut stamps,
and the SPA1 interior taps. The compact ledger stays in the unused
IMEM gap between the automatic MODE ledger and its code until it can
be copied to the boot snapshot.

~~~sh
python3 -B tools/check_boot_compare_horizontal.py mailbox.bin
~~~

The decoder keeps the directly measured intervals separate from the
edge projections on the later BANK clock. It reports projected
coverage for the original controls and every swept visit. The
projection assumes a continuous period and phase across first RI
enable. The independent early SP taps can show fetch delay, and
unchanged SP taps alone cannot establish the position of an early
edge. For continuous Count, an isolated Compare pacing of
15/32/14 or 15/32/15 Count is accepted when the other Compare
and the NOP both show 15/30/15. The rule uses all three
adjacent intervals from the physical cut.

[Original-console qualification](qualification/boot.md#cold-compare-and-nop-near-a-horizontal-edge)

### First-seconds CPU/VI clock windows

Build with `ACCU64_BOOT_REFRESH_ORIGIN=2` and select cold #1355
`47` or `48` for BTF1. Count runs continuously from the first IPL3
stamp. CP0 Count increments every second CPU clock. The scope retains
the inherited VI program and leaves RI refresh under the ordinary loader.
[VR4300 User’s Manual, §§6.3.3–6.3.4](https://hack64.net/docs/VR43XX.pdf#page=164)

Before calibration, the CCH1 caller executes the SPA1 register body
at `0xa4001800` with SP halted. Fifty openings cover one nominal
horizontal period using an aim based on the current Count. The first
observed inside stall centers a 30-cut refinement. Two separate
openings give wider-offset references. The raw launch retains both possible
Count halves. The IMEM runner and witness use registers and SP local
memory during the pre-enable sweep. The surrounding setup reads RI.

The first post-enable cluster runs before the preclear observer and
the second follows the loader's final BANK observer. Six more start
at elapsed 0.6, 1, 2, 4, 7 and 10 nominal seconds from the first
retained IPL3 Count stamp. The long waits execute out of warmed I-cache.
Each cluster brackets the BLH1 SP sweep with quiet RI.BANK cuts. The
same six-phase DPC reads resolve the local CPU/RCP rotation, and the
actual Count triplets check every SP opening. Selector `48` reverses
the pre-enable and SP sweep directions. The guest checks acquisition,
hardware context, early and late chronology and the established quiet
timings. Oscillator estimates are observations.

~~~sh
python3 -B tools/check_boot_thermal.py mailbox.bin
~~~

The host reports local SP and BANK periods independently before
comparing signed changes, offsets and shared-period solutions. Periods
between windows are secants. A secant's range includes endpoint
uncertainty and retains every whole-line separation compatible with
the stated search range.
Differences between successive secants give signed changes in average
Count per VI tick. Each change shares the middle window's phase alias.
The result retains raw BANK intervals and the independently calibrated
read-shape model. Inherited horizontal timing defines the conversion
to VI ticks. Individual oscillator frequencies, instantaneous
curvature, time since relay closure and some whole-line separations
remain unresolved.

### Pre-enable horizontal train

BHT1 selects cold #1355 `49` or `4a` in Mode 2. The original
Compare, Compare and NOP controls run first. The diagnostic keeps the
inherited VI and RI settings and leaves Count running. It saves the
timer image before installing the pre-calibration train and restores
each word before the loader enables refresh.
[VR4300 User’s Manual, §§6.3.3–6.3.4](https://hack64.net/docs/VR43XX.pdf#page=164)

Two ten-visit passes sweep opposite directions. Each shot holds 20
consecutive Count reads in registers while fetching from SP IMEM.
The second pass uses the measured first-tap residues and offsets each
phase by half the gap to the next first-pass opening. Matched positions
exchange the aligned and word-skewed entry PCs. The remaining visits
continue reciprocal whole-line sweeps with rotating offsets until
the first net-positive interior response. Later visits then scan
around that response, with a seven-line pitch that changes the
edge residue against the SP issue grid. Both selectors run both
directions and they exchange the starting direction. The ledger
stores 128 actual launch displacements and every deviation from
the quiet gap encoding. The decoder recovers the launch, all 20
taps and the closing bookend, including shortened gaps and adjacent
redistributions.

The first two original BTF1 post-enable stages follow on the same boot.
Each includes the six DPC phase references and separate RI.BANK cuts.
The new row checks acquisition, data and chronology. Its inferred phase,
signs and rates are observations.

~~~sh
python3 -B tools/check_boot_preenable_train.py mailbox.bin
~~~

The host measures the quiet gap patterns from the blind pre-enable
passes. It reports the blind line coverage, the realized launch
residues and every anomalous cluster. A net-positive cluster is a
bounded fetch response. Its first positive interval provides a
conditional onset bracket alongside the entire cluster. Both launch
halves remain possible. The host fits response intervals under the
explicit local-period search `1971.75…1972.25` Count and retains line
aliases and separate traversal fits. Its extrapolation from the
post-enable secant is conditional on continuing that later rate.
The independent early and late secants remain available when that
condition is unresolved.

### Independent BANK calibration of the IMEM train

Select cold #1355 `4b` or `4c` in Mode 2. Both selectors acquire
the original pre-enable BHT1 train. Stage 3 replays its aligned and
word-skewed instruction bodies, dispatch, schedule, and sparse capture
at the same IMEM addresses with SP halted. The replay uses the mapped
boot sampler's uncached stack. It restores IMEM before continuing.
Both launches share continuous Count and inherited VI_H_SYNC.
RI automatic refresh is active for the replay, making RI.BANK
observable. The scope retains the raw RI and VI configuration.

The replay sits between two full SPA1 reference windows and two nearer
ROS1 BANK cuts. Each SPA1 window includes the six DPC phase references.
Those reads and the BANK reads use their own visits. The train only
samples Count in its timed bodies. The guest grades the boot,
acquisition guards, restored IMEM, layout and time ordering.

~~~sh
python3 -B tools/check_boot_train_bank.py mailbox.bin
~~~

The decoder fits raw BANK, shaped BANK, and SPA1 independently before
testing the full post-enable Count-tap vectors. Its additional combined
reference requires agreement between the shaped BANK and SPA1 bounds.
It retains distinct line and rotation aliases. A tap's response windows
are half-open on the nominal tap-minus-edge axis. The host adds delays
in CPU clocks before flooring to Count. It checks quiet and altered
visits, reports changed entry durations separately, and runs both the
common CPU return residue hypothesis and free launch-half alternatives.
The pre-enable intercept and rate are free fits. Their raw coarse and
conditional shaped projections share the same line-zero convention.
The reverse capture keeps the same model. Compare the actual reference
widths and polarity before interpreting a shaped projection. A common
offset in the physical witnesses remains unresolved.

### Held-out horizontal epoch projections

`analyze_boot_horizontal_grid_alias.py` replays the retained `4B`/`4C`
and BTF1 `47`/`48` packets. It freezes the pre-enable SP responses
and, separately, the first post-enable window. It projects each fit
onto later apertures in original Count units. The held window's
scheduled Count positions label nearby line ordinals. The late SP
stalls and BANK reads enter only the signed comparison. The output
retains raw and shaped BANK references, SP-only and joint fits,
the conditional CPU half assignments, and the raw polarity labels
from both brackets.

The fits locate observable response phases. A common shift of the
horizontal epoch can be offset by the opposite shift in both response
delays. The BANK observation also admits a transfer of delay between
the refresh and read-response stages. A calibrated length step could
measure a relative phase step. Assigning an absolute phase modulo
2,048 video clocks needs a separate physical timing anchor with a
known relation to the horizontal edge.

~~~sh
python3 -B tools/analyze_boot_horizontal_grid_alias.py mailbox.bin
~~~

### Reset and RI-enable grid transfer

Mode 2 selectors `50` through `59` retain the on-demand `24`/`31`
boot budget, Count and Compare slots, and original SBP1 transaction
train. `50`–`57` exchange a four-trip and twelve-trip independent
IMEM instruction loop across the timer slot. The two visits keep 16
trips total. Odd selectors put the longer block first. Bit 1 selects
the continuous-Count sham and bit 2 samples BHT1 on the old side of
the timer. BHT1 uses reciprocal traversals and records its realized
epochs. `58`/`59` move the same block across the ordinary RI enable
store with a fixed Count write. The loader uses the original
calibration and inherited RI/VI configuration in every arm.

Early BANK and SP measurements use the existing BHT1/BTF1 routines.
The response fit uses the epoch on its own side of the timer, then
translates it with the saved Compare and Count bridge. A separate
late launcher requests the 19.8-million-Count aperture from the
reset or sham slot before the legacy landing observer. It brackets
each BANK read through dependent return and records two transitions
without the allocation body running. Reciprocal eight-line cold
cached `LW` and register-sham visits preserve the offer schedule and
return the payload sum. All timed launch bodies run from fixed,
warmed I-cache lines. The report keeps the realized opening when the
preceding boot work extends past the requested age.

The host freezes the early BANK fit before considering the two
launch transitions. It retains raw and shaped aliases, including
the expected BANK polarity, and checks free-running, reset-relative,
enable-relative and one-missed-toggle projections. BHT1 measures a
fetch response, so its signed offset from BANK is reported with the
ordinal possibilities. Rate and phase are observational. The ROM
checks the treatment, guard data, device state and chronology.

~~~sh
python3 -B tools/check_boot_reset_grid_transfer.py mailbox.bin
~~~

### IMEM instruction service before RDRAM training

Build with `ACCU64_BOOT_REFRESH_ORIGIN=4` and select cold NTSC #1355
`2f` or `30` for EIT1. The loader has already saved its first Count
on entry. The diagnostic reads the ordinary scope selector and stages
an original CPU loop in unused SP IMEM before USB setup, the Count
reset, or RI initialization. The SP stays halted. The early arm
observes RI and VI without reprogramming them. Once RDRAM is mapped,
the loader publishes the IMEM ledger before the ordinary IMEM clear.
Both late arms install the same loop image at `0xa4001800` and seed
their operands afresh in disjoint IMEM at `0xa4001f00`.

Every taken iteration issues 16 instructions. The three forms use
the same address and dependency schedule with ALU operations, two
local loads plus two local stores, or the local operations and a
MULTU with both halves used. Each form runs for 8, 128 and 192
trips. The reciprocal selector reverses the visit and late-arm
orders. The ROM grades trip, product, operand, guard and restoration
witnesses. It retains entry, terminal, drain and caller timestamps
separately.

The early caller runs from uncached IMEM and preserves the raw Count
taps with unresolved halves. The warmed late caller supplies the
recognized 3/5 and 3/3 clock triplets to recover both opening and
closing halves. The late fixture records the DPC origin, stops
scanout, sets `H_SYNC=0x7ff`, and uses matching LEAP `0x07ff07ff` and
an empty vertical window. A fresh rising BANK bracket controls the
shared refresh guard for each visit. The paused arm restores automatic
refresh before the 45 ms recovery interval.

The host fits slopes from the loop entry and terminal stamps and
carries their Count uncertainty. At the late waveform, the short
independent ROS1 and SPA1 period bounds and the retained BANK brackets
enclose the number of possible horizontal opportunities. The early
raw VI and RI registers describe its inherited waveform. Its Count
taps lack a trained BANK phase reference. The early opportunity upper
bound is conditional on the settled 2047 period. Timing slopes and
opportunity counts are observations.

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 imem-forward.z64 1355 2f
python3 -B tools/scope_mailbox.py select accu64.z64 imem-reverse.z64 1355 30
python3 -B tools/check_boot_imem_throughput.py --check forward/mailbox.bin reverse/mailbox.bin
~~~

### DMEM data turns before automatic refresh

BST1 uses the existing `ACCU64_BOOT_REFRESH_ORIGIN=4` loader and the cold
NTSC #1355 scope. Select `34` for forward order, `35` for reverse order,
or `36` for the state-only control. The loader measures after calibrating
and checking the mapped chips and before its ordinary AUTO enable.
The SP stays halted. The sampler occupies the DMEM workspace released
by the loader's last MODE call, with the stack and ledger in disjoint
SP memory. All timed RDRAM data addresses are within the first verified
chip, in the four-word block starting at physical `0x001ff800`.
The block can be initialized and cleared as ordinary cold scratch.

One visit at a time stages the same five operation slots at the same PC.
The access order is SW +4, LW +4, SW +0, SW +0. Moving one independent
slot from the tail to the SW-to-LW gap keeps the loop work fixed.
The sweep crosses the two schedules with one or ten groups, all-zero or
all-one data, and installed RDRAM, local DMEM or register operands.
The branch delay slot checks the loaded word, and the independent slot
accumulates the preceding check. Two untouched guard words surround
the operands. The state-only selector takes the same device snapshots
and enables refresh without installing or running the sampler.

The opening Count precedes the first SW. Completion follows the last
iteration's branch and delay slot. Separate taps bound SYNC and a
dependent use of the explicit LW +0. This separates group timing from
the ordered drain of the final store. Count's two-CPU-clock resolution
leaves the sub-Count opening unresolved. The matched reference is the
same linked DMEM PC and pre-AUTO RI state, with raw configuration and
BANK carried in the packet. The parked DPC check retains START, END,
CURRENT, command status and the buffer, TMEM and pipe counters. Cold
boot can leave PIPE_BUSY set and its counter advancing with no valid
command range. The ROM grades the device guards, preserved
configuration, loaded words, guard words and tap ordering. Absolute
durations and signed differences are observations. The VR4300 manual
describes the write buffer and half-rate Count. SYNC occupies a matched
compatibility slot and the dependent read establishes ordered completion.
[§4.9](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[§6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[Chapter 16, SYNC](https://hack64.net/docs/VR43XX.pdf#page=524)

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 bst-forward.z64 1355 34
python3 -B tools/scope_mailbox.py select accu64.z64 bst-reverse.z64 1355 35
python3 -B tools/scope_mailbox.py select accu64.z64 bst-idle.z64 1355 36
python3 -B tools/check_boot_sp_data_turns.py forward/mailbox.bin reverse/mailbox.bin idle/mailbox.bin
~~~

#### Factored store and load slots

The BST1 factorial extension uses cold #1355 `37` and `38` for
installed RDRAM and `39` and `3a` for local DMEM. The second
selector in each pair reverses the visit order. The guard words,
calibrated first-chip scratch and halted-SP DMEM execution site are
the same as BST1. The normal diagnostic MODE and RI witnesses and
the `36` state-only control still use the pre-AUTO boundary.

The sweep independently enables the first SW, the LW and both
trailing SWs. It runs all eight combinations for one and ten groups
with input `0x3956a7c8`. Register instructions occupy disabled
slots. The load-only combinations prefill +4 with the expected
word. The dependency check in the branch delay slot and the ordered
drain remain fixed. A separate LW +0 drains each body that
uses memory. The all-register arm has a register drain.

The main sweep places two inert fetches between the opening MFC0
and the first operation. Companion cases preserve BST1's adjacent
opening for the register-only, lone SW and full group. Moving the
independent group slot ahead of LW gives the one-slot gap arm for
the SW/LW pair and the full group. All cases retain the same loop
slot count and branch sites. The packet carries the pre-call Count,
opening, completion and separate drain cuts. The observed interval
from the pre-call tap includes dispatch into DMEM.

The decoder publishes signed marginal and interaction terms within
each boot and visit order. It flags comparisons that cross the memory
and register drain paths. The qualified ROM grades the data, state
and timestamp order. Elapsed Count and signed timing remain
observations because the pre-AUTO CPU/RCP subphase is unresolved.

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 bst-factor-ram.z64 1355 37
python3 -B tools/scope_mailbox.py select accu64.z64 bst-factor-local.z64 1355 39
python3 -B tools/check_boot_sp_data_turns.py ram/mailbox.bin local/mailbox.bin
~~~

#### Read-only absent-memory control

CAR1 uses cold NTSC #1355 `3b` or `3c` on an 8 MiB retail
configuration. It measures after ordinary population detection and
calibration and before AUTO refresh. The loader checks the RCP
revision, the four calibrated MODE command witnesses and the
read-only TYPE registers of four installed and three absent
selectors. It then verifies zero data at the unmapped SAM1 address
and its neighbors with a nonzero guard in the installed alias.
It restores the original installed words before the ordinary
refresh enable.

The fixed CPU stream at `0xa4000428` uses the halted SP DMEM
workspace. The LW at `0xa400044c` reads KSEG1 `0xa0be0804`,
installed `0xa03e0804`, local `0xa40004c0`, or runs a register
sham. These stages issue only reads to the absent region. The
predecessor slot selects a register instruction or an SW to the
separate DMEM word at `0xa40004bc`. Two inert instructions follow
the opening Count read, and three separate slots precede use of
the load result. The independent drain reads the DMEM store word
in all cases. The selectors reverse the visit order of the
one-group and ten-group cases.

The ROM grades the population, payload, guard, restore and Count
ordering witnesses. The raw pre-call, opening, body-close and drain
cuts carry the fixed-PC and pre-AUTO references. The decoder reports
signed load and predecessor interactions per boot. The CPU/RCP
subphase remains unresolved in this pre-refresh state, so timing is
diagnostic. The ordinary loader and BST1 state-only selector `36`
retain their independent paths.

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 cold-absent.z64 1355 3b
python3 -B tools/check_boot_sp_absent_read.py forward/mailbox.bin reverse/mailbox.bin
~~~

#### Store-to-load word alias

The BST1 word-alias scope keeps the ten-group buffered loop at
`0xa4000428` and runs during the same pre-AUTO first-chip window.
Cold #1355 `3d` and `3e` use the low word of the read beat in
forward and reverse order. Selectors `3f` and `40` use the high
word. Each cartridge captures 24 visits. In each lane, the load
address stays fixed as the store changes location.

| LW lane | LW physical | Same-word SW | Other word in beat | Same lane in other beat |
| --- | --- | --- | --- | --- |
| Low | `0x001ff808` | `0x001ff808` | `0x001ff80c` | `0x001ff800` |
| High | `0x001ff80c` | `0x001ff80c` | `0x001ff808` | `0x001ff804` |

The two beats sit in the same aligned 2 KiB page. Every placement
runs the register sham, SW only, LW only and SW/LW, both adjacent
and with an independent instruction between the two operations.
The loop length stays fixed. Each quartet starts with the same four
distinct RAM words. The read-only arms get the original loaded
word and the overlapping pair gets the stored word. A branch delay
slot checks each result and the later backing reads check the first
store and all untouched words. The high guard at `0x001ff810` serves
as the fixed dependent read after the body in every arm.

The opening Count has two independent instructions ahead of the SW
slot. The packet retains the pre-call Count, both body endpoints,
the drain interval and the surrounding RI and RCP state. The ROM
grades the data, guards and bracket order. Elapsed Count and the
signed SW/LW interaction `both − SW − LW + sham` are observations
within each lane, gap and boot. The pre-AUTO setup has no resolved
sub-Count origin. The word-alias cartridges use the existing mode 4
diagnostic loader. Ordinary startup keeps the stock path and the
`36` selector remains the diagnostic's state-only control.
[VR4300 User’s Manual §4.9](https://hack64.net/docs/VR43XX.pdf#page=120)
· [§6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 bst-low-forward.z64 1355 3d
python3 -B tools/scope_mailbox.py select accu64.z64 bst-low-reverse.z64 1355 3e
python3 -B tools/scope_mailbox.py select accu64.z64 bst-high-forward.z64 1355 3f
python3 -B tools/scope_mailbox.py select accu64.z64 bst-high-reverse.z64 1355 40
python3 -B tools/check_boot_sp_data_turns.py cold-low-forward/mailbox.bin cold-low-reverse/mailbox.bin
~~~

### IPL3 Count across power cycles

A parked cold scope accepts USB command `C` and replies with a single
big-endian CP0 Count word. The host brackets that read with its request
and reply timestamps. The command runs after the cold packet has been
saved and samples the running counter without changing it.

For #1355 power-history captures, use the same BCD1 selector and
ROM on both sides of the power cycle. Keep both boots under one
bounded console lease. The runner records the departing Count just
before the off request and brackets the power commands with the
controller board's ordered reply. It timestamps the first guest USB
line on the arriving boot. The board reply establishes command
processing, while the relay voltage remains unmeasured.

The analysis compares zero-at-power-on, a retained Count and a
continuously advancing Count against those transport brackets. It also
projects the BANK phase back to original Count zero and to the first
IPL3 tap. Supply independent blank VI line-period bounds so the first
two marker groups must fit an admissible line spacing before the
withheld third group is checked. USB timestamps and late live Count
samples stay separate from the early marker fit.

```sh
python3 -B tools/analyze_boot_count_power.py --period 1971.96879 1972.02418 pair-a pair-b pair-c
```

[Original-console qualification](qualification/boot.md#ipl3-count-power-history)

### IPL3 debug transport before the Count reset

The same diagnostic loader supports #1355 selectors 3 and 4 on direct
cold NTSC boots. Both run the original USB detection. Selector 3 emits
the first `Libdragon IPL3` banner. Selector 4 calls a no-op in the same
indirect call slot. Later loader messages and the usual Accu64 reports
still use the detected pipe. Select the profiles from one built ROM so
only the final selector word differs.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 boot-print.z64 1355 3
python3 -B tools/scope_mailbox.py select accu64.z64 boot-sham.z64 1355 4
python3 -B tools/check_boot_count.py raw.bin
```

The BUT1 packet embeds the ordinary Count report. The original first
and pre-reset stamps enclose the selector read, raw PI domain registers,
USB initialization, and the banner or sham call. Adjacent Count reads
in the cartridge wrapper expose stamp overhead. The no-print arm
measures the dispatch and return overhead at the banner call site. It
does not disable the USB pipe. The pipe value is the result of
initialization before the banner runs. The report keeps each interval
and the residual after removing the two call brackets. These use the
free-running pre-reset Count anchor rather than a runtime phase origin.
The guest checks the original Count behavior, the selected call target,
and timestamp ordering. USB service and arrival times remain diagnostic.
[VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

### Uncached IMEM Compare return

BCT1 uses #1355 selectors 7 and 8 on direct cold NTSC boots with the
stock IPL3. It runs the BCD1 timer cut at `0xa4001c00`. Four NOPs
precede the first MFC0 Count. The MTC0 occupies offset `0x18`, and the
four uncached Count taps are stored after the timed instructions. The
two Compare cuts use the original IMEM trace slots. The independent
Count cut changes the destination CP0 register at the same write slot.

The fixture halts SP with both DMA slots idle, parks DPC and crosses an
empty VI field before stopping scanout. A fresh guarded DPC origin and a
rising RI BANK bracket locate the warm caller's JALR. The gate covers
all six launch residues, including both Count halves. Each visit
retains the achieved phase, BANK bracket, SP state and all four IMEM
Count readings. Selector 8 reverses phase and treatment order.

Both Compare cuts grade the adjacent Count deltas together as
`[15, 30, 15]` and independently check the complete return. From the
last cached opening tap to the first cached closing tap, the expected
interval is 480, 479, or 478 CPU clocks for launch residue 0, 1, or 2
modulo three. The two surrounding triplets decode the Count halves
without using the inline Compare taps. Count has its own epoch after
the timer write. That arm checks a 15-Count pre-write span, a first
post-write value of zero, and 14 Count between the post-write taps.
The decoder reports its closing half and elapsed clocks since the
zero seed.

Selectors `0x09` and `0x0a` cross the four original SW slots, each
single omission, and four register-only slots, at matched low SP
addresses in DMEM and IMEM. They use the same warmed caller address
and uncached entry. The caller reads the closing triplet into spare
registers before saving the four original timer samples. Both orders
grade the realized phase, adjacent taps, full call, and exact written
and untouched words. The zero-store controls take `453 - phase % 3`
CPU clocks in either bank. The decoder reports each variant relative
to the four-store visit at the same phase and destination.
[VR4300 User's Manual §§6.3.3–6.3.4](https://hack64.net/docs/VR43XX.pdf#page=164)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 compare-a.z64 1355 7
python3 -B tools/scope_mailbox.py select accu64.z64 compare-b.z64 1355 8
python3 -B tools/scope_mailbox.py select accu64.z64 stores-a.z64 1355 9
python3 -B tools/scope_mailbox.py select accu64.z64 stores-b.z64 1355 a
python3 -B tools/check_boot_compare_return.py forward.bin reverse.bin --check
```

[Original-console and emulator qualification](qualification/boot.md#uncached-imem-compare-return)

### First direct PIF read after the IPL3 Count reset

A cold selection of #559 parameter `0x28` captures an idle
LW from `0xbfc007fc` before Accu64's normal startup SI probes.
The capture runs after the normal ELF and runtime observations.
RDK's Stage 3 has completed the boot-end PIF write and drained SI.
The SDK constructor has acknowledged SI. The scope keeps inherited
video and refresh, issues no Joybus transaction, and restores CPU
Status after sampling. The packet records raw SI_STATUS and MI
around each access, the inherited device state, and the Count
ledger saved by IPL3.

The pinned RDK IPL3 writes zero to CP0 Count in Stage 1, before
RDRAM initialization. The observer uses that post-reset timebase
with no subsequent Count writes before sampling. The ledger's
earlier Count reads describe the reset point. This boot configuration
does not give the absolute Count phase of a retail IPL that retained
its original Count.
[Pinned RDK IPL3 source](https://github.com/n64brew/realitydevkit/blob/db6698d2dcf744353053bdfde152761b6e0e3275/boot/ipl3.c) ·
[Accu64 IPL3 ledger](../patches/rdk-ipl3.patch)

One first read and two reciprocal passes over six settled starts
use the same warmed LW PC and dependent use. Later starts are
gated at least 8,192 Count after the previous close and spread
through the 48-Count period. Count triplets retain the CPU half
at the issue and closing taps. The closing tap measures execution
after the dependent instruction and supplies the observable
reference for the PIF return cadence. The absolute residue varies
across cold starts of this ROM. The ROM checks the cadence within
each boot and the settled lower bound from SIR1. It reports any
additional whole periods in the raw timing.
[VR4300 User's Manual §§4.6.7 and 6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sbp1.z64 559 28
python3 -B tools/check_si_boot_phase.py mailbox.bin --check
```

[Original-console qualification](qualification/boot.md#sbp1-first-direct-pif-return-phase)

#### ELF-entry control and direct read

The stock RDK path resets Count in Stage 1 and finishes normal SI boot-end
handling in Stage 3. Cold NTSC `0x29` and `0x2a` add a bracket at ELF entry,
after the inherited register snapshot and before the BSS scan and SDK
initialization. Both arms warm the complete instruction path and check
SI_STATUS and MI before and after the bracket. `0x29` takes a three-CPU-clock
control bracket with a register move. `0x2a` loads the ordinary PIF RAM word
at `0xbfc007fc` and uses the result before taking the closing stamps. The
word must be zero, SI must stay idle, and the reply must take longer than
the register operation. Neither arm writes SI or starts Joybus. Both run
the original late exact-gate check after SDK startup.

The v3 packet retains the first IPL3 Count and the single taps on either
side of Count reset. The old tap feeds a DMEM store before the reset
instruction. Its missing half and the interval through that store leave
the physical reset bridge unresolved. From ELF entry onward, the triplets
resolve both Count halves. The decoder reports full opening and closing
intervals to the first late read and the range from the single post-reset
tap. The raw first-stamp-relative close is
`(2 * (before_reset - first) + 2 * close_count + close_half) mod 96`.
That projection omits the unmeasured reset segment. Compare it between
original hardware and emulators using the exact same selected ROM. The
early-to-late phase overlap and differences between cold boots are
diagnostic. The ROM grades the guarded reads and the late cadence within
each boot.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sbp-control.z64 559 29
python3 -B tools/scope_mailbox.py select accu64.z64 sbp-entry.z64 559 2a
python3 -B tools/check_si_boot_phase.py mailbox.bin --check
```

#### Continuous clock across the Stage 1 Count reset

Build with `ACCU64_BOOT_REFRESH_ORIGIN=3` and select cold NTSC #559
`0x2b` for the DPC CLOCK sampler or `0x2c` for its register-only
control. Both use the same fixed CPU leaf in halted SP IMEM at
`0xa4001c00`. The requested path performs the real Stage 1 Count
reset there. The adjacent old Count read and DMEM store, Count write,
and new Count read and store are identical across treatments. The
clock arm has two DPC CLOCK reads in each Count epoch, each bracketed
by Count reads. The control patches only the four DPC reads to
register moves. The signed development trampoline, original first
Count stamp and Stage 3 SI boot-end operation are shared.

Both scopes retain the ELF-entry PIF read and the settled SBP1 phase
sweep. The decoder intersects the four cross-reset DPC intervals,
allowing for one DPC tick of endpoint quantization and both Count
halves. It reports CPU clocks from the old Count actually stored to
the effective zero epoch and from the initial IPL3 stamp to the first
PIF close. The two DPC reads in each epoch must show that the clock is
running. The absolute interval is diagnostic. The preceding Count to
following Count brackets include the uncached instruction path and
the DPC bus reply, which leave uncertainty about when each CLOCK read
sampled the counter.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sbp-clock.z64 559 2b
python3 -B tools/scope_mailbox.py select accu64.z64 sbp-control.z64 559 2c
python3 -B tools/check_si_boot_phase.py mailbox.bin --check
```

#### Matched cold Count reset and uninterrupted control

With the same opt-in loader, select #559 `0x2d` for the reset arm
and `0x2e` for the uninterrupted arm. Both keep the first IPL3 tap
and copy the same leaf to `0xa4001c00` while the RSP and its DMA are
idle. Both stage register operations in the DPC read slots, load
both candidate reset instructions from cartridge, and store one at
the fixed Count write address. The reset arm executes `mtc0 $zero,$9`.
The uninterrupted arm executes `or $zero,$zero,$zero`. The surrounding
Count reads and DMEM stores share their addresses and operands.

Both defer boot USB setup until the Stage 2 identity line, after
loading the ELF segments. Stage 3 still issues and drains the normal
SI boot-end acknowledgement. The ELF-entry hook checks SI_STATUS
and MI before the same safe PIF read as the other SBP1 scopes. A
second anchor is the first settled PIF reply after runtime startup,
with a Count triplet at each end. The paired scopes run this one
ungated late read, so it works through Count rollover. Use the
ordinary SBP1 phase sweep for scheduled openings.

The opt-in loader's PI selector timeout uses a Count difference.
The remaining loader waits poll device state. Compare is written
with zero in both arms and its interrupt is masked through the late
anchor. On rollover it can pend without dispatching. Stage 2, Stage 3,
the ELF entry hook, and the SDK path to the late anchor leave Count
free-running after the selected slot. See the [VR4300 User's Manual,
§§6.3.3–6.3.5](https://hack64.net/docs/VR43XX.pdf#page=164).

The decoder shows the raw Count and resolved close half at both SI
anchors. It reports circular residues in `[-48, 47]` CPU clocks.
The uninterrupted first-to-close interval uses unsigned Count
subtraction before doubling and shows both possible first-tap
halves. The reset arm's raw first-relative projection adds twice
the old Count difference to the close in the new epoch. The two
projections use the observed values directly. Absolute residues,
first-relative residues and ELF-to-late phase differences are
diagnostic. The guest grades the selected slot's ledger, ordered
stamps, safe device state, returned word and minimum late read time.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sbp-reset.z64 559 2d
python3 -B tools/scope_mailbox.py select accu64.z64 sbp-unbroken.z64 559 2e
python3 -B tools/check_si_boot_phase.py mailbox.bin --check
```

## Attended physical Reset witness

RIT1 (#4057) is on demand and requires a ROM with a
matching scope footer. It is excluded from Default and ALL.
Select `0x01` for a no-watch reset with CPU interrupts
masked and Cause.IP4 polled. Select `0x02` to use the SDK's
PRE-NMI handler. Select `0x03` for a local application watch
rehearsal with no physical Reset. Select `0x04` for the
first IPL1 SP_STATUS load, `0x05` for a return-only call
in the stock IPL2 IMEM copy, or `0x06` for one unsigned
multiply call in that same copy.

The reset modes blank VI, verify halted SP and idle DMA, and
emit `ACCU64/1 RITREADY` with a generation token. The attended
TAS-Mini runner waits for that line before pressing Reset once
inside the direct-SC64 lease. The guest writes a guarded record
in the application NMI buffer below the loader's RDRAM clear
and uses an 18-second guest timeout. The polled control keeps
the last low and first high Cause.IP4 checks bracketed in
Count. The SDK control retains its callback Count and the
interrupted application EPC. Both can retain alternating
value/complement Count checkpoints after PRE-NMI.

On warm application entry the scope consumes the token once.
It retains the boot type, eventual ErrorEPC, most recent
valid checkpoints and the loader's Count samples on both
sides of its explicit reset. When a checkpoint survives, the ROM
requires the guarded first IPL3 tap to advance by strictly less than
the 18-second fixture budget. This is the supported warm capture
window and is shorter than half a Count lap. Unsigned subtraction
handles a natural rollover. Bit `0x08` of the RIT1 flags records a
forward interval when a jump to zero cannot fit the same window.
Bit `0x10` records an indeterminate interval when the first stamp
could also follow a jump to zero, including a natural rollover.
Without a valid checkpoint the scope grades the other reset witnesses
and leaves Count continuity unobserved. The later loader Count write
and the application ErrorEPC snapshot remain separate observations.
[VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

The application watch uses the regular exception vector at
`0x80000180` for one read of SP_STATUS. Its first instruction
reads Count. It records Cause, EPC and Status, disarms the
watch and returns to the authored load. The ROM checks
that the read completed and that the vector and watch
registers were restored. The VR4300 routes NMI through the
fixed bootstrap vector with BEV and ERL set. IPL1 clears both before
its first SP_STATUS read, so `0x04` can capture that Watch at the
regular exception vector. The handler reads Count before any store,
records Cause, EPC, Status and Config, clears WatchLo, and resumes
at the interrupted EPC. The original `0x01` and `0x02` arms keep
Watch disabled. [VR4300 User's Manual §§6.4.6 and 6.4.17](https://hack64.net/docs/VR43XX.pdf#page=185) ·
[Nintendo's PRE-NMI sequence](https://ultra64.ca/files/documentation/online-manuals/man/developerNews/news-05.html)

The call visits take the Watch on IPL2's first DPC_STATUS load after
the stock PIF ROM lock write. They use the existing uncached IMEM
copy and one fixed uncached RDRAM caller. The control branches directly
to the same routine's return instruction. The active visit enters
the unsigned multiply leaf with fixed synthetic operands and guarded
RDRAM result words. The caller saves the registers the leaf can modify,
including HI and LO. Count brackets the call through the first
return instruction in the caller. This aperture includes instruction
fetch and publication stores. Its elapsed Count is an observation
under the fixture's documented setup. It does not time the original
boot call or the IMEM copy. [IPL1 and IPL2 sequencing and arithmetic ABI](https://github.com/decompals/N64-IPL/blob/main/src/pifrom.s)

### First IPL1 Watch vector residency

#4057 selectors `0xd8`–`0xdb` observe the first SP_STATUS read at
`0xbfc00018` after an attended Reset. Both arms use the same bytes
and address at the regular Watch vector. `0xd8` and `0xda` invalidate
the first instruction line. `0xd9` and `0xdb` leave it filled.
Selectors `0xda` and `0xdb` invert the order of the two ordinary
Watch controls that run before the Reset.

The fixed primer records the vector tag and a separate guard tag
immediately before the timed path. The warm wait and handler use
disjoint instruction-cache indices. The handler reads both tags again
after the vector's Count taps. The post-entry vector tag includes any
fill during redirection. The independent guard line checks whether its
fill survived the bootstrap to the Watch. [VR4300 cache states and refill](https://hack64.net/docs/VR43XX.pdf#page=281)

The no-IRQ wait retains alternating Count/complement checkpoints.
Its warmed straight-line path takes three Count samples three
instruction slots apart before a branch-free run. At an aligned
ErrorEPC in that run, the third sample and its Count half give the
last issue witness. The fixed instruction distance gives the restart
epoch relative to that sample. The first vector instruction reads
Count, followed by two additional taps. An undisturbed vector
triplet resolves the final half. A disturbed triplet leaves a
one-clock bracket.

Restart sites near a Count sample or loop branch keep their raw
witnesses. The packet separately classifies the checkpoint prepare,
store and commit regions and retains their raw stamps. The first
vector Count remains the endpoint for every
arm. [VR4300 ErrorEPC](https://hack64.net/docs/VR43XX.pdf#page=179) ·
[VR4300 NMI behavior](https://hack64.net/docs/VR43XX.pdf#page=185)

The ordinary control uses a matched watched SP_STATUS load at a
known three-slot distance from the last issue sample. The guest
checks that the invalidated line takes longer, that the load resumes,
and that the Reset arms preserve their tags, Watch address, nonce
and qualified checkpoint. The Reset duration remains observational.
[Console qualification](qualification/boot.md#first-ipl1-watch-vector-residency)

#### Read-only PIF divider witness

Selectors `0xdc`–`0xdf` use the matching invalidated and primed
Watch vectors. The mode bits retain the local Watch controls and
select forward or reverse serial openings. One resident sampler
runs before the no-IRQ PRE-NMI wait. The same body runs again after
the first IPL1 Watch has captured the original Count triplet and
cache tags. The handler preserves the live registers and reissues
the original SP_STATUS read.

Each train reads the non-command PIF RAM word at `0xbfc007c0`.
The first dependent close anchors the shared Count phase gate.
Six subsequent reads sweep the six realized CPU-clock opening
phases. Each quiet gap is at least 8,192 Count. The sampler keeps
the opening and dependent-close triplets and the surrounding SI
and MI state. It discards the load data.

The grader intersects the close phases using the measured Count
halves. An unresolved half contributes its two adjacent phases.
The decoder projects the last wait sample, clean restart and
first vector onto both observed grids in the original Count epoch.
It retains joint alternatives and the signed restart-to-vector
interval. Grid agreement is observational across Reset. The
reference is the CPU-visible dependent close, which includes the
fixed measurement-path offset from the underlying serial edge.

[Console qualification](qualification/boot.md#first-ipl1-watch-pif-divider-witness)

##### First warm PIF read delay

Selectors `0xe0`–`0xe5` use the same Watch and first PIF load
addresses. Each pair alternates an invalidated and primed vector
with the forward opening order. The pairs insert 0, 576 and
1,152 CPU clocks after the quiet interval and before the first
post-Watch load. Both the pre-wait train and every later load
remain controls. The first Watch Count and cache tags are saved
before the delayed visitor runs.

The copied sampler warms the entire code window, reads its delay
setting before the timing anchor and spins in a cached two-slot
loop. The Count triplets on either side check the realized delay.
A first-read service penalty moves the close along with the
opening. A fixed recovery deadline holds the close while the
issue-to-close time shrinks until the settled service time takes
over.

The decoder reports the 96-clock candidates for both trains and
preserves Watch-to-issue and Watch-to-dependent-close intervals
when a Count half cannot be resolved. ErrorEPC and the last wait
triplet locate an inferred restart within the uninterrupted wait
runway. With that anchor, every close must admit the restart's
96-clock residue. The first early close cannot predate +24,864
clocks from restart. An issue at least 24 periods ahead must
close on that edge. Later offers can close on subsequent periods.
The first Watch and warm recovery remain independent observations
when the restart aperture is ambiguous. The fixture measures
CPU-visible events. The electrical Reset pin is outside its timing
reference.

[VR4300 branch delay, §4.2](https://hack64.net/docs/VR43XX.pdf#page=94) ·
[VR4300 Count register, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[Console qualification](qualification/boot.md#first-warm-pif-read-delay)

##### First warm PIF return by address

Selectors `0xe6`–`0xea` keep the invalidated Watch vector and use
one fixed cached LW and dependent consumer. The first target is the
non-command PIF RAM word, the ordinary boot ROM address next to RAM,
or MI_VERSION. The ROM-address read discards its value. Only the
read address and CPU-visible timing enter the packet.

The three earliest visits start the first read after warming and the
SI/MI preflight. The last pair waits 8,768 Count and compares RAM and
the ROM-address path near the earlier twelve-period arm. Both the
pre-reset reference and the warm visit restore the RAM address after
the first close. The next RAM read follows a 4,096-Count wait. The
remaining reads use the original 8,192-Count wait and six-phase gate.
Every visit retains the first opening and dependent close, the gap
to the next RAM read, raw SI and MI, and the independent RAM grid.

The same-ROM pre-reset reference measures the selected address in
settled conditions. ErrorEPC and the wait triplet anchor the elapsed
reset timing when the CPU interrupted the straight-line runway.
The Watch brackets remain available for other restart positions.
The ROM checks both target stamps, both opening runways, the
relative issue phases and the SI/MI guards. With a clean restart,
the first RAM read must close after the opportunity preceding the
measured +24,864-clock release. A ROM-address or MI read offered
at least eight periods ahead must be able to close before the
release. The decoder retains the measured RAM grid candidates
independently of these checks.

[VR4300 Count register, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[Post-boot PIF ROM read service](memory-map.md#pif-boot-rom-read-timing-after-startup) ·
[Console qualification](qualification/boot.md#first-warm-pif-return-by-address)

##### First RAM return relative to Watch

The divider, delay and resource selectors `0xdc`–`0xea` also
grade the first post-Watch PIF RAM read against the Watch stamp.
In the ROM-address and MI visitors this is the second load. An
issue by +19,674 CPU clocks from Watch must close after +21,882.
The limit leaves one 96-clock period before the earliest
admissible console close. The issue cutoff leaves another
24 periods ahead of the observed edge for the read to be early.

The calculation keeps the same Watch half for each issue and
close pair. A close half that remains unresolved contributes
both adjacent choices. The packet decoder reports each joint
pair and whether the lower bound applies. The check works
through the sample hazard and loop-control restart regions
because it uses the verified first Watch stamp. The existing
absolute checks still apply when ErrorEPC and the wait triplet
locate a clean restart.

[Console qualification and native replay](qualification/boot.md#first-ram-return-relative-to-watch)

### Reset entry and early IPL1 MMIO

#4057 selectors `0x90`–`0x93` keep the original Count loop at
`0x801a0000`, including its 128-Count minimum spacing between
alternating value/complement checkpoints. The first instruction of the
regular Watch vector still reads Count. The handler captures the live
`t2` sample, the `t6` checkpoint stamp and ErrorEPC before the stock
SP_STATUS load is reissued. The packet retains the linked sample,
checkpoint-update, store and exit PCs.

The register-only path has ten instruction slots per sample. A restart
site past the Count hazard slots, with a matching retained checkpoint
and a sample outside the checkpoint-update transition, supports a
conservative seven-Count age allowance. At a transition the packet
retains the interval from the last corroborated stamp through the
Watch. ErrorEPC identifies the restart region. A branch restart can
include its delay slot, so it gives no exact interruption timestamp.
The resulting interval includes CPU NMI entry, early uncached IPL1
fetches, and Watch entry. The fixture has no independent observation
of the NMI pin.

All four selectors use the same first handler and exit instructions.
Selector `0x90` disarms Watch for the rest of boot. The other selectors
arm one further Watch, clear it on entry, and reissue the stock
instruction. Each hit records Cause, EPC, Status and a Count stamp
before the final store and ERET.

| Selector | Second Watch | Expected EPC |
| --- | --- | --- |
| `0x91` | First SP_STATUS store | `0xbfc00030` |
| `0x92` | First SP_DMA_BUSY read | `0xbfc00038` |
| `0x93` | First DPC_STATUS read in IPL2 | `0xa40010c0` |

Compare the second vector Count from the first handler's leave stamp.
This interval is independent of pre-reset sample age and still
includes handler exit, the reissued SP_STATUS read, intervening
instructions and the next Watch entry. The ROM verifies warm
completion, Watch cause and EPC, rearm and disarm, generation and
chronology. The entry and exit intervals remain observational.
Selectors `0x04` and `0x07` retain the original independent cuts.
[VR4300 User's Manual §§6.3.3, 6.3.12, 6.4.6 and 6.4.17](https://hack64.net/docs/VR43XX.pdf#page=179)
· [IPL1 SP accesses](https://github.com/decompals/N64-IPL/blob/main/src/pifrom.s#L47-L65)

#### Same-read retraps through IPL1

On-demand selectors `0xd0`–`0xd7` take the same initial Watch at
`0xbfc00018` and use the original vector's first Count instruction.
An installed handler preserves the live application registers and
rearms the same read through a bounded train. It records an initial
reference return, then seven returns with 0 through 6 independent NOP
slots before the shared leave stamp. The last same-read hit arms the
selected downstream Watch. The terminal handler disarms Watch and
returns to the stock IPL1 instruction. Any unexpected EPC, Cause,
or excess hit disarms Watch before return.

| Selector | Closing store in the sweep | Pad order | Downstream Watch |
| --- | --- | --- | --- |
| `0xd0` / `0xd1` | Uncached | Forward / reverse | First SP_STATUS store |
| `0xd2` / `0xd3` | Cached | Forward / reverse | First SP_STATUS store |
| `0xd4` / `0xd5` | Uncached | Forward / reverse | First SP_DMA_BUSY read |
| `0xd6` / `0xd7` | Cached | Forward / reverse | First SP_DMA_BUSY read |

The two store aliases have the same physical word and instruction
positions. Both visitors prime its cached line. The next handler reads
the closing stamp through the chosen alias and retains a separate
uncached read of the backing word. The initial and terminal handlers
publish their stamps to uncached records.

The packet records the actual Count at each vector and before each
exit store, the selected NOP address, raw Watch and exception state,
and a three-tap local Count half-phase witness. The cold handler's
triplet can span an instruction refill. The hot triplet witnesses the
CPU Count half before the restore sequence. The sweep does not have
an independent PIF grant or SP_STATUS completion timestamp.

A same-read return ends on a fresh Watch at the original read EPC.
It measures the closing store, synchronization, ERET, resumed IPL1
instruction supply and Watch entry. The downstream interval also
includes the reissued read and the intervening stock instructions.
Use the original `0x90`–`0x92` selectors as separate references for
the old handler's exit and early MMIO progression.

The ROM checks the seven hot returns against a three-Count grid
anchored to the first same-read return of each Reset. The cached
store also checks 358–361 Count to the next vector. At the measured
boundary residue both 358 and 361 land on the grid. Absolute
uncached and downstream intervals remain observational.

[`check_reset_timing.py`](../tools/check_reset_timing.py) decodes both
families. Each run uses a selected ROM and one attended physical Reset.
[Console qualification](qualification/boot.md#ipl1-sp_status-same-read-phase-sweep)

#### Warm SI RD64B after the first Watch

Selectors `0xeb`–`0xed` offer an ordinary 64-byte PIF RAM
read DMA at the earliest warmed opening or after a programmed
wait of 6,144 or 12,288 Count. Each boot has a settled pre-reset
reference with the same worker and private RDRAM destination.
The first Watch, verified checkpoint and ErrorEPC supply the
usual timing references before the warm visit starts.

The packet keeps the offer triplet and posted-write drain,
raw SI_STATUS and MI.SI transitions, and the next ordinary
PIF RAM return after SI cleanup. Poll brackets preserve the
interval between the latest pending and first terminal samples.
The worker checks idle SI before the offer, acknowledges its
own interrupt, restores SI_DRAM_ADDR and clears the destination
without reading the payload. The two destination guards check
for a write outside the transfer area.

The guest grades the offer aperture, BUSY-to-completion
transition, ACK and restoration. The BUSY-clear and MI.SI
brackets must admit a common effective service start at the
later of the actual offer and the recovery gate. The guest
compares each bracket with the corresponding settled service
on the same boot. It uses the checkpoint and Count runway
when they establish the restart, or a wider interval from the
first Watch when the restart is ambiguous.

The following PIF RAM load has its own service check against
the settled reference. The decoder also reports its close
phase when the restart is known. The recorded taps cannot
rule out an interruption before the first close tap, so the
exact close phase remains diagnostic.

[SI register definitions](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm) ·
[VR4300 Count register, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[Console qualification](qualification/boot.md#warm-si-rd64b-after-the-first-watch)

### IPL2 progress cuts

Selectors `0x07` through `0x0f` use the same first-instruction Count
tap and the same no-call exception tail. Arm one selector per physical
Reset. The observed data Watch provides the stage reference. The guest
publishes the cold IPL3 Count ledger before readiness, then retains the
warm ledger, both checkpoint slots and ErrorEPC. The Watch record
includes the programmed WatchLo readback, Cause, EPC, Status, Config
and a second Count tap near handler exit. It records no transferred
data.

| Selector | Physical granule | Access |
| --- | --- | --- |
| `0x07` | `0x04100008` | First DPC_STATUS read |
| `0x08` | `0x04000040` | First read of the loaded DMEM head |
| `0x09` | `0x04000ff8` | First read of the loaded DMEM tail granule |
| `0x0a` | `0x04000800` | First read of this interior DMEM granule |
| `0x0b` | `0x04000ff8` | First store into the tail granule during the copy |
| `0x0c` | `0x10001040` | First cartridge read of the second copy |
| `0x0d` | `0x10001ff8` | First read of the second copy's final cartridge granule |
| `0x0e` | `0x10001820` | First read of the second copy's midpoint granule |
| `0x0f` | `0x04000000` | First relocation store at trampoline entry |

The tail store is in a branch delay slot. The guest checks Cause.BD
and the branch EPC, then records the actual instruction PC as EPC plus
four in the host decode. The handler uses the kernel temporaries and
clears WatchLo before ERET, preserving EPC and the branch's registers
for reissue. Normal warm completion and the retained readiness token
are required. The two raw checkpoint slots allow the latest verified
Count to be selected without assuming the age of the checkpoint at
NMI. Compare Watch-to-IPL3 intervals for stage deltas that do not use
that launch anchor. The handler-body Count excludes the last record
store, ERET and reissue. Elapsed Count remains observational.
[VR4300 User's Manual §6.4.17](https://datasheets.chipdb.org/NEC/Vr-Series/Vr43xx/U10504EJ7V0UMJ1.pdf#page=198)

The second-copy reads hit the same load at `0xa4000000`, executing
from SP DMEM. The loop copies 1,008 words in five instructions per
word. The three watched granules start at copy ordinals 0, 504 and
1,006 because the tail granule contains the last two words. Use
the ordinal separation for slopes. The decoder reports the remaining
interval to first IPL3 Count both from vector entry and from the
handler-body closing stamp. The latter removes only the measured
part of the handler.

Selector `0x10` records the old IPL2 tail Watch, then arms a read-only
Watch on SI_STATUS at `0x04800018` before reissuing the tail load.
Selector `0x11` runs the same first handler with the second Watch
disabled. The active packet keeps both Watch records and both
handler-body timestamps. The first SI record precedes reissue
of the SI_STATUS load. The independent relocation-store visitor
supplies the boundary after the SI phase. The second exception can
change the subsequent polling schedule, so neither the time to
relocation nor the difference against the sham is a direct busy
duration. No SI data or transaction contents are recorded.

#### Same-boot DPC and DMEM Watches

#4057 selectors `0x9e`, `0x9f` and `0xa0` first watch the stock
DPC_STATUS LW at `0xa40010c0`. They rearm for the existing DMEM
head, middle or tail read. The head EPC is `0xa40011ac`. The
middle and tail share EPC `0xa40011f8` and use different physical
Watch granules, `0x04000800` and `0x04000ff8`.

Selector `0xa1` also watches IPL1's first SP_STATUS LW at
`0xbfc00018` before following the same DPC-to-tail path. The SP
stage retains the live Count sample, committed sample and ErrorEPC
with the same checkpoint corroboration as `0x93`. All four visits
use the same DPC handler and fill the same handler lines before the
DPC leave stamp. The second Watch uses the same hot handler in all
three DMEM placements.

The first vector instruction samples Count. The leave stamp is
followed by four instructions before ERET. Each leave-to-next-vector
interval includes that fixed exit, the reissued stock access and the
following stock instructions. The handler records both endpoints
and its own elapsed time for every trap. It uses only kernel
scratch registers and leaves the original EPC in place. The guest
checks the Watch sequence, disarm, reset generation, checkpoints and
warm loader return. The measured intervals remain observations.
[VR4300 Count §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[VR4300 Watch §6.4.17](https://hack64.net/docs/VR43XX.pdf#page=198)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rit-split.z64 4057 9e
python3 -B tools/check_reset_timing.py mailbox.bin --check
```

[Console qualification](qualification/boot.md#rit1-same-boot-dpc-and-dmem-watches)

#### Passive BANK anchors for the same-boot Watches

On-demand selectors `0xa2/0xa3` retain the head Watch, and `0xa4/0xa5`
retain the tail Watch. Each pair schedules the common DPC exit at
least 768 or 1,513 Count after the second launch marker closes.
The first vector stamp and the common leave stamp, four intervening
instructions and ERET keep their original code. The added observer
saves its GPRs in the unused cadence workspace and restores them
before resuming that exit. It reads VI and RI before the launch
stamp and after the terminal vector stamp. The original `0xa0` path
supplies an uninstrumented control.

Each observer captures the first and last Count brackets from a
bounded train of 129 public BANK transitions. Like SCL1, it labels
one-line and two-line gaps using the independently measured
525/3093 cadence near 2,979 Count. The labeled line count and
raw endpoints determine the local rate. A missing visible BANK
toggle can span two line opportunities, so BANK parity alone
does not determine the index across the measured interval.
If BANK stops advancing, a bounded VI_CURRENT read train retains
the alternative witness and the earlier RI readback.

The terminal drain is timed from the original vector-entry Count.
The guest checks the Watch sequence, deadline ordering, raw marker
bounds and warm reset guards. The decoder reports the actual
launch age, terminal-edge offset, matching configuration
readbacks, and feasible line-index differences and mean periods
from the closed edge brackets. It leaves the rate observational
when the edge train cannot be labeled. The probe changes neither
video nor refresh settings during the warm interval.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rit-bank-tail.z64 4057 a4
python3 -B tools/check_reset_timing.py mailbox.bin --check
```

[Console qualification](qualification/boot.md#rit1-passive-bank-anchors)

#### Full BANK trains for the tail Watches

On-demand selectors `0xa6/0xa7` use the same two programmed launch ages
and the same tail Watch as `0xa4/0xa5`. They export both 129-transition
trains. Each transition includes the previous and current register read
open and close Counts, the observed BANK value, and the one- or two-line
step when it can be resolved. The version 4 packet keeps the version 3
anchor prefix. The additional records use the unused IPL3 refresh ledger
slot, which survives the stock warm clear.

The observer takes one additional Count stamp at the start of each train
and writes two words per transition after the current read closes. It
restores its extra registers before waiting for the original deadline.
Compare the realized launch ages in the packet. The vector's first
instruction, the common exit and the entire measured body use the original
path. The observer makes no VI or RI writes.

The decoder bounds one period and launch-edge age using the closed outer
bracket of each transition, from the previous read opening to the current
read closing. It reports separate fits for each train, the four endpoints
and all transitions. For incompatible brackets it gives the minimum
symmetric expansion in Count that admits a common fit. The fit is
diagnostic. Neither the body duration nor an emulator's timing sets the
period or phase. The relation between the observed public BANK transition
and an internal memory service edge remains unresolved.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rit-bank-train.z64 4057 a6
python3 -B tools/check_reset_timing.py mailbox.bin --check
```

[Console qualification](qualification/boot.md#rit1-full-tail-bank-trains)

#### Full BANK trains for the head and middle Watches

#4057 selectors `0xac` and `0xad` use the `0x9f` middle DMEM
Watch at physical granule `0x04000800` and EPC `0xa40011f8`.
Selector `0xae` uses the `0x9e` head Watch at `0x04000040` and
EPC `0xa40011ac`. The middle visits keep the 768- and 1,513-Count
launch targets from `0xa6/0xa7`. The head uses 768 Count. All use
the same DPC starter, both 129-transition BANK trains and the same
post-vector drain as the tail controls. Both BANK observers run outside
the original DPC-to-DMEM path.

The returned Count interval ends at the original precise Watch
entry. Compare it with the independently fit BANK rank and launch
age, holding the recorded VI and RI configuration together. A short
head interval may admit a wider video-clock range. Its conditional
native comparisons should retain that range and the measured launch
age. The ROM checks the original guards and capture integrity.
Clock fits and cross-engine timing remain observational.

[Console qualification](qualification/boot.md#rit1-head-and-middle-bank-trains)

#### Transfer of the BANK cutoff to a short DPC reissue

#4057 selectors `0xc0`–`0xc5` retain the two BANK trains and the common
DPC handler exit. The next Watch covers the same DPC load at
`0xa40010c0`. The CPU restarts the original IMEM fetch and the precise
data Watch samples the second vector before the load takes effect. It
disarms the Watch and returns to the original access. The first four
ages walk the second vector around the following BANK cutoff. The
two later ages aim the handler's closing stamp itself at that cutoff.
Each uses an independent cold boot and physical Reset.

The first stamp at the second vector bounds the reissued fetch from
above. The interval includes exception entry, so this is a short
sentinel for the actual restart path. The first untrapped acquisition
used by a long-loop replay needs its own timing relation to this marker.
The ROM checks the precise Watch sequence, original warm reentry,
nonce, deadline and complete BANK brackets. The early/late phase and
any change between the short sentinel visits are observational.

The host uses the hardware ROS1 return and visibility classes with
the RIT1 `MFC0` / `LW` / dependent `OR` / `MFC0` aperture. It enumerates
the unavailable Count halves and CPU/RCP rotations, trains on a fixed
interleave of edges, and retains predictions for the remaining ranks,
including separate 14- and 15-Count read-width holdouts. The raw bounds
and the alternate fit with untied Count halves remain available. A
shared delay measured solely from the public read brackets has an
unresolved common offset. The ROS1-shaped bound is conditional on
transferring the measured response class to this warm aperture.
[ROS1 RI return calibration](qualification/timing-state.md#ros1-exact-six-slot-return-and-independently-permuted-holdout)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 bank-reissue.z64 4057 c0
python3 -B tools/check_reset_timing.py mailbox.bin --check
python3 -B tools/analyze_reset_bank_phase.py mailbox.bin
```

#### Frozen holdouts for the uninterrupted boot loop

`analyze_boot_loop_holdout.py` replays the existing `ae`, `ac`, `ad`
and `a7` scopes and `c0`–`c5` reissue sentinels. It freezes the launch
BANK observations, then checks the independently bracketed terminal
train. The console and native near head-to-middle and far middle-to-tail
duration contrasts use the same observer endpoints and report both
native clock settings. Neither the loop vector time nor the projected
serial reply selects the clock fit. Real warm Reset uses `H_SYNC=3093`.
The passive cold native `h38` and `h61` loop traces use `H_SYNC=2047`
and keep the following SI offer and projected response as separate cuts.

The closing Count stamp, fixed closing sequence and short Watch reissue
bound the first resumed acquisition without dating the untrapped fetch
in the uninterrupted loop. A matched SP probe before the DPC starter
would date that probe. Its transfer across the closing sequence and
warm release needs a calibrated observation on the natural path. The
post-boot #4058 first-Count controls establish a BANK-sensitive return
in their own context. The warm and cold absolute offsets remain separate.

~~~sh
python3 -B tools/analyze_boot_loop_holdout.py INTERIOR_ARCHIVE PHASE_ARCHIVE COLD_TRACES
~~~

### PIF reply timing

Selectors `0x12`–`0x18` use the same reset-tail Watch and the same
first-instruction Count tap at each subsequent exception. The handler
uses only the kernel temporary registers and only accesses its
timing record, descriptor and CP0. Each stage clears WatchLo, checks
the expected EPC and Cause.BD, then either installs the next Watch
or returns disarmed. ERET resumes at the original EPC. The stage
record includes Count at entry and near exit, Cause, EPC and Status.
The fixture retains the guarded warm Count comparison and requires
normal loader completion.

| Selector | Final watched access | Programmed dwell |
| --- | --- | ---: |
| `0x12` | DMEM tail read, sham | None |
| `0x13` | PIF store at `0xa40015ec` | 0 Count before the store reissues |
| `0x14`–`0x17` | PIF read at `0xa4001600` | 0, 4,000, 9,000 or 16,000 Count before the read reissues |
| `0x18` | PIF store at `0xa40015ec` | 16,000 Count before the store reissues |

Both PIF Watches target the last 8-byte PIF RAM granule. The active
read visitors arm the read-only Watch in the store handler before
reissuing the original store. The dwell loop uses Count and registers.
The recorded dwell bracket includes its fixed setup, so even the
zero-target visit has a nonzero measurement. Compare handler-close to
first IPL3 Count within each store or read treatment. That interval
includes reissue and the remaining stock boot work. There is no
fixed numeric timing grade. [VR4300 User's Manual §6.4.17](https://datasheets.chipdb.org/NEC/Vr-Series/Vr43xx/U10504EJ7V0UMJ1.pdf#page=198)

#### Short read handler and next-write cut

Selectors `0x19`–`0x35` use the same watched DMEM tail and first PIF
store as the earlier selectors. They also share an indirect vector
dispatch. Inside the first store handler, each visitor fills the same
short-handler I-cache lines and installs the final vector target
before the first store reissues. The stock IPL2 runs uncached between
the exceptions. The short handler records Count, EPC, Cause, Status
and WatchLo, waits only on Count and returns with Watch disarmed.
The ROM checks the actual final Watch EPC and the preserved earlier
records after normal warm entry. The handler leaves the stock
instructions, transaction values and EPC intact.
[VR4300 CACHE instruction, chapter 16](https://hack64.net/docs/VR43XX.pdf#page=402)

| Selector | Final watched access | Programmed dwell |
| --- | --- | ---: |
| `0x19` | First store only | None, matching the store handler of the read visitors |
| `0x1a` | First read at `0xa4001600`, original long handler | 0 Count before the read reissues |
| `0x1b` | Next store at `0xa400162c`, armed by the post-read SI_STATUS Watch | None |
| `0x1c`–`0x34` | First read at `0xa4001600`, short handler | 0 to 1,536 Count in steps of 64 |
| `0x35` | Post-read SI_STATUS load at `0xa400161c`, reissued with Watch disabled | None |

Use the first store handler's closing Count as the common origin.
Compare the elapsed time to first IPL3 and report each later handler
body separately. Subtracting the measured bodies leaves the rest of
the CPU-visible interval. The device can run during those handlers,
so the difference alone does not measure device service.

Programming the same write Watch in the first store handler catches
the reissued first store. The next-store visitor instead leaves the
first PIF read untrapped and rearms at the existing SI_STATUS load.
It records that relay's entry and exit. Selector `0x35` runs the
same relay with the next Watch disabled, isolating the additional
next-store exception. The handler adds no SI transactions. The
timing curves are observational.

#### Early reply phase reference

Selectors `0x40`–`0x5b` add two Watches between the DMEM tail and
the original PIF store. The first catches the ordinary read at
`0xa40015c8`. It rearms the write Watch on physical granule
`0x1fc007f0` for the store at `0xa40015d0`, two instructions after
the read. That store then rearms the original `0xa40015ec` store
and `0xa4001600` read sequence. The first-vector Count at
`0xa40015d0` is the candidate reply anchor. The separate
`0x60`–`0x7b` controls omit the two early Watches and use the
same store and read handler.

Each range is ordered by read-handler Count target
(896, 960, 992, 1,024, 1,056, 1,088, 1,152). Within a row, the
store-handler targets are 2,460, 2,472, 2,484 and 2,496 Count.
Both deadlines are relative to the first-vector stamp of that
handler. The captured body includes the fixed exit work. The
closing `MFC0 Count` precedes four instructions and then ERET.
The vector and handler are warm after the initial DMEM-tail Watch.
The chain retains raw Count, Cause, EPC and Status below the IPL3
clear. The handler touches only the fixture's scratch and CP0.
The stock access at every watched EPC reissues.
[VR4300 Watch registers §6.4.17](https://datasheets.chipdb.org/NEC/Vr-Series/Vr43xx/U10504EJ7V0UMJ1.pdf#page=198)

Compare the candidate anchor with the actual store and read
exit ages. Match on measured store-handler duration before
interpreting differences near the transition. A Watch before
the anchor can move the original read, so use the unanchored
visitors and prior short and long guards to check that effect.
The ROM scores the precise Watch chain, bounded handler waits,
clean disarm and the existing warm Count witness. Phase and
elapsed-time contrasts remain observational.

#### Independent early handler holdoffs

Use selector `0x4c` as the five-hit baseline. Selectors `0x80`–`0x83`
change the Count deadline at the early `LW` Watch (`0xa40015c8`). The
deadlines are 397, 541, 733 and 1,261 Count from that handler's entry.
Selectors `0x88` and `0x89` sample the intervening early deadlines
of 445 and 493 Count.
Selectors `0x84`–`0x87` instead change the proxy `SW` Watch
(`0xa40015d0`) with deadlines of 349, 397, 493 and 685 Count. Those
deadlines precede the fixed exit work. Compare actual handler bodies
from the packet against the baseline's approximately 324 Count.

The same copied handler serves all selectors. Only the named early
deadline changes. The `0xa40015ec` store and `0xa4001600` read keep
the `0x4c` deadlines, and the original accesses reissue. Run each
visit with a cold direct-SC64 boot, one attended physical Reset and
four neutral ports. Decode the resulting `RIT1` mailbox with
`tools/check_reset_timing.py --check`. The decoder reports every adjacent
entry-to-entry and leave-to-entry interval. Comparing those two
intervals distinguishes a delayed instruction reissue from a moved
next Watch entry. The raw Count residues relative to the tail and
preceding Watch are retained. The existing single-instruction stamps
leave the individual Count halves and the physical SI phase unresolved.

#### Uninterrupted write pair through relocation

#4057 selector `0x94` takes the same three early Watches at
`0xa40011f8`, `0xa40015c8` and `0xa40015d0`. The proxy store
handler arms the physical DMEM store Watch for the relocation
entry at `0xa4000048`. The original command store, polls and reply
reads execute between those two Watches. This interval is measured
from the proxy handler's leave stamp to the first instruction of
the relocation vector. The packet also records relocation leave
to first IPL3.

Selectors `0x95` and `0x96` insert a Watch at the same command store
at `0xa40015ec` and use the same hot handler and relocation Watch.
The former uses the shortest handler path. The latter waits until
1,500 Count after command-vector entry, targeting about 1,200 Count
of extra body time. Compare the actual body difference against the
change in proxy-to-relocation duration. Both command variants share
the redirect and reissue path. Their comparison with the uninterrupted
visit also includes the effect of introducing a Watch at that store.
Selector `0x97` goes straight from the tail Watch to relocation.

All visits use one attended Reset after a fresh direct-SC64 cold
boot. The scope keeps the cold IPL3 Count ledger for each visit,
the actual warm hit and leave stamps, and Count residues from the
tail vector. The residues describe the CPU observations. The
handler records no PIF contents and reissues the stock accesses.
The ROM checks the expected Watch sequence, handler deadlines,
disarm and warm completion. The raw timings and signed contrasts
are observational.
[VR4300 Count and Watch, §§6.3.3 and 6.4.17](https://hack64.net/docs/VR43XX.pdf#page=198)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rit-uninterrupted-pair.z64 4057 94
python3 -B tools/check_reset_timing.py mailbox.bin --check
```

#### Consecutive PIF reads before the first stock exchange

#4057 selectors `0x98`–`0x9b` use the existing warm tail Watch at
`0xa40011f8`. They execute a fixed eight-load sampler before the
stock loader's first PIF RAM LW at `0xa40015c8`. The target is the
ordinary PIF data word at physical `0x1fc007c0`. Only Count taps are
retained. The sampler issues no PIF writes or intervening SI/MI
requests. The second Watch at the first stock LW verifies resumption,
records its EPC and disarms before reissuing that instruction.

The tight arm uses successive dependent reads. The no-access arm
annuls the same LW slots and uses the same programmed tail release.
The fifth read in the gated arms opens from the actual fourth close.
The opening taps are at +360 and +408 Count. The first tap precedes
the LW by eight CPU clocks in the warmed instruction body. The two
arms issue one 48-Count serial word apart at the same PC.
The sampler keeps three taps per close in registers, along with the
fifth opening, through the final close. The ROM repeats the same
installed body after the warm loader has completed, with VI stopped.
The two sets of timestamps use their own Count epochs.

The guest checks the original Reset guards, the Watch sequence, Count
halves, programmed opening and matched release. Active reads must
close on the 96-CPU-clock serial grid. Consecutive closes must be at
least 28 words apart before the exchange and 31 after boot. The
annulled control checks the fixed 10-clock spacing and the 19-clock
middle interval. Raw close gaps retain any extra word times. The
scope grades the observed CPU-facing cadence. The background SM5
instruction path and cold firmware state remain unresolved. The
annulled control and stock LW Watch also retain any change in loader
progress after leaving the sampler.
[VR4300 Count §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[VR4300 Watch §6.4.17](https://hack64.net/docs/VR43XX.pdf#page=198) ·
[SM5 warm reset and StandbyExit](https://github.com/GenericHeroGuy/pif-sm5-rom/blob/main/pif.sm5.asm#L428-L443)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rit-cadence.z64 4057 98
python3 -B tools/check_reset_timing.py mailbox.bin --check
```

[Console qualification](qualification/boot.md#rit1-consecutive-pif-reads-before-the-first-stock-exchange)

#### Ninety-six queued PIF reads

#4057 selector `0x9c` extends the tight warm visit to 96 reads.
Selector `0x9d` annuls the same LW. Both visit the same tail and
stock-read Watches and repeat the installed body after the warm
loader. The active loop reoffers the same non-command word at a
single warmed PC. It holds the three Count taps at reads 1, 32,
64 and 96 in registers through the last close. All other taps are
used immediately for the extrema and integrity checks. No payload
word is exported.

The loop checks the Count halves on every close and, in the active
visit, every gap's 96-CPU-clock grid. An opening tap four CPU clocks
before each LW lets the ROM limit the reoffer age to one 48-Count
serial word from the preceding close. This is well inside the
earlier +360-Count opening that still made the first eligible
warm return. The ROM checks all 95 gaps against the existing warm
and settled floors through their minimum and the per-gap grid
check. The tagged duration from the first to last close retains
all extra PIF words. Both visits hold the tail until the same
196,608-Count deadline before resuming the stock loader.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rit-long.z64 4057 9c
python3 -B tools/check_reset_timing.py mailbox.bin --check
```

[Console qualification](qualification/boot.md#rit1-long-queued-pif-read-train) ·
[SM5 boot wait loop](https://github.com/GenericHeroGuy/pif-sm5-rom/blob/69dfe40baeb806271e55a3bb69733ce08b1390c3/pif.sm5.asm#L606-L632)

#### Final warm direct-read phase

#4057 selectors `0xa8`–`0xaa` share the DMEM tail Watch and the early
PIF read/store pair at `0xa40015c8` and `0xa40015d0`. They retain the
late LW at `0xa4001600`, its following store at `0xa400162c` and the
first IPL3 Count. Only the late LW handler deadline changes, from 896
to 920 to 944 Count after its vector opens. The command store and stock
polls run on their ordinary path. The packet contains each realized
handler duration. Selector `0xab` uses the tail and relocation Watches
with the same serial observer after IPL3 entry.

The late observer Watches the stock Stage 1 MODE clear at physical
`0x04000028`, beyond the relocation copy. This starts after the first
IPL3 stamp and before Stage 1 writes the Count ledger and resets Count.
It disarms, saves the earlier Watch stamps, then runs the existing
eight dependent reads of physical `0x1fc007c0` before reissuing the
MODE clear. The same read body runs again after the warm loader has
finished. Each train contains Count triplets and excludes PIF data.
The decoder reports the late Watch stamps against the measured
return grid in the original Count epoch. The settled train has its
own Count origin.

The closing Count precedes the fixed four-instruction ERET tail,
including an uncached stamp store and SYNC. The decoder retains
the bracket from that stamp to the next precise Watch or first IPL3
stamp. The physical ERET instant and the split of the late LW-to-store
interval between the LW, stock polls and subsequent instructions stay
unresolved. Polls are neither added nor individually counted. The ROM
grades the Watch order, deadlines, disarm, warm completion and serial
observer chronology. The return-grid and interval comparisons are
observational.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rit-tail-grid.z64 4057 a8
python3 -B tools/check_reset_timing.py mailbox.bin --check
```

[Console qualification](qualification/boot.md#rit1-final-warm-direct-read-phase) ·
[VR4300 Count and Watch, §§6.3.3 and 6.4.17](https://hack64.net/docs/VR43XX.pdf#page=198)

#### Long read train at the warm MODE clear

#4057 selectors `0xc6` and `0xc7` reuse the `0xab` Watch path through
relocation and the Stage 1 MODE clear. Selector `0xc6` runs 96 dependent
loads from ordinary physical PIF RAM word `0x1fc007c0`. Selector `0xc7`
annuls the loads at the same PC. The worker admits the warm visit at the
precise MODE-clear EPC `0xa40000f8`, after the normal exchange and the
first IPL3 stamp. The ROM checks that the train and matched release
complete before the Watch returns and before the original Count reset.
The ordinary Stage 3 termination and drain run on both visits. The
application reinstalls the same sampler at the same address, stops VI,
masks CPU interrupts, and waits 32,768 Count before the settled repeat.

The worker issues the next read from one warmed LW PC. The opening tap
is four CPU clocks before the LW. During the train, all records stay in
registers. The packet retains the first opening, the exact Count triplets
at zero-based reads 0, 7, 15, 31, 47, 63, 79 and 95, the gap and reoffer
extrema, and each active gap modulo four serial words. The Count
triplets resolve the clock half. The modulo-four values give the exact
gap sequence when the observed extrema span fewer than four words.
The first dependent close serves as the observed grid origin for its
own train. The packet contains timing and status only.

The result row checks the Reset and Watch guards, sampler release, the
96 reads or annulled slots, the active 96-CPU-clock grid and minimum
28-word warm and 31-word settled gaps, and the annulled instruction-path
bound. When the residue encoding resolves an exact sequence, the ROM
checks each retained checkpoint against the sum of its gaps. The host
compares the reconstructed vector against the timer forecast. The
extra-word counts and model fit are observations.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rit-mode-long.z64 4057 c6
python3 -B tools/check_reset_timing.py mailbox.bin --check
```

[Console qualification](qualification/boot.md#rit1-long-read-train-at-the-warm-mode-clear) · [VR4300 Count §6.3.3](https://datasheets.chipdb.org/NEC/Vr-Series/Vr43xx/U10504EJ7V0UMJ1.pdf#page=164) · [VR4300 Watch §6.4.17](https://datasheets.chipdb.org/NEC/Vr-Series/Vr43xx/U10504EJ7V0UMJ1.pdf#page=198)

#### Last-store reference and MODE-clear launch shifts

#4057 selectors `0xc8`–`0xcb` combine the five `0xa8` Watches with
the 96-read `0xc6` sampler. The late LW handler keeps the 896-Count
deadline. The final Watch at `0xa400162c` disarms the PIF Watch and
returns to reissue the ordinary SW. Its closing `MFC0 Count` is
followed by `NOP`, `NOP`, the uncached stamp store `SW k1,-4(k0)`,
`SYNC`, and `ERET`. The first IPL3 stamp supplies a later upper
bound for the resumed SW. The six issue slots from the leave tap to
the earliest resumed SW provide a lower bound. The store's exact
issue and publication clocks remain unresolved.

The warm selectors use a common cached gate after the sampler start
stamp. `0xc8` is the zero-added-idle reference, `0xc9` adds 48 Count
and `0xca` adds 816 Count. `0xcb` takes the reference gate and
annuls the LW. The gate has three CPU instructions per iteration and
adds 32 iterations per serial word. All placements retain the same
LW PC and first Count offer tap. The ROM checks the realized offer
age independently of the observed first close. The `0xc6` control
retains its original relocation Watch and bypasses the gate.

The settled repeat bypasses the gate as well. For the new active
selectors, the settled sampler records the nearest whole-word gaps
and retains the first displaced gap. It checks each dependent close
against its accumulated grid with a three-CPU-clock displacement
bound, following the qualified settled SITR excursions. The warm
train retains its exact grid and gap encoding. [SITR calibration](qualification/si.md#sitr-consecutive-direct-pif-reads)

The packet retains all five Watch stamps, the first IPL3 stamp,
first offer and close, and the complete packed gap records. The host
uses each active 95-gap vector to find matching positions in the
timer forecast and subtracts the corresponding background-word age
from the observed SW-leave-to-close bracket. Candidate intervals
retain the unobserved half of the SW leave stamp and the 276-word
carry aliases. The forecast comparison and the first close response
to the launch shifts are observational.

Selectors `0xcc`, `0xcd` and `0xce` reuse the same gate with 159,840,
146,592 and 173,088 Count of additional warm idle. The `0xcf` control
takes the `0xcc` delay and annuls the LW. The branch delay slot and the
first gate instruction initialize the loop counter without issuing
another data access. All four extend the warm release cut to 327,680
Count from sampler start, leaving time for the full 96-read train at
the longest delay. The five Watches, cached read PC, offer and close
taps, and settled repeat use the original paths. The new selectors
score the realized idle, release bracket, train guards and warm grid.
Deeper carries and the common timer origin are checked against measured
close brackets and full gap vectors in the host comparison.

[Console qualification](qualification/boot.md#rit1-last-store-reference-and-launch-shifts) · [VR4300 Count and Watch, §§6.3.3 and 6.4.17](https://datasheets.chipdb.org/NEC/Vr-Series/Vr43xx/U10504EJ7V0UMJ1.pdf#page=198)

#### Early warm store dwell and first natural status poll

The `0xa8` visitor is the zero-deadline control for the store at
`0xa40015d0`. Selectors `0xaf`–`0xb6` lengthen only that handler,
in nominal six-Count steps up to +48. They use the same copied worker
and four-instruction closing tail. The `0xa4001600` handler keeps the
`0xa8` 896-Count deadline, and the `0xa400162c` Watch and first IPL3
stamp remain in the chain. Each store body is measured from vector
entry to its actual closing Count. The decoder retains entry-to-entry
and stamp-to-entry times. The closing stamp bounds ERET from below,
since the stamp store and SYNC still precede return.

Selectors `0xb7`–`0xb9` use the zero, nominal +24 and nominal +48 store
holds and route the next Watch to the first natural SI_STATUS load
at `0xa40015dc`. After this cut the stock polls and later PIF accesses
run untrapped. The status loop masks IO_BUSY and branches on it
without maintaining an architectural loop counter. Its first-entry
stamp localizes the start of polling. The physical number of poll
iterations remains unresolved. Selector `0xab` retains the tail-to-relocation control with the intervening
PIF and SI accesses untrapped.

The warm and settled serial witnesses use separate Count epochs, as
in `0xa8`. The earlier stamps are expressed relative to the warm
return grid with both compatible Count halves. The ROM checks
chronology, exact Watch EPCs, deadlines, nonce and disarm. The
inferred serial phase and between-handler timings remain observations.
The physical Reset runner retains the cold IPL3 ledger separately
from the warm packet. [VR4300 Count and Watch, §§6.3.3 and 6.4.17](https://hack64.net/docs/VR43XX.pdf#page=198)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rit-first-store.z64 4057 b2
python3 -B tools/check_reset_timing.py mailbox.bin --check
```

[Console qualification](qualification/boot.md#rit1-early-warm-store-dwell-and-first-status-poll)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rit-poll.z64 4057 1
python3 -B tools/scope_mailbox.py select accu64.z64 rit-irq.z64 4057 2
python3 -B tools/scope_mailbox.py select accu64.z64 rit-watch.z64 4057 3
python3 -B tools/scope_mailbox.py select accu64.z64 rit-reset-watch.z64 4057 4
python3 -B tools/scope_mailbox.py select accu64.z64 rit-return.z64 4057 5
python3 -B tools/scope_mailbox.py select accu64.z64 rit-mult.z64 4057 6
python3 -B tools/scope_mailbox.py select accu64.z64 rit-dpc.z64 4057 7
python3 -B tools/scope_mailbox.py select accu64.z64 rit-head-read.z64 4057 8
python3 -B tools/scope_mailbox.py select accu64.z64 rit-tail-read.z64 4057 9
python3 -B tools/scope_mailbox.py select accu64.z64 rit-middle-read.z64 4057 a
python3 -B tools/scope_mailbox.py select accu64.z64 rit-tail-write.z64 4057 b
python3 -B tools/scope_mailbox.py select accu64.z64 rit-cart-head.z64 4057 c
python3 -B tools/scope_mailbox.py select accu64.z64 rit-cart-tail.z64 4057 d
python3 -B tools/scope_mailbox.py select accu64.z64 rit-cart-middle.z64 4057 e
python3 -B tools/scope_mailbox.py select accu64.z64 rit-trampoline-entry.z64 4057 f
python3 -B tools/scope_mailbox.py select accu64.z64 rit-post-tail-si.z64 4057 10
python3 -B tools/scope_mailbox.py select accu64.z64 rit-post-tail-sham.z64 4057 11
python3 -B tools/scope_mailbox.py select accu64.z64 rit-reply-sham.z64 4057 12
python3 -B tools/scope_mailbox.py select accu64.z64 rit-reply-store.z64 4057 13
python3 -B tools/scope_mailbox.py select accu64.z64 rit-reply-read.z64 4057 14
python3 -B tools/check_reset_timing.py mailbox.bin
```

## Investigate a mismatch

- **100 differs and 150 matches.** Check the ELF entry address and trace the actual boot jump. A fixed jump to RDK's original `_start` can start `main` while bypassing the observer. Entry observation rows skip with reason 1 when its marker is absent. [ELF entry observer](../src/boot/boot_entry.S)
- **150 differs.** Check the path into the runtime capture at the beginning of `main`. Its observation rows skip with reason 2 when the marker is absent. [Runtime capture](../src/main.c) · [Marker check](../src/boot/boot.c)
- **139 differs.** Check ID 119 for the complete VI_CONTROL. An EverDrive menu can leave a 16-bit format active while displaying black. A documented EverDrive-only format mismatch can be excepted by its exact ID. The result measures inherited pixel format. Beam phase and RDRAM calibration still need their own measurements. [VI entry check](../src/boot/boot.c)
- **183–185 show programmed timing.** A cartridge menu can leave its video timing active at ELF entry. These observations retain the original entry snapshot across reruns. For a reset-style launch, use `tools/check_text.py --require-reset-vi` to require zero V_SYNC, `0x7ff` H_SYNC and zero LEAP. #1232 reports a separate sample after SDK startup, before the harness parks scanout. [VI entry observations](../src/boot/boot.c) · [VI setup witness](../src/vi/vi_setup.c)
- **163, 164 or 165 differs.** Check the ELF load range for initialized data, zeroing for the BSS sample, or the constructor list and the SDK's startup call. The checks report the actual values so a trace can identify the missing store or affected region. [Initialization checks](../src/boot/boot.c)
- **166–168 differs.** Compare the ELF snapshot's DMEM word with the runtime value. Check the memory-size word, the byte lanes of the TV and reset flags, and their reads during startup before tracing later game or device state. [Boot flag reads](../src/boot/boot_fields.inc) · [Pinned runtime entry](https://github.com/n64brew/realitydevkit/blob/db6698d2dcf744353053bdfde152761b6e0e3275/src/entrypoint.S)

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

An earlier diagnostic captured VI, RI, MI, DPC, PI and CP0 registers after
the development trampoline and before RDK Stage 1 initialization.
It preserved the snapshot in SP DMEM and compared it with the ordinary
ELF-entry observations from the same boot. Stage 1 resets Count, so each
snapshot has its own Count bracket.
[Console measurements](qualification/boot.md#vi-startup-before-stage-1-and-at-elf-entry) · [Historical native packets](boot-stage1-ares-smoke.json)

## Cold TLB tags and the first probe of VA zero

**#173 BTL1** samples the TLB at the end of the open Stage 1 pre-clear
capture, once it has working RDRAM for the report. This is before
Stage 2 loads the ELF and before the application's entry observer,
RDK's `_start`, constructors, or any Accu64 test can program a
TLB slot. Stage 1 has already calibrated or inherited RDRAM,
written Cause, Count, Compare and WatchLo, and taken the pre-clear
samples. The two probes are the first TLB instructions in the
pinned open loader. The observation starts after IPL2 and the
development trampoline. It leaves the exact pre-IPL2 state open.
[Stage 1 source](https://github.com/n64brew/realitydevkit/blob/db6698d2dcf744353053bdfde152761b6e0e3275/boot/ipl3.c) ·
[ELF loader](https://github.com/n64brew/realitydevkit/blob/db6698d2dcf744353053bdfde152761b6e0e3275/boot/loader.c)

The packet saves the full EntryHi and the initial Index, PageMask,
EntryLo0/1, Status and Wired. With PageMask set to zero, two TLBP
visits use VPN2 zero with the inherited ASID and then ASID zero.
TLBR surveys all 32 slots after both probes. The slot survey is
read-only, and the capture uses unmapped addresses and restores
the five staging registers. The snapshot starts at physical
`0x3e6c00` within the existing pre-clear report reservation. The
boot overlay saves it to the shared retained trace archive on
its first evaluation during Default or the #173 cold profile.
Later tests can reuse the loader area while menu reruns read the
retained launch.

On a cold NTSC launch that required RI setup, the regression
checks Index.P and the absence of a matching entry for both ASIDs.
Raw Index and its low bits remain visible. Index values on reset
and the low bits on a miss are unspecified. EntryLo.V determines
validity for an address access. The TLBP tag search uses VPN2 and
ASID or G irrespective of V. With inherited RI state or another
video region the row reports the observed probe bits.
[VR4300 User's Manual §5.4.1](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=146) ·
[§5.4.11](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=158) ·
[TLBP and TLBR](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=532)

**#1710 TPC1** is an independent control in the managed TLB
instruction fixture. It installs a four-KiB page pair with both V
bits clear. Probing the same VPN2 with ASIDs `0x35` and `0x36`
produces a tag hit and a miss, respectively. The branch on
Index.P skips TLBR on a miss. A copied worker at `0x801d0000`
places the fall-through at `0x801d0040` and the common return at
`0x801d0080`. Each line can start cold or resident. The entry,
branch and second TLBR-path line remain resident. Count triplets
recover the CPU half-ticks at the opening and common return.
The three consecutive closing reads fit within the first half
of the return line so they can resolve the phase on a cold return. A
separate pair recovers the half-tick before the branch. The
probe-to-branch stamp takes 13 CPU clocks. With the executed path
resident, the complete interval takes 16 clocks on a miss and 30
on a hit. The fixture takes the even Count stamp of the slow idle
`DPC_STATUS` read as its CPU/RCP phase origin. It sweeps all six
opening phases for each cache state in forward and reverse order
and verifies the realized phase from the opening triplet. A cold
fill costs 44 clocks when the request phase modulo three is 2,
and 43 at the other phases. The fall-through fill on a hit issues
16 clocks after opening. The return fill issues at the warm path
length plus any preceding fill cost. The ROM scores the exact
enclosing time on every visit. The hit also has separate entry
and jump cuts. A final indexed
I-cache tag reports whether the fall-through line became resident.
The measured instructions access no data memory. VI is stopped
after parking it with an empty window. With refresh enabled, a
Count gate after a rising RI bank edge keeps each probe away
from the next transition. The worker runs after that anchor and
the packet retains its actual age bracket.
[VR4300 User's Manual Appendix B](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=623)

Select either ID in the cold mailbox or use `RUN 173` or
`RUN 1710`, followed by `RAW` for the same ID.

```sh
python3 -B tools/check_boot_tlb.py --json btl1.bin tpc1.bin
```

[Original-console qualification](qualification/boot.md#btl1-cold-tlb-state-and-tpc1-controlled-probe)

## RDRAM before the Stage 1 clear

The boot RDRAM probe samples four 4 KiB pages through KSEG1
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

After booting the default ROM, send `RAW 1356` to retrieve the
24,828-byte packet.

```sh
python3 -B tools/check_boot_rdram.py report.bin --check
```

A debugger can also read it at physical `3E0000` once the ready word at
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
[Expansion Pak qualification](qualification/boot.md#untouched-expansion-pak-windows)

[Console qualification](qualification/boot.md#cold-rdram-before-the-stage-1-clear)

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

MAME 0.289 can echo the written high bits while DMA is busy. RDK's
loader uses the cursor to decide when compressed input is available, so
these bits can make it begin reading before the transfer has delivered data.
[PI test](../src/pi/pi.c) · [MAME PI readback](https://github.com/mamedev/mame/blob/mame0289/src/mame/nintendo/n64_m.cpp#L1427)
