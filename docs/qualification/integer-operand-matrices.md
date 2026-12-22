# Immediate operands and fixed shifts

Base `ba70150a1862f7bb36e717b33194c4f2be69e8fe`, fixture `d0a7d27b`,
implementation `a0f0a82f`. The qualified unselected ROM has SHA-256
`a089f0dd92872f2aedca96ce33797fb2877e41d76534e885ab4caeb7a51e534f`.
It displays the fixture revision because it was built before the consuming
implementation commit. Frozen source inputs identify the measured code.
Subsequent commits change documentation and the displayed revision only.

Six independent boots used the original NTSC N64 with Expansion Pak,
SummerCart64 direct boot, neutral fixture, isolated EEPROM seed, and
authenticated JF:V 1 / JY:V 1 receiver with waits 900 on all four ports.
Each shared-runner receipt retains boot flags and receiver state; every
separate lease completed power-off and controller restoration.

| Default row | Cases per visit | Exact checks | Regular-ROM dispatch, two visits |
| --- | --- | --- | --- |
| 1670 arithmetic immediates | 768 | 6,155 | 111.228 / 102.531 ms |
| 1671 logical immediates | 768 | 6,155 | 102.546 / 92.362 ms |
| 1672 word shifts | 1,248 | 9,995 | 145.072 / 133.438 ms |
| 1673 doubleword shifts | 1,248 | 9,995 | 136.448 / 135.321 ms |
| 1674 upper doubleword shifts | 1,248 | 9,995 | 136.683 / 166.974 ms |

All five cold scopes and both regular-ROM visits to every new row pass all
cases and checks. The sixth boot runs
1670,1671,1672,1673,1674,1605,1606,1614,1674,1673,1672,1671,1670;
all thirteen rows match. Each new visit retains the complete raw packet,
including captures larger than 64 KiB. No case or valid failing sample was
discarded. Full dispatch includes loading, preparation, execution, scoring
and cleanup, excluding raw export. Every row remains below 200 ms and runs
in Default. The rows have independent workloads; elapsed Count is diagnostic
and does not enter their exact functional verdicts.

The immediate rows cover ADDIU/DADDIU/SLTI/SLTIU and ANDI/ORI/XORI/LUI.
Each operation uses 56 boundary pairs and eight seeded pairs, with separate,
aliased and zero destinations. Fixed shifts cover every encoded amount,
six source patterns, separate/aliased destinations and all-ones zero-destination
controls. Alternate groups run in a taken branch slot. Every case checks all
four guest GPRs, HI/LO preservation, normal completion and absence of traps;
all shared CPU/vector/context restoration and total-case checks pass.

Host integer oracles provide the expected bits. Six published Dillon ADDIU
tuples independently check the oracle, including noncanonical full-width
sources. Other host assertions cover immediate extension, signed carry,
SLTIU, logical operations, LUI and reproducibility. Fixed shifts reuse the
established VR4300 shift oracle. The host suite passes 202 tests with ten
optional skips. Every commit boundary builds and the generated index passes;
the generated fixture precedes its consumers. No binary code-shape checker
was added. The matrices do not claim to port Dillon's full 100,000-case files.

Durable shared archive `integer-operand-matrices-a089f0dd9287` retains exact
ROM/ELF and selected ROMs, frozen and committed source/bundle, all six boot
transcripts/receipts, raw and decoded cases, runner, oracle/build/host logs,
EEPROM seed, selected upstream provenance and reread checksums. Full-suite
cold Default and warm ALL qualification remain the merge worker's gate.

[Test construction and processor references](../instruction-semantics.md#cpu-integer-results-and-exceptions)
