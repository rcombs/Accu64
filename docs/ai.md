# Audio Interface (AI)

[Audio Interface qualification](qualification/ai.md)

Cleanup requires BUSY and FULL to remain clear continuously for one
millisecond before disabling AI. A single idle read can fall between queued
descriptor retirement and promotion; stopping there can strand the next
buffer and make later tests correctly reject the AI as occupied. The quiet
interval is outside the measured DAC windows and spans more than two stereo
frames at the slowest DACRATE used by these fixtures.

## CPU timing of AI register reads

The fixture uses explicitly warmed straight-line assembly
with `MFC0 Count`, one producer slot, another `MFC0 Count`, a dependent
`ADDU`, and a final `MFC0 Count`. The producer is either an ALU
instruction or a KSEG1 `LW` of AI_LEN or AI_STATUS. It records all
three timestamps, the loaded word and the dependent sum.

Each boot runs 32 matched triples per visit in each of three AI
states. The disabled-empty and enabled-empty states have no
descriptor. The active state plays 1,536 bytes of silent PCM at
DACRATE `3FFE`. A second visit reverses the state order and flips the trial
order. The fixture disables VI format and masks CPU interrupts.
SP, DPC, PI and SI must be idle. Setup and teardown retain AI_LEN,
AI_STATUS and raw MI. The active sweeps verify declining AI_LEN,
and cleanup checks drain, ACK and uncached PCM guards.

```sh
# USB commands on accu64.z64: RUN 1401, then RAW 1401
python3 tools/check_ai_read_clock.py report.bin --summary --check-timing
```

Capture USB through the shared console queue. Omit `--summary` for
all raw Count and device observations. The summary keeps the
read and consumer intervals and signed differences from the matched
ALU control. Before every arm the assembly gate waits for a rising
refresh BANK edge and settles for 128 Count. It then selects the first
CPU half of the same Count phase modulo three for the triple. Each
active arm first observes falling AI_LEN. After the read, the ROM
requires that length and checks that the arm finished within 28,000
Count of the FIFO step. The active sweep also verifies BUSY and
decreasing AI_LEN. Each ALU interval must take one Count. Each read
must add 10–11 Count. Summary medians are
diagnostic only.
[Console qualification](qualification/ai.md#cpu-timing-of-ai-register-reads)

## Descriptor admission, final beat, and interrupt delivery

IDs 400–411 run the same six descriptor combinations at DAC rate register
values 1520 and 16382. The combinations use a single descriptor of 8, 16,
24, or 64 bytes, then the two orders of a queue containing 8 and 24 bytes.
All samples are silent. The reference is the twelve-arm silicon capture
`ai-final-beat-physical-01`.

The first active descriptor raises MI.AI on admission. A waiting descriptor
raises a second MI.AI when promoted. Stable BUSY reads must expose a
nonzero AI_LEN, including the final eight-byte beat. The transition to
idle does not raise another interrupt. Sampling STATUS on both sides of LEN
avoids assigning a transition sample to a stable active descriptor.

A zero result word indicates all checks succeeded. Nonzero bits show which
observations differed.

| Bit | Meaning |
|---|---|
| 0 | No initial interrupt was pending after descriptor submission |
| 1 | BUSY was stable around a zero-length read |
| 2 | A second interrupt appeared during drain of a single buffer |
| 3 | Interrupt count disagreed with the number of submitted descriptors |
| 4 | AI did not drain before the bounded deadline |

For the 8→24 byte arm, a single interrupt can cover admission and promotion
if the 24-byte buffer is already active by the first acknowledgement. The
case requires that readback witness. On an IRQ-count mismatch, bits 23:16
record the actual count.

The application reserves AI for these tests. It records inherited state
during boot and can drain an inherited zero-byte descriptor before the first
test. An active nonzero descriptor or failure to drain the inherited state
causes a skip. Cleanup restores the MI mask and leaves audio disabled.
The silent PCM area borrows storage from the contention tests' RDP
target. Those tests use their own audio buffer for simultaneous AI and
RDP work and check that AI is idle before using the target. If contention
cleanup times out draining the RDP, audio tests skip with reason 4 until
a contention test confirms a fresh FullSync.
The DAC-rate and precision registers are write-only, so the tests own their
settings. The separate silicon DAC samples-per-field sweeps are tracked in
[coverage.md](coverage.md).

### CPU delivery after AI_LEN

ID 422 (AIE1) measures the CPU exception caused by a silent
256-byte AI_LEN offer at DACRATE 1520 and BITRATE 15. Each visit
leaves scanout stopped and allows only MI.AI to drive CPU IP2.
The controls mask CPU delivery or queue behind a still-active
descriptor whose admission IRQ was acknowledged. Both controls
use the same offer and readback instructions as the empty,
unmasked arm.

The warmed sampler puts AI_LEN at `0x801A8880`, the start of a
32-byte I-cache line. A Count read immediately precedes the store.
The following Count read moves by zero through four NOPs within
that line. All five gaps run in forward and reverse order through
the three treatments. A straight-line runway keeps branch
boundaries out of the initial delivery window.

The vector timestamps entry before reading Cause, EPC, Status
and raw MI. The handler preserves the offer's Count register,
acknowledges AI and returns through a one-instruction Count
sampler before replaying the original EPC. The packet records
both the register as seen by the handler and the eventually
observed Count, plus the original EPC and BD. The return stamp
includes the instrumented handler and is separate from entry.
The [VR4300 User's Manual §6.4.18](https://datasheets.chipdb.org/NEC/Vr-Series/Vr43xx/U10504EJ7V0UMJ1.pdf#page=199)
defines EPC, BD and interrupt masking. Count increments every
two CPU clocks under §6.3.3.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 aie1.z64 422
python3 -B tools/check_ai_admission_epc.py capture.bin --check --raw
```

AIE1 warms the offer and vector before acquiring a rising RI bank edge.
It schedules the same AI_LEN offer about 512 Count later, clear of the
edge. The version 3 packet adds both RI edge stamps to every visit.
The worker and handler retain their original timed PCs and the
established timing bands.

[Original-console qualification](qualification/ai.md#cpu-exception-after-an-idle-ai_len-store)

### AI admission, Cause.IP2 and acknowledgement

#423 (AIP1) uses the AIE1 offer PC, guarded PCM buffers and
exception runway. Its full scope sweeps zero through 32 slots
between AI_LEN and one Cause, MI_INTR or AI_STATUS read. The
CPU holds IE clear. The empty, MI-masked and already-queued
arms use the same instruction positions at each gap. The last
gap slot, when present, reads Count immediately before the
sample. The zero-gap aperture opens at the pre-store Count.
The closing Count follows consumption of the sample.

After warming the worker and exception vector, each visit observes a
rising RI BANK edge and schedules the offer 512 Count after the closing
sample. Version 2 packets retain both stamps around that edge. The
ROM checks the bracket width and the actual opening age, with refresh
enabled throughout the visit.

Separate visits enable CPU delivery and either write AI_STATUS
or execute a sham at the same slot. A handler can still run
after the foreground ACK has cleared raw MI.AI. Another pair
starts with MI.AI already set and replaces AI_LEN with an
MI_MASK write, keeping the offer PC and exception runway fixed.
The final cleanup ACK has an independent Count and Cause
bracket, with the raw MI read after the Cause samples.
When Cause starts pending, the ROM grades the last-pending and
first-clear bracket against the existing transition window and
checks the four-to-five-Count observer cadence separately.

The measured edges bracket observed register values. An
uncached load can consume several Count ticks, so a positive
MI read in an overlapping aperture cannot locate the exact
acceptance of AI_LEN. The R4300 interrupt mask and pending
fields are defined in [VR4300 User's Manual §§6.4.18 and 14.5](https://hack64.net/docs/VR43XX.pdf#page=199).
The [N64 Functions Reference](https://ultra64.ca/files/documentation/online-manuals/man/n64man/os/osAiGetStatus.html)
describes the AI_STATUS FIFO and BUSY flags.

Default runs 32 representative visits. `RUN 423 00000001`
or the cold selector below runs all 698, including the reciprocal
gap sweep. Both versions score the register states and Count
windows on the console.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 aip1.z64 423 00000001
python3 -B tools/check_ai_admission_ip2.py capture.bin --check-timing --raw
```

[Original-console qualification](qualification/ai.md#ai-admission-pending-and-acknowledgement)

## Disabled descriptor setup for #380

The retrace test requires halted SP and an idle AI. It brackets
AI_LEN with two AI_STATUS reads before changing AI. A nonzero
length, FULL, or changing BUSY rejects setup. Stable BUSY with
zero length and FULL clear allows the shared empty-descriptor
drain. It enables AI at DACRATE 1520, waits up to 10 ms for a
stable idle interval, then disables AI. An MI.AI bit pending
before the drain is preserved. AI_CONTROL is write-only.

Send `CONFIG AI_SETUP 1` over USB to enable IDs 418 and 419.
The diagnostic checks clean setup, disabled raw LEN writes
of 0 and 7 (both effective length zero), and a disabled 512-byte
descriptor with the same private silent source. The zero controls
require MI.AI from admission. If zero has already retired by the
status sample, they exercise the same bounded empty drain on the
idle channel. The occupied control must return with the length,
BUSY and AI interrupt still present. Test cleanup then drains its
own silent buffer.

## Disabled PIF zero offer and later ACK

ID 419 explicitly disables AI and clears pending MI.AI. It
then reproduces the native cold PIF's writes of zero to
AI_DRAM_ADDR and AI_LEN, followed by the loader's AI_STATUS
acknowledgement. One arm acknowledges promptly and the other
keeps DMA disabled for about 5.69 million Count before ACK.
The occupied arm submits a private 512-byte silent buffer
and acknowledges it with DMA still disabled.

All arms record STATUS/LEN/STATUS and raw MI pending and
mask before the offer, before and after ACK, and after at
least 4,096 more Count. MI.AI must assert on the fresh offer
and clear after ACK. FULL stays clear. At the last sample,
the zero-length offers must have retired, while the occupied
descriptor keeps its length and BUSY. The Count samples are
observations. A bounded cleanup runs between arms if a zero
offer stays BUSY, and drains the private nonzero buffer at
the end. [Console qualification](qualification/ai.md#quiet-refill-ai-startup)

### Idle AI_STATUS readback

`RUN 419 00000001` selects AIS1 after `CONFIG AI_SETUP 1`. The
cold mailbox selector enables the diagnostic automatically. The original
`RUN 419` keeps its disabled-offer and delayed ACK controls. Boot case
128 keeps the word sampled at application entry.

AIS1 samples the inherited state, then enables and disables an empty
channel at DACRATE 1520. It samples a redundant ACK, a disabled zero-byte
offer and its ACK separately. A second sequence plays 512 silent bytes
and samples the drained FIFO with DMA enabled, before and after ACK
and again after disabling. The trace keeps every STATUS/LEN/STATUS
read, MI pending and mask, and absolute Count around each sample and
action. The two visits offset the read deadlines by 64 Count. The
disabled-entry sample precedes the rate write on the cold visit.

The guest checks LEN, BUSY/FULL and raw MI.AI separately from status
readback. Bits 20 and 24 must be set in prepared stable idle samples. Bit 25
must follow the authored enable setting. The complete scan must
observe both values of bit 19 in stable idle. The raw packet preserves
its phase and the other varying bits, including the post-drain bits.

```sh
# USB commands: CONFIG AI_SETUP 1, RUN 419 00000001, RAW 419
python3 -B tools/scope_mailbox.py select accu64.z64 ai-idle.z64 419 00000001
python3 -B tools/check_ai_idle_status.py capture.bin --check
```

[Console qualification](qualification/ai.md#idle-ai_status-readback)

### Divider and bitrate readout with an empty FIFO

`RUN 419 00000002` selects AIS2 after `CONFIG AI_SETUP 1`.
It keeps AI_CONTROL disabled, leaves the FIFO empty, and
crosses DACRATE 1008, 1520, and 2000 with BITRATE 15. A fourth
arm repeats 1520 with BITRATE 7. A reciprocal visit reverses
programming order and shifts the sampling start.

A fixed cached observer records independent Count brackets
around the DACRATE and BITRATE writes. It waits at least 8,192 Count
after the writes, which spans a complete period even at the highest
previous 14-bit DACRATE. It then retains 768
pairs of raw STATUS words per arm. The middle Count stamp
closes the first read and opens the second. The packet also
retains the inherited first STATUS tuple and the FIFO and MI
witnesses around each arm. No descriptor is offered.

The guest grades the long countdown interval and its wraps,
the stable empty FIFO and masked CPU delivery, and the
qualified bit-19 behavior. The sampler starts with an empty
vertical window and stopped scanout. A transient divider word
is retained in the packet. Its neighboring reads must bracket a
valid clock step before the guest can use that step for the period
and bit-19 grades. The longer-divider grade requires a common
cutoff across the arm and accounts for the separation the counter
and bit can have within each read's Count bracket. At 1008/15 the guest still grades the countdown
and wraps. The bit-19 transition pattern remains observational on
that arm. The decoder reports clock fit, within-period and
inter-period transitions, and the inferred countdown cutoff where
a comparison fits. It retains isolated
incoherent steps alongside all raw words and timestamps. The
original AIS1 selector exercises enable, descriptor, drain and
IRQ behavior independently.

```sh
# USB commands: CONFIG AI_SETUP 1, RUN 419 00000002, RAW 419
python3 tools/check_ai_status_divider.py report.bin --check
python3 tools/scope_mailbox.py select accu64.z64 ai-divider.z64 419 2
```

[Console qualification](qualification/ai.md#divider-and-bitrate-readout-with-an-empty-fifo)

### First DACRATE programming and the first timed LEN steps

The AFD1 cold mailbox selects #419 parameters 3 through 8. Each cold
boot observes one first programming event. The two parameters in each
row use retrace-relative starts 389 CP0 Count apart.

| Parameters | DACRATE | BITRATE |
| --- | ---: | ---: |
| `00000003`, `00000004` | 1520 | 22 |
| `00000005`, `00000006` | 1520 | 6 |
| `00000007`, `00000008` | 1520 | 15 |

The fixed cached sampler captures 16 STATUS pairs before the stores and
128 after them. DACRATE and BITRATE have individual Count brackets.
Each arm then offers the same silent 128-byte buffer near the middle
of a closed NTSC line and brackets LEN 112→104 and 104→96. It keeps
the preceding STATUS countdown, raw MI.AI, the ACK, and the settled
FIFO state. The first arm enables DMA after the idle STATUS trace.

Warm controls leave DMA enabled through an idle sham, a same-value
DACRATE write and a 1008→1520 write. The rate-change arm establishes
1008 before its retrace gate and records the seed store and old counter.
The two visit orders reverse the rewrite and rate-change controls. All
warm arms retain the previously programmed BITRATE.

The scope records the early ELF-entry AI registers and boot metadata
as well as the pre-test state. RDK's IPL3 loader acknowledges AI
STATUS in `rcp_reset()`. AFD1 makes the first DACRATE and BITRATE stores
in the Accu64 application path on a fresh mailbox boot. A previous
Accu64 test or a warm launch can leave a programmed divider. The first
arm requires a cold boot for qualification.

CP0 Count uses the half-PClock rate from the [VR4300 User's Manual,
§6.3.3](https://datasheets.chipdb.org/NEC/Vr-Series/Vr43xx/U10504EJ7V0UMJ1.pdf#page=179).
The [N64 Programming Manual §8.8](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro08/08-08.html)
describes the frequency divisors and remaining DMA length. The STATUS
countdown scale and bit-19 transitions come from AIS2. AFD1 reports
the observed wrap parity and preserves the individual Count brackets.
The ROM grades the first wrap, countdown continuity, eight-byte LEN
steps, and the phase of each step relative to the sampled divider.
The cold precondition excludes this scope from Default.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 afd1.z64 419 00000003
python3 -B tools/check_ai_first_divider.py capture.bin --check --summary
```

[Console qualification](qualification/ai.md#first-dacrate-programming-and-stereo-len-phase)

### BITRATE write order at first DACRATE programming

AWO1 extends the cold #419 mailbox with fixed BITRATE 6 store slots
before and after the first DACRATE write. Each selector takes one
original-console cold boot. The other two slots use a matching sham.

| Parameter | DACRATE | BITRATE slot from DACRATE | First STATUS pair |
| --- | ---: | ---: | --- |
| `00000009` | 1520 | −384 Count | Earliest |
| `0000000A` | 1520 | +80 Count | Earliest |
| `0000000B` | 1520 | +384 Count | Earliest |
| `0000000C` | 1520 | −384 Count | +32 Count |
| `0000000D` | 1008 | −384 Count | Earliest |
| `0000000E` | 1008 | +384 Count | Earliest |

The table gives programmed gates. The packet retains the actual
store and read brackets. All selectors use the same DACRATE store
instruction and later STATUS gates at +140, +300, +445 and +560
Count. The +560 gate starts 128 STATUS pairs. The sampler then
offers AFD1's silent buffer at the same closed NTSC beam aperture
and brackets LEN−24 and LEN−32, with raw MI.AI and ACK.

The ROM checks that both samples in each pre-BITRATE pair read a zero
low counter and that each post-BITRATE pair contains a running
counter. It also checks the actual apertures, settled divider period,
and LEN cadence. The first origin estimate and the STATUS bit 16/19
edges remain measurements.

The decoder projects wrap origins from the low-16 counter using
the AIS2 scale, the entire DACRATE store bracket and ±2 divider
ticks. It folds the result modulo the measured divider period.
The per-read, early, and dense windows keep the origin estimate
conditional on those timing apertures. Bits 16 and 19 are reported
alongside the raw STATUS words. As in AFD1, Count uses the
[VR4300 User's Manual §6.3.3](https://datasheets.chipdb.org/NEC/Vr-Series/Vr43xx/U10504EJ7V0UMJ1.pdf#page=164)
rate, and the
[N64 Programming Manual §8.8](https://ultra64.ca/files/documentation/online-manuals/man/pro-man/pro08/08-08.html)
describes the AI frequency and remaining-length registers. A cold
mailbox launch preserves the first-programming precondition.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 awo1.z64 419 00000009
python3 -B tools/check_ai_first_divider.py capture.bin --check --summary
```

[Original-console qualification](qualification/ai.md#cold-ai-divider-and-bitrate-write-order)

## DMA continuity with CPU interrupt delivery masked

ID 420 runs the same two silent, 8 KiB-separated descriptors in
three arms and repeats them in reverse order. The first descriptor
is 1,024 bytes. The queued descriptor is 1,536 bytes. The fixture
uses DACRATE 1520, the qualified NTSC clock geometry, and 22-bit
precision. VI scanout, PI and SP DMA, and RDP work are idle. It
uses no PIF transactions during the measurement.

CPU Status.IE remains clear. The only enabled MI source is AI.
The launch sample checks both FIFO flags and allows up to two
eight-byte beats of early LEN progress. The guest acknowledges
the initial admission, then leaves AI alone apart from the
fixed read samples. The window crosses promotion and drain
without servicing the promotion interrupt.
Raw MI.AI and Cause are separate observations. The final
acknowledgement clears the retained raw bit.

The quiet arm waits with cached Count reads. The CPU-work arm
runs a dependent arithmetic loop with no AI reads from the
+260,000 cut to the +540,000 cut. The rollover arm uses the quiet
schedule and starts Count near `0xFFF80000`, then restores the
original Count timeline after measuring across zero. The guest
only borrows Count with the CPU timer interrupt masked.

Each STATUS/LEN/STATUS sample retains its raw Count bracket and
relative timestamps. Stable FULL, BUSY, LEN and raw MI.AI show
the active descriptor, FIFO promotion and the eventual drain.
Active LEN must be eight-byte aligned and within 24 bytes of
nominal on NTSC or 48 bytes on PAL and MPAL. The NTSC reference
uses #413's DAC period of about 1,465.5 Count per stereo frame.
The console's faster PAL VI/AI clock predicts about 1,436.74
Count per frame. Two original-console optical reports measured
nearly the same #416 replenished-buffer period.

| PAL recording | ROM CRC1 | #416 Q16 word | Count per stereo frame | #420 flags |
| --- | --- | --- | ---: | --- |
| 13:17 video | `38310178` | `059D0F79` | 1437.060440 | `0702` |
| 14:00 video | `E9604407` | `059D0FA2` | 1437.061066 | `0702` |

The modeled PAL centers for the six active checkpoints are 968,
632, 304, 1,056, 552 and 112 bytes. The optical reports contain the
old failure flags and clock observations. Direct PAL #420 LEN
samples are still needed to tighten the absolute band.
[Clock reference](https://github.com/meauxdal/N64-Refresh-Rate-Reference/blob/main/N64_Timing_Reference.md)

On NTSC and PAL, the guest also scores progress between each pair
of active checkpoints within the same descriptor. The opening and
closing Count brackets bound the elapsed time, including across
rollover. The calculation allows an unknown beat phase and uses
2,930–2,932 Count per beat on NTSC and 2,872–2,876 on PAL. This
tests the rate without the initial admission or promotion offset.
Bit `0x80` identifies an out-of-range progress check. USB
`AICONTPROGRESS` lines retain the visit, both checkpoint indices,
the measured byte difference, and its endpoints. The other trace
lines preserve deviations from nominal and the quiet arm. The
arithmetic operation count is a separate workload witness.

The [manual optical trace](results.md#diagnostic-traces)
exports each visit's raw AI_LEN, Count brackets, AI status, MI and
CPU Cause, including on PAL. The same packet is available through
`RUN 420` followed by `RAW 420`.

```sh
python3 tools/check_ai_continuity.py trace-420-CRC.bin > decoded.json
```

[Console qualification](qualification/ai.md#ai-dma-continuity-with-cpu-interrupts-masked)

## Transient FIFO phase across VI retraces

The standalone FIFO phase guest starts from an enabled empty queue
with DACRATE 1520 and precision 22. Three silent PCM descriptors
start at separate 8 KiB-aligned addresses and carry lengths of
2,112, 2,176, and 2,240 bytes. Each experiment keeps the descriptor
order fixed. A second experiment reverses it. Two visits reverse
the order of both experiments and their early and late arms.

The guest leaves horizontal and vertical display fetch blank,
retains a progressive NTSC beam, and uses raw MI.VI at halfline 2
as its retrace marker. Two preceding VI edges estimate the field
period. The first offer targets 65,536 Count before or after
the following edge, and the second queues 4,096 Count later.
The third replenishes the queue 180,224 Count after the next
observed edge. Each LEN store has its own Count bracket, address
and value, with FIFO samples on both sides. Five successive
retrace samples cover startup, both promotions and drain.

CPU interrupt delivery stays masked. The foreground brackets the
first raw AI admission bit and both promotion bits independently
of its service reads and ACK stores. A sparse sampler keeps the
last observed pre-assertion state. Every state sample records
STATUS/LEN/STATUS, raw MI and VI_CURRENT. When both sources are
pending in one poll, the guest samples the retrace first and
retains the overlapping raw edge brackets. The final quiet
sample, cleared interrupts and PCM guards verify completion.
The ROM scores FIFO state at each retrace, IRQ and ACK ordering,
and the qualified admission-to-first-promotion interval.

```sh
# USB commands on accu64.z64: RUN 1402, then RAW 1402
python3 tools/check_ai_fifo_phase.py report.bin --check-phase --summary
```

AFP1 v2 adds four words per trial. A tight LEN poll after the second
offer brackets the fifth eight-byte decrement and saves the adjacent
lengths. The ROM checks the remaining time to promotion against
2,931 Count per remaining eight bytes (±128), the next promotion
against 797,100–797,380, and the retrace periods against 783,300–783,775.
The decoder accepts the 6,668-byte report and the 6,540-byte v1 report. The full JSON
keeps each offer, read, IRQ and ACK aperture, actual FIFO flags,
signed late-minus-early Count and length differences, and the
ordering relative to each VI sample. `--check` verifies the
workload and cleanup. `--check-phase` also verifies the
retrace FIFO states, the signed ordering and the qualified
admission-to-first-promotion interval for each descriptor order.

`opening_length` groups the first post-write sample, first IRQ-service
sample and first promotion-service sample for each visit. It records
the signed post-write-minus-first-service length in bytes and retains
each sample's Count bracket, beam, FIFO flags and raw MI. The Count span
covers the whole STATUS/LEN/STATUS, VI_CURRENT and MI tuple. Relative
brackets use either the corresponding descriptor's LEN write, the first
LEN write or the sampled raw IRQ edge. The raw first-promotion interval
is also available independently of its service read. These are timing
observations.

[Console qualification](qualification/ai.md#transient-ai-fifo-phase-across-vi-retraces)

## First FIFO promotion during paced graphics

Select `RUN 1402 00000001` for the AIG1 scope. The original
unparameterized run selects the quiet AFP1 fixture. AIG1 holds the
DAC rate, blank NTSC beam, fixed-clock LEN writes and guarded 2,112-
and 2,176-byte PCM buffers constant. Its paired visits release or
hold the same resident scalar RSP producer. The producer offers four
batches of eight generated shaded Z draws to a mapped RDP list.
The PCM buffers, command list and surfaces occupy disjoint scratch
ranges. The only paced SP work is command production.

Independent visits bracket the last old AI_LEN and first new AI_LEN,
FULL clearing and raw MI.AI. Each observer uses one volatile register
read per poll and retains its last negative and first positive values
in registers. The LEN observer also keeps the last nonzero residue.
The guest checks SP and DPC activity around the aperture and records
the realized Count and beam brackets for both PCM offers. At +832,000
Count from the first offer it takes a STATUS/LEN/STATUS sample with
the new interrupt still pending. CP0 delivery and the MI.AI mask
remain disabled until the measurement finishes.

```sh
# USB commands on accu64.z64: RUN 1402 00000001, then RAW 1402
python3 tools/check_ai_graphics_promotion.py report.bin --check

# Equivalent cold mailbox selection
python3 tools/scope_mailbox.py select accu64.z64 ai-graphics.z64 1402 1
```

The 7,504-byte raw report retains all 12 visits, realized brackets,
signed active-minus-idle Count intervals and subsequent LEN differences
in bytes. The scope checks paired offer apertures, FIFO state, interrupt
ACKs, producer and pixel witnesses, and PCM and surface guards. Timing
differences are observations.

[Console qualification](qualification/ai.md#first-fifo-promotion-during-paced-graphics)

## Opening LEN and the first two refill beats

`RUN 1402 00000002` selects AIF1. The existing closed NTSC VI mode,
DACRATE 1,520 and BITRATE 22 stay fixed. Each visit submits one silent
descriptor of 16, 128 or 2,112 bytes from the same address into an idle
enabled FIFO. The two Count gates are +65,536 and +66,304 after the
retrace bracket. Each cold boot repeats the matrix in reverse order.

The assembly at `801A8000` warms itself before the gate. It brackets
VI_CURRENT, the pre-offer STATUS counter and the CPU's LEN store. The
first read follows immediately, then four adjacent reads follow at a
selected offset. The assembly retains every result and Count stamp in
registers until the last read. LEN visits reach past +1,024 Count.
Separate visits use the same read instructions for BUSY and raw MI.AI.
The guest preserves the later IRQ, ACK, drain, and silent PCM guards.

The guest checks the immediate offered LEN and the later two-beat
readback in the +80 and +128 bursts. It keeps the separate transition
brackets as signed observations. A read first observed positive
gives an upper bound. An initial zero can still be idle before the
descriptor is visible. The decoder retains the raw pre-offer DAC
counter and its Count bracket with every transition.

```sh
# USB commands: RUN 1402 00000002, then RAW 1402
python3 -B tools/scope_mailbox.py select accu64.z64 aif1.z64 1402 00000002
python3 -B tools/check_ai_idle_refill.py capture.bin --check
```

[Console qualification](qualification/ai.md#opening-len-and-the-first-two-refill-beats)

## Idle refill across a scanline

`RUN 1402 00000003` selects AIF2. It uses the same fixed sampler at
`801A8000`, the closed progressive NTSC mode, silent PCM source and the
AIF1 drain and acknowledge checks. Every visit offers 128 bytes to an
idle, enabled AI. The Count gates step from +65,536 to +66,304 by 128,
with the early and late gates repeated 2,979 Count later on the
adjacent scanline. Separate BUSY and raw MI.AI visits at the original
anchors use the same sampler. LEN visits preserve the immediate read
and the bursts at 0, 12, 24 and 48 Count.

The packet adds independent brackets for the transitions to VI_CURRENT
42 and 44, before the measured aperture. It keeps the pre-offer beam
and DAC STATUS reads, the separate LEN store and the later beam read.
The guest checks the reference edges, FIFO and immediate readbacks,
IRQ acknowledgement, drain and PCM guards. Refill timing remains a
signed observation. The two complete visits use reciprocal order.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 aif2.z64 1402 00000003
python3 -B tools/check_ai_idle_refill.py capture.bin --check
```

[Console qualification](qualification/ai.md#idle-refill-across-a-scanline)

## Opening AI request versus a CPU RAM load

`RUN 1402 00000006` selects AOC1. Parameter 7 starts in the reverse
order. The test keeps an empty AI enabled at DACRATE 1520 and BITRATE
22 and offers 128 bytes of silent PCM or writes zero to the same
AI_LEN register. The guarded PCM starts at physical `0x20c000`.
An uncached read opens the CPU row in each of two banks before every
offer. The following CPU load reads `0x20c900` in the AI bank or
`0x1a6900` in another bank. Both addresses contain checked guard words.
VI crosses an empty vertical window and stops before the measurement.
The installed sampler launches at +384 or +1,024 Count from a rising
RI BANK sample, with refresh running.

The LEN store stays at a fixed PC. The sampler inserts a single KSEG1
LW with an immediate dependent use after 0–128 resident instruction
slots. The primary matrix measures each CPU load before reading AI_LEN.
Separate visits take one AI_LEN cut after the load, or take the cut with
no CPU RAM load. The packet preserves the actual write, load and LEN
read brackets, a pre-offer DAC STATUS sample, both RI endpoints, and
the final drain and MI.AI acknowledgement. Early competing loads can
finish after the first LEN decrement is already visible. In that case
the first read supplies an upper bound without an old-value opening.

The guest checks the no-DMA timing, the two stall windows and the
same-bank difference at matched BANK-relative launch phases. Separate
LEN reads check the offered value and the first two decrements at
stable gates. The transition cuts retain their raw apertures for the
comparison of CPU interference with LEN visibility. They bracket
observable behavior while individual bus grants remain unobserved.
[Console qualification](qualification/ai.md#opening-ai-request-versus-a-cpu-ram-load)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 aoc1.z64 1402 6
python3 -B tools/check_ai_opening.py capture.bin --check
```

## LEN phase after restarting a drained FIFO

`RUN 1402 00000005` selects ART1. A silent 64-byte primer drains before
the restart. The DAC stays enabled at DACRATE 1520 and BITRATE 22.
With quiet progressive NTSC timing, the first train offer moves
through five offsets spanning 1,465 CP0 Count, about one stereo sample.
The remaining offers have fixed offsets from their assigned retraces.
The final offer is 16,384 Count later within its retrace to leave
room for the late LEN cut. The two visits reverse the offset and
grouping order.

Both trains play the same 32,384 bytes from the same RDRAM range.
One makes 15 offers at consecutive
retraces. The other groups adjacent descriptors into eight offers
two retraces apart. The sampler brackets the same cumulative LEN
positions in both, including 328 to 320 bytes remaining in descriptor
14 of the original train. It records the actual LEN store and beam,
the preceding pair of raw STATUS reads, and each raw MI.AI promotion
and ACK. During the LEN cut, the fixed scratch sampler reads only
AI_LEN and keeps the endpoints in registers.

Separate idle arms take AIS2-style STATUS pairs immediately before
and after a same-value DACRATE rewrite or a sham at two retrace
offsets. These arms run after the trains. The packet retains the
full STATUS words and the tool reports modulo-divider phase shifts.
The guest checks acceptance, uninterrupted queue service, promotion
count and ACK, exact eight-byte transitions and PCM guards.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 art1.z64 1402 00000005
python3 -B tools/check_ai_restart_train.py capture.bin --check --summary
```

[Console qualification](qualification/ai.md#len-phase-after-a-drained-fifo-restarts)

## DACRATE and sample clock

Both automatic batch modes run the descriptor/interrupt checks 400–411,
the replenished-stream observation 416, and the short four-rate divider
check 421. The long-buffer observations 412–415 and the full divider
check 417 run on demand through `RUN <id>` or controller A.

IDs 412–415 use DACRATE 1519, 1520, 1521 and 1522 with one 262,136-byte
descriptor. ID 416 runs DACRATE 1520 with two continuously replenished
2,144-byte descriptors. All use BITRATE 22 like the earlier five-arm
`ai-dac-clock-physical-01` cartridge. Each descriptor points into an
8 KiB-aligned PCM area. Before starting DMA the test zeros and writes
back the entire used area and an extra guard against an address carry.

These arms measure the active stream in an approximately 30-million
CP0 Count window. Each endpoint requires matching BUSY and FULL around
AI_LEN. After the ending timestamp, the test polls through 32 more bytes
of progress, bounded by one millisecond and a poll limit. Every stable
read must report a nonzero, eight-byte-aligned length within the active
descriptor. This covers several stereo-frame phases while using the
original endpoints to compute the period. Consumed bytes equal bytes
submitted minus remaining bytes and one queued buffer when FULL is set.
Divide by four for stereo frames. The observed word is unsigned Q16 Count
per stereo frame. Divide it by 65,536 to read the period.

| ID | DACRATE | Descriptor | Earlier physical reference, Count/frame |
| --- | --- | --- | --- |
| 412 | 1519 | 262,136 bytes | 1463.5640 |
| 413 | 1520 | 262,136 bytes | 1465.5039 |
| 414 | 1521 | 262,136 bytes | 1465.5614 |
| 415 | 1522 | 262,136 bytes | 1467.4481 |
| 416 | 1520 | Replenished 2,144-byte FIFO | 1465.5041 |

The reference periods come from the earlier guest's elapsed Count and
consumed bytes across 96 VI fields. Accu64 temporarily installs the same
progressive NTSC timing geometry while retaining the framebuffer,
pixel format, filter and interrupt line. It restores the original VI
timing after the test. A standalone physical capture measured the
1520 and 1521 long-arm periods equal to each other at 1465.418–1465.419
Count per frame. The replenished 1520 arm measured 1465.562. The five
absolute periods remain observations while further runs establish
their variation.

Use `check_text.py report.txt --timing-reference silicon.txt` to
compare the periods in Count per frame with signed offsets and distances.
Default #1574 checks the absolute DACRATE-1520 period on NTSC with one
short descriptor and the same two AI_LEN edges as #421. Its timing
result is in Q16 Count per stereo frame.

ID 417 runs four sustained single-descriptor measurements with shorter
tails and checks the divider relationship seen on silicon. The periods
for 1520 and 1521 must be within 0.5 Count per stereo frame. Moving
from 1519 to 1520 and from
1521 to 1522 must each lengthen the period by at least 1 Count per
frame. The 8-byte beat quantizes each progress sample to two stereo
frames. The window is long enough to distinguish a one-tick divider
change from that quantization.

ID 421 checks the same four rates and the same divider relationships. It
brackets the CPU Count at two AI_LEN transitions 8,192 bytes apart
(2,048 stereo frames). Each bracket may span at most 256 Count. The
midpoints give a period estimate with at most 0.125 Count per frame of
timestamp-bracket uncertainty. The descriptor leaves room to verify LEN
alignment through another 32 bytes after the second edge and then drains
before the next rate is installed.

For IDs 412–416, failed-check bits 0–3 mean invalid starting sample,
FIFO underrun, invalid ending or follow-up sample or insufficient progress,
and out-of-range Q16 period, respectively. When bit 1 is set, bits 31:16
count observed underruns, saturated at 65,535. For IDs 417 and 421, bits 0–3 mark
the four divider arms in register order, bit 4 marks the equal-pair check
and bits 5–6 mark the lower and upper step controls. The expected failure
word is zero. Cleanup drains the last silent descriptor before releasing
the AI.

## AAC1 successor address carry

Send `RUN 1402 00000004` followed by `RAW 1402`. The scope uses raw
AI address and length stores at DACRATE 1520. It holds the previous
descriptor at 4096 bytes and varies the exclusive end modulo 16 KiB
across `0x1ff8`, `0x2000` and `0x0000`. It either queues the next
descriptor behind that transfer or submits it 1 ms after the first
stable idle observation, with AI_CONTROL kept enabled. It visits the
six cells in forward and reverse order.

Each visit starts with a 500 Hz synchronization marker. The
programmed successor and the address 8 KiB above it contain 1 kHz and
2 kHz stereo markers respectively, at approximately −33 dBFS peak
with 128-frame ramps. The previous descriptor plays silence. The
binary packet includes the offers, detected BUSY and FULL transitions,
LEN and raw MI.AI snapshots, acknowledgements, exact physical
addresses, and verification of the PCM and adjacent guards.

The console plays both successor addresses explicitly before and
after the matrix. The decoder requires these controls, Count-aligned
synchronization markers and an unambiguous successor tone to qualify
the recorded PCM. The guest grade covers register and buffer guards.
A register-only packet leaves the physical address result pending.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 aac1.z64 1402 00000004
python3 -B tools/check_ai_address_carry.py raw.bin --check
python3 -B tools/check_ai_address_carry.py raw.bin --wav capture.wav --require-pcm
```

The [Nintendo AI reference](https://ultra64.ca/files/documentation/online-manuals/man/n64man/os/osAiSetNextBuffer.html)
describes an address workaround for a previous end at `0x2000` modulo
16 KiB. This fixture programs the requested address directly.

## AI refill and a short SP contender

AFR1 (#4028) submits guarded, non-musical 32-byte PCM descriptors at
DACRATE 1,520 and BITRATE 15. The low-reserve pair uses the same primary
with either an empty successor slot or a queued 16-byte successor. The
first descriptor offers 16 bytes across the 2 KiB boundary in the seam
arm. Its same-page shadow preserves the rate and length and keeps all
four qwords on the earlier page. The initial-prefill comparison also
places the whole descriptor on either side of the boundary. The
same-rate empty arm keeps AI enabled and the delayed-offer control
offers its descriptor after the witness.

The CPU runs a copied I-cache worker. A read-only rising RI BANK
bracket and the guard's DPC Count origin identify the opening. The
worker checks the Count half around the actual opening and brackets
the AI LEN offer, SP RD_LEN offer, and dependent observation. VI
crosses an empty field before the fixture stops it. Stock refresh stays
enabled. All plan operands are loaded ahead of warming, and the only
deliberate RDRAM access before launch is the fixed prime. During the
timed window RI is left alone. The second RI read follows AI and SP
completion. FIFO retirement is read at independent sparse checkpoints
with a one-millisecond idle separation before the next visit. The
queue arm observes the first raw admission before clearing it, so
its promotion visit can sample a separate raw interrupt.
[Installed worker](../src/ai/ai_refill_arbiter_program.S)

The SP contender is one CPU-started, tagged qword. Its offer moves
across the AI prefill, later refill and low-reserve cuts. A donor visit
and a one-shot DMEM read use the same offer. Independent visits read
public AI_LEN, AI_STATUS, raw MI or a dependent CPU word. Cache code,
guard words, source addresses, local destination and rate stay fixed
within those comparisons.

The row-history observer reads a separate word on either candidate
page. Known CPU primes and isolated SP qwords deliberately train both
rows, including a calibration near the later aperture. The mirrored
AI-only prefills and the same-page/seam controls provide independent
tests of that proxy. The decoder exports both probe brackets and
signed upper-minus-lower durations. An eligible row-history comparison
requires matching observations at the two physical addresses and
agreement with the relevant known orders. The data are retained for
incompatible and overlapping apertures. A row witness concerns
retention after service. AI_LEN, MI.AI, the serializer and SP local
publication have their own observations.

Selectors 1 and 2 traverse the same schedules in reciprocal order.
The read-only pre-offer divider gate targets the same slice across
the observer and donor visits for each placement. It also exercises
four targeted sets from the original-console stall investigation.
The packet records the actual divider and excludes phase mismatches
from phase-matched comparisons. Selector 3 emits the compact Default
path. The ROM checks the guarded
PCM and SP payloads, FIFO admission and drain, raw interrupt
acknowledgement and opening. The packet keeps the individual timings
for analysis.
[Packet decoder](../tools/check_ai_refill_arbiter.py),
[original-console qualification](qualification/ai.md#afr1-ai-refill-and-a-short-sp-contender).

## A single AI refill crossing a row seam

ARS1 (#4044) places a 32-byte primary or 16-byte queued successor
wholly below, across, or wholly above a 2 KiB boundary. Each starts
eight bytes past a 16-byte boundary. The seam starts at the last
qword of the lower row, so within the first two qwords only the
second crosses to the upper row. The queued case keeps the primary
on the lower row. DACRATE stays 1,520 and BITRATE stays 15.
Each guarded PCM stimulus contains only non-musical test words.

The worker primes a disjoint location, then launches one descriptor
with the same AI_LEN store in every placement. A guarded DPC Count
origin identifies the CPU/RCP opening. A fresh rising RI BANK
bracket gives the refresh reference. While idle the worker finds a
BANK opportunity with time to reach the chosen DAC countdown and
channel phase. A short AI_STATUS poll bounds the actual divider at
the gate. The ROM checks the acquired countdown and flags an
exhausted search.
RI is sampled before the launch and after both devices drain.
See the [VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=179)
for the half-PClock Count reference.

Each row-history visit reads one fixed uncached word on one side of
the seam. A separate visit reads the other side. CPU and isolated
tagged SP controls establish the signed latency for both retained
pages. Sham and delayed offers keep the lower-row signature. AI_LEN,
raw MI.AI, SP DMA_BUSY and local DMEM each get their own visits. The
SP transfer reads one tagged qword from the lower row. A donor at
the corresponding offer and tap records timing without a dependent
external load.

The console grades the calibrated latency contrasts, FIFO bookkeeping,
opening phases, and final tags. Selectors 1 and 2 traverse identical
visits in reverse order. Selector 3 records the compact Default
schedule. The full packet separates transient AI_LEN and MI.AI
from row retention and SP-local publication. The row read may
overlap the traffic that leaves the retained page. These probes
bound observations across visits and leave internal AI and SP grant
order unresolved.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 ars1.z64 4044 1
python3 -B tools/check_ai_refill_seam.py mailbox.bin --check
```

[Original-console qualification](qualification/ai.md#ars1-single-refill-page-transition)
