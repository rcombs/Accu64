# Behavior and timing scoring

A mixed test contributes to Exact when its functional checks pass, and to
Timing when it has a valid timing measurement. It can therefore appear as
an Exact match and an out-of-range Timing result in the same batch. The
overall pass/fail total counts the test once. A functional failure retains
its exact diagnostic value; measurements from that invalid run do not
contribute to Timing.

## Scoring retained measurements

For a simple test, initialize the functional result with `accu_exact` and
append qualified measurements with `accu_timing_check`. A passing exact
comparison becomes `ACCU_TIMING_MATCH`. Timing accumulation retains the
largest absolute distance outside the inclusive reference bounds, keeping
the first evaluated measurement on ties. All measurements accumulated in
one result must use the same unit.

Use the [timing contract](development.md#set-the-timing-contract) to choose
the expected value for each retained sample. For an exact CPU-cycle cost,
pass that value as both bounds. If several opening phases or device states
produce different costs, select each sample's expected value from its
phase or state witness before comparing the elapsed time. Keep the raw
phase and timestamps so a miss can be traced to the relevant condition.

For CPU timing, score the [resolved cycle interval](development.md#resolve-individual-cpu-cycles)
when the fixture can recover it. A doubled Count delta still has two-cycle
quantization. If the fixture can record only Count, keep the timestamp
uncertainty in the grade and identify the measurement as Count in the
report.

Submit each qualified operation, segment, or checkpoint as its own timing
comparison alongside the total. This lets an early interval and a late
interval each fail even if their errors cancel in the total. Collect only
witnesses whose placement preserves the workload's timing, then run the
comparisons after measurement.

Nested graders can use `accu_timing_in_range`, `accu_timing_at_least`,
`accu_timing_at_most`, and `accu_timing_overlaps`. They return the original
Boolean decision while collecting its numeric measurement. The guarded
runner resets the collection before each test and merges it after cleanup.
Do this work after measurement, away from live polling loops and warmed
code whose execution time defines the result.

Keep the packet's failure flags and raw measurements for diagnostics. Use
`accu_exact_scored(result, flags, timing_mask)` to remove dedicated timing
flags from the functional verdict. It conservatively retains those flags
when no numeric miss has been collected. This is not a substitute for
separating shared flags: if a flag can also mean missing evidence, bad
state, or a failed fixture, retain that condition separately in the
functional verdict, even when another timing check fails. Apply this split
before compressing an arm's flags into a single Boolean failure bit.
Collect a complete retained cohort before calling the reporting helpers when
extra calls between trials could disturb the next trial's cache state.
Keep a sampler's assumed warm instruction path explicitly prefetched; a
caller's current layout must not decide which observer branches are warm.
Keep live poll state, event ledgers and samples on verifiable, distinct
data-cache indices when a writeback can perturb the measured interval.
ID 384 uses a fixed scratch workspace and retains diagnostics after cleanup.
Adding a grader's stack frame must not change the polling fixture. ID 39
keeps grading in an after-cleanup callback and tail-calls its original
measurement function. Even scoring after a loop in the same C function can
change register allocation and the live frame inside that loop.

One-sided predicates report the signed miss against `0..0`, in the
measurement's native unit. Inclusive two-sided checks retain their value
and reference band. Overlap checks report the closest feasible endpoint
when the measured bracket is outside the reference band. Keep the complete
bracket and the identity of each arm in the diagnostic packet.

Every scored verdict must satisfy [Deterministic verdicts](development.md#deterministic-verdicts):
tests must never be probabilistic and must be guaranteed to pass on correctly
functioning original hardware in their documented supported configuration,
on every run. Score every retained measurement against its applicable
checks. Do not use means, medians, M-of-N thresholds, majority voting, or
retries to excuse individual failures. Statistical summaries belong in
diagnostics only. Missing trials and unmatched phases remain functional
fixture failures; obtaining valid evidence must not depend on luck either.

Existing uses of `accu_score_median_overlaps`, aggregate timing scores, and
`accu_timing_require` with fewer required successes than trials are legacy
violations to repair, not approved scoring patterns. The historical audit
below describes their retained behavior, not an exception to this rule.
Checkpoints of collected predicates preserve a normalized scale without
applying that conversion twice.

## Common measurement scale

Tests that combine different native units call `accu_timing_relative`
before collecting samples. Their reported range is `0..0`, and the value
is the signed bound miss in parts per million (ppm):

```
ceil(abs(miss) * 1,000,000 / max(abs(reference endpoints), 1))
```

Restore the sign after rounding away from zero. For a one-sided check,
the denominator is the absolute checked endpoint, with a minimum of one.
For example, 220 against `100..200` reports `+100000` ppm; 90 against that
band reports `-50000` ppm. An accepted check reports zero. Values exceeding
the signed 32-bit transport range saturate; native raw measurements remain
available in the packet. Ppm compares the miss against the specified
reference magnitude, rather than expressing a percentage of elapsed run
time.

This scale is used by DMEM bandwidth and contention, SI/SP overlap and
serial DMA, IMEM same-address branch, CPU SP completion/resume, RDP width
cadence and alignment, load-pipe, post-SP/retained scanout and depth
contrasts, and matched fetch/short-row tests. Their names generally carry
`[ppm]`. ID 1039 (`rsp.dma.rsp-busy-512`) also uses ppm because its qualified
wait counts and Count completion bounds have different units. Alternate
scopes of a shared row may have only functional or observed results.

## Suite audit

For workloads that retain measurements without grading the underlying
behavior or timing, see the [in-ROM validation audit](validation-audit.md).

The suite-wide audit covers the ROM graders and shared include files,
including on-demand scopes. It moves quantitative reference bands and
latency/throughput contrasts out of Exact in these families:

| Family | Measurements retained in Timing |
|---|---|
| CPU caches and refill | Hit/fill duration, copy/refill penalties, spacing and refresh contrasts, beam service, instruction-fetch and reuse contrasts |
| CPU/SP interface | Read/store/issuer timing, release phase/length, Count and CPU-clock resume contrasts, posted reads and writes |
| RSP execution and DMA | Branch and FC0 timing, DMA row/seam completion, IMEM cursor/retirement, vector throughput, bandwidth and contention |
| RDP command and raster paths | Fetch/IRQ bands, publication envelopes, command slots, FIFO credit/bursts, startup, load-pipe, raster service/footprint/edge contrasts |
| RDP/VI/RSP interaction | Retained and post-SP scanout/depth contrasts, wrap/remaining-work comparisons, producer offers, second-yield cadence and tail timing |
| AI, PI, SI and VI | Divider rate and continuity progress, raw serial timing, completion ownership, wire overlap, field cadence, mailbox/queue and producer timing |

This does not turn register semantics, payload comparisons, event ordering,
fixture admission, matched-phase coverage, timestamp validity, or hard
watchdogs into performance measurements. A missing completion or invalid
measurement remains a functional/setup failure. Comparisons that establish
causal order or the validity of a sampling aperture retain that role.
Uncalibrated observations remain observations. That conversion preserved
existing reference bounds, median/majority requirements and documented
retries. The statistical acceptance rules still require repair under the
deterministic-verdict requirement above.

Two shared packet flags now have dedicated timing counterparts: AFP1
(`ai.fifo-retrace-phase`) uses `0x200` for field/promotion bands while
`0x100` retains invalid phase/state evidence; TMS1 uses `0x80` for the
long-minus-short TMEM counter contrast while `0x40` retains invalid
counter activity. Existing decoders still treat any raw flag as a failed
check. The ROM row separates their functional and timing verdicts.

The landing rebase also covers mapped texture composition (MTC1), visible
scanout/origin contrasts (MTV2), and short FullSync prefixes (SFR1). Their
state, surface, TMEM and event-order checks remain functional. Each SFR1 bare
IRQ must now meet the ordinary band. Each load-pipe trial must
meet the cursor bounds and intersect its own terminal timing band,
including the backlog-specific bound for the advanced 2 KiB NOP arm.

SFR1 retains its original `0x20` flag for IRQ-minus-CURRENT and cross-prefix
latency contrasts. These compare independent observer trials and contribute
to Timing. Actual event-state and freshness checks within each captured run
remain functional. The timing collector is initialized inside the
post-measurement grader, so its setup call cannot alter the measurement
function's live frame.

Both short-TMEM and short-FullSync scopes explicitly prefill the complete
fixed sampler before each visit. A cold first observer can delay the RDP
while fetching its own instructions; matching register and payload checks
alone do not establish the qualified warm measurement path.
