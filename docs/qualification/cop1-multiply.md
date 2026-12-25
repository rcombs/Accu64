# Revision 1.0 multiply-pair qualification

Implementation `7fe2fa9b4dc3cc08b8bcbfa925f2676a2fb1fb8b`; standard-ROM SHA-256
`e74ecce9f5c462fcedbf3784a7d0190e66ebf6d394a0b55e38a24648cd5894bc`. The test has 284 vectors in three instruction layouts,
852 arms and 4,270 scored checks per visit. Each arm must match its exact
expected result for the detected CPU.

## Revision 2.2 controls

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

## Revision 1.0 and landing status

The affected path is pending a run of this candidate on PRId `00000B10`.
The handout's original-console results support the model, but do not
qualify this Accu64 instruction fixture. A portable auto-start ROM,
standard ROM, matching decoder and capture instructions are prepared for
external testers. Preserve their raw successes and failures with exact
ROM identity and machine details. Do not treat a revision 2.2 pass as a
revision 1.0 result.

This branch is held for those captures before submission to the merge
queue. Rebase on current main and perform the full original-console cold
Default and same-boot warm ALL gate before landing. The pending state is
intentional; the exact revision 1.0 verdict must not be described as
hardware-qualified yet.

[Model, source provenance and capture instructions](../cop1-multiply.md)
