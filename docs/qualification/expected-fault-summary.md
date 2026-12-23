# Internally handled exception accounting

Original NTSC N64 qualification used implementation `0b0306c275c7812aee5b78f5b6a2ef61fd279090` and
ROM SHA-256 `6b621bfa3844d2ae784cb7951dd8b2c1f497dc8e8f5bf1731aa2db09bdae0c35`. The fixture used an Expansion Pak,
SummerCart64 direct boot, four neutral controllers and an isolated 4 Kbit
EEPROM seed. Full receipts are retained under `expected-fault-summary-6b621bfa3844`.

Independent cold scopes for 1610 and 1828 both returned `MATCH_EXPECTED`,
with 6,082 and 16,190 exact checks respectively. A normal-ROM sequence ran
23 selected rows in forward and reverse order, followed by two normal
controls: all 48 visits passed. Retained SEM1 diagnostics contain 116,986
passing checks across the cold and warm visits. Both 1441 captures also
pass the existing host decoder's functional checks for all 130 arms.

| Expected classification | IDs |
| --- | --- |
| Outer-guard `EXPECTED` | 1 |
| `MATCH_EXPECTED` | 3, 15–18, 1441, 1529, 1532–1533, 1590–1591, 1610–1611, 1644, 1828–1830 |
| `TIMING_MATCH_EXPECTED` | 2437 |
| Ordinary `MATCH` controls | 14, 1442, 1600, 1604 |

The selected rows therefore contribute 19 Expected assessments, counted
once per row. Repeated trapping subcases do not increase that count.
RSP self-HALT, pure interrupt delivery, divide by zero and signed-division
overflow remain ordinary matches. The native C reporter tests check the
Exact/Timing/Expected overlaps, single pass totals, failure preservation,
per-invocation reset, and C/Python packet agreement. Packed optical grids
round-trip both new summary versions through the actual C renderer.
All 342 host tests pass; four optional Data Matrix tests require zxing-cpp.
The ROM build, header CRC and generated source index pass.

The scoped runs cover the implementation above. Subsequent documentation
and displayed-revision changes reuse those runs. The merge queue rebases
onto current main and performs full cold Default and same-boot warm ALL
qualification, including the USB README screenshots. These scoped results
do not establish a full-suite landing result.
