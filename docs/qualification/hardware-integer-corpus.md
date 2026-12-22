# Independent hardware integer reference scopes

Base `7627574b5aa16826ef343e1e70f3033a02c86d0e`, fixture `4dfe53f1`,
implementation `2e06f8b7`. The exact qualified unselected ROM has SHA-256
`72135ad393027783069154af4eaf0acaad350a1485ee999e9fa0068a14904cf9`.
It displays the fixture revision; frozen source inputs identify the measured
implementation. Subsequent changes affect documentation and displayed revision.

Seven independent boots used the original NTSC N64 with Expansion Pak,
SummerCart64 direct boot, standard neutral fixture and isolated EEPROM seed.
Receiver JF:V 1 / JY:V 1 was authenticated, with waits 900 on all four ports.
Every shared lease completed power-off and controller restoration.

| Default row | Exact checks per visit | Regular-ROM dispatch, two visits |
| --- | --- | --- |
| 1675 register | 8,203 | 167.195 / 138.841 ms |
| 1676 multiply/divide | 4,107 | 89.619 / 89.236 ms |
| 1677 word shifts | 9,227 | 166.008 / 151.637 ms |
| 1678 doubleword shifts | 9,227 | 150.069 / 163.413 ms |
| 1679 upper shifts | 9,227 | 151.853 / 168.797 ms |
| 1680 merge loads | 6,155 | 72.018 / 114.012 ms |

All six cold scopes and both regular-ROM visits to every new row passed.
Case counts are 1,024, 512, 1,152, 1,152, 1,152 and 384 respectively.
The regular sequence was
1675,1676,1677,1678,1679,1680,1615,1616,2200,1680,1679,1678,1677,1676,1675;
all fifteen rows matched. Full dispatch includes loading, preparation,
execution, scoring and cleanup, excluding raw export. Every new row stayed
below 169 ms and belongs in Default. No failing case or valid measurement
was discarded. Elapsed Count is diagnostic; exact functional comparisons
and restoration determine each console verdict.

The 29 imported numeric families cover ADDU/LUI, variable and fixed shifts,
eight multiply/divide operations and four merge loads. They retain unchanged
full-width hardware reference answers, including noncanonical word operands,
HI/LO sign extension and partial LWR upper-bit preservation. Aliases, zero
destinations, normal and branch-slot contexts supplement the source records.
Every case checks all guest GPRs, HI/LO and trap/return state; merge cases also
check backing and guard memory. HGC1 exports every observation through the
existing raw/optical interface. Complete raw and decoded packets are retained,
including 239,712-byte captures. No new optical capture comparison was made.

The source data is pinned to Thar0/N64-CPU-Tests fca9f406 and retains CC BY-SA
4.0 attribution and license. All 29 original files were checked against Git
blob IDs and SHA-256, then retained as immutable shared references. The
importer only reads numeric memory records; original instruction chunks stay
opaque. Four host tests check parsing/bounds, HI/LO ordering, full-width merge
values, deterministic sampling and pins. The host suite passes 206 tests with
ten optional skips. All commit boundaries build and the generated index
passes. No binary code-shape validator was added.

Durable archive `hardware-integer-corpus-72135ad39302` retains tested ROM/ELF,
selected ROMs, source snapshots/bundle, seven receipts/transcripts, raw and
decoded cases, runner, build/host logs, provenance/license and reread checksums.
Full-suite qualification after rebasing and merging remain the queue worker's
gate under the landing runbook.

[Test construction and source attribution](../hardware-integer-corpus.md)
