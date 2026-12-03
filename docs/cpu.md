# CPU checks

IDs 1–2 exercise exception recovery, 10–13 check instruction-cache visibility after SP DMA, and 20–31 measure a CP0 producer-to-consumer delay. IDs 700–780 check COP1 data-cache and arithmetic timing. IDs 781–795 check integer LW refill history and the adjacent load-use delay. Use the stable IDs when comparing the screen, USB text, or binary report. [Result formats](results.md) · [CPU tests](../src/cpu.c)

## Breakpoint recovery

ID 1 deliberately executes `break 0`. It reports **EXPECTED** with the breakpoint exception, Cause.ExcCode 9. The SDK unwinds the exception frame and returns into the suite's recovery trampoline. ID 2 then checks that the cleanup callback wrote `AC640001`. Later tests should continue normally. [Exception handler](../src/fault.c) · [Recovery trampoline](../src/fault_entry.S)

When debugging a failure, run ID 1 followed by ID 2. If ID 1 reports a mismatch or never returns, trace exception dispatch, the saved EPC and Status, and the ERET target. If it reports a breakpoint but ID 2 fails, trace the restore path and cleanup callback. Record Cause and EPC together. The report includes BadVAddr, whose meaning depends on the exception class. [Result formats](results.md#binary-pages-and-screen-grid)

## Instruction cache after SP DMA

Each arm writes a two-instruction function into a private aligned cache line, writes back the data cache, and calls the function through KSEG0 to warm the instruction cache. The function returns 42. An eight-byte SP-to-RDRAM DMA updates the return delay slot so the same function returns 43 when fetched from memory. The test verifies the new instruction through the uncached alias before executing one `CACHE` operation and calling the cached function again. [Fixture setup and controls](../src/cpu.c)

| ID | Operation after DMA | Expected return |
| --- | --- | --- |
| 10 | Hit Invalidate I with a different index and tag | 42 |
| 11 | Hit Invalidate I with the same index and a different tag | 42 |
| 12 | Index Invalidate I with the same index and a different tag | 43 |
| 13 | Hit Invalidate I with the matching index and tag | 43 |

ID 11 isolates the tag comparison by holding the index constant. If 10 passes and 11 fetches 43, check whether Hit Invalidate invalidates a line solely by index. If 12 still returns 42 and 13 returns 43, check whether Index Invalidate is requiring a tag match. If both stale arms return 43, check the warmed cache line and whether the DMA path invalidates it before the `CACHE` instruction. If both fresh arms remain stale, compare the next interpreter fetch or recompiled block with the verified backing word. [Cache cases](../src/cpu.c)

A setup mismatch can report the initial return value or the backing instruction. The backing check expects `2402002B`. Skip reason 1 means the SP was active or DMA failed to become idle before the test. Reason 2 means the test's own DMA exceeded the polling bound. Check SP DMA completion before diagnosing a cache mismatch. [Setup guards](../src/cpu.c)

The earlier physical fixture `pif-icache-chip-n64-01` independently observed all four terminal returns, including the same-index, wrong-tag Hit Invalidate. Its guest SHA-256 is `278bcc0878511448d51170151c20d1f62120bf9413b58ffd2027210b07b6b560`, and its raw result packet SHA-256 is `d225bda1694f2954764913d92267151f5eca993e7187d99239a371b898063bda`. Accu64 recreates the test at its own private address. [Coverage and provenance](coverage.md)

## CP0 read-use timing

The timed assembly holds the instruction count constant. Each of 64 repetitions contains a producer, a consuming OR, and a NOP. The adjacent arm consumes the register on the next instruction. The spaced arm moves the NOP between producer and consumer. An ordinary integer producer controls for instruction rate. Each minimum or maximum is taken over 32 samples of the warmed body with CPU interrupts masked. The values are elapsed CP0 Count ticks between in-guest reads. [Timed assembly](../src/cpu_programs.S) · [Sampling wrapper](../src/cpu.c)

| Minimum and maximum IDs | Producer and use | Observed N64 range |
| --- | --- | --- |
| 20–21 | Integer, adjacent | 97–98 Count |
| 22–23 | Integer, spaced | 97–98 Count |
| 24–25 | `MFC0 PRId`, adjacent | 129–130 Count |
| 26–27 | `MFC0 PRId`, spaced | 97–98 Count |
| 28–29 | `MFC0 Count`, adjacent | 129–130 Count |
| 30–31 | `MFC0 Count`, spaced | 97–98 Count |

If an adjacent CP0 arm is fast while its spaced arm and the integer controls agree, trace readiness of the GPR destination at the dependent OR. If only one CP0 source differs, compare its read path with the other source. If the integer arms also move, compare Count cadence, instruction issue, and cache state before changing the CP0 timing model. An outlying maximum is a reason to inspect the run and its execution settings before changing a band. [Timed assembly](../src/cpu_programs.S)

The bands come from 32 samples per arm of `count-read-cost-n64-01`. The endpoints of the adjacent CP0 bands are 32 Count above the matching spaced bands over 64 dependent uses. The fixture constrains these warm instruction sequences. Its guest SHA-256 is `7009b4a5d0ff30b42b433b07bc753cbc4698fe8e466027f5e8fc073ec9112c45`, and its raw packet SHA-256 is `c641a9e7b18e46ba90299deab8f9f659845e66dac4316df1181d42205ee29a3a`. Include the ROM hash, execution engine and mode, and the full set of related rows when reporting a discrepancy. [Coverage and provenance](coverage.md)

## COP1 data-cache timing

The timed loops run `LW/LWC1`, `LD/LDC1`, `SW/SWC1`, and `SD/SDC1` over
128 distinct 16-byte cache lines. Each memory instruction is followed by an
independent integer `ADDIU`. The loop and final `SYNC` are identical across
opcodes. Before the timed window, the assembly invalidates the tested
indices, fills the target lines for the hot case, or fills the conflicting
tag 8 KiB away. The dirty case also modifies that tag. The guest masks CPU
interrupts and pauses VI scanout for sampling.
[Setup and controls](../src/cop1.c) · [Timed loops](../src/cop1_programs.S)

Each arm reports the median of four Count intervals. Contrast rows
remeasure both arms and alternate their order. The `x2` suffix means the
measurement, bounds and signed deviations are reported in half-Count
units. Every sample checks the final load or store operand and checks the
target words in backing RAM after cleanup. The dirty-victim check reads the
donor words through the uncached alias before that cleanup.

| IDs | Timing measurement |
| --- | --- |
| 700–731 | Absolute cost per opcode, in invalid, hot, clean-conflict and dirty-conflict order |
| 732–747 | COP1 minus integer for each matched opcode pair, in the same state order |
| 748–763 | Invalid minus hot and dirty minus clean, for each opcode |

The absolute bounds use the lowest and highest individual samples across
both standalone boots for each cache state and load or store family.
Pooling the matching opcodes includes the refresh variation encountered
by their controls. The contrast bounds use the difference of the two
arms' endpoint ranges, so both phases can vary independently.
The integrated ROM with the long SP DMA tests moved the scratch window.
Its USB `RUN 730` reruns and two cold boots put the absolute
clean-conflict SDC1 median at 2,750–2,755.5 Count. ID 730 extends its
upper bound to 2,756 Count. The paired contrasts stayed in range.

The standalone physical boots measured 258–259 Count in every hot arm,
with COP1-minus-integer medians within ±0.5 Count. The non-hot paired
medians fell within ±17 Count. On the standalone guest, the selected Mupen
v21 timing omits the COP1 refill and dirty-victim costs, the selected ares
v14 adds around 64 Count to each hot COP1 arm, and both overstate isolated
clean refill costs. Use the absolute rows to see when a bias affects both
members of a pair. The schedule exercises an independent integer follower.

The fixtures were `reference-cache-cop1-n64-01/02`, ROM SHA-256
`6a36d5b5ba1497e8a72e88e314e59f45b4104c7e5bf01f93fcd5aa0df340317d`.
Their packet SHA-256 values are
`a5ece8ee470bd0a5f473fa1f721144543be1672b10aa003b8605aa8bba9df7bf` and
`1de77083f54bf974b85a7a5e17a30b9adabf3f7a416ddc938cbdf00411968345`.
[Timing bounds](../src/cop1_cases.inc) · [Integrated qualification](qualification.md)

## COP1 single-precision issue timing

Each warm Count window has 128 iterations of 16 operation slots. The
matched NOP arm uses the same loop and register readback. In the independent
arms two source registers stay fixed and the operations rotate through
eight destinations. Each dependent arm feeds the output back into the
next instance of the same opcode. The guest reloads its inputs and sets
round-to-nearest before each sample. It checks all eight destinations
and permits only the FCSR inexact flag and cause. Rows 764–772 report the
absolute NOP, chain and independent costs. The NOP median was 1,222 Count.
These measurements also use half-Count units in the report.

| Opcode | Independent-NOP ID | Count above NOP | Chain-independent ID | Additional Count |
| --- | --- | ---: | --- | ---: |
| ADD.S | 773 | 2,048 | 774 | 960 |
| MUL.S | 775 | 4,096 | 776 | 960 |
| DIV.S | 777 | 28,672 | 778 | 960 |
| SQRT.S | 779 | 28,672 | 780 | 960 |

The 960 Count difference is one CPU cycle per adjacent dependent pair
within the unrolled body. The inputs stay finite and normal. ADD.S uses
exact binary fractions and MUL.S and DIV.S alternate 1.03125 with its
rounded reciprocal. The dependent SQRT.S arm starts at 2.25 and converges
to 1.0. The independent arm repeatedly takes the square root of 2.25.
The bounds apply to these operands and the tested same-opcode schedule.
On the standalone guest, selected Mupen v21 reports zero for all eight
contrasts and selected ares v14 misses the additional chain cost.

Both `reference-fpu-issue-n64-01/02` captures produced identical packets.
The standalone ROM SHA-256 was
`9684c79d5f5aa29cac45859ab7f1a4c549cbd558dc93256f3bb136baac6ef363` and the
packet SHA-256 was
`018649009f5e3418c4ca4e38ce881ba2d1fae2917dde1aa3c6acffe337078bfc`.
[Operands and result checks](../src/cop1.c) · [Timed loops](../src/cop1_programs.S)

## LW refill history and load-use timing

The four schedules measure one isolated LW, an ordered 128-line walk,
the same 128 addresses interleaved across two source pages, and the
ordered walk with an adjacent dependent ADDU. The interleaved walk
rotates the seven-bit line index to visit 0, 64, 1, 65, and so on. The
guest changes only the follower's source-register field when selecting
dependency. The measured LW and ADDU execute at the same addresses in
every arm. The Count window matches the standalone assembly. A later
checksum uses each loaded word after the first-use slot.
[Timed assembly](../src/refill_program.S)

The probe uses private RAM with the standalone fixture's offsets within
the D-cache and RDRAM pages. Assembly prepares the invalid or hot data
lines and reads a common uncached prime word immediately before timing.
The guest warms the exact patched instruction window on every visit.
Each result uses twelve intervals for each arm, alternating forward and
reverse visitation order. The checks cover the order-dependent checksum,
follower accumulator, final loaded word and uncached prime. Sampling
pauses VI scanout and masks CPU interrupts. Skip reason 1 indicates the SP
or RDP was already active. [Sampling and controls](../src/refill.c)

| IDs | Measurement |
| --- | --- |
| 781–788 | Absolute cold and hot medians for isolated, ordered, interleaved and dependent schedules |
| 789–792 | Cold minus hot for those four schedules |
| 793 | Interleaved cold excess minus ordered cold excess |
| 794 | Dependent minus independent follower on hot lines |
| 795 | Dependent cold excess minus independent cold excess |

The rows report half-Count units to preserve signed differences between
medians. The isolated cold excess field (789) is also the corresponding
number of CPU clocks. Dividing row 790 by 128 gives CPU clocks per line.
Each contrast remeasures its arms within one twelve-repeat cohort. The
separately measured absolute rows can vary with refresh phase.
[Physical calibration and holdout](qualification.md)

| Standalone fixture metric | N64 | Selected Mupen v21 |
| --- | ---: | ---: |
| Isolated cold excess, CPU clocks | 42 | 46 |
| Ordered cold excess, CPU clocks per line | 34.54 | 46.98 |
| Interleave effect on cold excess, Count | +377.5 | +1.5 |
| Dependent follower on hot lines, Count | +63.5 | +63.0 |
| Dependent follower effect on cold excess, Count | −62.5 | +1.0 |

The standalone ROM SHA-256 was
`3479a30a4d56846e102b96c47ffa68c3e73129515ec2faed7e80ac37f2a8e9a9`.
Its `reference-cache-refill-n64-01` packet SHA-256 was
`d24ec9be6a50c3036db80dcf2c8ebff1b0ef0a61ff086497d936fc8f4a668bfa`.
The selected Mupen `reference-cache-refill-mupen-02` packet SHA-256 was
`488bb799d06bee65f7b73e738a56eeb87979e18bb0dc612fe4a732e419384a2a`.

## D-cache index writeback and invalidate timing

IDs 32–35 cover 0, 16, 128 and 512 dirty lines. The guest primes
one private 8 KiB region with a distinct word pattern, so all 512
16-byte indices hold its data. It then changes the first word in
the selected prefix through KSEG0. Before measuring, it checks
the first cached word of every line and verifies that the uncached
backing still contains the original word.

The same stackless, four-instruction assembly loop executes 512
`CACHE 0x01` operations in all arms. Both instruction lines are
warmed before the Count reads. The surrounding preparation,
peripheral reads, and final checks are outside the Count window.
Afterward the test checks all backing words. It writes a new word
to each physical line and verifies that the first KSEG0 load of
every index sees that word, which checks invalidation independently
of writeback.

SP is halted, VI and AI output are disabled, AI_LEN is zero, and
PI and SI must be idle. The DPC check combines the command, DMA and
queued-range bits with stationary START, END, and CURRENT values.
CLOCK and busy counters are retained in the report. A latched
PIPE_BUSY bit by itself is allowed. The independent N64 holdout
held DPC_STATUS at `0xa8` with stationary addresses while both
CLOCK and PIPEBUSY advanced.
[Standalone holdout timings](qualification.md#standalone-activity-holdout)

Each row checks four elapsed samples against its reference. USB
retains all four counts, data mismatch totals, both peripheral
snapshots, and a signed twice-median offset so half ticks survive.
The failure word uses bits 0–3 for the four data checks, bit 4 for
peripheral state and bit 5 for DPC cursor movement.
[Raw report format](results.md#text)

The original standalone ROM SHA-256 was
`39da47ad9ff33f4f31c119b45d3fc63e20d79c40fcbec73c51f3bb9a738b152f`.
The first N64 packet SHA-256 was
`1e95f51b9d93f1bff2b0bafcab7d605b443a38f77307a0f89ef27f70915dd862`
and the activity holdout packet SHA-256 was
`6289add3490432b1433a0dc05f5db181bca5200d7ec5a11feecdf4c0e8149238`.
[Console qualification](qualification.md)
