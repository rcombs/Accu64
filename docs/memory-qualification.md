# Pre-integration memory and contention qualification

This report preserves measurements from before integration with the newer
CPU/RSP tests on main. Its `mem.*` IDs 700–798 now map to 900–998.
See [integrated memory and contention qualification](qualification/contention.md#integrated-memory-and-contention-suite)
for the integrated ROM.

## Fast audio update

Fast batches now omit long-buffer audio observations 412–415 as well as
extended contention rows 824–835. Descriptor/interrupt tests 400–411,
queued-stream observation 416 and the full-length four-rate divider check
417 remain enabled. Explicit single-test runs bypass the exclusions.

The updated fast-start ROM has SHA-256
`d2f483885450ab20a4d27bae3983a2e81c13304319542b295e9ec1cc8be77eb3`.
On the same NTSC N64/X7/Expansion Pak with four neutral controllers, its
cold batch recorded 175 matches, 212 observations, 12 timings in range,
16 intentional skips, the known boot difference 139 and one expected
fault. No observations were unintentionally missing. The power-off
interval was 5.025 seconds. All retained AI checks passed.

USB `FAST` took **17.242 seconds**, compared with 25.498 seconds before
the audio exclusions, saving about **8.26 seconds (32%)**. `RUN 412` while
in fast mode took 2.220 seconds and replaced only that skipped row.
A subsequent `FAST` reinstated all four audio exclusions. `ALL` took
42.620 seconds and restored all 228 observations, including 412–415 and
the extended contention rows. Runtime batches again encountered only
the previously documented PI 600 state guard (reason 1). CPU 24 and SI
524 USB round trips also completed.

Both build modes and all 12 host tests pass. The updated full-start ROM
build has SHA-256
`ff5fcece4ee9cdbd26a3b62b9420e42dc04101fb7ebb4f7ba84837ccc0ce6c24`;
full execution was checked through `ALL` on the fast-start ROM rather than
another full-start cold boot. [Audio/mode reference rows](fast-audio-reference.txt)
and [capture provenance](fast-audio-reference.json) retain this run separately
from the earlier contention qualification below. All three corrected
capture images were visually inspected and their decoded packets checked
against USB. The current fast summary shows 212 observations, 16 skips
and zero missing observations.

![Fast summary with long audio observations omitted](screenshots/console-fast-audio.png)

## Preceding full and contention qualification

The preceding full ROM uses the [pinned libdragon SDK](development.md#build-locally), is based
on `3ec0294` with the memory/contention additions, and has SHA-256
`62f71b56e3f8f19496c495d5160ad729b82e082f30d0ee505bee79c8417b0e65`.
The fast-start build (`ACCU64_FAST=1`) has SHA-256
`1d422dced88b2b95e4d0d924d85fffe76f16bfc2e965fe640176c900111b3300`.
Validation was performed on 2026-12-03. [Captures and provenance](contention-reference.json)

## N64

Both ROMs were uploaded over USB to volatile EverDrive-64 X7 memory on an
NTSC N64 with an Expansion Pak and four neutral controllers. The power-off
intervals were 5.029 and 5.030 seconds. All 417 rows were present.

| Result | Full cold boot | Fast-start cold boot |
|---|---:|---:|
| Exact matches | 175 | 175 |
| Exact differences | 1 | 1 |
| Timing in range | 12 | 12 |
| Observations recorded | 228 | 216 |
| Unintentionally missing observations | 0 | 0 |
| Intentional extended skips | 0 | 12 |
| Expected faults | 1 | 1 |
| Other faults or pending | 0 | 0 |

The only cold-boot difference was the known X7 boot check, ID 139: the
captured VI control word retained 16-bit scanout. CPU BREAK and its recovery
sentinel behaved as expected. BSS at ELF entry, SP source data including the
above-8-MiB observation, PI address readback, neutral controller replies and
the AI divider relationship all completed normally.

## Combined contention and mode behavior

All 54 new combined-contention observations (800–853) were recorded in the
full cold batch and the full runtime batch. The core profiles also completed
in fast mode. Per-device busy/completion, destination-data, CPU pointer and
visible-VI-window witnesses passed. [Protocol and case table](contention.md)

The refresh-anchored profiles measured a maximum bank-edge bracket of
35 Count (about 0.75 µs) in both arms. Their combined starting-phase bounds
were 58–176 Count after the observed marker for VI/RDP/AI, and 64–184 Count
for VI/RDP/AI/SP. These include launch work and the requested delay sweep;
they do not identify the electrical beginning of every refresh command.

Measured USB batch round trips, including the report, took **42.613 seconds
full** and **25.498 seconds fast**. Cold launch to the first full report took
43.483 seconds, including ROM startup. Fast mode omits the dense combined
PI/SI cohorts, IDs 824–835, with reason `0x00020000`; it retains all other
cases, including both anchored profiles. Each probe measures one cohort
per batch rather than repeating it for every statistic.

The full ROM was exercised through `FAST`, then `RUN 824` while still in
fast mode, then `ALL`, followed by individual `RUN 836` and `RUN 842`.
The explicit extended run took 8.722 seconds and replaced only row 824;
other excluded rows remained skipped. `ALL` restored all twelve extended
observations. Both explicit anchored runs measured fresh cohorts and took
about 2.31 seconds each. The fast-start ROM separately verified that the
build option selects the same exclusion policy at boot.

Runtime full and fast batches encountered the existing PI-state guard on
ID 600 (skip reason 1). Full runtime therefore had 174 exact matches,
228 observations and one skip. Runtime fast had 216 observations and thirteen
skips: twelve planned extended exclusions plus that guard. No memory or
combined-contention observation was unintentionally skipped.

[Reference extracts](contention-reference.txt) retain the full-ROM cold,
fast and full-runtime cohorts, including planned skips. The earlier
[single-master references](memory-reference.json) retain their original ROM
identity and are historical data, not timing bands for this changed ROM.

## AI cleanup correction

A preceding full-build run encountered occupied AI state after the queued
DAC test: 417 skipped and subsequent memory bus-idle guards correctly
refused to measure. The prior cleanup relied on one BUSY-clear read before
disabling AI. Cleanup now requires both BUSY and FULL to remain clear for
one millisecond, covering a possible descriptor-promotion gap, before
stopping DMA. This dwell is outside the DAC timing windows. Expectations
were not relaxed. The corrected full and fast builds passed those guards
and the existing AI checks. The failed candidate's hashes and representative
rows are retained in the provenance record.

## Output and screenshots

The final full cold report contained 29,385 text bytes and transferred in
about 0.13 seconds. CPU timing (24) and controller timing (524) USB round
trips returned complete reports; 24 measured 130 Count within 129–130 and
524 detected all four ports.

The README images show the full cold summary and first result page, then
the CPU timing detail from generation 2. The additional fast-mode image
shows the fast-start ROM's cold summary: 216 observations, twelve planned
skips and zero missing observations. All four 640×480 images were corrected
using both axes of the 304×52 optical outline. Their CRC-protected packets
were decoded and compared against the corresponding USB reports, and their
text and mode labels were inspected visually.

## Earlier validation

In an earlier console run, a build with `ACCU64_SKIP_TESTS=276` showed
74 observations recorded, one missing, and one skipped row. The USB report
gave ID 276 skip reason `0x00010000`. Sending `RUN 276` recorded the zero
result in the next report. The diagnostic ROM SHA-256 was
`92d435d10c4bd061302fab055fe3cf161ab2b6c6cc022bbea71de3861ef24e54`.

## Emulator comparison

The new memory ROM has not been qualified against an emulator.
For the earlier ROM with SHA-256
`74a91d54dc7e373dc6e0248e54ad182819966c0164fd0a540237d64013e52d0c`,
ares v148 and Gopher64 v1.2.4 both completed the batch.
Both matched IDs 169, 275 and 600 and observed zero words for ID 276.
ares rejected the AI length samples in all five DAC period rows. Gopher64
reported all five periods and failed the 1520/1521 equal-pair check in
ID 417. [Audio checks](ai.md)
