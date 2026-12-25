# Revision 1.0 multiply-pair qualification

## First trial (superseded)

Implementation `7fe2fa9b4dc3cc08b8bcbfa925f2676a2fb1fb8b`; standard-ROM SHA-256
`e74ecce9f5c462fcedbf3784a7d0190e66ebf6d394a0b55e38a24648cd5894bc`. The test has 284 vectors in three instruction layouts,
852 arms and 4,270 scored checks per visit. Each arm must match its exact
expected result for the detected CPU.

### Revision 2.2 controls for the first trial

An original NTSC N64 with PRId `00000B22`, Expansion Pak, direct
SummerCart64 boot, neutral controllers and an isolated 4 Kbit EEPROM
passes two independent cold scopes and three warm visits. The warm
sequence is `1809, 1800, 1808, 1615, 1801, 1809, 1808, 1809`; all eight
visits pass. Retained MUL1 packets verify all 852 result/HI pairs on each
1809 visit, with zero unexpected exceptions and zero semantic failures.
The warm test's complete command-to-test-end interval is
93.702–100.487 ms; guest time is 68.258–68.265 ms. The test remains in
Default. These times establish the later-CPU dispatch budget.

The 400-test host suite passes, with four optional zxing-cpp skips. The
244 affected-domain generated vectors agree bit-for-bit with the program
printed in the supplied PureMetal Labs handout. Host checks also cover
the published numerical witnesses, signed low-bit removal, rare double
rounding changes, repeated producers, empty-fraction bypass, raw packet
geometry and rejection of a single wrong arm despite other corruption.
Build, numeric-data reproducibility, ROM CRC and source index pass.

## Revision 1.0 failure and corrected model

A user-provided USB excerpt from PRId `00000B10`, FCR0 `00000A00`, NTSC,
8 MiB and SummerCart64 identifies build `Git 7fe2fa9`, ROM header CRCs
`AEFD5F7D / 19729D4D`. It retains the failing verdict: 4,270 checks,
36 failures. The first failure is arm 493, field 3, actual `03A97ABF`,
expected `03A97ABA`. The identified RAW 1809 payload is 20,544 bytes,
CRC-32 `D62B093A`; the supplied excerpt does not include that payload.

The original handout omitted the read-after-write dependency between
successive early-terminated producers. Version 1.2 (SHA-256
`4e6d717bb0300313e801b1d8b3a4af97a2d1059194f4a67938751edfac00ad89`)
explains that a read of the preceding result through fs or ft waits and
clears its retained state. Independent producers still carry OLD/STEP;
a write-only destination alias does not clear it.

The corrected rule predicts the recorded arm 493 exactly. It changes
36 old result-field expectations across 28 adjacent/branch arms, including
eight arms whose LO and HI both change. Thus its predicted check-count
delta agrees with the excerpt; the complete raw capture is still needed
to compare every recorded sample directly. The original failure and ROM
are retained without relabeling them as a passing run.

The corrected fixture retains the original fs-dependent arms and all old
indices, then appends ft-read, independent-destination and write-only-alias
comparisons.
It has 356 vectors in three layouts, 1,068 arms. The decoder accepts both
the first trial's MUL1 version 2 and the new version 3; it preserves each
captured ROM's original verdict and failure count.

## Current qualification and landing status

The corrected candidate requires fresh revision 2.2 controls and a revision
1.0 retest. Later-CPU scope results for it are recorded below when complete.
This branch remains held before the merge queue until an original revision
1.0 run qualifies the corrected fixture. The complete rebased cold Default
and same-boot warm ALL gate is still required before landing.

[Model, source provenance and capture instructions](../cop1-multiply.md)
