# Concurrent peripheral memory access

[Peripheral contention qualification](qualification/contention.md)

IDs 800–853 and 860–889 measure uncached CPU loads while several RCP bus
masters are active. They complement the [single-peripheral probes](memory.md). The
combinations model devices expected to coexist during rendering, audio,
controller polling and cartridge streaming. The command lists and DMA bursts
are synthetic; their sizes are not a claim about a particular game's traffic
or frame time. CPU interrupts and SDK Joybus work are suspended during each
cohort, and refresh remains enabled.

VI scanout is enabled in **both** arms of every group: progressive NTSC,
320×240 RGBA16, from a private framebuffer. The remaining devices are:

| Base ID | Control | Treatment | Sweep |
|---|---|---|---|
| 800 | VI | VI + RDP | 16 line/delay coordinates |
| 806 | VI | VI + AI | 16 line/delay coordinates |
| 812 | VI + RDP | VI + RDP + AI | 16 line/delay coordinates |
| 818 | VI + RDP + AI | VI + RDP + AI + SP read DMA | 16 line/delay coordinates |
| 824 | VI + RDP + AI | VI + RDP + AI + PI read DMA | 128 coordinates, on demand |
| 830 | VI + RDP + AI | VI + RDP + AI + SI read DMA | 128 coordinates, on demand, long window |
| 836 | VI + RDP | VI + RDP + AI | 32 coordinates, refresh-anchored, on demand |
| 842 | VI + RDP + AI | VI + RDP + AI + SP read DMA | 32 coordinates, refresh-anchored, on demand |

The default batch uses the four 16-coordinate groups and the short versions
below. Each short version selects eight coordinates from its corresponding
full sweep and keeps both arm orders and all overlap and data checks.

| Short base ID | Full base ID | Selected coordinate indices |
|---|---|---|
| 860 | 824 | 0, 1, 18, 37, 64, 91, 110, 127 |
| 866 | 830 | 0, 17, 34, 51, 76, 93, 110, 127 |
| 872 | 836 | 0, 3, 6, 9, 18, 23, 28, 31 |
| 878 | 842 | 0, 3, 6, 9, 18, 23, 28, 31 |

Six rows per group report control min/max, treatment min/max, then paired
treatment-minus-control min/max. Each automatic batch measures one cohort
per enabled group and shares it across its result rows. Every coordinate is measured in **both
orders**, controlling drift from always running the same arm first.
An explicit `RUN <id>` always measures a fresh cohort.

## Pre-integration N64 observations

The pre-integration [reference data](contention-reference.txt) and
[capture provenance](contention-reference.json) cover full, fast and
full-runtime cohorts on the earlier qualified ROM. The integrated landing
ROM has a separate [qualification record](qualification/contention.md#integrated-memory-and-contention-suite) and
[reference data](landing-reference.txt). Paired added-time envelopes in the
earlier captures were:

| Added contender | Existing background | Added time per CPU window |
|---|---|---:|
| RDP | VI | +1.79 to +2.97 µs |
| AI | VI | −0.49 to +0.34 µs |
| AI | VI + RDP | −0.49 to +1.02 µs |
| SP read DMA | VI + RDP + AI | +6.21 to +8.06 µs |
| PI DMA | VI + RDP + AI | −0.58 to +1.60 µs |
| SI DMA | VI + RDP + AI, long window | −4.67 to +8.30 µs |
| AI, refresh-anchored | VI + RDP | −0.49 to +0.64 µs |
| SP read DMA, refresh-anchored | VI + RDP + AI | +6.17 to +8.19 µs |

Except SI, these windows perform 64 loads; SI performs 4096. These are
extrema of actual paired differences, not differences between independent
minima/maxima or mean slowdowns. Negative differences reflect phase/history
variation and do not establish that a peripheral improves CPU latency.
Address placement and traffic differ from the single-master fixtures, so
their costs cannot simply be summed to predict these results.

The original full and fast USB batches took about 42.6 and 25.5 seconds respectively,
before fast mode also omitted long-buffer audio observations (see [AI](ai.md)).
Current builds select the shorter streaming cohorts in both batch modes.

IDs 848–850 report the maximum edge-detection width, minimum starting-phase
lower bound and maximum starting-phase upper bound for group 836. IDs
851–853 report the same for group 842. IDs 884–886 and 887–889 report
the corresponding bounds from groups 872 and 878. Both arms contribute.
All values are CP0 Count ticks; one nominal tick is about 21.33 ns. Paired
differences are signed two's-complement words. Timings remain observations,
with no assumed universal pass/fail bands.

The comparison is a marginal cost against the stated background: for
example 818 measures the additional effect of SP DMA with VI/RDP/AI already
active. It is not a comparison against all devices disabled. Envelopes from
separate cohorts cannot establish exact additivity of contention costs.

## Traffic and overlap witnesses

Short windows execute 64 dependent loads through a private 64-node KSEG1
ring. RDP fills a separate 512×128 RGBA16 buffer, with a terminal FullSync.
AI plays 128 zero bytes at DACRATE 1520 and BITRATE 22. SP reads 32 rows of
4096 bytes (128 KiB total) into halted DMEM. PI copies 32 KiB of this ROM
into another private buffer. These use the same traffic sizes as the
corresponding single-master probes.

The SI group uses 4096 dependent loads in a hot 16-load loop. Its backgrounds
are deliberately long enough to remain active: four 512×512 RDP fills and
a silent 1024-byte AI descriptor. The SI copies 64 bytes from the already
quiescent PIF RAM; it does not send commands to accessories or start a new
Joybus transaction. This longer window includes the short SI transfer's
completion. Its absolute durations should not be compared directly with
the 64-load groups.

Each active RDP/AI/SP/PI must be busy at both witnesses bracketing delay and
timing. Inactive slots must be idle at both. The SI treatment instead requires
busy before and idle after its long window. The status reads bracket the
Count window with a small polling gap; they are not electrical timestamps
of individual bus beats. AI is an active stream with sparse memory beats,
so some short windows can contain no AI beat.

RDP, AI and the extra DMA are launched in that fixed order by assembly.
They cannot start atomically. Matched status reads sample all three slots in
both arms. DP completion must raise MI.DP, and GPU pixels and DMA destinations
must replace inverted endpoint tags. SI verifies all 64 bytes. Every CPU
ring must return to its starting pointer. VI control, origin and horizontal
window must retain their configuration, and the observed line-counter
interval must stay within the visible field without wrapping.

All buffers are disjoint. Cleanup drains each submitted job, acknowledges
test-owned interrupts, restores device masks/cursors and VI state, and
restores borrowed SP DMEM. A previously pending PI interrupt is preserved.
Write-only RDP render state and AI DAC/precision settings are owned by the
fixture, as in the individual-device tests. Polling is bounded. An assembly
submission marker lets exception cleanup distinguish a prepared slot from
a job actually submitted to hardware.

## Phase and cache controls

The assembly executes the actual load body once before starting devices,
then stays inside that routine through setup and measurement. This prevents
the C caller or a polling helper from displacing its warmed instruction
lines. The final load is consumed before the ending Count stamp. Result
stores and status reads are outside the measured instruction window.

Each arm first waits through a preceding scanline to the same target line.
The 16-coordinate groups distribute target half-line counters across
80–320. The first eight delays are consecutive; the other eight use
`((n - 8) * 293 + 17) % 2048`. Group 824 uses 128 lines across 80–334,
with consecutive delays for its first 64 coordinates and
`((n - 64) * 73 + 17) % 2048` for the rest. Group 830 crosses 16 earlier
scanlines, 80–110, with eight fine delays: 128 distinct coordinates. Its
early positioning leaves room for warming and the long window while keeping
all measured loads in the visible field.

Every delay iteration is five CPU cycles, after the **last** MMIO status
read. Five is coprime with Count's two-cycle cadence and the three-CPU-cycle
period of the CPU/RCP clock relationship. No later MMIO can erase that
intended delay before the first Count stamp.

The anchored groups use fine delays 0–31 and scanlines across 80–328.
Both arms wait for RI_REFRESH bank 0→1 **before launching traffic**, after
warming. They preserve the Count bracket around the observed edge and the
starting stamp, exposing the polling uncertainty and launch-to-measurement
offset. This anchors to an observable bank transition, not a proven
electrical start of refresh. The extra device changes startup work; a common
edge and requested delay do not promise identical instantaneous bus phase.

## Full and fast modes

Both suites leave 824–853 on demand with reason `0x00100000`. Fast also
omits tests that took at least 500 ms in a cold Default run on an original
NTSC console with an Expansion Pak. The measurement includes loading the
test overlay and test cleanup. When several rows share a measurement, Fast
skips the whole group so a later row cannot rerun that measurement. Select
any of these rows with A or `RUN <id>` to measure it individually.

Open **Test sets** with C-left to select Fast, or send `FAST` over USB.
Fast omissions use reason `0x00020000`. The text checker accepts them with
`--allow-fast-mode`.

## Failure word

| Bit | Meaning |
|---|---|
| 0 | Target scanline wait expired |
| 1–3 | RDP, AI or extra-master busy/completion witnesses differed |
| 4 | VI configuration changed or the observed interval left the visible field |
| 5 | CPU pointer result or elapsed-time sanity check failed |
| 6 | Refresh bank transition was not observed within the polling bound |
| 7 | A submitted device failed to complete within the polling bound |
| 8 | RDP destination tags did not become the fill color |
| 9 | SP/PI/SI destination tags differed |

Bit 12 records the arm, bits 22:16 the coordinate index and bit 24 the pair
order. Setup skip 1 means a required initial device state was unsuitable.
Runner skip `0x100` means SDK Joybus did not drain.
