# Full-width signed word multiplication

Default row 1681 checks signed word MULT on full-width operands. Its workload
uses the affine generator and starting values documented by
[Thar0/N64-IntegerMulDiv-Test at ba98a31f](https://github.com/Thar0/N64-IntegerMulDiv-Test/tree/ba98a31ff5491be866a94b69230589d235464b5e).
The million-pair sequence starts at 65,521 and 2; each operand advances by
`x = x * 2862933555777941757 + 3037000493` modulo 2^64. Accu64 independently
implements the experiment and adds explicit boundaries and both KX modes.

For noncanonical word inputs, original VR4300 MULT uses the full first
operand and the signed low **35** bits of its second operand. The low 64-bit
product is split into two independently sign-extended words in HI and LO.
The [VR4300 manual, chapter 16](https://hack64.net/docs/VR43XX.pdf) describes
MULT, MFHI, MFLO and the doubleword instructions. The operand-width finding
extends beyond its portable signed-word input contract. Appendix D has no
applicable restriction. Status.KX is documented in chapter 5.

Every result is compared against a 35-step unsigned shift/add product with
the signed-bit correction. No multiply or divide instruction computes the
expected product. The RNG uses DMULTU; independently generated final states
check its progress. Every HI and LO comparison contributes to the ROM's
verdict, including comparisons after the first mismatch. Block counters,
completion markers, final generator states, KX and restored Status must also
match. There is no sampling, digest or statistical acceptance within a
selected block.

The complete position-independent assembly image is copied into named code
scratch at 0x801a6000. It enters uncached, fills every image line after entry,
then executes cached through oracle, MULT, comparison, RNG, recording and
return. Its live block is in the named probe packet scratch. It has no helper
calls, external data accesses or stack traffic. Count measures overall guest
runtime diagnostically; it does not affect this functional verdict.

Default runs four disjoint 256-pair windows beginning at sequence indices
0, 333,248, 666,624 and 999,744. Host affine skip-ahead supplies their starting
and final states. Eight explicit boundaries accompany each KX mode: zero,
all ones, noncanonical first/second operands and either side of bit 34's sign
transition. The complete Default workload is 2,064 pairs across both modes.

Controller parameters expose **Full million pairs in both KX modes**;
USB selects the same profile with `RUN 1681 00000001`. It runs all one million
upstream pairs and eight boundaries per KX mode: 2,000,016 pairs total.
The full profile is intentionally explicit because it exceeds the Default
budget. Default always runs its representative windows and boundaries.
Division's malformed-input matrix and independent holdout already live in
row 1616 and are not duplicated here.

Reproduce seed constants with `python3 tools/generate_mult_stress.py --check`.
Host tests compare affine skip-ahead with sequential generation, the shift/add
oracle with Python's integer arithmetic, and published original-console
examples with exact full-width HI/LO values.

`RAW 1681` and the optical raw viewer export MST1. A 48-byte header and
64-byte semantic verdict precede 120-byte blocks. Each block records its
source index, KX, boundary/window kind, input and final RNG states, requested
and executed counts, exact checks/failures, completion and the first failing
pair's input/actual/expected values. Passing per-pair values are computed
and checked in place; they are not retained. Decode with
`python3 tools/check_mult_stress.py raw.bin --check`.
