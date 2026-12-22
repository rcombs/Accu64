# Controlling timing state

[VI, refresh, and timing-state qualification](qualification/timing-state.md)

Additional NTSC N64 / Expansion Pak controls tested whether the remaining
refresh-free timing spread can be reduced by preparing more state. The
cache/refill/index scored instruction words stayed unchanged. Their target
buffers also kept the same addresses across the diagnostic builds.

Each comparison interleaved the control and treatment, reversing visit
order on alternate rounds. Data and device-state witnesses remained enabled.
The research comparisons below precede the production integration described
at the end. Raw receipts, source snapshots, ELF files and reproduction scripts
are retained by ROM SHA-256 in the local Accu64 validation archive.
[Per-build summaries and input hashes](timing-state-data.json) cover six
cold boots, 2,208 case visits and 25,024 individual samples.

## Two-read preparation

The refill probe already ends preparation with an uncached read from its
private priming word at offset `0x1000`. The treatment adds an uncached read
of the first target word immediately before that read. Neither read is
inside the scored Count window. The cache and index controls use analogous
pairs of uncached reads from their private backing storage.

Pooling the first three cold boots gives these raw Count envelopes. There
are 288 samples per refill arm and condition, and 96 per other row and
condition. These envelopes describe individual samples, rather than the
median values displayed by the ordinary refill tests.

| Workload | Original preparation | Two-read preparation |
| --- | --- | --- |
| Ordered cold refill | 3080–3086 | 3080–3081 |
| Dependent cold refill | 3082–3088 | 3082–3083 |
| Interleaved cold refill | 3459–3464 | 3459–3464 |
| Isolated cold refill | 30 | 30 |
| Cached LW | 258–259 | 258–259 |
| Invalid LW | 2409–2415 | 2409–2413 |
| Dirty LW conflict | 4501–4508 | 4501–4508 |
| Dirty SW conflict | 4503–4509 | 4503–4507 |
| 512-line dirty index sweep | 5378–5386 | 5377–5383 |

The strongest repeatable improvement is in ordered and dependent cold
refills. A fixed 32-CPU-cycle settling delay did not reproduce the same
uniform improvement. This implicates recent access history, but does not
by itself identify a particular internal RI state machine. Interleaved
refills and dirty writebacks still need an envelope. The index sweep also
changes its center; conditioning cannot be treated as a drop-in range edit.

## Count alignment

An eight-tick gate aligned refill start stamps modulo eight, but left three
start residues modulo 24. It did not consistently reduce timing spread.
Count and the RCP have a 3:4 frequency ratio on this console, so a
power-of-two Count boundary alone does not select one relative RCP phase.
[Clock definitions](https://github.com/n64brew/realitydevkit/blob/db6698d2dcf744353053bdfde152761b6e0e3275/include/n64sys.h)

Twelve-tick polling exposed another trap: a polling stride can repeatedly
miss the requested phase. A bounded first implementation sometimes exhausted
its retries; its actual timestamps demonstrate that failure. Those samples
are retained as failed phase-lock attempts, not evidence of aligned timing.
A modified stride reduced the start-phase spread, but still did not fix the
CPU half-tick or consistently improve measured costs. Absolute Count phase
also needs validation across resets before it can support narrower bounds.

## Automatic RI clock stopping

A separate comparison clears the transmit stop bit, receive stop bit, or
both in `RI_MODE`, crossed with the two-read preparation. It preserves the
operating-mode bits, checks register readback and restores the inherited
value after each case. This leaves refresh suppression unchanged.
[SGI register definitions](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)

None of the clock-stop combinations produced a consistent reduction in
spread. There is no measured reason to change these bits in production.

## Recovering the sub-Count phase

A self-checking timestamp prototype removes Count quantization without
resetting Count or selecting an absolute launch phase. It reads Count three
times before the scored interval, with instruction spacings of 3 and 5 CPU
cycles, and three times afterward, spaced 3 and 3 cycles. All timestamp code
must be resident in I-cache. The original scored instruction words remain
unchanged.

Let the start readings be `s0,s1,s2` and the end readings `e0,e1,e2`.
The measured interval is `s2` through `e0`. Require:

- `s1-s0` is 1 or 2 Count, `s2-s1` is 2 or 3, and their sum is 4.
- Each adjacent end difference is 1 or 2 Count, and their sum is 3.

These constraints check the assumed spacing. The odd-spaced reads expose
the CPU half-tick phase. Inferred elapsed CPU cycles are
`2*(e0-s2) + (e1-e0) - (s1-s0)`, using wrapping 32-bit Count differences.
The [independent decoder](../tools/check_timing_state.py) rejects receipts
whose spacing checks fail. It also checks the producer's corrected values.

The first prototype caught 97 I-cache misses in its newly added timestamp
prefix. Their spacing checks failed and no corrected costs were accepted.
Explicitly filling both preceding I-cache lines fixed that preparation bug.
The full 32-opcode/state matrix then produced **4,096 valid timestamp
receipts, with zero invalid receipts**, on a separate cold boot:

| Workload | Raw Count | Reconstructed CPU cycles |
| --- | --- | --- |
| All eight cached-hot opcodes | 258–259 | **517 exactly** |
| Primed SW invalid / clean | 2696–2697 | **5393 exactly** |
| Primed SD clean | 2696–2697 | **5393 exactly** |
| Primed LW invalid | 2410–2413 | 4820–4826 |

Each opcode/state and preparation condition has 64 samples. The two hot
preparation conditions together provide 1,024 exact 517-cycle results.
Misses and writebacks retain variation after quantization is removed;
phase correction cannot make their remaining envelopes disappear.
[Retained hardware vectors, including invalid prefix receipts](../tests/fixtures/count-phase.json)

Run `python3 tools/check_timing_state.py RUN_DIRECTORY --expected-visits 1024`
to check the full-matrix capture. The tool also reads the ordinary STATE
controls without CLOCKPAIR records. The mathematical reconstruction tests
cover both CPU half-ticks and Count wraparound; 47 host tests passed.

## Initial production integration

This section records the earlier two-read integration. The subsequent
[access-state study](access-state.md) changes the cache/refill preparation
contract again and provides the current bounds.

Production now uses two-read preparation for the cache and refill probes,
and checked phase-aware timestamps for cache measurements. All 64 cache
bands and six refill bands are narrower than the preceding refresh-free
calibration. Eight hot opcode rows require exactly 517 CPU cycles, and
their four paired contrasts require zero. Non-hot cache bands retain
headroom around measured CPU-cycle envelopes, with contrast bounds derived
from independent endpoints. The 4 MiB-constrained run exposed an SD dirty
sample at 9015 cycles; that valid result is included with two cycles of
headroom, along with its derived contrasts.
Another holdout measured an SW dirty-minus-clean contrast at 3610 cycles.
That paired result does not identify which arm exceeded its independently
calibrated envelope, so the SW bounds conservatively allow both directions
that reduce the contrast. A subsequent constrained full-suite run measured
SD clean at 5397 cycles, despite the isolated matrix's exact 5393; another
normal-memory boot independently measured SW invalid at 5397. The SW
invalid/clean and SD clean bounds therefore retain an upper limit of 5399,
including two cycles above that valid production result. Their derived
contrasts include the expanded endpoints. The two-read preparation reduces
variation but does not establish a complete reset of memory-controller state.

The ordered cold refill band is 6160–6162 in half-Count units, and the
dependent cold band is 6164–6166. Two interleaved-refill bands instead need
wider envelopes: valid native and relocated-buffer results reached 6928
and 5131 respectively. These results remain part of calibration.

Historical receipts retain their original preparation, timestamp contracts
and reference bands. New full-suite cold/warm and targeted holdouts replay
against the current tables, including a diagnostic with all principal
cache/refill buffers moved 3 MiB into Expansion Pak RAM and a run with the
SDK allocator and stack constrained to 4 MiB. The scored instruction words
remain unchanged. Fresh PAL qualification is still required.
[Integration receipts](../tests/fixtures/precise-timing.json) ·
[Console qualification](qualification/timing-state.md#integrated-refresh-calibration-and-base-ram-operation)
