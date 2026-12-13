# Instruction and short-DMA semantics

These 115 exact-result matrices extend the timing and workload checks with
instruction corner cases. They run in the main ROM and score every comparison
in their result rows. None uses an emulator result as its reference or applies
a cycle-count bound.

The starting reference is
[nemu64-test revision 9a8b9f7](https://github.com/thelemmy/nemu64-test/tree/9a8b9f7d94ee2f6f57d7feed70c98c22cdc30e6c).
The CPU/RSP guests and Accu64 integration are authored for this ROM. The scalar
RSP models and divider tables adapt reference algorithms from nemu64-test and
[ares revision 1875ec6](https://github.com/ares-emulator/ares/tree/1875ec6ec4942e162b1ac84ed482dc8d960ed69f). See the
[nemu64-test](../LICENSES/nemu64-test.txt) and [ares](../LICENSES/ares.txt)
notices for the reference algorithms. These are build-independent inputs;
neither repository is required to build Accu64.

## CPU integer results and exceptions

| IDs | Checks |
| --- | --- |
| 1600–1603 | DIV, DIVU, DDIV and DDIVU with zero divisors, including zero, positive and negative dividends. Both HI and LO are checked at full width. |
| 1604 | Signed minimum divided by −1, for word and doubleword division. |
| 1605–1606 | Word and doubleword shifts, count masking, sign extension and destination/source aliases. Expected results are generated on the host from fixed integer inputs. |
| 1607 | ALU results with separate registers, destinations aliasing either input, and writes to register zero. |
| 1608 | Taken and untaken ordinary/likely branches, with independent delay-slot and fallthrough markers. |
| 1609 | JALR link visibility in the delay slot, including a link register aliasing the jump source and register-zero links. |
| 1610 | ADD, DADD, ADDI, DADDI, SUB and DSUB overflow, directly and in delay slots, including register-zero destinations. |
| 1611 | All six register and six immediate trap predicates, with signed/unsigned and equality controls, directly and in delay slots. |
| 1612 | Misaligned integer and COP1 loads/stores. Check ExcCode, EPC, BD, BadVAddr, unchanged destination registers, backing data and adjacent guards. |
| 1613 | Immediate HI/LO reads following multiply/divide operations. |

Word SRA on a non-sign-extended source is a silicon behavior rather than a
portable MIPS programming technique: high source bits can reach the low word
before the result is sign extended. The fixed fixtures keep this distinct
from SRL and from doubleword arithmetic right shifts.

## Linked loads and conditional stores

| IDs | Checks |
| --- | --- |
| 1640 | LL sign extension, SC status, LLAddr and guarded word writes. |
| 1641 | SC/SCD to a different physical cache line from LL/LLD, with LLAddr still identifying the linked-load line. |
| 1642 | Full-width LLD/SCD data, conditional-store status and untouched neighboring doublewords. |
| 1643 | ERET clearing the reservation for both widths while retaining LLAddr. Failed stores must leave all backing words unchanged. |

Each arm establishes a fresh reservation and uses a replacement different
from both its source and destination sentinels. No assumptions are made about
the reservation left by the preceding test.

## Cache tag operations

| IDs | Checks |
| --- | --- |
| 1660 | A real store dirties a cache line for writeback; setting the visible dirty TagLo state alone does not produce that writeback. |
| 1661–1663 | Hidden dirty state through Hit Invalidate, Hit Writeback Invalidate and Index Writeback Invalidate. Cross initially clean/dirty and valid/invalid lines, revalidate by tag, then check conflict writeback. |
| 1664 | Changing a resident line's physical tag moves its cached data to the peer address. Read the moved data before writeback and check both backing locations. |

The critical CACHE/load/store sequences run without intervening C calls.
Manufactured tags, including invalid ones, only name private scratch pages.
Cleanup writes back the index's current occupant before invalidating it, so
C stack spills that reused the index remain intact. It then restores TagLo
and TagHi.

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

Exception arms verify the faulting instruction and preserved destination,
in addition to the FCSR flags, causes and enables. NaN expectations use raw
VR4300 encodings rather than the host language's NaN classification. Integer
conversion results are sign extended at both widths. In FR=0 double
arithmetic, an odd FS selects the even source, while an odd FT and FD
retain their separate register selections.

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

## Short PI DMA

IDs 2000–2003 reuse the ROM's deterministic filesystem payload. They check
small transfer lengths around the 128-byte boundary, misaligned destinations,
ordinary page splits, and very short first pages. Each arm checks every byte
of a private 4 KiB destination and its guards, both final cursors, PI status,
raw MI.PI and acknowledgement. The original cartridge cursors are restored.
No save region or external game asset is used.

## Diagnostics and reproduction

Every row reports `MATCH` or `DIFFERENT`. A `SEMANTIC` text record retains the
comparison count, failure count, first failing arm and field, full observed
and expected values, exception witnesses and elapsed CP0 Count. First-failure
field numbering is local to the relevant source file; memory fields identify DMEM word offsets.
Arm `4294967295` identifies a cleanup check. Cleanup fields use `0xff00`
for CP0/peripheral restoration, `0xfe00` for TLB entries, and `0xf000`/`0xf600`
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
```

The decoder accepts a raw packet or a cold-scope mailbox, validates its
structure and checksum envelope. For a mailbox, it also checks that the ROM
verdict agrees with the comparison count. The ROM performs all functional comparisons itself.

[Original-console qualification](qualification/instruction-semantics.md) records
the integrated cold/warm runs, matched controls and retained evidence.
