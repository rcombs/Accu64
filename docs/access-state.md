# Remaining access-time variation

Matched original-console controls reduced cache and refill variation further.
The controls varied start delay, priming history, write readback, target address,
walk length, HSYNC period, VI fetch state, and alignment to a line boundary.
[Inputs, hashes and calibration envelopes](access-state-data.json) identify
frozen source/ROM/transcript records in the local validation archive.
All measurements here used one NTSC N64 with Expansion Pak and an X7.

## What affected the measurements

Changing the start delay through twelve CPU cycles left variation within the
same inferred CPU/RCP phase. Extra uncached reads, a quiet delay, and reading
back preceding stores did not consistently improve the bounds. Adjacent-pair
contrasts also retained tails: dirty LW/LWC1 comparisons across priming and
layout controls ranged from −10 to +11 CPU cycles. Selecting only the narrower
ordinary-suite sample would discard valid original-console measurements.

Address layout changes the intended signal. Moving the interleaved refill
fixture away from a row boundary largely removed its extra cost. Production
keeps that boundary: removing the conflict would change the workload.

Short walks were much steadier than long walks. Ordered cold refills of up to
32 lines spanned at most two CPU cycles in the length controls; 128 lines
spanned ten. Longer HSYNC periods removed much of the additional variation,
including when RI_REFRESH.EN was clear. This implicates activity coupled to
HSYNC, rather than only refresh requests or the initial CPU/RCP clock phase.
It does not identify a unique internal controller operation.

## Quiet cache/refill windows

The adopted preparation first blanks both horizontal and vertical output.
Horizontal blanking alone left substantial extra costs when VI was running.
A field transition clears inherited vertical-fetch state; this setup runs
with refresh enabled. The temporary field has V_SYNC 511, V_START 03ff0000
and VI_INTR 1023, all saved and restored afterward.

For each probe, the guard waits for the same 0→1 RI refresh bank transition
before disabling refresh. It sets H_SYNC 4095 with matching LEAP and starts
VI briefly. After cache preparation, assembly waits for a
fresh VI_CURRENT line edge, stops VI, performs the two uncached priming reads,
and measures the original instruction sequence. The wait is bounded and
outside the scored window. VI_CURRENT did not advance with VI_CONTROL zero
in the failed alignment control, so polling a stopped counter cannot align
these tests.

Recovery stops VI and restores the fast H_SYNC 1023 period before enabling
refresh. Fast sweeps between short groups and on cleanup retain the existing
refresh budget; the maximum refresh-disabled interval remains 3 ms. All
modified VI fields are restored and checked, including on setup failure.
The fault hook restores refresh before general exception handling. The
explicit refresh-contention groups keep their original guard and clocks.

Two full opcode matrices used ordinary and upper-RAM buffer placement.
Across their 6,144 cache-arm samples under the new preparation, 24 of 32
absolute arms were individually exact: hot accesses were 517 CPU cycles,
invalid/clean loads 4820, and invalid/clean stores 5394. Memory arms retain
one CPU cycle of margin beyond the observed envelope; hot-cache arms remain
exact. Dirty conflict arms and their controls use eight samples, with four
samples for other cache timings. Dirty conflict arms still require several
cycles of range. Their
first full-suite holdout also measured LD dirty at 9003 cycles, below the
isolated matrix's 9005; its lower band and derived contrasts include that
valid result with one cycle of margin. Their
roughly 96 µs durations exceed the roughly 84 µs long line period, so a
remaining periodic opportunity during the measurement is plausible. That
is an inference, not a measurement of the responsible internal signal.

Refill timestamps now independently resolve CPU cycles using the same checked
six-Count-read method as cache timings. Each cohort's fifteen derived values
are reconstructed from its individual receipts. Ordered, interleaved and
dependent cold medians pooled across the two placements were 6161–6162,
6918–6919 and 6164–6165 CPU cycles. Bands include one further cycle on each
side. Derived bounds cover independent endpoint ranges; they do not assume
that separate measurements share a phase.

Relative to the preceding conditioned calibration, 52 cache bands and seven
refill bands are narrower. Twelve cache bands and six refill bands keep their
width; ordered and dependent cold refill each gain one cycle of width for
the measured phases and margin. The interleaved cold band shrinks from
6916–6930 to 6917–6920 CPU cycles.

## Evidence exclusions

The first priming studies accidentally used a cached target alias in two
experimental modes. An isolated “cold” sample became identical to the hot
sample; those modes are disqualified, and corrected studies use uncached
aliases. A first varying-length build failed to report; its loop-count word
shared a cached line with an uncached-written diagnostic pointer, suggesting
an aliasing bug. The corrected build uses coherent accesses. The initial
line-alignment control timed out on the stopped VI counter. Raw inputs and
failed builds are retained, and regression fixtures check these rejection
paths. They do not contribute to production calibration.

These bounds still require fresh PAL and additional-console qualification.
The upper-RAM matrix is a placement control, not an exhaustive Expansion Pak
test. Ordinary ROMs retain base-4-MiB support and test private upper-memory
allocations only when installed RAM is available.
