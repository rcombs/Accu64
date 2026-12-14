# Extended CPU coverage qualification

[Coverage and reproduction](../instruction-semantics.md)

## Candidate and setup

Qualification date: 2026-12-14.

Source `22550ec63fb44efcb9ad070265312abd9cad81bd`, based on current main
`1813901a38caf2e7d43ac24ae04388ab274e4029`, with pinned libdragon
`e356bf3f56f7afbf7e5246329562f145965cfdfc`. Default 4 MiB build and empty
`ACCU64_SKIP_TESTS`. The original NTSC console has an Expansion Pak and
uses direct SummerCart64 boot, four neutral controller responders and an
isolated 4 Kbit EEPROM seed.

ROM SHA-256:
`8ac062e73f40a0be3534a9248342a32c842d547f6e9abbde88c3b50b535ad23a`.

## COP2 matched controls

The original move round-trip expectation failed on silicon. Neither four
NOPs between the moves nor eight NOPs before recovery changed the result.
A 14-arm control separated the previous bus driver from the COP2 operand.
Let A be `0123456789abcdef` and B be `1111222233334444`:

| Sequence before DMFC2 | Result |
| --- | --- |
| Fixture's final Status write, then MTC2/DMTC2/CTC2 of A | The Status write's value |
| CPU LD of B into the COP2 source, then MTC2 | B |
| CPU LD of B into another register, then MTC2 of A | B |
| MTC0 LLAddr with A, then MTC2 | A |
| MTC0 LLAddr with another value, then MTC2 of A | The CP0 write's value |
| Integer OR/LUI or DMTC1, then MTC2 | The preceding Status write's value |

The control ROM SHA-256 is
`beb677439bc6db2977f72903a3533fd539d8f64487d044c139fa7ecef827a3fd`.
The scope-selected copy, raw packet, source and full ELF are retained.
The reference's LD followed by a move round trip with the same value
cannot discriminate this behavior. The integrated row instead uses
complementary bus-driver and move operands, three payloads, all 32 selectors,
three to-COP2 and three from-COP2 forms, CP0/cached/uncached drivers, and
CU2 enabled/disabled: 5,184 arms. It also checks sign extension and guarded
source memory. Cleanup restores LLAddr and the caller's CP0/TLB state.

A cold standalone run caught unused PageMask-covered VPN2 bits in the
power-on TLB contents. TLBWI clears those bits; the new cleanup now uses
the same normalization as the existing KSU and indexed TLB fixtures.

## Host and build checks

Every commit boundary builds independently with the pinned SDK. The host
suite runs 133 tests, with 126 passes and seven optional skips. The new
integer/rational COP1 generator reproduces its fixture and has independent
anchors for tie-to-even, directed rounding, signed zero, SQRT(2), division,
subnormal-result exceptions and overflow. All result comparisons, frame
checks, payload guards and cleanup checks are scored by the ROM.

## Standalone cold check

The final COP2 scope ROM has SHA-256
`849ef6b40a543d6c88885419d2b7b5e14f9fe7107fd9ec668259208c5f6f6755`.
It passes all 33,847 comparisons, including the normalized power-on TLB
restoration and caller-register readbacks.

## Integrated runs

The cold Default, same-boot warm ALL and full shuffled batch each complete
1,242 rows with 1,016 passes, zero failures and 226 expected skips. All 37
new rows report MATCH and perform 558,173 scored comparisons per batch.
The shuffle command is `SHUFFLE OVERLAYS 224226228`.

| Batch | MATCH | TIMING_MATCH | TIMING | OBSERVED | EXPECTED | Expected skips |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Cold Default | 504 | 63 | 145 | 303 | 1 | 226 |
| Warm ALL | 504 | 63 | 145 | 303 | 1 | 226 |
| Shuffled | 505 | 62 | 145 | 303 | 1 | 226 |

The pre-existing serial-512 row 1038 uses its cached functional verdict when
an observation row collects it first in the shuffled order, reporting MATCH
instead of TIMING_MATCH. Its ordered runs include the timing verdict. The
Exact total is 567 in all three batches. No timing bound was changed.

The prepared matching main ROM has SHA-256
`fd2f506623a989744e8dc50baee8fc389a8b4b7c5295c0c72693f1b9b865344c`.
It was not booted because the candidate batches had no failures or unexpected
skips. The shared lease ended with console power off and neutral-controller
restoration confirmed.

A second boot repeated the full cold Default and warm ALL suites, again with
1,242 rows, 1,016 passes, zero failures and 226 expected skips in each. The
37 new rows again report MATCH with 558,173 comparisons per batch. Across
the two boots, all five full batches pass.

The initial screenshots after the shuffled run had advanced to the pager
and automatic trace view. A second attempt queued a screenshot during report
publication; the debug write timed out, after both full test reports had
completed successfully. Cleanup powered the console off and restored neutral
input. These capture attempts are retained as diagnostics and are not adopted
as summary/results images. The README retains its existing original-console
sample images, as allowed by the runbook's screenshot-reuse option.

A subsequent [screenshot timing investigation](usb-screenshot-timing.md)
reproduced the warm-summary presentation issue and obtained verified
replacement images from the same ROM. The README now uses those images.

## Retained evidence and packaging

The archive `cpu-coverage-depth-8ac062e73f40` retains the exact candidate and
prepared main ROMs and ELFs, source archive and commit bundle, pinned SDK and
receiver metadata, host and per-commit build logs, all complete USB reports,
standalone packets, matched-control ROMs/source, and the rejected image
captures. Its SHA-256 manifest identifies every retained file.

The validation-record commit changes documentation only. Its rebuilt ROM is
compared against the qualified artifact across initialized allocated/overlay
ELF sections, entry point, symbol values, bootstrap, cartridge TOC and assets.
Only the displayed seven-character Git revision may differ; the archive
retains the comparison and rebuilt ROM. The runbook permits reusing these
console runs for documentation and displayed-revision-only changes.
