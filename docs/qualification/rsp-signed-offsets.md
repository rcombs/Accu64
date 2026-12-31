# Signed RSP vector-memory offsets

Tested implementation: `90581656ebb0f3f39eefb7d37bcf17e12467d50d`, based on
main `5d7e2307769fb725580715b4a71b4a36d5bce226`.
Standard ROM SHA-256:
`37ccdace8d23b44426a28f40e662d73b87470422a04c37e6574a236579030283`.
The [test contract](../rsp-signed-offsets.md) describes rows 2132 and 2133.

An original NTSC N64 with 8 MiB, CPU PRId `00000B22`, SummerCart64 direct
boot, four neutral controllers and a standard isolated EEPROM seed passed
two independent cold selections and ten warm visits. Both new rows passed
all **61,676 checks**, including SP/state restoration, on every invocation:

| Visit | Row | Outcome | Guest duration | Complete dispatch |
| --- | ---: | --- | ---: | ---: |
| Cold load scope | 2132 | MATCH | 107.545 ms | — |
| Cold store scope | 2133 | MATCH | 107.613 ms | — |
| First warm load | 2132 | MATCH | 107.176 ms | 148.331 ms |
| First warm store | 2133 | MATCH | 107.212 ms | 140.677 ms |
| Reordered warm store | 2133 | MATCH | 107.214 ms | 141.491 ms |
| Reordered warm load | 2132 | MATCH | 107.175 ms | 127.595 ms |

The intervening unchanged holdouts all returned MATCH: LQV 2104, SQV 2124,
LTV 2111, STV 2131, scalar loads 2386 and scalar stores 2387. The last two
new-row visits reverse the initial order after these workloads. Dispatch
ends at the test-end progress marker, including overlay load, preparation,
execution, grading and cleanup, before diagnostic export. Both new rows are
enabled in Default and Fast. No timing verdict or calibrated band was added.

Each of the six RVO1 captures holds all 60 visits and all 1,024 observed
DMEM words per visit. Cold ASMB selection/verdict/payload CRCs validated.
The portable checker also decoded complete cold and warm terminal logs.
The captures preserve 368,640 scored DMEM words in total, with no failed
word comparisons, completion checks, count checks or cleanup checks.

## Challenge the scorer

**Counterexample:** decode a vector-memory displacement as unsigned seven
bits while retaining the correct opcode-specific scale, byte routing,
completion status and register readback. Both negative encodings then
access the wrong location, separated by `128 * scale` bytes in DMEM.

The native adapter compiles the actual ROM guest builder and `offset_grade`
routine. Before injecting the fault, it decodes and executes the generated
guest normally and requires every word to reproduce the corresponding
original-console image. It then changes only the effective-address rule
and regenerates the complete observation image. Valid completion is retained;
no guard or malformed-packet failure is substituted for the data mismatch.

| Row | Negative visits per capture | Visits excluding unsigned offsets | Failing word checks | Final native ROM verdict |
| --- | ---: | ---: | ---: | --- |
| 2132 loads | 24 | 22 | 67 | DIFFERENT, value 67 |
| 2133 stores | 24 | 24 | 117 | DIFFERENT, value 117 |

Rejection comes from the actual DMEM comparison at field `4 + word_index`,
carried by `semantic_check` and `semantic_finish` into the result row.
The unsigned mutant passes all 36 nonnegative controls in each capture.
These results hold for every cold and warm capture: 66 negative load visits
and 72 negative store visits exclude the counterexample across the three
invocations of each row. The two negative LWV cases per invocation are
no-ops and cannot distinguish effective addresses; all their preservation
checks still pass. A separate stopped-guest adapter case fails completion
and the required total-count check through the same final ROM verdict.

**Coverage and limits:** all retained DMEM bytes, vector readbacks, completion,
visit counts and restoration are exact checks. The fixture selects five
offsets, two base/element/register arrangements and every opcode/scale;
it does not claim every displacement or register combination. The larger
existing routing matrices retain their alignment/element sweeps. LWV's
address is unobservable, not a graded sign-extension witness. Elapsed Count
and host dispatch times are diagnostic; there is no statistical scoring,
timing ambiguity or phase-sensitive acceptance rule in these rows.

All 543 host tests completed successfully, with 42 optional optical tests
skipped because Pillow, NumPy or zxing dependencies were absent. The four
new host tests cover the actual builder/grader and unsigned counterexample,
stopped completion, full-size text captures, truncated/invalid metadata,
and a mismatch count inconsistent with the ROM verdict. The ROM built at
each code commit boundary; generated policy and source-index checks passed.
No binary-inspection validation pass was added.

These are scoped receipts. The merge queue must rebase onto current main
and run the complete cold Default and same-boot warm ALL landing gate.
