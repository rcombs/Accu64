# Seeded COP1 integer/single conversion corpus

Base `694fa71bb153eb02aef6b3651bc4729173359380`, fixture commit `b5b86ccd`,
implementation `4893ed9c`. The exact qualified unselected ROM has SHA-256
`69ff9bb16fb03b34d3888b215a86faa2e626c2e09bc9a293e9a919d311f542b5`.
It was built before the implementation commit and displays the fixture
revision. Frozen inputs identify the measured implementation; subsequent
commits change documentation and the displayed revision only.

Three independent console boots used the original NTSC N64 with Expansion
Pak, SummerCart64 direct boot, neutral fixture, an isolated EEPROM seed,
and authenticated JF:V 1 / JY:V 1 receiver with waits 900 on all four ports.
Each shared-runner receipt retains boot flags and receiver observations.
Every separate lease completed normal power-off and controller restoration.

| Default row | Cases per visit | Exact checks | Regular-ROM dispatch, two visits |
| --- | --- | --- | --- |
| 2290 CVT.S.W | 512 | 3,850 | 73.426 / 64.698 ms |
| 2291 CVT.W.S | 512 | 4,770 | 67.947 / 90.876 ms |

Both cold scopes and both regular-boot visits pass every check. The third
boot runs 2290,2291,1805,2280,2289,2291,2290; all seven rows match.
Every case is retained in each new row's raw capture. Complete dispatch
includes overlay load, setup, execution, scoring and cleanup, excluding raw
export. The sum of both rows' maximum observed dispatches is below 165 ms.
Elapsed Count is diagnostic and does not enter the functional verdict.

Each corpus has 128 distinct structured/seeded inputs in all rounding modes.
CVT.S.W has 144 exact and 368 inexact cases; CVT.W.S has 84 exact, 244 inexact
and 184 unimplemented-operation traps. Alternate input groups execute in
normal/delay slots and with separate/aliased destinations. Every case checks
the full result, source/neighbor preservation, complete FCSR and completion;
traps additionally check the exact exception frame and unchanged destination.
All shared CPU/vector/FCSR/context restoration checks pass too.

The integer/rational oracle uses no host FPU or emulator results. Four host
unit checks cover halfway rounding, carry, signed boundaries, directed
rounding, sign extension, special-input restrictions and reproducibility.
The host suite passes 202 tests with ten optional skips. Every commit boundary
builds and the generated source index passes. Generated data precedes its
consumer in the commit sequence. No binary code-shape checker was added.

Durable shared archive `cop1-conversion-corpus-69ff9bb16fb0` retains the exact
ROM and ELF, selected ROMs, source inputs/diff and committed source bundle,
all transcripts/receipts/raw and decoded cases, repeat runner, oracle and
build/host logs, EEPROM seed and reread checksums. Full-suite cold Default
and warm ALL qualification remain the merge worker's gate.

[Test construction and processor restrictions](../instruction-semantics.md#exact-integersingle-conversion-corpus)
