# Instruction and short-DMA semantics

These matrices extend the timing and workload checks with instruction corner
cases. They run in the main ROM and score every comparison in their result rows.
Most rows are untimed functional checks. The load interlock row also scores
the cycle cost of a false dependency.

The starting reference is
[nemu64-test revision 9a8b9f7](https://github.com/thelemmy/nemu64-test/tree/9a8b9f7d94ee2f6f57d7feed70c98c22cdc30e6c).
The CPU/RSP guests and Accu64 integration are authored for this ROM. The scalar
RSP models and divider tables adapt reference algorithms from nemu64-test and
[ares revision 1875ec6](https://github.com/ares-emulator/ares/tree/1875ec6ec4942e162b1ac84ed482dc8d960ed69f). See the
[nemu64-test](../LICENSES/nemu64-test.txt) and [ares](../LICENSES/ares.txt)
notices for the reference algorithms. These are build-independent inputs;
neither repository is required to build Accu64.

## CPU integer results and exceptions

The [independent hardware corpus](hardware-integer-corpus.md) adds curated
Thar0 reference results for 29 integer, shift and merge-load families in
Default rows 1675–1680, alongside the model-based and boundary cases below.

[Seeded full-width MULT stress](mult-stress.md) describes row 1681's
distributed Default windows and complete million-pair profile in both KX modes.

| IDs | Checks |
| --- | --- |
| 1600–1603 | DIV, DIVU, DDIV and DDIVU with zero divisors, including zero, positive and negative dividends. Both HI and LO are checked at full width. |
| 1604 | Signed minimum divided by −1, for word and doubleword division. |
| 1605–1606 | Word and doubleword shifts, count masking, sign extension and destination/source aliases. Expected results are generated on the host from fixed integer inputs. |
| 1607 | ALU results with separate registers, destinations aliasing either input, and writes to register zero. |
| 1608 | Taken and untaken ordinary/likely branches, with independent delay-slot and fallthrough markers. |
| 1609 | JALR link visibility in the delay slot, including a link register aliasing the jump source and register-zero links. |
| 1610 | ADD, DADD, ADDI, DADDI, SUB and DSUB overflow at both signed limits, valid neighbors, signed-immediate extrema, aliases and zero destinations; direct, delay and annulled likely slots. |
| 1611 | All six register and six immediate trap predicates, full-width signed/unsigned/equality boundaries, sign-extended negative immediates and nonzero trap codes; direct, delay and annulled slots. |
| 1612 | Misaligned integer and COP1 loads/stores. Check ExcCode, EPC, BD, BadVAddr, unchanged destination registers, backing data and adjacent guards. |
| 1613 | Immediate HI/LO reads following multiply/divide operations. |
| 1614 | `SRA` and `SRAV` shift from the full source and sign-extend the resulting low word, with kernel 64-bit addressing both enabled and disabled. |
| 1615 | `MULT` uses the full first operand and sign-extends the second operand from bit 34. Check both sign-extended words of the resulting product. |
| 1616 | `DIV` uses the signed low word of the dividend and the full divisor. Check HI and LO against the 67-bit carry recurrence, including operands whose divisor sign bits disagree. |
| 1617 | Cached load interlocks use encoded register fields, including consecutive loads to the same destination and either field of `LUI`. Check the register-zero exemption, distinct targets, and both directions of GPR/FPR load pairs. |
| 1670 | ADDIU, DADDIU, SLTI and SLTIU boundary/seeded operand matrices, with signed immediates, full source bits, source aliases and writes to zero. |
| 1671 | ANDI, ORI, XORI and LUI matrices, including logical zero extension and LUI result sign extension. |
| 1672 | Fixed SLL/SRL/SRA at every encoded shift amount, with six source patterns, source aliases and zero destinations. |
| 1673–1674 | Fixed DSLL/DSRL/DSRA and DSLL32/DSRL32/DSRA32 at all encoded amounts, covering shifts 0–63 in separate compact rows. |

Rows 1670–1674 complement [Dillon's instruction families](https://github.com/Dillonb/n64-tests/tree/bffe242e2fd7f177cc60136aa6e854c7c5eb32ec)
with independent precomputed integer expectations. Each immediate operation
crosses eight boundary source values with seven immediate patterns, plus
eight fixed xorshift64 pairs. Every pair uses separate, aliased and zero
destinations: 768 cases per immediate row. Fixed shifts cross all 32 encoded
amounts with six source patterns and separate/aliased destinations. Additional
all-ones inputs check zero destinations at every amount, giving 1,248 cases
per shift row. Alternate groups execute in normal and taken-branch slots.
These compact matrices do not reproduce Dillon's complete 100,000-case files.

The [VR4300 instruction entries](https://hack64.net/docs/VR43XX.pdf) in
chapter 16 specify immediate extension, unsigned comparison and shift/result
widths. Appendix D has no applicable restriction. Noncanonical word operands
deliberately check VR4300 behavior beyond portable MIPS source assumptions.
The existing qualified shift oracle supplies the fixed-form expectations;
selected published Dillon ADDIU tuples independently check the immediate
oracle, including noncanonical inputs. Host checks also cover carry, signed
boundaries, SLTIU's sign-extended immediate, logical extension and LUI.

Every case scores all four guest GPRs, unchanged HI/LO, normal completion
and the absence of a trap. Expected results are generated by
`tools/generate_integer_operand_matrices.py`; the guest does not calculate
its own arithmetic answer. `RAW 1670` through `RAW 1674` and the optical raw
viewer retain IOM1: a 24-byte header and 64-byte semantic verdict, followed
by 152-byte samples with the opcode, immediate/amount, form, branch placement,
input, expected/actual result, all guest GPRs, HI/LO and complete trap frame.
Decode with `python3 tools/check_integer_operand_matrices.py raw.bin --check`.
Verify the fixtures with `python3 tools/generate_integer_operand_matrices.py --check`.
[Original-console matrix qualification](qualification/integer-operand-matrices.md)
retains all cases and measured dispatch times.

Word SRA on a non-sign-extended source is a silicon behavior rather than a
portable MIPS programming technique: high source bits can reach the low word
before the result is sign extended. The fixed fixtures keep this distinct
from SRL and from doubleword arithmetic right shifts.

### Signed word division on VR4300 revision 2.2

The dividend magnitude is `abs(s32(rs))`. The sign of the low word of `rt`
selects whether to negate the full 64-bit divisor. Sign-extend the resulting
64-bit value to 67 bits to form `D`. When bits 31 and 63 of `rt` agree,
this gives the ordinary signed quotient with a full 64-bit divisor. When
they disagree, `D` is negative and the same carry recurrence produces the
anomalous quotient.

1. Start with a zero partial remainder, a zero quotient, and subtraction
   selected.
2. Shift the partial remainder left, feed in the next dividend magnitude
   bit from bit 31 down to bit 0, and keep the low 67 bits.
3. Add `D` or subtract `D` with a 67-bit adder. Subtraction means adding
   `~D` and carry-in one. Keep the low 67 bits of the sum for the next
   iteration. Append the carry-out to the quotient and select subtraction
   for the next iteration when carry-out is one.
4. Negate the quotient if bit 31 of `rs` and bit 31 of `rt` differ. Return
   that sign-extended low word in LO. HI is the sign-extended low word of
   `rs - LO * rt`.

The branch condition is the adder's carry-out. For example, with
`rt=0xFFFFFFFF00000003` and a small positive dividend, `D` represents
`-0xFFFFFFFD`. The first subtraction produces `0xFFFFFFFD` without a
carry. Adding `D` to twice that value retains `0xFFFFFFFD` and produces a
carry. Repeating the alternating subtract/add decisions gives LO
`0x55555555`. For other divisors the carries can break that pattern.

For a positive divisor magnitude `D`, a no-carry step leaves the true
partial remainder minus `D`. The next step doubles that value and adds
`D`, which recovers the same trial subtraction as restoring the previous
remainder first. Carry-out therefore selects the ordinary quotient bit.

`RUN 1616 1` crosses dividend and divisor boundaries and walks individual
upper divisor bits. `RUN 1616 2` repeats the same 2,048 independently seeded
operand pairs with Status.KX clear and set. Both grade the captured HI and
LO against the recurrence. The second also checks equality across KX and
restoration of the saved Status. `RAW 1616` exports the `DVS1` packet for
either selection, with PRId, starting Status, sample count, selector, a
semantic log, and four big-endian 64-bit words per sample in `rs`, `rt`,
LO, HI order. `python3 -B tools/check_cpu_divide.py capture.bin` compares a
raw capture or cold mailbox with the host implementation.
[Console qualification](qualification/cpu.md#vr4300-revision-and-errata)

### Load interlock timing

The interlock test compares an adjacent pair with the same two instructions
separated by one NOP. Both sequences have four slots per repetition. The
guest fills the fixed instruction image and primes the operand line before
the Count window. Sixteen pairs amplify a one-cycle stall to eight Count
ticks. Each of the two visits checks a 34-Count spaced control, the adjacent
minus spaced delta, and the final destination value. The arm order and the
adjacent/spaced order reverse on the second visit. `RAW 1617` records both
intervals per case in each visit.
[N64brew VR4300 behavior notes](https://n64brew.dev/wiki/VR4300) ·
[Console qualification](qualification/cpu.md#vr4300-revision-and-errata)

## Linked loads and conditional stores

| IDs | Checks |
| --- | --- |
| 1640 | LL sign extension, SC status, LLAddr and guarded word writes. |
| 1641 | SC/SCD to a different physical cache line from LL/LLD, with LLAddr still identifying the linked-load line. |
| 1642 | Full-width LLD/SCD data, conditional-store status and untouched neighboring doublewords. |
| 1643 | ERET clearing the reservation for both widths while retaining LLAddr. Failed stores must leave all backing words unchanged. On NTSC, SCF1 also scores failed word SC timing and D-cache residency. |
| 1644 | Two conditional stores from one linked load, with and without an intervening exception or ERET. |

Each arm of 1640–1643 starts with a fresh linked load. The store data
differs from both source and destination sentinels.

### Consecutive conditional stores

[1644](../src/cpu/llsc_semantics.c) asks whether a successful SC or SCD
consumes LLBit. The VR4300 User’s Manual (U10504EJ7V0UM00, LL, LLD, SC,
SCD and ERET entries) describes how LLBit gates the store and how ERET
clears it. The following results describe the tested VR4300 hardware.
Portable atomic code should still pair each conditional store with a
fresh linked load to the same address.

Each arm starts with LL or LLD and a successful SC or SCD of `0x1337`
to the linked address. A second store of `0x5A21` uses the same width and
either the original address or an address 64 bytes farther into cached
RAM. No new linked load intervenes. All four combinations must give
the following results.

| Path | Between stores | Second store result | Final EXL |
| --- | --- | --- | --- |
| 0 | Nothing | 1 | 0 |
| 1 | SW of the first success flag to the linked word | 1 | 0 |
| 2 | Save the flag elsewhere, BREAK, then JR from the vector | 1 | 1 |
| 3 | ERET without exception entry | 0 | 0 |
| 4 | As path 2, then ERET | 0 | 0 |

The BREAK handler jumps back with EXL set so the test can isolate
exception entry from ERET. Cause must report BREAK outside a delay
slot and EPC must point to that BREAK. In every case LLAddr still
identifies the linked line. The ROM checks both success flags and all
32 backing doublewords, including the saved flag, untouched halves and
guards. The separate-address cases expose the first write even when a
second store to the same address would have overwritten it.

In a SEM1 failure, the arm is `10 × doubleword + 5 × different_line + path`.
Fields 0–4 identify the first and second store results, LLAddr, EXL and
unexpected traps. Fields 5–6 report BREAK Cause and EPC. Fields 16–47
identify backing doublewords in address order.

### Failed SC timing and allocation

SCF1 clears LLbit with ERET after linking the same aligned KSEG0 word in
every arm. It then keeps the line clean and valid or invalidates it. The
measurement image is prewarmed in I-cache. After the rising RI bank
sample, an uncached load primes a different word in the target's 2 KiB
page. The sampler uses registers through the last Count stamp, with VI
stopped after crossing an empty field.

The failed SC and register sham occupy the same instruction slot. Count
samples bracket the slot and the first use of the result to form a load
address. Separate visits execute a dependent LW at a fixed PC. A normal
cached SW followed by that LW supplies a positive allocation control.
Post-timing tag reads, LLAddr, the loaded value and uncached guards
distinguish the store result from a cache side effect. The ROM scores both
the five-cycle SC consumption bracket and the residency witnesses. It
records the absolute cold refill time for analysis.

The Default profile covers Count phases 0 and 3 in reciprocal order.
`RUN 1643 1` and `RUN 1643 2` cover all six phases with opposite starting
orders. `RAW 1643` exports SCF1 on NTSC after the original ERET controls
pass. Use `python3 -B tools/check_llsc_failure.py capture.bin --check` to
decode the packet and pair the signed timing differences.
[VR4300 User's Manual, SC, pp. 487–488](https://hack64.net/docs/VR43XX.pdf#page=488) ·
[Count register, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

## Cache tag operations

| IDs | Checks |
| --- | --- |
| 1660 | A real store dirties a cache line for writeback; setting the visible dirty TagLo state alone does not produce that writeback. |
| 1661–1663 | Hidden dirty state through Hit Invalidate, Hit Writeback Invalidate and Index Writeback Invalidate. Cross initially clean/dirty and valid/invalid lines, revalidate by tag, then check conflict writeback. |
| 1664 | Changing a resident line's physical tag moves its cached data to the peer address. Read the moved data before writeback and check both backing locations. |
| 1665 | Create Dirty Exclusive from invalid, clean hit, dirty hit and dirty conflict states, at all four word offsets. Check the new physical tag, displaced dirty data, retained hidden dirty state, and full-line publication. |
| 1666 | I-cache Hit Writeback with a hit, invalid line, conflicting resident and mismatched operand, at all eight word offsets. Check the complete RAM image and execute the target afterward. |
| 1667 | Every byte offset for all thirteen documented CACHE operations. Word-aligned operands check tags and backing data; other operands check AdEL, EPC/BD, BadVAddr, vector and unchanged marker. |
| 1668 | Sustained D/I Index Load Tag, matching dirty CDE, and invalid I Hit Writeback issue cost. Compare 0, 32 and 64 operations at fixed PCs, alternating two independent indices. Separately compare 0, 1 and 2 CDE allocations from invalid clean lines. |
| 1669 | D/I Index Load Tag with a TagLo consumer after one, two or four independent slots. The matched sham has the same MFC0 and dependent use, and returns a distinct seeded tag. |
| 2872 | Cache allocation by an integer load into GPR zero, paired with a scratch-register load and an omitted load. |

The critical CACHE/load/store sequences run without intervening C calls.
Manufactured tags, including invalid ones, only name private scratch pages.
Cleanup writes back the index's current occupant before invalidating it, so
C stack spills that reused the index remain intact. It then restores TagLo
and TagHi.

Rows 1665–1667 use private, congruent scratch lines and a generated instruction
image at the shared semantic entry. All critical operations and observations
are inside that image. The I-cache target has a different index from the
issuer; the target returns directly to the image. Result checks run afterward.
The checks follow [CACHE in the VR4300 manual, pp. 402–405](https://hack64.net/docs/VR43XX.pdf#page=402)
and its TagLo hazards in Table 19-1. Appendix D's conversion restrictions do
not apply. Reserved operations and uncached operands are excluded.

Create Dirty Exclusive does not define newly allocated data. The invalid
and conflict controls overwrite the entire line before publication; their
verdicts never depend on those prior bytes. The clean-hit control changes
RAM behind the resident line. Despite CDE's visible PState=3, silicon retains
the hidden clean state and a subsequent Hit Writeback does not publish the
old bytes. The matched real-store control remains dirty and does publish them.
The dirty-conflict control checks the displaced line separately.
For I Hit Writeback, RAM and cache start with distinct executable markers.
Only the hit publishes the old complete line. Fetch afterward distinguishes
retained residency from a refill in the invalid/conflict controls.

The three Default rows retain 16, 32 and 304 arms respectively. Each arm
also checks surrounding RAM guards. Cleanup preserves the current D-index
occupant before discarding it and restores both CP0 tag registers, vectors
and other semantic state. `RAW` and the optical raw viewer expose CFO1:
a 24-byte header, 64-byte semantic verdict, and 176-byte version-2 samples containing
the arm, operation, offset, exception status, tags, sixteen observed words
and fetch marker, followed by the complete exception frame. Misaligned
offsets whose bit 1 is set execute in a taken branch slot; other misaligned
offsets execute directly. Decode with `python3 tools/check_cache_functional.py raw.bin --check`.
The decoder also accepts the retained version-1 exploratory capture.
[Original-console scopes](qualification/cache-functional-ops.md) record the
corrected predictions, per-row results and Default dispatch measurements.

### Integer loads into GPR zero

#2872 runs LB, LBU, LH, LHU, LW, LWU, LD, LWL, LWR, LDL, and LDR
against one initialized private KSEG0 line. Ordinary loads use the
aligned address. Each merge load selects an interior byte of the
first word or doubleword so some of the register seed survives.
Every instruction runs at the same PC in three arms, with a scratch
GPR destination, a GPR zero destination, or a NOP in the slot.

Each arm starts with an indexed writeback-invalidate and verifies the
invalid state. Index Load Tag reads the resulting address and validity
without accessing the line's data. Both loads must install the same
valid tag. The NOP leaves the index invalid. After that observation,
an uncached write changes one backing word. Indexed writeback-invalidate
must leave the replacement in backing, which checks that a loaded
line was clean despite the valid PState bits. The ROM also checks the
scratch value, zero value, backing guards, and normal completion.
The ZLA1 raw packet contains the deployed instruction, before and
after tags, values, and in-ROM verdict across all 33 arms.
[VR4300 User's Manual, CACHE and integer loads](https://hack64.net/docs/VR43XX.pdf#page=402)
· [Original-console qualification](qualification/cache-functional-ops.md#gpr-zero-load-allocation)

### Serialized CACHE issue and TagLo availability

Rows 1668–1669 use a complete copied assembly image, entered through its
uncached alias. It prefills its complete cached path after entry, then performs
operand preparation, tag witnesses, phase selection, measurement, postchecks
and return without an external call or stack access. The image and both
operand indices are disjoint by source and assembler construction. Samples
use the uncached named packet scratch; the timed window uses only registers
and the selected cache indices.

VI crosses an empty field before stopping. Other memory requesters remain
idle and automatic refresh stays enabled. D-cache operands are resident;
CDE uses matching dirty lines and I Hit Writeback uses invalid lines, so
these operations issue no RDRAM transfer inside the bracket. The independent
D Index Load Tag timing already covered by #2423 serves as a control.
Index stores/invalidations and other hit maintenance have their own cases.

The issue row keeps 180 observations and the TagLo row keeps 144:
six Count phases relative to a fresh anchor,
forward and reciprocal order, and all its shapes. Relative unsigned Count
arithmetic preserves the phase schedule across wrap. Opening 3/5-clock and
closing 3/3-clock triplets recover complete CPU clocks. Every observation
must satisfy its exact duration and functional controls; no extremum or
aggregate decides acceptance.

The issue row alternates two independent operand indices, with 0, 32 or 64
CACHE slots replacing NOPs. The separate allocation arm uses 0, 1 or 2
initially invalid indices after real clean fills and invalidation. Each arm
resets backing words inside the image before cache preparation, so reciprocal
order cannot inherit CDE's writes. The expected bracket is `65 + (cost - 1) * N`
CPU clocks, where issue costs for D/I Index Load Tag, CDE and I Hit Writeback
miss are respectively 6, 7, 5 and 6 clocks; invalid-line CDE predicts 7.
The TagLo row uses one producer
and a legal one-, two- or four-slot gap, then MFC0, one NOP and a dependent
OR before the same closing PC. Its 65-clock sham and measured increment
resolve the complete producer-to-use sequence. They do not distinguish
TagLo availability earlier than the shortest legal read schedule.

The [VR4300 manual](https://hack64.net/docs/VR43XX.pdf#page=402) specifies
CACHE behavior; [Table 19-1 and note b](https://hack64.net/docs/VR43XX.pdf#page=621)
specify the TagLo hazards, and §6.3.3 specifies half-rate Count. Appendix D
has no applicable restriction. The numerical cost predictions come from
nemu64-test `4e5d72c`'s CACHE timing cases and Accu64's D-cache control,
and the retained exploratory scope that separated CDE's state-dependent costs.
[Original-console qualification](qualification/cache-operation-costs.md)
confirms the final exact predictions independently.

`RAW 1668` and `RAW 1669`, also available in the optical raw viewer, export
COT1 version 2. Its 88-byte header holds setup and completion metadata; each 96-byte
sample holds the shape, phase, full Count triplets, tags, consumed value,
backing witnesses and return guard. Decode with
`python3 tools/check_cache_operation_costs.py raw.bin --check`.

## TLB translation, register state and faults

| IDs | Checks |
| --- | --- |
| 1700 | Index, EntryHi, EntryLo0/1 and PageMask register write masks, plus both write orders of the shared Context/XContext PTE base. |
| 1701 | ASID match/mismatch crossed with both Global bits, even/odd pages, and 4 KiB through 16 MiB pages. Check TLBP and actual loads. |
| 1702 | Invalid loads/stores and stores to valid non-dirty pages, including Invalid versus Modified priority and delay slots. |
| 1703 | Misses immediately beyond the mapped page pair at every supported page size. |
| 1704 | Word/doubleword COP1 memory faults in delay slots, with preserved FPR contents. |
| 1705 | Missing instruction fetches and a valid branch whose delay instruction occupies an invalid page. |
| 1706 | Cached/uncached XKPHYS and translated addresses in the three 64-bit mapped regions. |
| 1707 | Indexed readback across all 32 slots and page sizes, including EntryHi normalization and the combined Global bit. |
| 1708 | Extended-refill and address-error frames in 64-bit addressing mode, for loads and stores, directly and in delay slots. |
| 1709 | PageMask normalization of each bit pair on TLBWI/TLBR. |

The 32-bit translation fixtures explicitly clear KX; the wide-address
fixtures set it. The fixture saves all 32 entries before installing unique
nonmatching entries.
It uses explicit mappings for successful accesses and deliberate misses, so
launcher TLB state cannot satisfy a negative control. Cleanup restores all
entries and the writable portions of the borrowed CP0 registers; read-only
Context/XContext VPN fields retain the last exception address. Their PTE-base
storage is shared: either register write supplies the same 41 base bits, while
XContext reads expose the upper 31. Cleanup restores XContext before Context.
Cold entries can contain unused VPN2 bits which hardware normalizes when rewritten, as in the existing KSU fixture.

Fault checks retain the vector used, full BadVAddr, Context, XContext,
EntryHi, EPC, Status and Cause. TLB faults verify the VPN update and preserve
ASID/PTE-base fields where the case specifies them.

## COP1 arithmetic and register modes

| IDs | Checks |
| --- | --- |
| 1800–1801 | Single/double arithmetic, square root, absolute value, move and negate, under all four rounding modes. Include exact operands, inexact division, upper destination bits and direct/delay-slot execution. |
| 1802–1803 | Both precisions with zero division, overflow, invalid operations, both NaN bit classes, subnormal operands and underflow. Cross enabled/masked exceptions with flush-to-zero and delay-slot placement. |
| 1804 | All 16 comparison predicates with less/equal/greater, signed zero, NaNs and a subnormal operand. Check the FCSR condition, Invalid behavior and preservation of the prior condition on a trap. |
| 1805 | Word/long conversions under all rounding modes, explicit ROUND/TRUNC/CEIL/FLOOR, and exact integer/float and single/double conversions. |
| 1806 | MTC1/MFC1 and doubleword readback in FR=0/FR=1, including odd word registers and preserved upper halves. |
| 1807 | Odd source and destination indices for double arithmetic in FR=0, inspected after returning to FR=1. |
| 1808 | FCSR writes, masked causes and exceptions raised by CTC1 itself. |
| 1809 | Back-to-back multiplies after a single- or double-precision producer. Test consecutive instructions, a taken branch's delay-slot/target pair, and a NOP-separated control. |
| 1810–1811 | Long-to-single/double limits around the asymmetric `±2^55` boundary, all rounding modes and enabled Inexact traps. |
| 1812–1813 | Single/double-to-long `±2^53` neighbors, ties, nonfinite/subnormal inputs, explicit rounding instructions and precise traps. |
| 1814–1815 | Signed tiny ADD/SUB/MUL/DIV results under every rounding mode, FS setting and UF/IX enable combination, plus exact minimum-normal controls. |
| 1816–1817 | Double-to-single high/low range neighbors, rounding-dependent overflow/underflow, exact endpoints and enabled IX/OF/UF traps. |
| 1818–1819 | Nonfinite ADD/SUB/MUL/DIV results and NaN/subnormal exception priority in both operand orders, including signed infinity/zero controls. |
| 1820–1821 | ABS/NEG/SQRT and S↔D conversions of signed zero, infinities, NaNs and subnormals versus MOV bit/FCSR preservation. |
| 1822–1823 | All masked FCSR Cause combinations with sticky Flags and complementary enables; intermediate DIV→MOV→ADD state without resetting FCSR. |
| 1824 | Exact largest-finite × smallest-normal products with every sign/order/RM/FS/enable combination, plus largest-finite cancellation and signed zero. |
| 1825–1826 | Enabled/masked IX, OF, DZ and IV for finite arithmetic, negative SQRT, signed overflow and all signed-zero divisor pairs; preserve destinations/Flags and publish complete Cause. |
| 1827–1829 | Word conversion limits after rounding, explicit rounding instructions, enabled Inexact and Unimplemented, plus CVT.S.W precision boundaries. |
| 1830 | Tiny normal S/D sources converted to W/L under all rounding/FS/IX settings versus smallest/largest subnormal sources: ordinary Inexact versus Unimplemented. |

Exception arms verify the faulting instruction and preserved destination,
in addition to the FCSR flags, causes and enables. NaN expectations use raw
VR4300 encodings rather than the host language's NaN classification. Integer
conversion results are sign extended at both widths. In FR=0 double
arithmetic, an odd FS selects the even source, while an odd FT and FD
retain their separate register selections.

The multiply probe checks 1,068 exact arms, including finite, zero, infinity
and signalling NaN producers, all six follower multiply operations, rare
`MUL.D` rounding errors, dependent and independent repeated producers,
write-only aliases and NOP controls. PRId
`0x00000B10` uses the published deterministic retained-multiplier rule;
later steppings use ordinary products. Every arm must match. The number
of differing products is diagnostic only. The raw report retains PRId,
the semantic log and each follower's result, HI, FCSR and exception count.
[Exact multiply model and capture instructions](cop1-multiply.md) ·
[Nintendo developer notice](https://ultra64.ca/files/documentation/online-manuals/man/developerNews/news-02.html#1)

## RSP vector arithmetic and transfers

IDs 1900–1945 use the vector function number as their offset from 1900;
only the registered instruction IDs are present. They cover the multiply,
multiply-accumulate and rounding families; ADD/SUB/ABS and carry; comparisons,
clipping and merge; and the six vector logical operations. ID 1929 checks
VSAR's three accumulator slices and other element selections. ID 1955
checks VNOP's preservation of state.

The matrices cross all 16 element selectors, separate and overlapping source
and destination registers, and boundary operands. Four flag seeds distribute
all 32 combinations of VCO-low, VCO-high, VCC-low, VCC-high and VCE across
the eight lanes. Full 48-bit
accumulators are seeded near positive/negative saturation and carry boundaries.
The ROM compares destination and source lanes, all three accumulator slices
and all flags against a scalar integer reference calculation.

| IDs | Checks |
| --- | --- |
| 2100–2111 | LBV, LSV, LLV, LDV, LQV, LRV, LPV, LUV, LHV, LFV, LWV and LTV routing. |
| 2120–2131 | The corresponding vector stores, including packed/fractional and transpose behavior. |
| 2132–2133 | [Signed vector-memory offsets](rsp-signed-offsets.md): −64/−1/0/+1/+63 across all twelve load/store forms and scales, DMEM wrapping and ignored high base bits. |
| 2140 | VMOV destination element and accumulator effects. |
| 2141–2142 | Every 16-bit input to VRCP and VRSQ, checking both halves of the 32-bit result. |
| 2143 | Divider instructions and VMOV across element selectors, destination element encodings and source/destination aliases. |
| 2144–2145 | 32-bit high/low inputs, lookup-table bins, exponent parity, signs and integer endpoints for reciprocal and reciprocal square root. |
| 2146 | Shared high-input, pending-input and output state across reciprocal/square-root high and low instructions, ordinary producers, VMOV and VNOP. |
| 2147 | MFC2/MTC2 byte selection, sign extension and element-15 wrap asymmetry; CFC2/CTC2 aliases, flag masks and the selector-3 control-bus latch. |

CTC2 selectors congruent to 3 leave the canonical flags unchanged. CFC2 at
those selectors returns the control bus's previous 16-bit transfer, sign
extended. The matrix checks both zero- and three-instruction gaps and follows
independent reads of each canonical register with a selector-3 read.

Memory cases compare the entire 4 KiB DMEM image, including a complete vector
register-file readback, untouched bytes and both sides of wrapping accesses.
Transpose cases visit every vector register and every element selector at
five byte alignments; the other memory operations visit all 16 alignments.
The reference expects LWV to preserve its destination, independently of SWV.
SHV takes zero for the source byte beyond element 15. Its controls toggle
every vector's byte-0 high bit and retain a non-wrapping carry, so a wrapping
implementation cannot pass by sharing the same initial bit value.

The RSP fixture saves and restores scalar registers, all 32 vectors, the
accumulator, flags, IMEM, DMEM and the borrowed SP/video state. Divider hidden
latches are seeded explicitly by each case. Completion polling is bounded;
terminal PC, HALT/BROKE and raw MI.SP checks prevent stale outputs from passing.
Cleanup reads back the restored scalar/vector registers, accumulator and flags
and includes any mismatch in the row's verdict.

## Numeric RDP texture formats

The [numeric RDP texture matrix](rdp-texture-formats.md) covers row 2600's
formats, palettes, independent alpha checks and conversion references.

The [coordinate and filter rows](rdp-texture-coordinates.md) add exact
fixed-point addressing, all shift fields, point-sampling boundaries,
three-point interpolation, midpoint averaging and filtered mirror/clamp edges
in rows 2610–2612.

The [texture-cycle and mip rows](rdp-texture-cycles.md) check raw mux routing,
current/next-pixel selection, every maximum mip level, detail, sharpen and
signed LOD fractions in rows 2620–2629.

The [combiner precision rows](rdp-combiner-precision.md) add exact rounding,
nine-bit saturation and RGB/alpha intermediate checks in rows 2630–2636.

The [programmable-input rows](rdp-combiner-inputs.md) add full primitive
fraction and K4/K5 sweeps, key-center/scale byte domains and exact native
key-alpha boundaries in rows 2640–2649.

## Short PI DMA

[Instruction publication after PI DMA](pi-instruction-publication.md) adds
row 2004's stale-code, matching-invalidation and negative controls.

IDs 2000–2003 reuse the ROM's deterministic filesystem payload. They check
small transfer lengths around the 128-byte boundary, misaligned destinations,
ordinary page splits, and very short first pages. Each arm checks every byte
of a private 4 KiB destination and its guards, both final cursors, PI status,
raw MI.PI and acknowledgement. The original cartridge cursors are restored.
No save region or external game asset is used.

## CPU merge memory operations

| IDs | Checks |
| --- | --- |
| 2200–2207 | LWL, LWR, LDL, LDR, SWL, SWR, SDL and SDR at every byte offset across two doublewords, cached/uncached, zero and mixed-bit inputs, base/destination aliases and register zero. All 64 backing bytes, including guards, are checked. |
| 2208–2209 | Both orders of merge pairs, word/doubleword, every starting offset, and cache-line/page crossings. |
| 2210–2211 | Invalid-page and missing-page faults, register-zero accesses and delay slots. A pair whose second instruction faults must retain only the first instruction's completed merge or partial store; reversing the order must leave the destination untouched. |

Word LWL sign-extends the merged word. Partial LWR retains the previous upper
word until the entire word has been loaded. A byte-placement model checks
these separately, including negative and non-sign-extended inputs.

## Random, Wired and random TLB replacement

| IDs | Checks |
| --- | --- |
| 2220 | Wired's six writable bits and ignored Random writes. |
| 2221 | All 64 Wired values, with Random sampled after 1, 16, 31 and 100 instructions. This includes out-of-range Wired values and Random's six-bit rollover. |
| 2222 | Random reads zero through three instructions after a Wired write. |
| 2223 | TLBWR changes exactly one entry outside the wired prefix, retaining both EntryLo values, EntryHi and PageMask; eight trials for every legal Wired value. |

The decrement and hazard probes execute their complete generated path twice
without a call or memory access inside the sampled interval. The first
iteration warms all instructions; only the second is scored. Indexed readback
checks every TLB slot after each random write. Out-of-range Wired values are
used only for register tests, never for TLBWR. Cleanup restores all entries,
the caller's TLB register state, Wired and LLAddr, with scored readbacks.

## Coprocessor usability and privilege

| IDs | Checks |
| --- | --- |
| 2240 | CU1 enabled/disabled crossed with aligned/misaligned and valid/missing/invalid addresses for all four COP1 memory instructions, directly and in delay slots. Check exception priority, CE, EPC/BD, Status, FCSR, destination and guarded memory; unusable faults preserve address-translation witnesses. |
| 2241 | COP1 register/control moves and a reserved transfer encoding with CU1 enabled/disabled, directly and in delay slots. |
| 2242 | CPU COP2's shared read bus across all 32 register selectors, MTC2/DMTC2/CTC2 and MFC2/DMFC2/CFC2, full-width payloads and word sign extension. Cross CP0-write/cached-load/uncached-load bus drivers with three payloads. The bus driver and to-COP2 operand deliberately differ. Disabled CU2 must trap before the transfer. |
| 2243 | Kernel/supervisor/user CP0 reads with CU0 enabled/disabled, directly and in delay slots. |
| 2244 | Canonical-low versus full-width TLB matches with identical low addresses in kernel, supervisor, user and reserved KSU=3 modes, with all address-extension bits clear. |
| 2245 | User32 load/store TLB misses and misalignment faults with non-sign-extended operands: distinguish the BadVAddr latch from the Context, XContext and EntryHi VPN fields. |
| 2246 | Cached and uncached mapped fetch through a full-width JR target with KX clear/set, with exact target markers and immutable code-page guards. |
| 4083 | Cause.CE after controlled COP1/COP2-unusable faults, exception return, independent integer and COP1 instructions, and a Cause write. |

The shared fixture initializes COP1 in kernel mode, enters the requested mode
through ERET, and enables CU1 before inspecting FCSR after a fault. Mapped
programs exit with a checked SYSCALL. All guest memory accesses use explicitly
installed mappings. No user-mode fixture accesses a kernel stack or report
buffer before exception recovery.

### Cause.CE lifetime

**#4083 CCE1** runs from a fixed, warmed KSEG0 image with interrupt delivery
masked. A COP1- or COP2-unusable exception seeds CE, either directly or in
a branch delay slot. BREAK and a no-fault path are controls. The handler
records Cause, EPC and Status before enabling COP1 and returning to the
same address for each first-fault treatment. The first instruction there
is a Cause read, an unrelated integer operation, or an enabled COP1
transfer. With either successor, a second instruction reads Cause.

The test checks CE after ERET, later integer and COP1 instructions and
a Cause write that attempts to set CE to 3 while toggling software IP.
A sham occupies the same write slot. A subsequent coprocessor-unusable
exception replaces CE with its own unit number. On the tested VR4300,
BREAK and SYSCALL set CE to zero. The ROM verifies both frames, the
actual EPC and BD, EXL, the software IP change, and the return markers.
Cleanup restores EPC, the vector, Status and writable software IP.
Raw incoming Cause, including external pending interrupt bits, remains
diagnostic. The no-fault control checks retention relative to its own
opening sample.

All profiles retain the original 96 synchronous visits. The timer
extension seeds CE with the same first fault, then crosses integer
and enabled COP1 runways at the same hot PCs, with both orders of an
alternating sequence. A masked control lets
IP7 pend without delivery. The active arms either admit an already
pending IP7 or let Compare match inside the runway. The vector takes
Cause before ACK and records EPC, BD, Status and the last register
marker. A second Cause sample after ERET checks what survived return.
The ROM checks retention before delivery, then grades CE from the last
retired word on the straight-line runway. The alternating visits put
different opcodes at EPC and at that predecessor. For active visits, the
ROM also grades EPC and vector entry time. Already-pending IP7 permits
one runway instruction and reaches the first vector Count tap 19 CPU
clocks after the first opening tap. For a live match, let `t` be twice
the signed modular Count difference from the third opening tap to Compare,
minus the opening half-tick decoded from the triplet. EPC is at zero-based
slot `t - 4` and the first vector tap is at `slot + 18` CPU clocks. The
register marker must agree with the preceding word in both active arms.

Default and compact selector `03` run 24 timer visits. Selectors `01`
and `02` run 64, including five live Compare offsets and both masked
controls for each seed and runway. Selector `02` reverses both visit
orders. The manual defines the Count and Compare registers, exception
frame, and IP7 delivery and acknowledgment. CE outside a
coprocessor-unusable frame is measured silicon behavior.
[VR4300 User's Manual §§6.3.3–7, 6.4.12 and 6.4.18](https://hack64.net/docs/VR43XX.pdf#page=164)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 cause-ce.z64 4083 01
python3 -B tools/check_cause_ce_lifetime.py mailbox.bin
```

[Original-console and native qualification](qualification/instruction-semantics.md#causece-lifetime)

### Upper address bits in 32-bit modes

IDs 2244–2246 use private mapped guests and the shared CP0/TLB save and
restoration fixture. Every comparison contributes to the ROM result.
The ordinary mode and translation contracts are described in the
[VR4300 manual, chapters 5 and 6](https://hack64.net/docs/VR43XX.pdf).
The non-sign-extended operands and reserved KSU encoding deliberately probe
silicon behavior beyond that ordinary contract. Reference observations are
in [nemu64-test 4e5d72c](https://github.com/thelemmy/nemu64-test/tree/4e5d72c7503639f60bd2d6268d6b09d7ee2f045b/src/tests/privilege).

The matching row pairs a canonical-low TLB entry with a full-width entry
while holding the low address and physical payload fixed. User32 and KSU=3
use the canonical low address; supervisor and kernel matching retains the
full TLB region and implemented VPN bits. The seven upper-word inputs
separate bits 32, 40 and 61, region bits and mixed-bit operands.

The fault row crosses eight upper-word inputs with load/store and aligned/
misaligned addresses. BadVAddr retains operand bits 61:40 and 31:0. The
translation fields use the canonical low word, and the software-controlled
page-table bases must survive. The load destination remains unchanged.
The fetch row pairs KX clear/set and cached/uncached mappings at two
noncanonical kernel32 addresses. Each executes a distinct target marker
and returns without an exception. Mapped instruction aliases share the
installer's I-cache indices. All three rows run in Default.

`RAW 2244`, `RAW 2245` and `RAW 2246` export PVB1: a 24-byte versioned
header, the 64-byte semantic verdict, then 104-byte samples with the full
operand, installed EntryHi, returned value, Status/mode/selector and saved
exception frame. The generic optical raw viewer exports the same bytes.
Decode a capture with `python3 tools/check_privilege_bits.py raw.bin --check`.

On the qualified console, COP2 reads retain the value driven by the preceding
CPU doubleword load or CP0 write; to-COP2 moves do not replace that value.
Pure integer operations and COP1 moves in the matched controls do not drive
it. A move round trip following a load of the same operand cannot distinguish
these behaviors. ID 2242 uses complementary operands to prevent that false
positive. There is no separately restored COP2 register bank; cleanup restores
the borrowed LLAddr and CP0 state, which also drives the shared bus.

## Reverse-endian address lanes

| IDs | Checks |
| --- | --- |
| 2260–2261 | Ordinary integer and COP1 loads/stores at every aligned offset within a doubleword, cached/uncached, RE on/off, all three privilege modes and 32/64-bit addressing controls. |
| 2262–2263 | Every merge load/store byte offset, both widths, under the same privilege and RE controls. |
| 2264 | LL/SC and LLD/SCD data, successful conditional-store status, and guards at a different destination line. |
| 2265 | Cached/uncached instruction fetch with distinct word pairs, a taken branch and its delay slot. |
| 2266 | Translation and alignment exceptions retain the original virtual BadVAddr, rather than a lane-adjusted address. |

RE acts in user mode. Ordinary accesses XOR the address with `8 - width`;
merge operations XOR it with 7 before byte placement. Payload bytes retain
their big-endian order. User instruction fetch exchanges the two instruction
words in each doubleword; the installer encodes only that mode this way.
Kernel and supervisor RE controls execute the ordinary image. Unsupported
64-bit user/supervisor operations are omitted when UX/SX is clear.

## Exact floating-point arithmetic corpus

IDs 2280–2289 cover ADD, SUB, MUL, DIV and SQRT in single and double precision.
Each row evaluates 80 operand pairs in all four rounding modes: 3,200 cases
total. Named cases include halfway ties with even/odd significands, exact
cancellation, signed zero, adjacent representable values, minimum-normal
boundaries and overflow. A fixed xorshift64 stream adds normal operands
across the exponent range. Alternating operand pairs execute in delay slots.

`tools/generate_cop1_corpus.py` produces the checked-in expected result bits
and FCSR values using exact rational operations and integer square roots.
It never calls a host FPU or emulator. FS is clear and exceptions are
disabled: subnormal results take the VR4300 unimplemented-operation path,
which must preserve the destination. Every case checks result bits or the
exception frame, plus FCSR causes, flags and rounding mode. The existing
1802–1803 rows separately cover NaNs, subnormal operands, exception enables
and flush mode.

### Exact integer/single conversion corpus

Default IDs 2290–2291 cover CVT.S.W and CVT.W.S respectively. Each row
checks 128 distinct inputs in all four rounding modes, for 512 cases.
Structured inputs include zero, signed word limits, halfway ties, adjacent
values around the single-precision integer boundary, and normal/subnormal
boundaries. A fixed xorshift32 stream fills the remaining input slots.
CVT.W.S also includes both signs of infinities and NaNs, including both
NaN payload conventions, and values just outside the signed word range.

`tools/generate_cop1_conversion_corpus.py` derives full result bits and FCSR
using integer/rational arithmetic. Host floating-point operations, host
rounding modes and emulator results do not enter the oracle. Word inputs
are sign-extended, single inputs occupy the low word, single results clear
their upper word, and integer word results sign-extend. FS and exception
enables are clear. The [VR4300 CVT descriptions](https://hack64.net/docs/VR43XX.pdf#page=577),
[unimplemented-operation rules, §8.2.7](https://hack64.net/docs/VR43XX.pdf#page=243)
and Appendix D require unimplemented traps for subnormal operands, NaNs,
infinities and integer overflow in this configuration. The host tests check
ties-to-even, directed rounding, signed boundaries and those restrictions.

Successive input groups alternate normal and delay-slot execution, and
separate versus aliased source/destination registers. Every case checks the
full destination, unchanged source or defined alias result, neighboring FPRs,
FCSR causes/flags/mode, and completion. Traps also check ExcCode, EPC, BD,
EXL, vector and the unchanged destination. Shared cleanup checks restore
FCSR, CP0 context and vectors. These are fixed seeded regression corpora;
they do not claim an exhaustive sweep of every possible input.

The raw CVC1 packet retains every input, expected/actual result and FCSR,
source readback, delay/alias selection and exception frame. Its 24-byte
header and 64-byte verdict precede 512 samples of 112 bytes. `RAW 2290`
or `RAW 2291` and the optical raw viewer export the same complete data.
Decode with `python3 tools/check_cop1_conversion_corpus.py raw.bin --check`;
regenerate or verify expectations with
`python3 tools/generate_cop1_conversion_corpus.py --check`.

[Original-console conversion scopes](qualification/cop1-conversion-corpus.md)
retain the complete per-case observations and reordered dispatch measurements.

## Decoder and control-flow completion

| IDs | Checks |
| --- | --- |
| 2300 | Reserved major, SPECIAL, REGIMM and COP0 encodings, RFE, and recognized idle COP0 forms, directly and in branch delay slots. |
| 2301 | Reserved COP0 CO functions crossed with three operand patterns and delay slots; preserve TLB control registers. |
| 2302 | Undefined COP1 arithmetic, transfer and branch encodings with CU1 on/off. Check unimplemented-operation versus unusable priority, FCSR, EPC, BD and CE where defined. |
| 2303 | TLBR, TLBP and ERET with unused operand fields set; RFE remains reserved. |
| 2304 | COP3 stays reserved with CU3 clear or set, including delay slots. |
| 2320–2322 | Nested J/JAL/JR/JALR and conditional branches; link and source aliases; indirect targets whose source changes in the delay slot; taken/untaken conditional links. |
| 2323–2324 | Successful cached/uncached fetch across a mapped page boundary in 32/64-bit addressing. The two virtual pages map noncontiguous physical pages around an untouched guard page. Include linear, branch, indirect and nested transfers. |
| 2325 | HI/LO reads immediately before all eight multiply/divide forms, both read orders and zero to three intervening NOPs. Check both retained reads and new HI/LO results. |
| 2326 | ERET in ordinary, likely, direct and indirect branch slots. Distinct EPC/branch/fallthrough markers, swapped targets, pre-return EXL witness, annulled-slot control, and linking/nonlinking forms. |
| 2327 | SYSCALL/BREAK at the outer target of a nested jump: capture the inner delay-slot exception's EPC, BD, vector, untouched marker and full-width guest link. |

Nested transfers are silicon checks. The first outer-target instruction executes
before a taken inner transfer redirects execution. A relative branch uses that
outer target as its PC base; a separate wrong-base marker checks the distinction. These expectations are not
portable guarantees for MIPS programs that branch in a delay slot.

### Exception return and nested synchronous faults

ID 2326 crosses eight outer transfers with two placements of the distinct
branch and EPC targets. An untaken BEQL annuls ERET, keeps EXL set and
reaches the fallthrough marker. The other seven transfers execute ERET,
clear EXL and reach EPC. MFC0 witnesses EXL before the branch. JAL/JALR
also retain their link even though ERET selects the next PC.
The [ERET entry in the VR4300 manual](https://hack64.net/docs/VR43XX.pdf#page=434)
explicitly prohibits ERET in a branch delay slot; these are deliberate
silicon checks beyond that programming contract.
Appendix D's conversion restrictions do not apply to these integer and
exception-control instruction streams.

ID 2327 crosses five outer transfers (J, JAL, JR, JALR, taken BEQ), four
inner jumps and SYSCALL/BREAK with nonzero code fields. The trap sits at
the outer target, far from the two original jump instructions. It must
report BD with EPC naming the inner jump. A linking inner jump writes
outer-target+4 to RA. A small test-owned vector prefix records that RA
before shared exception recovery uses it; the common frame ABI is
unchanged. The unreachable inner target and fallthrough carry separate
markers and bounded returns, so a missing or misplaced trap fails visibly.

The shared harness restores the original vectors, Status, EPC/ErrorEPC,
FCSR and CP0 context. Both rows run in Default. `RAW 2326` and `RAW 2327`
export NEC1: a 24-byte header, 64-byte semantic verdict and 112-byte
samples containing the opcodes, requested and observed Status, marker,
full guest link and exception frame. The generic raw viewer exports the
same bytes optically. Decode with
`python3 tools/check_nested_exceptions.py raw.bin --check`.

[Original-console scopes](qualification/nested-exceptions.md) retain the
individual arms and reordered dispatch measurements.

## Self-modifying CPU code

| IDs | Checks |
| --- | --- |
| 2340 | Uncached patches in the current or next instruction-cache block. |
| 2341 | Cached patches with no publication, Hit Writeback, read/write conflict eviction, or explicit I-cache invalidation. |
| 2342 | Writes before or in an indirect branch delay slot, cold/warmed target lines and direct/trampoline targets. |

Each guest reads the patched word through its uncached alias before returning.
The ROM separately checks executed markers, that backing-memory witness and all
instruction words and guards. A dirty D-cache line is published only after its
witness is captured. The direct branch target can be prefetched before a
delay-slot store; the intermediate-target control distinguishes that effect
from a later fetch of the patched word.

### Posted store instruction latch

**#2498 CSL1** extends the three self-modifying-code tests with
fixed instruction placement and separate CPU-clock measurements.
The original #2340–2342 arms retain their own ROM verdicts.

The first group runs an uncached `SW` followed by Index Invalidate I
with zero or one NOP between them. The operand addresses the active
line through KSEG0, the same physical word through KSEG1, or a
separate warmed index. The no-CACHE control substitutes a NOP.
The replacement word is one, two or three instructions after CACHE,
with a second placement that reaches the last word of the 32-byte
line. Every arm pairs the code store with an otherwise identical
store to a nearby scratch word. There is no SYNC in the measured
path. The ROM checks the instruction executed, the uncached backing
witness taken after return, and the warmed and invalidated cache
indices.

The store-gap sweep keeps CACHE and the two patch addresses fixed
while moving SW earlier through already warmed instructions. The
gaps are 0, 1, 4, 8, 16 and 32 NOPs. A third arm replaces SW with
a NOP, giving a no-store baseline at the same entry, CACHE and
return addresses. Each gap retains both aliases, the disjoint-index
and no-CACHE controls, and the patch and sham stores.

The fetch-pair sweep places CACHE at line offsets 8, 12, 16 and 20.
It patches either of the two following words with zero or eight NOPs
between SW and CACHE. Neighboring placements include the same patch
PC with opposite CACHE parity. Both aliases, the disjoint index, the
no-CACHE control, and the two SW destinations use the same opening
and closing stamps. A second comparison at offsets 12 and 16 puts
the same warm cached LW immediately before an OR. The OR either
consumes the load result or reads zero, so the control holds the load
and both instruction PCs fixed. The expected hot load-use stall is
one CPU clock. [VR4300 User's Manual §§4.6.5 and 4.6.8](https://hack64.net/docs/VR43XX.pdf#page=110)

These visits use a rising RI BANK transition and a final uncached
read from a fixed address on the instruction page before opening.
The packet retains the actual edge bracket. Timing contrasts use
the same recovered CPU phase and overlapping RI-age brackets.
The manual describes the external block-read width and refill
sequence. The executed word only resolves whether a buffered
instruction survived invalidation, and cannot reveal a latch with
no execution-visible effect.
[VR4300 User's Manual §§11.3.3 and 12.2.1](https://hack64.net/docs/VR43XX.pdf#page=282)

The JR group places the uncached store one instruction before
JR, two instructions before JR with an intervening NOP, or in the
delay slot. For each timing, JR lands directly on the changed word,
one through four words earlier, or at the preceding line's start.
The changed word starts a line in these cases. A second one-word lead
starts in the changed word's own line. The fixture explicitly
invalidates the cold target indices before the timing anchor and
also tries each entry with both target lines warm. The JR location
and the guard checked at return are fixed. The cold delay-slot arms
distinguish entry points that execute the old instruction from those
where a later fetch sees the new backing word.

The instruction image and sampler have disjoint I-cache indices.
The sampler warms code and records preparation tags before observing
an RI BANK edge with VI stopped. It launches in the quiet part of
the line and holds the schedule and Count stamps in CPU registers
through the measured path. The Count triplets recover CPU clocks
and witness the selected phase. The ROM checks execution and backing
first, and tests absolute timing and paired differences from valid
observations. See the [VR4300 write-buffer description](https://hack64.net/docs/VR43XX.pdf#page=120),
[I-cache indexing and refill](https://hack64.net/docs/VR43XX.pdf#page=278),
and [Count](https://hack64.net/docs/VR43XX.pdf#page=164).

`RUN 2498` uses two opening phases for the JR and original short
indexed cases, the two endpoints of the store-gap sweep, and the
eight-NOP fetch-pair patch witnesses.
`RUN 2498 00000001` preserves the original six-phase matrix.
`RUN 2498 00000002` runs all JR entries and all sweep gaps at
all six phases. Parameters 3 and 4 run all six fetch-pair opening
phases in reciprocal order. Use `RAW 2498` or a cold mailbox to retain
instruction, backing, tag and phase observations.

```sh
python3 tools/scope_mailbox.py select accu64.z64 code-store-scope.z64 2498 00000002
python3 tools/check_code_store_latch.py raw.bin --json latch-visits.json
```

[Original-console and emulator results](qualification/cpu.md#csl1-posted-code-stores-and-instruction-visibility)

## CP0 non-TLB state

| IDs | Checks |
| --- | --- |
| 2360 | PRId, Config, LLAddr, PErr, CacheErr, TagLo, TagHi and Status write masks, including upper-word and Status bit-19 controls. Preserve live Config clock, endian and cache fields. |
| 2361 | EPC/ErrorEPC full-width storage versus LLAddr word-width storage, with MFC0 sign extension and DMFC0 readback. |
| 2362 | Unused registers 7, 21–25 and 31 expose the previous CP0 write bus. Cross MTC0/DMTC0, complementary payloads, integer controls, read widths and zero to three NOPs. |
| 2363 | Count write/read hazards at zero, ordinary, sign-boundary and rollover seeds. A copied, self-prefilled image keeps each write and four immediate reads in one cache line and restores the caller's counter epoch. |

Borrowed Config, LLAddr, PErr and cache-tag state has cleanup readback checks.
The common recovery fixture restores the caller's exception state. The Count
image and its sample storage occupy named, disjoint scratch views.

## RSP scalar completion

IDs 2380–2389 cover ADD/ADDU/SUB/SUBU, logic, signed/unsigned comparison,
immediates, fixed/variable shifts, scalar loads/stores, conditional branches
and direct/indirect links. Matrices include register-zero writes, destination
aliases, signed boundaries and masked shift counts. Every load/store arm checks
all 4 KiB of DMEM, including unaligned and wrapping footprints. JR/JALR checks
link/source aliases and the effective instruction-address mask.

## COP1 register-mode completion

IDs 2400–2404 cross FR=0/FR=1 with odd register selection for all four memory
operations, conversions, single-word arithmetic upper bits, all comparison
predicates and mixed-mode move sequences. Whole physical FPR readback after
returning to FR=1 catches writes to neighboring or hidden registers. Guarded
memory and FCSR preservation are scored alongside the operation's result.

## Additional vector opcodes and long sweeps

The vector table now also registers functions 18, 22–28, 30–31, 46–47 and
56–63 at IDs 1918, 1922–1928, 1930–1931, 1946–1947 and 1956–1963. The
zero-result forms update the low accumulator from the operand sum; VNULL
(function 63) preserves the full state. The existing element, register-alias,
accumulator and flag matrices apply to each.

IDs 1970–1982 are on-demand multiply/MAC stress rows: VMULF, VMULU, VMULQ,
VMUDL/M/N/H, VMACF/U and VMADL/M/N/H. Each checks all 65,536 first-operand
values against eight boundary second operands (524,288 pairs), with changing
accumulator seeds, flags, element selectors and destination aliases.
IDs 2148–2149 test 262,144 deterministic full-width reciprocal/square-root
inputs apiece, including power-of-two neighbors and both signs. These are
seeded 32-bit sweeps, not exhaustive 2³²-input enumeration.

The fifteen long rows are excluded from Default/ALL/FAST. Select their stable
IDs using the controller menus or `RUN <id>`. Every comparison contributes to
the ROM result; there is no retry or majority acceptance.

## Diagnostics and reproduction

Every row reports `MATCH` or `DIFFERENT`. A `SEMANTIC` text record retains the
comparison count, failure count, first failing arm and field, full observed
and expected values, exception witnesses and elapsed CP0 Count. First-failure
field numbering is local to the relevant source file; memory fields identify
the checked byte or word offsets.
Arm `4294967295` identifies a cleanup check. Cleanup fields use `0xff00`
for CP0/peripheral restoration, `0xfe00`/`0xfd00` for TLB state, and `0xf000`/`0xf600`
for RSP register, accumulator and flag readbacks.

After `RUN <id>`, `RAW <id>` exports an 80-byte big-endian `SEM1` packet with
the same diagnostic state and elapsed CP0 Count. Elapsed Count is diagnostic
only and has no timing verdict. The latest raw capture expires when another
test captures a packet; per-row text diagnostics remain available.

```sh
python3 -B tools/check_semantics.py semantic.bin --check
python3 -B tools/scope_mailbox.py select accu64.z64 semantic-scope.z64 2146
python3 -B tools/check_semantics.py mailbox.bin --check
python3 -B tools/generate_cpu_shift_vectors.py --check
python3 -B tools/generate_rsp_divider_tables.py --check
python3 -B tools/generate_cop1_corpus.py --check
```

The decoder accepts a raw packet or a cold-scope mailbox, validates its
structure and checksum envelope. For a mailbox, it also checks that the ROM
verdict agrees with the comparison count. The ROM performs all functional comparisons itself.

[Original-console qualification](qualification/instruction-semantics.md) records
the integrated cold/warm runs, matched controls and retained evidence.
[Extended CPU qualification](qualification/cpu-coverage-depth.md) records the
2200–2289 additions, independent COP2 controls and shuffled full-suite run.

[Completion qualification](qualification/nemu-completion.md) records the
remaining decoder, flow, CP0, scalar RSP, COP1-mode and vector/stress additions,
including the unchanged-bound graphics preparation repair.
