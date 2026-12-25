# Exact early-stepping multiply results

Test 1809 (`cop1.multiply.early-stepping`) checks every result against an
exact value for the detected CPU. PRId `00000B10` uses the VR4300 1.0
multiplier-state model; later CPUs use ordinary multiplication. Every arm
must pass. The number of products differing from ordinary multiplication
is a diagnostic, never a verdict or a coverage threshold.

The model comes from PureMetal Labs, *The N64's multiplication bug
(VR4300 1.0)*, 2026-12-24, version 1.2, sections 2–3.3, derived from findings F-CPU-50
and F-CPU-55 in [N64 Hardware Findings](https://github.com/ajtaji/PureMetal-N64-Demo-Cartridges/blob/main/docs/N64%20Hardware%20Findings.pdf),
revision 1.61. The supplied four-page handout has SHA-256
`4e6d717bb0300313e801b1d8b3a4af97a2d1059194f4a67938751edfac00ad89`.
Its program predicts all 316 affected-domain vectors in this test to the
bit. The remaining vectors are finite-producer and empty-fraction controls.
The publication reports independent original-console verification of its
model. The corrected Accu64 fixture also passes an original revision 1.0
capture: all 1,068 arms and 5,350 checks match.
[Qualification evidence](qualification/cop1-multiply.md)

## What is checked

The fixture retains the previous 96 operand/consumer combinations and
extends them to 356 vectors, each in three instruction layouts: adjacent,
a taken branch's delay slot/target, and one intervening NOP. The 1,068 arms
include single- and double-precision producers, zero/infinity/signalling
NaN triggers in either operand, both FP follower precisions, and signed
and unsigned word/doubleword integer followers. Focused operands expose
the rare one-ULP `MUL.D` errors in both directions. Ninety-six vectors
repeat an early-terminated producer before the follower: reads through fs
and ft, independent destinations, and a write-only destination alias. Empty follower fractions cover the
documented bypass for zero, one, two and infinity.

The host oracle calculates the first producer's retained radix-eight
partial sum and the injected first step. It preserves the old triple for
digits ±3 where required, removes the follower's signed low multiplier
bits, and applies the documented integer truncation or FP rounding.
Normal FP expectations use the separate rational COP1 oracle. Generated
constants are checked into the owning test overlay; the ROM does no FP
arithmetic to derive an expectation.

Each arm scores exception absence, normal return, the producer result,
and the exact follower result and HI value. Word HI/LO results are checked
as sign-extended GPR values. FCSR is retained for diagnosis. The paper's
round-to-nearest domain is used throughout: no subnormal inputs, NaN
followers or alternative rounding modes are inferred from its model.

The complete instruction sequences are installed with the shared semantic
scratch installer. CPU interrupts are masked across each guest. Calls,
sample writes, and C grading occur outside the multiply pairs. Cache-miss
latency does not clear this hazard; an intervening instruction does. For
repeated producers, reading the earlier result introduces a dependency wait
that clears its retained state; the later producer alone determines the
follower result, using its updated operands. Independent producers retain
OLD/STEP, including when they write the same destination without reading
it. The write-only-alias fixture copies that destination into the sampled
register after the final multiply. The NOP layout separates both producers
as well as the final follower.

Some published witnesses, as raw result bits:

| Producer and follower | Ordinary result | Revision 1.0 result |
| --- | --- | --- |
| `MUL.S 00000000 × 3F800000`, then `MULT 12345 × 321` | `038F5AE5` | `038E37A0` |
| `MUL.S 00000000 × 3F800000`, then `MUL.S 3F812345 × 3F800321` | `3F81266D` | `3F81266C` |
| `MUL.S 00000000 × C2A0FDC6`, then `MULTU 011C0DBD × 9E66FAE6` | `00AFC2BE_83ECE9CE` | `00AFC2BE_882E3FB7` |
| `MUL.S 7F800000 × 37BAD25F`, then `MUL.S 38978B5D × 0C50A394` | `05770422` | `05770421` |

## Capture and reproduce

Run 1809 normally or use a cold-scope-selected copy of the standard ROM.
The normal USB commands are `RUN 1809`, then `RAW 1809`. Without USB, the
controller's raw trace viewer exports the same capture optically. A cold
scope runs the row automatically and opens its raw mailbox trace.

`RUN 1809` prints readable `MUL_ARM` lines for every retained arm, including
producer and follower operands, dependency, layout, actual and expected
LO/HI, FCSR and exception count. `MUL_BEGIN` identifies the PRId and model;
`MUL_END` gives the arm count. These diagnostics are also available through
`TRACE 1809` and optical Text diagnostics. If no complete current or archived
capture remains, the reporter prints `MUL_UNAVAILABLE` instead of stale samples.
`RAW 1809` adds the complete packet as [framed text](results.md#usb-raw-captures),
so saving an ordinary terminal session retains all the data.

```sh
python3 tools/check_cop1_multiply.py raw.bin --check --summary
python3 tools/check_cop1_multiply.py raw.bin > multiply-detail.json
python3 tools/check_cop1_multiply.py session.txt --check --summary
```

The decoder also accepts the complete cold-scope mailbox. For optical
video, retain the complete uncropped image and several complete cycles
of the code pages; use the matched checkout's video decoder:

```sh
python3 tools/decode_video.py capture.mp4 --trace-dir traces -o capture.json
```

Save the raw capture, complete USB transcript if available, exact ROM
hash, displayed build, PRId and console/flashcart details. Include failed
attempts. A revision 1.0 capture is required to qualify the affected path;
a later-CPU pass exercises the ordinary products and cleanup.

`RAW 1809` uses `MUL1` version 3. Its eight big-endian header words are
magic, version, PRId, sample count, sample stride, vector count, shape count
and diagnostic differing-product count. The 64-byte semantic log follows,
then 24-byte samples (result/LO, HI, FCSR and exception count). Vector order
is the generated file's order, with NOP, adjacent and branch layouts for
each vector. The decoder reconstructs inputs and exact expectations from
the matched generator and reports each mismatching arm. Version 2 captures
are also accepted using their original 284-vector ordering and the corrected
model. The captured ROM verdict and failure count remain unchanged.

The first trial exposed the omission in the original handout: its repeated
producers read fs. On PRId `00000B10`, arm 493 returned `03A97ABF` while the
old model expected `03A97ABA`. Version 1.2 predicts the observed value.
Across the first trial, the correction changes 36 result-field expectations
in 28 arms; eight arms change both LO and HI. This matches the excerpt’s
36 failed checks. It does not replace validation of the complete raw capture
or qualification of the corrected instruction fixture.
[Failure evidence and qualification status](qualification/cop1-multiply.md)

Regenerate and check the numeric data with:

```sh
python3 tools/generate_cop1_multiply_vectors.py
python3 tools/generate_cop1_multiply_vectors.py --check
```
