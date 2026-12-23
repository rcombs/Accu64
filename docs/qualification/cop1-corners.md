# COP1 semantic boundaries

These compact Default tests isolate numeric and exception-state boundaries.
They use exact bit patterns and the shared, untimed copied semantic guest;
instruction timing is not part of their verdict. Every mismatch is scored
in the ROM. `RAW id` returns the existing SEM1 first-failure record, whose
arm identifies the source loop and whose field identifies the failed check.

All probes check full FCSR, the destination and source registers, neighboring
registers, HI/LO, and whether the successor executed. Trapping probes also
check the general exception vector, exception code, EPC, EXL and BD. Direct
and delay-slot paths and aliased destinations occur throughout the matrix.
The fixture restores the original exception vectors and control state.

The reference is the [VR4300 User's Manual](https://hack64.net/docs/VR43XX.pdf),
§7.4, chapter 8, chapter 17 and Appendix D, together with directed cases from
[nemu64-test at 4e5d72c](https://github.com/thelemmy/nemu64-test/blob/4e5d72c7503639f60bd2d6268d6b09d7ee2f045b/src/tests/cop1/mod.rs).
The inputs are selected semantic neighbors rather than imported execution
streams. No host floating-point result or emulator supplies an expectation.

## Long conversion limits: 1810–1813

1810 and 1811 convert signed long integers to single and double. The
supported input range is `[-2^55, 2^55)`, even though floating-point formats
can represent much larger integers. In particular, `-2^55` succeeds and
`+2^55` takes Unimplemented Operation. An allowed input just below the
positive boundary can round to `2^55` and succeed with Inexact.

1812 and 1813 convert single and double to long with CVT and explicit
ROUND/TRUNC/CEIL/FLOOR. They exercise the neighbors of both `±2^53`
boundaries, fractional ties, signed zero, largest finite values, infinities,
both NaN encodings and subnormal inputs. The fixed-rounding instructions
run with an opposing FCSR rounding mode. Integer conversion of nonfinite
or subnormal inputs takes Unimplemented Operation, as do inputs at or
beyond the tested `±2^53` boundaries.

Each long-to-float row has 272 arms; each float-to-long row has 704. Every
input crosses disabled/enabled Inexact and direct/delay execution; source
aliases are distributed across the inputs and rounding modes. Inexact
enabled must produce a precise FPE, preserve the old destination, and leave
sticky Flags unchanged. Unsupported conversions must report Unimplemented
rather than an ordinary Invalid or Inexact exception.

The generator uses integer/rational arithmetic. Its host tests independently
pin the asymmetric input range, an in-range value rounding to the rejected
endpoint, signed float-to-long neighbors and negative tie/directed rounding.
Run `python3 tools/generate_cop1_long_boundaries.py --check` to reproduce the
numeric fixture; this checks data, not instruction shape.

## Underflow rounding and enables: 1814–1815

Each precision has 800 arms. Four normal-operand operations produce an exact
subnormal result: minimum normal times one half, minimum normal divided by
two, and ADD/SUB cancellation of adjacent minimum-normal values. An exact
minimum-normal multiplication is the non-underflow control.

Cross both signs, all four rounding modes, FS clear/set, disabled exceptions,
UF alone, IX alone, UF+IX and unrelated Invalid enable. With FS set and UF/IX
disabled, the result is signed zero except directed rounding away from zero,
which yields the signed minimum normal. Both UF and IX Flags and Causes are
set, even for a mathematically exact subnormal. FS clear, or enabling either
UF or IX, instead requires Unimplemented Operation and no destination write.
The exact normal controls must succeed with every setting.

## Double-to-single range neighbors: 1816–1817

1816 has 480 arms around the largest finite single, its overflow midpoint,
the next power of two, the largest double and halfway significands near one.
1817 has 576 arms around the smallest normal single and its halfway
predecessor, plus very small normal doubles. Both signs and every rounding
mode run with IX and the relevant OF/UF enable masked or enabled; the low
row also crosses FS clear/set. Direct/delay execution and source aliases
check precise trapping and source preservation.

A double just above the largest finite single can produce that finite
single with IX alone, or infinity with OF+IX under directed rounding. A
value just below the minimum normal can round into the normal range;
otherwise the underflow FS/enable rules apply. Exact single endpoints must
remain exact. Fixtures come from integer/rational conversion arithmetic,
with host checks pinning overflow ties, directed signs and rounding into
the normal range. Reproduce with
`python3 tools/generate_cop1_narrow_boundaries.py --check`.

## Nonfinite operations and operand priority: 1818–1821

1818 and 1819 each have 960 binary arms. ADD/SUB of opposing/same infinities,
infinity times zero and infinity divided by infinity must raise Invalid and
return the canonical VR4300 NaN when masked. NaN-class mixtures and
NaN/subnormal mixtures require Unimplemented in either operand order. The
infinity, signed-zero and finite controls check operations that must succeed,
including infinity divided by zero with Divide-by-Zero enabled.

1820 and 1821 each have 720 unary arms for ABS, MOV, NEG, SQRT and conversion
to the opposite floating precision. Inputs include both signs of zero, one,
infinity, both NaN classes and smallest/largest subnormals. NaN payloads
include the canonical result of Invalid itself. ABS/NEG/SQRT/conversions
classify the source; MOV copies its raw bits, including the upper half of a
single-format source, and preserves prior Cause as well as sticky Flags.
Negative SQRT inputs distinguish Invalid from subnormal/NaN Unimplemented.

All rows cross FS, masked/enabled Invalid and direct/delay execution, with
source aliases distributed across arms. Unary probes start with a different
masked Cause and sticky Flag, so overwriting the complete FCSR or leaving a
stale Cause cannot pass. Encodings follow the VR4300 legacy NaN convention;
host language NaN names and floating-point transformations are not used.

## FCSR history: 1822–1823

Each precision has 400 arms. Exact ADD, SQRT, ABS, NEG, MOV and word-to-float
conversion run after each of the 32 masked Cause combinations, with
independently seeded sticky Flags and complementary enables. Computation
must clear the prior Cause and retain Flags; MOV must retain both. Rounding
mode, condition, FS and unrelated enables must also survive.

Sixteen additional sequences per precision execute masked divide-by-zero,
MOV and exact ADD in one guest. CFC1 snapshots after each operation require
DZ Cause/Flag after DIV, unchanged state after MOV, then cleared Cause with
the same sticky Flags after ADD. No FCSR reset separates those observations.
The shared integer/FPU pipeline synchronization follows UM §7.6.
Direct/delay-slot MOV variants check the same result. Registers, intermediate
FCSR snapshots, final payloads, normal completion and fixture restoration
are scored in the ROM. See VR4300 UM §7.4 and chapter 8.


## Exact finite extrema: 1824

This 576-arm row covers both precisions. Multiplying the largest finite
value by the smallest normal is exact: `4 - 2^(2-p)`, with `p=24` for
single and `p=53` for double. The expected raw results are `0x407fffff`
and `0x400fffffffffffff` before applying the product sign. Neither Overflow,
Underflow nor Inexact may be raised despite the extreme source exponents.

Cross both operand orders, all four sign combinations, every rounding mode,
FS clear/set, all exception enables disabled/set and direct/delay execution.
Source aliases are distributed throughout the product arms. Additional
largest-finite cancellation controls exercise all four destination/delay
shapes and require negative zero only with round-toward-negative-infinity.
All results, full FCSR, preservation and normal completion are console-scored.
References: VR4300 UM §7.5 and chapter 17 MUL/ADD, and nemu64-test MulS/MulD.


## Trapping arithmetic and integer conversions: 1610–1611, 1825–1830

The existing integer rows retain every original arm. 1610 now has 600 arms:
the original positive overflows, negative ADD/ADDI/DADD/DADDI/SUB/DSUB
overflow, adjacent valid results, cancellation, `-32768`/`32767` immediate limits,
source aliases and zero destinations. Each new case runs directly, in a
taken branch's delay slot and in an annulled branch-likely slot. A successor
marker distinguishes precise recovery from unintended continued execution.

1611 now has 528 arms. The original small predicates remain, supplemented
by twelve full-width signed/unsigned boundary pairs and their sign-extended
immediate forms. Every register/immediate trap predicate runs directly,
in a delay slot and in an annulled slot, including nonzero register trap
code fields. Fixed predicate masks are independent of CPU comparisons.
Sources, destinations, HI/LO, FCSR, successor and precise frames are checked.
References: VR4300 UM chapter 16 arithmetic/trap instructions and chapter 6.

1825 and 1826 each have 768 COP1 arms. Finite inexact ADD/SUB/MUL/DIV/SQRT,
negative SQRT, signed overflow and all four signed-zero division pairs cross
every rounding mode with disabled, IX-only, OF-only, DZ-only, IV-only and
all enables. Traps preserve the old destination and sticky Flags while
publishing the complete Cause; OF raises IX too, even when a directed masked
result is finite. Existing underflow rows cover its separate Unimplemented
path. References: VR4300 UM §7.4 and chapter 8, especially §8.2.2–8.2.5.

1827 and 1828 have 768 and 960 arms for single/double-to-word conversions.
CVT and explicit ROUND/TRUNC/CEIL/FLOOR exercise signed word boundaries,
fractional ties, zero, largest finite inputs, both NaN classes, infinity
and subnormals. Rounding an input just outside the integer range back into
range can succeed; rounding a value just inside out of range must take
Unimplemented. Valid inexact conversions instead take enabled Inexact.
FS settings are distributed across the word profiles; a subnormal source
must still take Unimplemented with FS set. Fixed-rounding instructions use
an opposing FCSR mode, and word results
must be sign extended across the entire FPR.

1829 adds 96 enabled/masked Inexact arms for CVT.S.W around the single
integer-precision limit and signed-word extrema. CVT.D.W has no ordinary
numeric exception for a valid word input because every word is exactly
representable as double; existing routing/usability tests cover that form.
The new numeric fixtures use exact integer/rational arithmetic and pinned
host checks. Reproduce with `python3 tools/generate_cop1_trap_boundaries.py --check`
and `python3 tools/generate_cop1_word_boundaries.py --check`.

1830 adds 1,024 tiny-input-to-integer arms across both floating precisions,
word/long targets, CVT and fixed-rounding instructions, FS and IX enables.
A tiny normal source is not an FP underflow when converted to an integer:
directed rounding away from zero gives `+1` or `-1`, other modes give zero,
and all these results are Inexact. Enabling IX must take ordinary Inexact,
including with FS set, rather than Unimplemented or Underflow.
Smallest/largest subnormal sources are distributed across the conversion
encodings. Each instead requires Unimplemented with either FS setting and
either IX enable.


The new arithmetic/word-conversion log arrays use 384 bytes of the existing
retained trace-state area, before the fixed SP save area and raw archive.
Putting them in resident BSS crossed a 4 KiB export-buffer alignment boundary
and caused the existing boot-probe/guarded-stack overlap assertion to fail.
The source-controlled trace placement fixes that without moving the stack,
scratch, SP save area or archive boundaries. The pre-console link failure
and corrected layout are retained with the scope receipt.

## Original-console scope receipts

### Original-console scope: cop1-long-limits

Unselected ROM SHA-256 `8bb31d27e863413cabcf9e5d66d5cb91ac644d0e86037be83442b1672401170a`; implementation `ec4f7ff2a863990205790fc70eb04c11455c00c4`.
Each row passes its own independent cold scope and both normal-ROM visits
in a reordered sequence. All interleaved holdouts pass. Standard original
NTSC N64, Expansion Pak, direct boot, four neutral controllers and an
isolated 4 Kbit EEPROM seed; no test parameters or special fixture settings.

| ID | Checks per visit | Cold guest ms | Warm full dispatch ms |
| --- | ---: | ---: | ---: |
| 1810 | 4362 | 29.632 | 50.660–56.358 |
| 1811 | 4242 | 29.348 | 54.117–54.908 |
| 1812 | 12074 | 77.986 | 102.659–103.713 |
| 1813 | 12074 | 78.022 | 104.731–118.811 |

Raw SEM1 packets, authenticated boot/receiver receipts, complete USB logs,
the exact ROM and source provenance are retained under receipt
`cop1-long-limits-8bb31d27e863`. These are scoped results; the merge queue performs the
rebased full cold Default and same-boot warm ALL qualification.

### Original-console scope: cop1-underflow

Unselected ROM SHA-256 `44276f368093ff3541beaec997f35d39885f4f7ada1b640548edbdeec16d006a`; implementation `f7290dcb3167560a5fcc34f308afea61b9fcae4b`.
Each row passes its own independent cold scope and both normal-ROM visits
in a reordered sequence. All interleaved holdouts pass. Standard original
NTSC N64, Expansion Pak, direct boot, four neutral controllers and an
isolated 4 Kbit EEPROM seed; no test parameters or special fixture settings.

| ID | Checks per visit | Cold guest ms | Warm full dispatch ms |
| --- | ---: | ---: | ---: |
| 1814 | 13370 | 87.003 | 107.240–110.717 |
| 1815 | 13370 | 87.066 | 110.297–111.909 |

Raw SEM1 packets, authenticated boot/receiver receipts, complete USB logs,
the exact ROM and source provenance are retained under receipt
`cop1-underflow-44276f368093`. These are scoped results; the merge queue performs the
rebased full cold Default and same-boot warm ALL qualification.

### Original-console scope: cop1-narrowing

Unselected ROM SHA-256 `cbb58b719154ff3e1ac2bfadc7cd5d7095ff21050c53de0981624ba568f54d61`; implementation `9930f9f7b0a3a31d28cc49eefdda11be184e4bfe`.
Each row passes its own independent cold scope and both normal-ROM visits
in a reordered sequence. All interleaved holdouts pass. Standard original
NTSC N64, Expansion Pak, direct boot, four neutral controllers and an
isolated 4 Kbit EEPROM seed; no test parameters or special fixture settings.

| ID | Checks per visit | Cold guest ms | Warm full dispatch ms |
| --- | ---: | ---: | ---: |
| 1816 | 7490 | 51.076 | 70.773–74.527 |
| 1817 | 9306 | 61.990 | 84.230–88.033 |

Raw SEM1 packets, authenticated boot/receiver receipts, complete USB logs,
the exact ROM and source provenance are retained under receipt
`cop1-narrowing-cbb58b719154`. These are scoped results; the merge queue performs the
rebased full cold Default and same-boot warm ALL qualification.

### Original-console scope: cop1-nonfinite

Unselected ROM SHA-256 `a2c8e640f64a3dfc63d005d74b63eb34969ffaf47fdd1a5052d6699cc5781ecc`; implementation `dc2010da080d74d90b2e67a153d5dc6e0d9c176e`.
Each row passes its own independent cold scope and both normal-ROM visits
in a reordered sequence. All interleaved holdouts pass. Standard original
NTSC N64, Expansion Pak, direct boot, four neutral controllers and an
isolated 4 Kbit EEPROM seed; no test parameters or special fixture settings.

| ID | Checks per visit | Cold guest ms | Warm full dispatch ms |
| --- | ---: | ---: | ---: |
| 1818 | 15850 | 109.138 | 129.514–131.131 |
| 1819 | 15850 | 109.158 | 132.355–132.911 |
| 1820 | 11366 | 80.437 | 102.935–105.127 |
| 1821 | 11366 | 80.444 | 104.722–109.660 |

Raw SEM1 packets, authenticated boot/receiver receipts, complete USB logs,
the exact ROM and source provenance are retained under receipt
`cop1-nonfinite-a2c8e640f64a`. These are scoped results; the merge queue performs the
rebased full cold Default and same-boot warm ALL qualification.

### Original-console scope: cop1-fcsr-history

Unselected ROM SHA-256 `85b94167d06c825f6e8d949cfe6b7775a271fbd2a6b955c4f30a54d78dfcaac7`; implementation `8770cd58bb5d2c96b95a3155fdd2803c561e3617`.
Each row passes its own independent cold scope and both normal-ROM visits
in a reordered sequence. All interleaved holdouts pass. Standard original
NTSC N64, Expansion Pak, direct boot, four neutral controllers and an
isolated 4 Kbit EEPROM seed; no test parameters or special fixture settings.

| ID | Checks per visit | Cold guest ms | Warm full dispatch ms |
| --- | ---: | ---: | ---: |
| 1822 | 5402 | 37.218 | 57.496–63.216 |
| 1823 | 5402 | 37.236 | 63.020–63.595 |

Raw SEM1 packets, authenticated boot/receiver receipts, complete USB logs,
the exact ROM and source provenance are retained under receipt
`cop1-fcsr-history-85b94167d06c`. These are scoped results; the merge queue performs the
rebased full cold Default and same-boot warm ALL qualification.

### Original-console scope: cop1-finite-extrema

Unselected ROM SHA-256 `1094c77ab925bb2046374080a4cb007f0f2533fbbbebb6d2e1deda653388c76b`; implementation `a74481f8eb01f8d046b53742182978906693ad09`.
Each row passes its own independent cold scope and both normal-ROM visits
in a reordered sequence. All interleaved holdouts pass. Standard original
NTSC N64, Expansion Pak, direct boot, four neutral controllers and an
isolated 4 Kbit EEPROM seed; no test parameters or special fixture settings.

| ID | Checks per visit | Cold guest ms | Warm full dispatch ms |
| --- | ---: | ---: | ---: |
| 1824 | 7786 | 56.492 | 76.447–81.378 |

Raw SEM1 packets, authenticated boot/receiver receipts, complete USB logs,
the exact ROM and source provenance are retained under receipt
`cop1-finite-extrema-1094c77ab925`. These are scoped results; the merge queue performs the
rebased full cold Default and same-boot warm ALL qualification.

### Original-console scope: arithmetic-trap-boundaries

Unselected ROM SHA-256 `484971b9eb882c68bb8e5c1d552c12eb20beb6d12975e4803a47c35ba67f451c`; implementation `b6b5d4f8768b00b6eb9dfd398db72531760d0d8d`.
Each row passes its own independent cold scope and both normal-ROM visits
in a reordered sequence. All interleaved holdouts pass. Standard original
NTSC N64, Expansion Pak, direct boot, four neutral controllers and an
isolated 4 Kbit EEPROM seed; no test parameters or special fixture settings.

| ID | Checks per visit | Cold guest ms | Warm full dispatch ms |
| --- | ---: | ---: | ---: |
| 1610 | 6082 | 53.320 | 76.518–77.892 |
| 1611 | 5098 | 46.616 | 70.308–72.295 |
| 1825 | 11738 | 82.434 | 105.791–106.523 |
| 1826 | 11738 | 82.496 | 105.322–106.039 |
| 1827 | 12938 | 85.438 | 108.786–111.042 |
| 1828 | 16190 | 106.849 | 129.617–129.967 |
| 1829 | 1546 | 10.581 | 32.727–34.985 |
| 1830 | 17674 | 123.557 | 141.978–148.181 |

Raw SEM1 packets, authenticated boot/receiver receipts, complete USB logs,
the exact ROM and source provenance are retained under receipt
`arithmetic-trap-boundaries-484971b9eb88`. These are scoped results; the merge queue performs the
rebased full cold Default and same-boot warm ALL qualification.
