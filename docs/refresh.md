# RDRAM refresh and timing

[VI, refresh, and timing-state qualification](qualification/timing-state.md)

Cache-index timing (32–35), cache costs (700–763), refill costs
(781–795), and baseline CPU memory observations (900–947) use the
[bounded refresh guard](cpu.md#refresh-free-memory-baselines). Each scored
window excludes automatic refresh; accelerated refresh sweeps between
windows preserve memory contents. These are measurements under that
explicit contract, rather than native scanout/refresh conditions.

Cache and refill groups additionally use the
[quiet VI/HSYNC preparation](access-state.md): a long line while refresh is
disabled, followed by fast recovery sweeps. Index timing, baseline memory
observations and explicit refresh-contention groups retain their preceding
clock setup.

## Other tests affected by refresh

| Tests | Possible refresh contribution | Contract |
| --- | --- | --- |
| SP DMA, including progressive transfers and IMEM arrival/fetch races | RDRAM transfer progress and completion | Keep automatic refresh; DMA is part of the interaction under test. Functional cursor/data checks do not imply a fixed bandwidth. |
| CPU/RSP concurrent loops (298–299) | DMA progressing alongside a resident CPU loop | Keep automatic refresh and retain the DMA progress witnesses. |
| RDP memory operations, including newer main's fill-cost 386 | Command fetch, framebuffer/depth writes, texture reads | Keep automatic refresh for functional and contention tests. Completion timing can include refresh. |
| VI and paced RDP/VI (including 378–379) | Framebuffer reads share RDRAM; refresh scheduling follows HSYNC | Keep the specified VI geometry and normal refresh. Visible-versus-blank comparisons do not isolate VI from refresh phase. |
| AI, PI, SI DMA | Their RDRAM side and CPU completion polling | Keep automatic refresh for end-to-end device tests. Peripheral or launcher failures still need separate investigation. |
| RSP scalar branches (1025, newer main) | CPU observation of completion; the scored RSP program itself has no RDRAM traffic | No range change supported by the matched control below. |

Disabling refresh around every memory-related test would change the
interaction being measured. Conversely, a fixed latency reference for a
new isolated RDP or DMA baseline should control refresh explicitly before
calibration. An empty VI horizontal window preserves HSYNC and refresh;
it does not disable refresh. The guard's accelerated HSYNC is unsuitable
for tests that require ordinary active scanout.

### Test 1025 control

The 1025 RSP program and CPU polling implementation from source
`fcdf2543151dabfcc8a7c89b902293ab1dcd7f35` were copied unchanged into a
diagnostic build. Eight passes alternated native HSYNC/LEAP and accelerated
`1023` / `03ff03ff`, with an empty horizontal window in both arms.
All 384 trials passed, including the final DMEM checksum, HALT/BROKE, PC,
and absence of DMA.

Across all arms, native tight-poll completion bounds covered
18429–18489 Count for untaken branches and 19959–19996 for taken branches;
accelerated bounds covered 18420–18489 and 19956–20007. Tight brackets were
at most 34 Count in either mode. Sparse polling produced brackets up to
118 Count in either mode. The distributions overlap and give no evidence
that refresh changes the RSP's branch issue cost or requires wider bounds.
The diagnostic ROM SHA-256 was
`c72390c70eca2d51eb3e2fe751fb5fdf7453e713b31afb0add21fcf72fd0bf35`.
This is a refresh-rate control, not an electrical timestamp of RSP halt.
Changing refresh rate can still alter CPU observation phase.

## Explicit refresh contention

Current IDs are 1200–1229. Pre-integration archived refresh runs used
1100–1129; those receipts keep their original IDs, and the decoder supports
both namespaces. Current ROMs use the earlier IDs for separate RDP tests.

IDs 1200–1229 compare enabled and disabled automatic refresh with VI output
off. Both arms use the same accelerated HSYNC/LEAP and recovery sweeps.
The enabled arm never rewrites an already-enabled RI register. Each pair
starts from an observed refresh-bank transition, with Count bounds retained
for that observation. An individual run uses sixteen phase offsets and both
visit orders. Default uses offsets 0, 2, 8, 11, 12 and 15 for CPU loads
and offsets 8 and 12 for the longer and shorter SP-read regimes. Each
selected offset runs in both orders. The SP write and RDP fill cohorts complete and verify an enabled
priming write before sampling the paired timings. The primed writes remain
in one timing regime across the phase sweep, so Default checks offset 12
in both orders.

| IDs | Workload |
| --- | --- |
| 1200–1205 | Resident cached dependent loads, a control without scored RDRAM reads |
| 1206–1211 | The same dependent load ring through the uncached alias |
| 1212–1217 | SP DMA from RDRAM to DMEM |
| 1218–1223 | SP DMA from DMEM to RDRAM |
| 1224–1229 | RDP RGBA16 framebuffer fill and FullSync |

Each group reports disabled minimum/maximum, enabled minimum/maximum, and
minimum/maximum paired enabled-minus-disabled differences, all in Count.
Differences are signed. On NTSC with 8 MiB, the ROM scores the paired
minimum and maximum against their own bands. The RDP fill grades bracket
each paired difference from the last busy and first complete polls in both
arms. Every pair must resolve a positive cost. The grade uses the feasible
value nearest the center of the calibrated band for each extremum. The
retained timestamps still give the raw poll endpoints. CPU trials with refresh
enabled must witness bank transitions during the
scored interval. Device trials retain the before/after bank parity: a zero
does not mean no refresh, since an even number of transitions also yields
zero. The bank edge before launch separately verifies that refresh runs.
Data and device completion checks must pass before any
cohort is accepted; a failed witness produces an exact failure.

The CPU kernel includes identical RI polling in both arms. Device probes
read RI only before launch and after completion. Pilot probes that also
polled RI during SP/RDP work lost payload blocks or failed to complete,
even with refresh enabled; removing those reads restored their data and
completion checks. Their failure logs are retained as diagnostic evidence.
A matched control added only one RI read to the working polling kernel
(ROM `cf577688c549c0ab72680b3d22d4fa47204898ae1b1f05c8657dede29611d208`)
and reproduced all three device failures. This establishes an unsafe probe
interaction on the tested console, without identifying its electrical cause.
The passing probes poll only device completion while the device is active.
Device timings
include launch and polling; their raw lower/upper stamps bracket CPU-observed
completion. They are instrumented workload costs, not isolated RDRAM bus
latencies. The accelerated schedule deliberately increases refresh pressure;
these differences are not predictions for a native PAL or NTSC workload.

USB `ACCU64/1 REFRESH` records retain the group ID, cohort, sample index,
phase, refresh enable state, edge bounds, start Count, elapsed completion
bounds, bank-transition count (CPU) or parity (devices), RI before/after values and final
pointer/cursor. Full batches share a cohort across its six metrics;
explicitly rerunning a metric collects a fresh cohort.

Validate retained USB receipts and reconstruct the extrema with
`python3 tools/check_refresh.py console.txt`. It verifies every complete
cohort's ordering and witnesses, and compares all six displayed metrics
after a full sweep. A targeted rerun replaces only its selected displayed
row; the other five keep their older measurements.

The final full warm batch also reproduced the pre-existing VI-history
failure: visible rows 854/856 behaved like blanking, despite their programmed
register state. The same pattern occurred in the unchanged pre-refresh
control. These are retained unqualified fixture measurements, excluded
explicitly from valid visible-mode calibration. The new refresh cohorts
and all 83 cache/refill baseline timings passed in that batch.

## Long refresh-bank progress scope

Default row #1525 runs this NTSC check. Use `RUN 1525` and `RAW 1525`
to capture its RIP1 packet. `RUN 1230 00000001` and `RAW 1230`
also select it. To measure RI.BANK progress at H_SYNC 1023, the
fixture crosses an empty VI field and
parks the beam before each visit. It keeps automatic refresh enabled.
Both observers launch at the same Count target after parking. The
packet retains the realized park and line apertures for each pair.

The bracketed observer uses the #1230 Count/RI/Count read order and
per-poll bookkeeping. The post-only observer uses the #799 RI/Count
read order. Both add the same three stores per observed transition.
Their 32-edge and 512-edge visits run forward and in reverse order.
The report retains every observed edge and exports the first and
last 32, every 32nd checkpoint, and the number of observed edges by
the #799 deadline of 656,250 Count. A 200 µs no-edge watchdog and a
24 ms total bound preserve partial progress and the stop reason.

The scope verifies the matched launch, alternating bank samples,
and at least one resolved multi-line gap in each of the first
and last quarters of a 512-edge visit. The 32-edge excerpts
remain available for comparing poll phase. In the 512-edge visits it
checks that the post-only observer reaches the target by the #799
deadline and that the bracketed observer reaches it after that
deadline. The addressed REF_ROW measurement is a separate #1231
scope. Read the RIP1 packet with:

```sh
python3 -B tools/check_refresh_progress.py progress.bin
```

Add `--all-edges` for all raw Count brackets and RI words. Decoded gap
lengths describe successive observed bank values. Inferring refresh
work or counting missed toggles requires an independent witness.

### Per-poll observer slots

Send `RUN 1230 00000004` followed by `RAW 1230` for two reciprocal
visits to five 512-edge observers. The scope keeps the bracketed and
post-only bodies, then reuses the bracketed body with the following
instruction-slot controls.

- Replace the two ordinary per-poll stores with NOPs.
- Replace the leading Count read and subtract with register-only
  slots. The lower edge bracket then comes from the trailing Count
  two polls back, as in the post-only observer.
- Apply both replacements.

The patched arms keep the bracketed body's RI read, trailing Count
and subtract, branch positions, and three stores per observed
transition. The work and code addresses and the launch
target of +768 Count after VI park are fixed. The packet retains
both actual launch brackets, initial RI words, edge progress and
timeout status. The original short and long controls remain at
`RUN 1230 00000001`.

The ROM checks launch, trace integrity and completion in each
arm. The original observers also retain their horizon and
early/late gap checks.

```sh
python3 -B tools/check_refresh_progress.py observer-slots.bin --all-edges
```

The decoder reports each variant's signed deadline edge count,
time to edge 512 and third edge relative to its first. It records
whether the park-relative and line-two-relative launch brackets
intersect and whether the initial RI words agree.
[Console qualification](qualification/timing-state.md#per-poll-observer-slots)
