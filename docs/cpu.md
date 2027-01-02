# CPU checks

[CPU qualification](qualification/cpu.md)

[Additional integer, exception, LL/SC, cache, TLB and COP1 matrices](instruction-semantics.md)

ID 1 exercises exception recovery. IDs 3–9 and 14 check WatchLo, and IDs 10–13 check instruction-cache
visibility after SP DMA. IDs 20–31 measure a CP0 producer-to-consumer
delay, and IDs 36–38 check ERET. ID 699 pairs FR=0 and FR=1 packing schedules. IDs 700–780 check COP1 data-cache and arithmetic timing. IDs 781–795 check integer LW refill history and the adjacent load-use delay. IDs 796–797 time mixed COP1 matrix packing and its individual dependencies. IDs 798–799 measure clean refills across 2 KiB RDRAM pages. Use the stable IDs when comparing the screen, USB text, or binary report. [Result formats](results.md) · [CPU tests](../src/cpu/cpu.c)

## Wide integer and control-flow checks

IDs 40–56 execute fixed VR4300 instruction sequences. The assembly stores
wide results in big-endian order. The checker compares each 32-bit word
and reports the first mismatch, so it can still diagnose a guest with
broken 64-bit comparison.

| IDs | Checks |
| --- | --- |
| 40–44 | Doubleword load/store control, carry and borrow across bit 32, immediate sign extension, and left, logical right and arithmetic right shifts by 32 |
| 45 | Signed and unsigned order with bit 63 set, plus positive values whose low-word order reverses their full-width order |
| 46–49 | Both halves of signed and unsigned multiplies, including the divide-by-ten reciprocal, and the signed and unsigned quotient and remainder from division by ten |
| 50–51 | Matched NUL-terminated byte walks. The pointer increment and final subtract use word or doubleword instructions, including in the return delay slot |
| 52–54 | Direct and indirect tail jumps and a forward branch past an early return. The returned values witness the jump and return delay slots |
| 55–56 | A linked call followed by a stack-restoring tail jump, and a cold block after the only return that branches back to it |

The byte-walk pair reproduces the instruction shape Newlib selects for
MIPS `strlen`. These tests use ordinary 32-bit guest addresses with
both instruction widths. The tail-jump cases share a leaf that returns
to the original caller. IDs 55 and 56 place a reserved instruction after
the reachable code to catch fallthrough.
[Test cases](../src/cpu/cpu_integer.c) · [Instruction sequences](../src/cpu/cpu_integer_program.S)

## Breakpoint recovery

ID 1 deliberately executes `break 0`. The SDK unwinds the exception frame and returns into the suite's recovery trampoline. The test reports **EXPECTED** with Cause.ExcCode 9 after verifying that its cleanup callback wrote `AC640001`. [Exception handler](../src/fault.c) · [Recovery trampoline](../src/fault_entry.S)

To debug, run ID 1 on its own. **DIFFERENT** with expected value `1` means BREAK returned normally. **DIFFERENT** with expected value `AC640001` means the cleanup sentinel was missing. **FAULT** reports an unexpected exception with Cause, EPC, and BadVAddr. If the test hangs, trace exception dispatch, the saved EPC and Status, and the ERET target. [Result formats](results.md#binary-pages-and-screen-grid)

## Reserved KSU on a cached data load

ID 1529 executes the same warmed instruction image at cacheable mapped
address `04200000` with Status.KSU set to 0 or 3. Both arms mask interrupts
and clear EXL and ERL before the load. After eight NOPs for the Status
write, the instruction at `04200034` loads the aligned private KSEG0 word
at `801A5004`.

The kernel arm returns the sign-extended word and sets a continuation
marker. The reserved arm records the first exception frame before ERET
recovers to a cached kernel trampoline. The check requires ExcCode 4
(AdEL), BD clear, EPC at the LW, and BadVAddr identifying the KSEG0 word.
The destination retains its sentinel and the normal continuation
marker stays clear. Both arms must return with restored Status. The raw
packet also retains caller EPC, TLB register and entry readbacks, full
64-bit BadVAddr, and the two untouched backing guards.

```sh
# Send RUN 1529 followed by RAW 1529
python3 -B tools/check_ksu_load.py 1529.bin --check

# Select the same test for automatic cold startup and RDRAM mailbox export
python3 -B tools/scope_mailbox.py select accu64.z64 scope.z64 1529
```

[Probe source](../src/cpu/ksu_load.c) · [Mapped instruction image](../src/cpu/ksu_load_program.S)

## MI interrupt recognition in a cached branch loop

ID 1441 warms a single I-cache
line containing a self-branch and NOP delay slot. It enters
that loop with sixteen real VI interrupt compare lines
(102 through 132) crossed with eight lengths of a cached
NOP lead-in. Every trial arms from halfline 96. VI is the
only unmasked MI source. The CPU Compare watchdog bounds
a missed VI and has a distinct Cause pending bit.

The first vector entry records Count, Cause, EPC, Status,
and a Count-bracketed raw MI read. With EXL still set and MI.VI
still pending, the handler issues an original reserved
instruction outside a delay slot and records the second
entry the same way. The decoder checks the change from
ExcCode 0 to 10, the original branch EPC, and retention of
the original BD at either recognition phase. It also checks
raw VI before both entries, ACK, and restoration of the
general vector, MI mask and CPU Status. The Count witness is
a vector-entry observation and includes the vector fetch.

The row includes direct and delay-slot SYSCALL
followed by nested BREAK as synchronous controls. The
ROM scores the expected exception codes, EPC and BD retention, EXL state,
and return/ACK state after all measurements. A bad frame fails the row;
passing synchronous catches contribute once to Expected in the summary.
The separate hardware `r8_nested_general_frames.py` controls
and the `r21-wrong-refill-chip-n64-01` outer TLBL followed
by RI retain their original roles. The asynchronous sweep
uses its own code, addresses and schedule.

```sh
# USB commands on accu64.z64: RUN 1441, then RAW 1441
python3 tools/check_mi_branch_exl.py report.bin --check-phases --summary
```

`--check` verifies the recorded source, frames and cleanup.
`--check-phases` also requires observation of both branch
cuts over the sweep. The summary gives counts for both cuts
by compare line. Omit `--summary` for each Count, MI, EPC and
BD record. The per-arm phase and latency are observations.

## VI handler cache displacement

Select **vi.handler-cache-displacement** on demand or send `RUN 1552`
then `RAW 1552`. VHC1 installs a fixed general-vector jump and
waits for the real VI compare at halfline 514. The anchor is the
508→510 beam transition. The fixture has an empty scanout window
with SP and DP parked and refresh enabled. VI is the only
unmasked interrupt. The cached Count loop exits on a deadline if
the VI interrupt fails to arrive.

The handler uses a 12-line I-cache image and a 28-line D-cache
footprint. It saves and restores 16 integer registers in individual
stack lines and branches to a second block that reads 12 independent
data lines. Four reciprocal orders cross warm, I-only, clean D-only,
both clean, and I plus dirty D victims. The peer fills use physical
tags at the tested indices for displacement or disjoint indices for
the sham. The dirty arm redirects a matched store from the disjoint
sink to each conflicting D tag. The handler, wait loop, stack, data,
and timing stores have fixed addresses and disjoint live indices
within each cache.

The packet keeps the actual pre/post cache tags, register and stack
checks, guarded data and two uncached victim words read before
arming and after the first return. It records when the handler
entered, finished saving, reached the second block, finished its
data reads, executed the ERET path and resumed. The original EPC
and Cause are saved before the handler directs ERET to the fixed
continuation. Raw MI and the VI ACK are retained. Each treatment
takes a second VI interrupt with its cache state intact before
returning to the C harness. The guest grades the functional and
placement witnesses. The decoder reports the signed service
segments and the combined clean cost minus the two isolated costs.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 vhc1.z64 1552
python3 -B tools/check_vi_handler_cache.py cold-a/mailbox.bin --check --rows
```
[Console qualification](qualification/cpu.md#mi-interrupt-recognition-and-nested-ri)

## Shared DP and VI interrupt dispatch

Select **cpu.dp-vi-dispatch-order** on demand or send `RUN 1553` then
`RAW 1553`. DVO1 anchors each visit at the 498→500 beam transition
and uses the real VI compare at halfline 514 with empty scanout.
A fixed mapped RGBA16 fill ends in FullSync. Reciprocal visits move
the END offer from an early DP through a held-pending case, three
near-compare cases and a late DP. An empty range provides the VI-only
control. The early fill with MI.DP masked keeps the raster work
while removing its CPU interrupt. VI gets software priority if
both sources are pending when the handler samples MI.

Both sources share the general vector, fixed cached prologue and
sixteen register save lines. The displaced arm fills conflicting
instruction and stack tags before the anchor. The warm arm runs
the same prelude at disjoint indices. The first instruction after
ERET samples Count with CPU interrupts masked. A second return
restores delivery and enters the fixed post-VI workload or resumes
the interrupted PC for DP. The packet retains entry, save, dispatch,
ACK and return stamps, observed MI order, and the post-work close.

Separate masked visits bracket the raw DP and VI edges from the last
clear sample through the first set sample. Each visit keeps its actual
END offer aperture. A live IRQ can move an offer beyond the masked
visit, so a missing common offer aperture remains visible in the decoder.
The guest checks source delivery, ACKs, cache tags, the full fill,
stack guards and the post-work checksum. Timing and boundary order
remain measured fields.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dvo1.z64 1553
python3 -B tools/check_dp_vi_dispatch_order.py cold-a/mailbox.bin --check --rows
```

[Console qualification](qualification/cpu.md#dvo1-shared-dp-and-vi-dispatch)

## MI.SP transition between nested branch-delay faults

ID 1532 starts the same resident RSP NOP ramp at different PCs before a
fixed BREAK. The CPU keeps interrupt delivery disabled and unmasks only
MI.SP during the sweep. Two controls start with raw MI.SP already set
and keep its MI mask clear or enabled. VI stops after crossing a field
with an empty vertical window. Neither processor uses DMA.

A private, warmed CPU image takes a seed AdEL, then executes two pairs of
taken branch-likely instructions with an inner branch in the outer delay
slot. Both pairs resolve to the same misaligned store, outside a delay
slot, and return through the general vector. The first pair leaves a
memory marker and the second changes a GPR marker. The packet retains the
seed frame, both exception frames and markers, actual HALT release and
sample Count brackets, retirement and ACK. The general vector, CP0 EPC
and Status, MI mask, SP state and VI configuration are restored.

The Cause visit samples both MFC0 instructions without a device read.
Two separate visits substitute one raw MI read at the corresponding
instruction address. Only the substituted read is used from each MI
visit when comparing the two raw taps. The second aperture after a first
MI read is kept in the packet for observing probe overhead. The decoder
reports overlaps relative to the actual release and retains unmatched
visits. Close timing near the crossover remains raw.

```sh
# Send RUN 1532 and RAW 1532.
python3 -B tools/check_nested_ip2.py --check nbi1.bin
python3 -B tools/scope_mailbox.py select accu64.z64 scope.z64 1532
```

`--check-transition` checks coverage of before, between and after in
the independent, overlapping console apertures. The guest verdict checks
the exception and device behavior and fixed-level controls.

## MI.SP transition around JR with SC in its delay slot

ID 1533 executes the same warmed JR and store-conditional on an
unmapped aligned address (`0420A0E0`) and on the misaligned
address `0420A0E2`. The guest probes the TLB with ASID `9C`
before using that page. A successful LL/SC pair writes a guarded
cached word back unchanged. The CPU then executes BREAK outside
a delay slot to seed BD clear.

The initial SC leaves LLBit set. How the handler resumes execution
determines both EXL and LLBit at the delay-slot SC. ERET clears both.
Jumping directly from the general vector preserves both. The address
fault occurs in either case, so the fault frame alone cannot tell us
whether the conditional store would have succeeded on a valid address.

Both mapped controls use ERET. Without a new LL the SC returns 0 and
leaves the word unchanged. With a fresh LL it returns 1 and writes
`00005A21`. [Test 1644](instruction-semantics.md#linked-loads-and-conditional-stores)
checks the effect of BREAK with and without ERET on a valid destination.

The CPU releases a resident RSP worker at different offsets in a
NOP ramp leading to BREAK. CPU interrupt delivery stays disabled.
The timed arm unmasks MI.SP and varies its assertion across JR/SC.
The two fixed controls begin with raw MI.SP set and vary its mask.
The test runs with VI stopped after a field with an empty vertical
window. The probe and the three vector lines use disjoint I-cache
indices.

The Cause visit samples the line before JR and again after vector
entry. Independent visits replace only the first or the second
sample with a raw MI read at the same instruction address. The
packet retains the issue and vector-entry Count stamps, both
sample brackets, and any issue shift from the pre-JR MI read.
Exception code, BD, EPC, BadVAddr, EntryHi including ASID, the
store-result register and the private memory guards are checked.

```sh
# Send RUN 1533 followed by RAW 1533.
python3 -B tools/check_jr_sc_ip2.py --check jsi1.bin
python3 -B tools/scope_mailbox.py select accu64.z64 scope.z64 1533
```

`--check-transition` requires all three line patterns in overlapping
console apertures for each reciprocal fault arm. The guest verdict
checks architectural state and fixed-level controls. Context and XContext
export their read-only fault fields separately from the restored PTE bases.

### Retained BD with a rising interrupt

The JSI2 companion **#1590** runs in NTSC Default using the #1533
overlay, fixed data addresses, and original JR/SC PCs. #1533 remains
the full BD-clear sweep. The paired scope alternates a standalone BREAK
with a taken branch containing BREAK in its delay slot. Both seed the
same EPC, `0x801aa048`. For each seed it repeats aligned TLBS,
misaligned AdES and both incoming EXL states. The mapped controls
again use ERET with and without a subsequent LL.

A short late CP0 snapshot uses existing instruction slots before the
JR. Its Count bracket retains Cause, Status and EPC separately from
the earlier Cause or raw MI tap. A Count read after the fault-frame
stores closes the vector bracket before ERET. The CPU interrupt mask
and IE stay clear. Held MI.SP arms cross its MI mask; other arms
vary the release-to-RSP-BREAK delay. Raw MI and Cause retain separate
visits. Each scored interrupt state has a common early, late and
JR-issue aperture across both seeds and both orders. The JR-issue
comparison uses the Cause and raw-post visits because the raw-pre
load can shift the issue.

The expected fault uses the seeded BD and EPC when EXL remains set.
With EXL clear, the JR delay-slot fault sets BD and records the JR
PC. ExcCode, BadVAddr, the preserved store word and both memory guards
are checked independently of IP2. The manual describes the BREAK
seed, the nested TLB entry, and the read-only pending bits.
[VR4300 manual §6.4.11](https://hack64.net/docs/VR43XX.pdf#page=192) ·
[Figure 6-15](https://hack64.net/docs/VR43XX.pdf#page=203) ·
[§6.3.6](https://hack64.net/docs/VR43XX.pdf#page=171)

```sh
# Send RUN 1590 followed by RAW 1590.
python3 -B tools/check_jr_sc_ip2.py --check-transition jsi2.bin
python3 -B tools/scope_mailbox.py select accu64.z64 scope.z64 1590
```

## Nested likely branch and LLD exception frame

**#1591 NLL1** executes a negative-source BGTZ, a BEQL in its delay slot,
and an LLD in the next word. A misaligned LLD at
`fffffffffffffb34` must take the general AdEL vector before either target
marker executes. With EXL clear, BD is set, EPC is the assembled BEQL
address, and the reported fault PC is EPC plus four. With EXL set, the
fault preserves the incoming BD and seed EPC. The packet retains the
assembled LLD PC and reports a derived fault PC only when the exception
writes a new EPC.

An aligned cached LLD and a NOP replacement reach the BEQL target.
The unequal BEQL annuls the load and reaches the fallthrough marker.
A separate preceding taken branch bypasses the sequence and reaches
its own marker. The destination register and two private doublewords
distinguish an actual aligned load from all other visits. Each arm
runs in forward and reverse order with BGTZ `rt=0` and `rt=31`,
both incoming EXL values, and both BD seeds. A standalone BREAK or a
BREAK in a taken branch's delay slot seeds BD at the same EPC. A
separate misaligned LW primes BadVAddr to `0000000000001235` before
each BREAK. Each LLD fault must update that value and each control must
preserve it. SP is parked throughout. The idle, latched-masked and latched-unmasked
MI.SP states exercise Cause.IP2 with CPU interrupt delivery disabled.

The VR4300 manual covers the individual BGTZ, BEQL and LLD rules,
general address errors and exception restart. The nested outcome and
reserved BGTZ operand field are original-console observations.
[VR4300 Chapter 16, BGTZ](https://hack64.net/docs/VR43XX.pdf#page=391) ·
[BEQL](https://hack64.net/docs/VR43XX.pdf#page=386) ·
[LLD](https://hack64.net/docs/VR43XX.pdf#page=454) ·
[§6.4.7](https://hack64.net/docs/VR43XX.pdf#page=186) ·
[Figure 6-15](https://hack64.net/docs/VR43XX.pdf#page=203)

```sh
# Send RUN 1591 followed by RAW 1591.
python3 -B tools/check_nested_likely_lld.py --check nll1.bin
python3 -B tools/scope_mailbox.py select accu64.z64 scope.z64 1591
```

## ERET return targets and cached reservations

The three arms write ordinary 32-bit EPC, ErrorEPC and Status
through MTC0 with interrupt delivery disabled. EPC and ErrorEPC
point to distinct cached kernel stubs that identify which target
executed. The fixture reads both return registers before and after
ERET and checks the actual Status word.

| ID | Status before | Target | Status after |
| --- | --- | --- | --- |
| 36 | `0000FF02` | EPC | `0000FF00` |
| 37 | `0000FF06` | ErrorEPC | `0000FF02` |
| 38 | `0000FF04` | ErrorEPC | `0000FF00` |

A store immediately after ERET would overwrite a sentinel if
that instruction executed. The cached LL/SC control first
succeeds and changes a private word from `158A` to `2D70`.
A second LL and SC on that same word bracket ERET. The SC
must return zero and leave `2D70` in both the cache and
backing memory. Two adjacent guards must survive. The fixture
and runner restore the caller's return registers and Status.

ID 36 runs in the ordinary batch. Select ID 37 or 38 in the
menu or use `RUN 37` or `RUN 38` over USB to exercise ERL.
Some emulator cores terminate when ERET sees ERL, so both
ERL arms are on demand. The fixture covers software-set
Status and ordinary MFC0/MTC0 with interrupts masked.
[Instruction sequence](../src/cpu/eret_program.S) · [USB result format](results.md#eret-return-targets) · [NEC VR4300 manual, p. 434](https://datasheets.chipdb.org/NEC/Vr-Series/Vr43xx/U10504EJ7V0UMJ1.pdf#page=434) · [Console qualification](qualification/cpu.md#vr4300-eret-with-software-set-exl-and-erl)

## BadVAddr startup and retention

ID 140 records the low 32 bits of CP0 BadVAddr in the
ELF entry prologue immediately after the first Count stamp,
before RDK startup. ID 170 records it again at the
start of `main`. Both are observations of the loaded guest.
Pair them with the boot path and with IDs 106, 108, 119 and
162 for inherited RA, metadata, VI_CONTROL and the SDK
reset flag. A menu rerun displays the original startup
samples. They leave the pre-IPL3 reset value open.

ID 15 first issues a misaligned LW at virtual address
`A0123457` to seed BadVAddr with AdEL. It then executes
BREAK and a write to a private uncached word while a
write-only WatchLo is armed. Each trap records Cause,
EPC and BadVAddr. The guest reads BadVAddr after recovering
from each instruction and compares BREAK and Watch
independently against their incoming register values.
The protected store and an adjacent guard verify the
watchpoint separately from retention. A missing Watch trap
has its own result bit. The incoming BadVAddr is recorded
for diagnostics, and the checks use the seed established by
this invocation. Boot observations use the saved startup samples.
[VR4300 manual](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=164) · [Result format](results.md#text)

## WatchLo physical-address exceptions

IDs 3–6 watch a private, aligned RDRAM word through KSEG0
or KSEG1. The cached arms warm the target before arming.
The read-only arms store a new word before the watched load.
The write-only arms read the old word before the watched
store. Each checks the instruction that took the exception,
the earlier access, and the final cached and backing words.
The other word in the eight-byte watch granule is a guard.

IDs 7 and 8 arm WatchLo with `04040011` for a CPU store to
SP_STATUS. The store would release HALT and toggle SIG7.
Both must remain unchanged. A gated RSP program provides a
second witness through its PC and private DMEM marker.
ID 8 places the store in a branch delay slot and checks BD
and the preceding branch EPC. The ordinary Watch ExcCode is
23. The technical reference describes the physical address,
R/W masks and BD/EPC semantics. [NEC VR4300 manual, Watch exception](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=198)

ID 9 issues the same SP store with EXL set. It samples STATUS
and Cause before dropping EXL, verifies that the store took
effect, then requires delivery at the first instruction
after MTC0 Status. The progress store at that PC must stay
unexecuted. Cause bit 22 is checked in both the protected
sample and the delivered exception. The CPU then opens the
gate after disarming WatchLo and verifies the RSP's marker
and silent halt.

ID 14 releases the RSP while the gate is closed and arms
the same write watch before opening the gate. The RSP's
internal MTC0 sets HALT, with a DMEM marker and no CPU trap
or MI.SP. All SP arms restore their saved IMEM, DMEM, PC and
SIG7. The runner restores CP0 Status and the fixture restores
WatchLo and WatchHi after every arm. A live SP, DMA, or an
already pending MI.SP skips the SP arms.
[Fixture](../src/cpu/watch.c) · [Instruction sites](../src/cpu/watch_program.S)

### Watch entry and ERET return from SP IMEM

On-demand test #4058 compares CPU execution from uncached SP IMEM and warmed
cached RDRAM. A cached vector samples CP0 Count as its first instruction. The
foreground brackets a watched `LW` or `SW`, and the handler either advances
EPC to the first resumed Count marker or reissues the access at the original
EPC. A register operation, cached-hit store or uncached store occupies the same
closing slot, immediately before `SYNC` and `ERET`. No-Watch siblings measure
the corresponding instructions without a trap. Two-hit arms watch a store
and a load separated by 8 or 34 instruction issue spacings.

The ROM checks CP0 Cause, EPC and Status, pre-access data and destination,
the reissued result, guard words, cached and backing publication, and fixture
restoration. After the functional checks it grades the Watch entry and the
original two-hit brackets in Count. The debug packet keeps the functional
flags, timing masks and all raw endpoints even on a timing failure.

Selectors `0` and `1` visit the original matrix in forward and reverse order.
Selectors `2` through `7` walk six launch staggers. They move the foreground
Count read 0 through 3 NOPs away from the same watched `LW` and grade the
result for cached code and IMEM. The closing-slot sweep records the 8- and
34-spacing trains and the direct-return sibling at 0, 2, 4 and 8 NOPs between
the first closing slot and its `SYNC`/`ERET` pair. Each closing-slot variant
uses the same `ERET` PC and the second handler has a fixed uncached closing
store. A register holds the first leave stamp until the second handler has
sampled entry. The padded closing and return timings remain observational.

The packet keeps the fresh RI BANK bracket, the guarded DPC Count origin and
two launch samples with three CPU clocks between them. Those samples resolve
the Count half at launch. The timed endpoints themselves are in whole Count
ticks. The backing read follows the resumed marker and the handler `SYNC`, so
it verifies publication by its return. The exact visibility edge is unresolved.

Use `tools/check_ipl_watch_return.py --table` for the timing segments or
`--check` with the USB mailbox for verification. The fixture runs after boot,
with the RSP halted, VI stopped and automatic refresh enabled.

Selectors `8` and `9` sweep a BANK transition in reciprocal order with
automatic refresh enabled. They start from the same warmed scratch
launcher and select all six CPU clock phases from the guarded DPC
origin. Separate visitors run a cached no-Watch jump, an `ERET` to
cached code or halted SP IMEM, and an `ERET` to a harmless second
watched `LW` in each region. The direct leaves issue `MFC0 Count` as
their first instruction. The two-hit leaves report the second vector's
first `MFC0` and independently verify the reissued load and EPC.

Each visitor crosses a register-held closing stamp with an uncached
store in that slot. A second Count read three CPU clocks before the
closing stamp resolves its half tick. The guest checks the actual
opening phase, path and marker order, Watch state, data, stamp
retention, publication and restoration. The timing from closing to
the marker and its signed contrasts across BANK phases are diagnostic.
BANK reads bracket the opening from outside the timed interval. Use
`tools/check_ipl_watch_phase.py --check` with the mailbox to decode
both bracketed reads and the guarded DPC origin. The direct marker
bounds the first resumed instruction. A second-vector marker includes
the Watch exception, and neither marker resolves an internal bus grant.

[VR4300 Count, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) · [Watch exception, §6.4.17](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=198) · [Timed instructions](../src/boot/ipl_watch_return_program.S)

## COP1 conversion exceptions

IDs 16–18 run in the default batch and can be selected individually.
Each arm checks whether the conversion traps, the FCSR value, the
source register and the destination word. A trap must report CP0
ExcCode 15 at the conversion instruction. The handler saves the
exception state, clears pending FPU causes and resumes after the
instruction so the test can check that the destination kept its
original value. Cleanup restores the incoming FCSR.

| ID | Cases |
| --- | --- |
| 16 | Signed word conversion bounds. Feed `TRUNC.W.S` the largest binary32 value below +2³¹, +2³¹, +2³², −2³¹ and the next binary32 value below −2³¹. Flush-to-zero and Invalid Operation are enabled. A second +2³¹ arm clears both settings. |
| 17 | Convert both signs of infinity and both legacy NaN classes with `TRUNC.W.S`. Repeat positive infinity with Invalid Operation enabled. |
| 18 | Convert 37 exactly with Inexact enabled, then convert 37.625 with Inexact disabled and enabled. The disabled arm writes 37 and sets the Inexact flag and cause. The enabled arm traps. |

The nearest positive binary32 value below +2³¹ converts exactly.
The negative endpoint −2³¹ is also representable as a signed word.
The out-of-range arms and the nonfinite operands exercise the FCSR
Unimplemented Operation cause.
[VR4300 conversion restrictions](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=244) ·
[Raw result format](results.md#text)

## Instruction-cache demand fetch

ID 39 measures demand fetch after branching to each word of a single
32-byte I-cache line. It runs in Default and can be rerun with `RUN 39`
or from the standard cartridge's results menu. The caller and both neighboring target lines are filled
before each visit, including the next line that holds word seven's return
delay slot. Only the demand line differs between the warm and cold arms.
The Count reads and JALR are at fixed addresses, and the generated code
returns a different signature for each word offset. Grading runs in the runner's after-cleanup callback, outside the qualified
measurement function. The entry wrapper tail-calls that function so grader
locals do not change its live stack frame.

The runner drains Joybus, parks scanout for a field, stops VI, and masks
CPU interrupt delivery. The refresh guard opens a bounded quiet window
for each warm/cold pair and restores automatic refresh between pairs.
Device snapshots check that SP is halted, DPC
has no command or DMA work and stable cursors, AI has no data queued,
and PI and SI are idle. Eight visits reverse the slot and arm orders on
alternate passes. `IFETCHSTATE` records the target line, caller PC, and raw
device state before and after. The idle check permits changes in the AI
status bits outside BUSY, FULL and DMA enable. Each `IFETCH` record gives
the visit, word index, entry address, warm begin/end and signature, cold
begin/end and signature, and signed cold-minus-warm CP0 Count. When the
functional checks pass, the result reports the largest bound miss against
+21 to +23 Count and contributes to both Exact and Timing. The per-word
measurements remain in the `IFETCH` records. Exact failure bits 8–11 retain
VI setup, device state, address layout, and sample integrity failures.
[Console qualification](qualification/cpu.md#instruction-cache-branch-demand)

### Branch demand during NTSC scanout

The phase sweep uses the same Count/JALR instructions as ID 39.
For #1453–1456 each wrapper contains its own copy. Its section
alignment and assembled size keep the wrapper, Count body and return
path outside the three target-line indices after relinking.
The #1453 synthetic instructions are at physical `00240020` and the
320×240 RGBA16 surface is at `00200000`. The three modes retain the same NTSC
timings and surface. They switch only VI_CONTROL and H_START between
format off, an enabled format with a closed horizontal window, and
visible AA0 scanout.

Slots 0 and 7 are sampled at VI_CURRENT 100 and 320. The probe primes
the caller and both target neighbors before waiting for a fresh line
edge. It then waits in cached code for one of 64 Count delays from the
first new-line read. The packet brackets the edge with the last old
read and first new read, preserves raw parity, and confirms the same
line after each demand. The format-off control uses the same delays
from a local Count read because the beam is stopped. Arm order
alternates and the second line visits the delays in reverse.

```sh
# USB commands on accu64.z64: RUN 1453, then RAW 1453
python3 tools/check_ifetch_scanout.py report.bin --summary
```

Capture the cartridge's single raw USB packet through the shared
console queue. The decoder validates geometry, device state, signatures
and phase brackets. Omit `--summary` for each raw Count window, signed
cold-minus-warm pair, and signed visible-minus-closed comparison.
The optional `--check-tail` requires at least one delay in each line and
slot sweep with +8 Count or more of visible excess in both the absolute
cold time and the cold-minus-warm penalty. It checks for a measurable
tail anywhere in the sweep. Requested delays and measured brackets
describe the CPU observer schedule.
[Console qualification](qualification/cpu.md#instruction-cache-demand-during-scanout)

### Branch demand with silent AI DMA

This separate cartridge uses the same warmed Count/JALR body, with
word four of the generated instruction line at physical `00380020`.
VI_CONTROL remains `13016` and H_START stays zero. The AI control
is enabled in both arms. Each active visit gives AI one private
4,096-byte silent PCM descriptor at `00480000`, programs DACRATE
`05F0`, and verifies drain and the PCM guards. The Expansion Pak
supplies the source address. Both arms retain SP, DPC, PI and SI
activity guards.

The guest rotates and reverses 24 requested phases across four
visits. It predicts a next beat from a prior 8-byte AI_LEN decrement
and uses a cached wait to approach it. Count stamps bracket each
AI_LEN read immediately before and after the shared demand body.
A change between those reads yields an observed aperture with
signed endpoints relative to the first and last demand stamp.
The predicted interval and raw BUSY/FULL are separate fields.

```sh
# USB commands on accu64.z64: RUN 1454, then RAW 1454
python3 tools/check_ifetch_ai.py report.bin --summary
```

Collect the raw USB packet using the shared console queue. The summary
keeps warm, cold, decrement-positive and signed active-minus-empty
results. Omit `--summary` for each raw Count bracket. The optional
`--check-edge-tail` asks for one decrement-positive cold trial with
at least +8 Count of excess in both the absolute cold time and the
cold-minus-warm penalty relative to its enabled-empty pair.
[Console qualification](qualification/cpu.md#instruction-cache-demand-with-silent-ai)

### Empty AI queue demand near a VI line transition

This separate cartridge keeps VI_CONTROL at `13016`, H_START at zero,
and AI enabled at DACRATE `05F0`. The fixture uses the same fixed Count/JALR
body and branch target as the silent AI DMA test. It runs one arm without
submitting audio and a second after a 64-byte silent transfer drains and is
acknowledged. Each demand reads AI_LEN before and after the timed region,
and each sweep has SP, DPC, PI, SI and AI activity guards.

The guest visits VI_CURRENT 116, 120 and 168 in both directions. It brackets
the preceding line's first observed read, then schedules 29 phases around
the projected next transition. The phase grid spans −168 to +168 Count in
12-Count steps. Warm and cold visits alternate order. The packet preserves
raw Count windows and beam reads, signed offsets from the projected edge,
and cold-minus-warm and cold-minus-flank differences. Projected offsets use
the anchor bracket plus the nominal scanline period.

```sh
# USB commands on accu64.z64: RUN 1455, then RAW 1455
python3 tools/check_ifetch_empty.py report.bin --summary
```

Collect the raw USB packet through the shared console queue. Omit
`--summary` to retain each individual measurement. The optional
`--check-tail` expects one cold demand from requested phases −60 through
−12 to exceed both flank controls by at least 40 Count on each line,
in each sweep direction and playback history.
[Console qualification](qualification/cpu.md#empty-ai-queue-demand-near-a-vi-line-transition)

### Branch demand with matched refresh and VI windows

The fixture keeps NTSC beam timing, VI_CONTROL `13016`,
H_START zero and AI enabled with an empty queue. It crosses automatic
RI refresh enabled or paused with two VI vertical windows: a passing
window and an inverted window that closes vertical scanout. Both visits
bracket VI_CURRENT 112→114 and schedule warm and cold branches around
the projected edge at 116. The phase grid runs from −168 to +168 Count,
including two far-phase controls. The Count/JALR body and target slot
are shared with the enabled-empty and silent-AI fixtures.

The refresh-off arm waits 2 µs after clearing enable and restores it
immediately after the measurement. The fixture bounds each pause at
6,000 Count and leaves at least 45 ms between pauses with refresh enabled.
SP, DPC, PI and SI are idle. A separate silent-PCM sweep keeps refresh
enabled and records AI_STATUS, two bracketed AI_LEN and VI_CURRENT
reads around demand, and the directly observed preceding VI edge.
An eight-byte LEN step is an observation of descriptor progress.

```sh
# USB commands on accu64.z64: RUN 1456, then RAW 1456
python3 tools/check_ifetch_refresh.py report.bin --check-contrasts --summary
```

Collect the raw USB packet through the shared console queue. Omit
`--summary` for every raw Count and MMIO bracket. `--check` verifies
the branch signature, device state and safety checks independently of
timing. `--check-contrasts` also compares the −12 Count cold demand
against each mode's flanks and the closed/paused arm, allowing a
small flank-to-flank difference. Active-AI timing remains telemetry.
[Console qualification](qualification/cpu.md#branch-demand-with-matched-refresh-and-vi-windows)

## Instruction cache after SP DMA

Each arm writes a two-instruction function into a private aligned cache line, writes back the data cache, and calls the function through KSEG0 to warm the instruction cache. The function returns 42. An eight-byte SP-to-RDRAM DMA updates the return delay slot so the same function returns 43 when fetched from memory. The test verifies the new instruction through the uncached alias before executing one `CACHE` operation and calling the cached function again. [Fixture setup and controls](../src/cpu/cpu.c)

| ID | Operation after DMA | Expected return |
| --- | --- | --- |
| 10 | Hit Invalidate I with a different index and tag | 42 |
| 11 | Hit Invalidate I with the same index and a different tag | 42 |
| 12 | Index Invalidate I with the same index and a different tag | 43 |
| 13 | Hit Invalidate I with the matching index and tag | 43 |

ID 11 isolates the tag comparison by holding the index constant. If 10 passes and 11 fetches 43, check whether Hit Invalidate invalidates a line solely by index. If 12 still returns 42 and 13 returns 43, check whether Index Invalidate is requiring a tag match. If both stale arms return 43, check the warmed cache line and whether the DMA path invalidates it before the `CACHE` instruction. If both fresh arms remain stale, compare the next interpreter fetch or recompiled block with the verified backing word. [Cache cases](../src/cpu/cpu.c)

A setup mismatch can report the initial return value or the backing instruction. The backing check expects `2402002B`. Skip reason 1 means the SP was active or DMA failed to become idle before the test. Reason 2 means the test's own DMA exceeded the polling bound. Check SP DMA completion before diagnosing a cache mismatch. [Setup guards](../src/cpu/cpu.c)

The earlier physical fixture `pif-icache-chip-n64-01` independently observed all four terminal returns, including the same-index, wrong-tag Hit Invalidate. Its guest SHA-256 is `278bcc0878511448d51170151c20d1f62120bf9413b58ffd2027210b07b6b560`, and its raw result packet SHA-256 is `d225bda1694f2954764913d92267151f5eca993e7187d99239a371b898063bda`. Accu64 recreates the test at its own private address. [Coverage and provenance](coverage.md)

## I-cache index-invalidate timing

ID 1524 measures `CACHE 0x00` across 32-byte I-cache indices. The
normal loop visits 511 indices from index one. The matched self-index
loop visits 511 from index zero, and the full traversal visits all
512. The timed body occupies one warmed line at index zero, with two
CP0 Count samples around the CACHE, independent comparison, branch,
and stride increment in the branch delay slot. The sham replaces only
the CACHE word with a register operation.

The uncached wrapper primes either invalid or valid target indices and
then fills the executable line. It reads every raw TagLo before and
after the loop. The guest checks the expected valid tags, the full
traversal cursor, the executable line and the untouched backing words.
The 511-index self loop leaves the last target as a separate tag guard.

Reciprocal visits compare VI stopped after an empty field with enabled
NTSC VI, H_START zero, at the half-line 192 transition. With VI stopped,
the wrapper brackets an RI BANK transition and settles before launching
the loop so the first self-invalidate refill has a known refresh phase.
The report retains the launch bracket, raw Count and TagLo samples,
the VI configuration and idle DMA observations. The decoder reports signed CACHE-minus-sham
Count and the extra cost of including the loop's own index at the
same iteration count.

```sh
# Send RUN 1524 followed by RAW 1524
python3 -B tools/check_icache_index_timing.py 1524.bin > decoded.json
```

[Qualification](qualification/cpu.md#i-cache-index-invalidate-timing)

### One I-cache index restart across RI refresh

#1524 arguments `1` and `2` select the two IRE1 sweep orders.
Argument `3` keeps three ages per launch route, including the quiet
flanks and the cached interior restart cut. Each arm runs one iteration of
the #1524 line with the ALU sham, a disjoint index operand, or its
own executing index. Both I-cache lines are warmed beforehand.
The runner enters the same MFC0 and JALR sequence through its
cached or uncached alias. An uncached read of the body page fixes
the page before the launch. Opening and closing triplets provide
both Count halves for the full interval. The raw trace keeps the
wrapper stamp, the two stamps in the body, the cursor and both
pre/post TagLo pairs.

The copied runner uses an idle DPC Count origin for opening
phases 0 and 3. With VI stopped after an empty field and refresh
enabled, it schedules against the next BANK opportunity projected
from a read-only bracket. It confirms BANK after the timed
return and brackets the following visible change. Neighboring
visible changes can be one cadence slot later. The fixture checks
each admitted cadence explicitly and retains every bracket.
[VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[I-cache operations](https://hack64.net/docs/VR43XX.pdf#page=285)

The guest grades the quiet entry and body separately for each
route and checks the cached sham and disjoint controls throughout.
At the cached +8 Count cut it grades the longer self restart
with the same launch timing as the quiet controls. The crossing
cuts retain entry, body and return durations with their realized
BANK-relative ages.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 restart.z64 1524 1
python3 -B tools/check_icache_index_refresh.py mailbox.bin --check
```

[Original-console qualification](qualification/cpu.md#one-i-cache-index-restart-across-ri-refresh)

### Index Store Tag timing by issuer

#2502 (CST1) compares `CACHE 0x08` and `0x09` against an ALU
instruction in the same CPU instruction slot. The issuers are uncached
SP DMEM at `0xa4000200` with the RSP halted and warmed cached RDRAM
at `0x801cd200`. Both advance one adjacent cache index per trip. The
one-trip body brackets isolated operation cost. The 32- and 128-trip
bodies measure sustained cost with the same loop and a reciprocal
visit order. Initially invalid `CACHE 0x00` and `0x01` give separate
I- and D-cache invalidation controls.

Only the body changes the timed tags. Untimed probes verify every
initial invalid tag, each resulting tag and the two adjacent guards.
The target I indices start at 0x2000, above both cached issuer lines
and the test overlay. The target D indices start at 0x1000 and end at
0x17f0, below the bounded stack frame. The setup writes back any
previous D occupant before seeding the invalid test tag. The test
preserves the copied DMEM words, TagLo/TagHi, CPU interrupt state and VI
configuration. It crosses an empty vertical window and stops VI before
the measurement. The packet retains the idle-device checks.

The Count window includes each operation and the loop branch with its
stride update. The stamps carry Count's half-cycle uncertainty. The
decoder reports each signed operation-minus-ALU difference with a
one-Count uncertainty and the 32→128 growth across 96 added trips.
The isolated operation bracket includes any issue delay visible to
the closing Count read. Cached timing checks allow either Count half-phase
at each opening. Default's DMEM wrapper reads a rising BANK bracket with
refresh enabled, waits for it to settle and launches from a fixed phase
relative to the DPC origin. CST1 version 3 includes those launch witnesses.
The 1- and 32-trip DMEM timing checks compare arms contained within that
refresh interval. The 128-trip DMEM timing remains diagnostic. The tag and
execution checks cover both issuers.

[VR4300 User’s Manual §5.4.8](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=154) ·
[Chapter 16, CACHE operation table](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=404)

```sh
# Send RUN 2502 followed by RAW 2502.
python3 -B tools/check_cache_index_tag.py --summary 2502.bin
```

#### Four-operation trains during PI reads

Selectors `1` and `2` run the same 96-visit matrix in opposite orders.
Selector `3` selects the compact Default case. In both train orders, the
four instruction slots at `0xa4000220` hold adjacent Index Store Tags or
four matched ALU instructions. Each group ends with the address increment,
branch and NOP used by BCD1 Stage 2. The arms cover 32 and 128 tags in
each cache, with PI idle and during an asynchronous PI read. The scoped
case requires halted SP, quiet DP, SI and AI, stopped blank VI and enabled
refresh. It seeds invalid tags and checks each tag, both neighboring
guards, the final cursor and the copied DMEM code.

The PI arm offers a 2,408-byte read from cartridge address `0x10001e38`.
The disjoint scratch destination `0x801ff698` preserves the loader
destination's low 16 bits. The packet records the current domain timing
registers. The first PI status read follows the cached return timestamp.
The ROM checks that DMA is still busy at that read and verifies the drained
addresses, payload and destination guards.

The shared DPC sampler supplies an RCP phase origin. Each visit brackets
a rising RI BANK transition and gates the cached offer opening to one of
six CPU phases. The wrapper saves Count triplets for the beginning and end
of PI setup, the DMEM entry and exit, and the cached return. The cached
triplets identify both halves of Count and yield exact CPU-clock intervals.
The DMEM triplets include uncached fetch stalls. The decoder retains the
possible half-phase and reports signed store-minus-sham, active-minus-idle
and 32-to-128 differences. The cached return phase and DMEM opening
candidates accompany each comparison.

The 32-tag arms must return within 1,600 Count of the earliest BANK
bracket endpoint. With the NTSC line timing programmed by this fixture,
that leaves margin before the next refresh opportunity. The short bodies
score 870 Count for the sham, 942 for D Store Tag and 966 for I Store Tag.
The same-phase store-minus-sham checks score +72 and +96 Count. Each
absolute and signed check allows one Count for endpoint uncertainty.
The 128-tag timings span refresh opportunities and remain observations.
The tag, launch, guard and PI checks apply to every visit.

Use `RUN 2502 00000001` or `RUN 2502 00000002`, then `RAW 2502`.
The decoder accepts both the existing CST1 packet and the train packet.

### Sequential restart after Index Invalidate I

**#2473 IRP1** times a single Index Invalidate I in a warmed helper at
physical `0x1a0400`. The CACHE occupies byte offset 12, 20, 24 or 28.
At each offset the same instruction selects its own index or the
warmed disjoint index at `0x1a0440`. An ALU instruction in that slot
provides the sham. The fallthrough line at `0x1a0420` stays hot and
contains the return. The runner reads raw TagLo for all three indices
before entering and immediately after the closing timestamp.

The warmed runner first reads `0x1a0500` through its uncached alias to
choose the open row. The timed uncached LW then reads `0x1a0500` or
`0x1a0d00`, at the same offset in two 2 KiB pages within one 1 MiB region.
The runner anchors the timed prime about 545 Count after a rising RI
bank observation and confirms the bank stayed the same through the
measurement. It records the primer's value and resolves both endpoints
to a CPU clock. The enabled NTSC fixture keeps H_START zero
with the normal vertical window. After an empty field the stopped
control repeats the offset-12 and offset-28 arms. No DMA is active.

At offset 12 the enabled fixture also compares a cached and an
uncached ERET at physical `0x1a0c9c`, in the other prime's page.
Both aliases return to the same hot continuation before calling the
helper. CPU interrupts stay masked and the runner restores EPC.
ERET has no delay slot, so the uncached path executes one opcode.
The mirror's bracket measures the redirect and CPU response. The cached
mirror takes five clocks. The uncached mirror takes 45 clocks after the
same-page prime, which leaves the bridge page closed, or 37–38 clocks
after the other-page prime, with the score selected by the redirect
phase. The register-only path from the prime return stamp to the
redirect opening takes 13 clocks. The helper has a separate bracket for
the sequential restart after the redirect.

The manual defines indexed invalidation and nonfilling tag reads,
and describes a full sequential refill before instruction restart.
The number of already fetched successors at CACHE retirement is
the measured behavior here. The ROM grades timing and the resulting
tag state. Both profiles use the idle DPC phase reference and gate
the prime and helper openings. Default covers the three CPU/RCP
residues in both orders with complementary Count halves. Parameter 1
samples all six phases in each order. The primer takes 35 or 36 clocks
on the open page and 43 or 44 clocks when it switches pages. The ROM
scores an exact primer, redirect and restart cost for each applicable
phase. The decoder keeps signed timing
differences at matching CPU opening phase and overlapping RI age.
[VR4300 User's Manual §11.3.3](https://hack64.net/docs/VR43XX.pdf#page=282) ·
[CACHE](https://hack64.net/docs/VR43XX.pdf#page=404) ·
[ERET](https://hack64.net/docs/VR43XX.pdf#page=434)

`RUN 2473 00000001` and `RAW 2473` export all 576 visits.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 irp1.z64 2473 1
python3 -B tools/scope_mailbox.py extract mailbox.bin irp1.bin --rom irp1.z64
python3 -B tools/check_icache_index_restart.py --json irp1.bin
```

[Original-console qualification](qualification/cpu.md#irp1-sequential-i-cache-index-restart-and-page-history)

## D-cache maintenance timing

Default #2423 (DMT1) measures `CACHE 0x11` (Hit Invalidate D) and
`CACHE 0x05` (Index Load Tag D) on cached, unmapped RDRAM. Each
operation replaces a NOP at the same aligned PC (`0x801ea200`).
The scratch worker enters with six Count phases and repeats the
comparisons in reciprocal order with VI stopped and H_START closed.
There is no visible scanout or other active RCP memory requester.

The throughput runs process 16 distinct D-cache indices. A separate
single operation uses a clean matching tag, an invalid tag, or a clean
different tag at the same index. The same three preparations apply to
the trains. The alternate seed at `0x801bca00` aliases the indices of
the measured `0x801baa00` operand. Tag witnesses and backing checks
sit outside the timed interval. The store control uses a disjoint
warmed line at `0x801eb100`.

A single Hit Invalidate can occupy a taken branch's delay slot or
follow four warm stores. Index Load Tag runs with no consumer or
with `MFC0 TagLo` after one, two or four independent slots. A
dependent register use consumes the returned value before the outer
Count close. The sham retains the same consumer slots and returns
the seeded TagLo. The shortest legal gap checks result availability
in the measured sequence. The timing grade measures outer CPU clocks
and the paired CACHE cost. [VR4300 CACHE entry, ch. 16](https://hack64.net/docs/VR43XX.pdf#page=402) ·
[CP0 hazards, Table 19-1 and note b](https://hack64.net/docs/VR43XX.pdf#page=621)

```sh
# Send RUN 2423 followed by RAW 2423.
python3 -B tools/scope_mailbox.py select accu64.z64 dmt1.z64 2423
python3 -B tools/check_dcache_maintenance.py dmt1.bin --check
```

[Qualification](qualification/cpu.md#dmt1-d-cache-maintenance-timing)

## Explicit I-cache fill timing

ID 1528 measures `CACHE 0x14` from a single warm cached line at
`801D0000`. The NOP control changes only the CACHE slot. One, two,
four and eight operations refill the same target line or, for bursts,
successive 32-byte lines. The target starts at `801D4200`, with a
different-tag alias at `801D8200` on the same cache indices. Each
schedule repeats with invalid indices, resident target lines, and
resident alias lines. The cached launcher drains setup traffic with
register-only instructions and varies the entry by zero to five NOPs.
Both Count reads, the loop branch and its delay slot fit in the same
cached line.

The KSEG1 wrapper fills the old instructions, changes the target's
backing instructions and synchronizes before launch. It samples raw
TagLo before and after the timed loop, then executes each target entry.
This distinguishes a resident target retaining the old instruction
in the NOP control from an explicit fill fetching the new instruction.
The guest checks the cursor, tag maps, return values and backing guards.
The timed loop uses registers apart from the CACHE and Count operations.

The guest stops NTSC VI after an empty field, checks idle DMA, and
leaves normal RDRAM refresh enabled. It grades the NOP spans and the
lower fill timing band in each six-opening cohort. Longer visits stay
in the packet with their raw Count ticks. The decoder reports paired
fill minus NOP and optionally compares both absolute and paired
intervals against another capture using the same visit keys. Launch
NOP counts are programmed offsets, with the measured launch-to-entry
Count reported separately.

```sh
# Send RUN 1528 followed by RAW 1528
python3 -B tools/check_icache_fill.py 1528.bin --reference cold-a.bin
```

[Qualification](qualification/cpu.md#explicit-i-cache-fill-service)

## Repeated I-cache demand fills

Select **Repeated demand fills** under on-demand #1513, or send
`RUN 1513 00000001` and `RAW 1513`. `RUN 1513` selects the legacy
redirect-collision case. The selectable cold mailbox exports
the same IDR1 packet.

The cached wrapper at `801A8000` warms its full instruction image,
then calls the two helpers before timing. In the alias case this leaves
the second helper resident. In the control both are resident. Every
timed pair calls A then B. The helpers each execute one JR and one
register increment in the delay slot, at entry bytes 0, 8 or 24 of a
32-byte line. All useful instructions of a helper stay in that line.
The next line contains NOP padding. The measured body, both call sites and the
Count stamps use the same addresses for one pair and sixteen pairs.
Output stores follow the closing stamp and post-run beam read.

The first line is at `801A0400`. The second is either at `801C4400`
or `80220400`, separated by `24000` or `80000` bytes. Each warm
control moves B forward `200` bytes within the same 2 KiB page.
The second pair crosses a 1 MiB physical-address boundary.

Reciprocal visits compare stopped VI after an empty field with
settled 320-wide NTSC RGBA16 AA0 scanout. The visible visits
bracket the 190-to-192 halfline transition and open the timed
body about 224 Count after the later edge stamp. Both modes leave
refresh enabled. The guest checks the Count and beam aperture,
device state, returned increments, helper and wrapper backing bytes,
and the scanout plane.

The timing grade checks every warm control and the minimum signed
collision-minus-warm difference across the six entry/order visits
for each scanout, placement and pair count. All individual visits
remain in IDR1, including longer spans with refresh active.

The decoder preserves the Count and beam stamps, both helper PCs,
and the return witnesses. It reports signed collision-minus-warm
results, the excess for the last 15 pairs, and the interactions
with entry offset and scanout within each reciprocal visit.

```sh
python3 -B tools/check_icache_demand_repeat.py 1513.bin > decoded.json
```

[Qualification](qualification/cpu.md#repeated-i-cache-demand-fills)

## CP0 read-use timing

The timed assembly holds the instruction count constant. Each of 64 repetitions contains a producer, a consuming OR, and a NOP. The adjacent arm consumes the register on the next instruction. The spaced arm moves the NOP between producer and consumer. An ordinary integer producer controls for instruction rate. The test scores all 32 samples of the warmed body with CPU interrupts masked and reports the requested extreme. Count triplets resolve the half-tick at each end of the interval, using the same phase recovery as the [cache timing tests](timing-state.md#recovering-the-sub-count-phase). [Timed assembly](../src/cpu/cpu_programs.S) · [Sampling wrapper](../src/cpu/cpu.c)

| Minimum and maximum IDs | Producer and use | Expected CPU clocks |
| --- | --- | --- |
| 20–21 | Integer, adjacent | 195 |
| 22–23 | Integer, spaced | 195 |
| 24–25 | `MFC0 PRId`, adjacent | 259 |
| 26–27 | `MFC0 PRId`, spaced | 195 |
| 28–29 | `MFC0 Count`, adjacent | 259 |
| 30–31 | `MFC0 Count`, spaced | 195 |

If an adjacent CP0 arm is fast while its spaced arm and the integer controls agree, trace readiness of the GPR destination at the dependent OR. If only one CP0 source differs, compare its read path with the other source. If the integer arms also move, compare Count cadence, instruction issue, and cache state before changing the CP0 timing model. An outlying maximum is a reason to inspect the run and its execution settings before changing a band. [Timed assembly](../src/cpu/cpu_programs.S)

The control measures 192 instructions plus the two NOPs and closing Count read. Adjacent CP0 uses add 64 clocks, one per dependent use. The earlier `count-read-cost-n64-01` fixture measured these intervals as 97–98 and 129–130 Count ticks. Its guest SHA-256 is `7009b4a5d0ff30b42b433b07bc753cbc4698fe8e466027f5e8fc073ec9112c45`, and its raw packet SHA-256 is `c641a9e7b18e46ba90299deab8f9f659845e66dac4316df1181d42205ee29a3a`. Include the ROM hash, execution engine and mode, and the full set of related rows when reporting a discrepancy. [VR4300 MFC0](https://hack64.net/docs/VR43XX.pdf#page=469) · [Coverage and provenance](coverage.md)

### CP0 reads to the same destination

#2842 compares two MFC0 reads to the same or distinct nonzero GPRs.
The second always writes `t3` at the same installed PC. The first
writes `t3` or `t4` inline, in a never-taken BNE delay slot, or in
an always-taken BEQ delay slot. Both branches target their own
fallthrough so the same instruction addresses execute. Each arm
has an adjacent and an independently marked one-instruction gap
case. Both MFC0 instructions read Count or both read PRId.

The sampler warms its instruction image before the window. There
are no memory accesses or cache operations between the opening
and closing Count triplets. The triplets use separate destinations
from the measured pair. Their relative free-running Count phase and
the opening and closing halves resolve whole CPU clocks. CDI1 retains
all stamps, both result registers and the gap marker in both visit
orders. The PRId witness comes from a read outside the measured
window. [VR4300 Count, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[MFC0](https://hack64.net/docs/VR43XX.pdf#page=469)

The nine-clock bracket includes the fixed instruction scaffold.
Adjacent reads to the same destination take ten clocks, with
either CP0 source and in all three branch contexts. The one-word
gap brings both destination variants to nine clocks. The ROM
scores each bracket and verifies the two available register
values and the gap marker. For Count, it derives the first
value from the opening half and the second from the closing
half. When the first value was overwritten, the unused
alternate register must still hold its sentinel.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 cdi1.z64 2842
python3 -B tools/check_count_destination.py mailbox.bin --check --json cdi1.json
```

### Indexed TLB setup across instruction refills

#2846 times three 24-instruction bodies copied to the same
32-byte-aligned cached KSEG0 addresses. The integer control keeps
the independent register setup and uses NOPs in the CP0 slots.
The MTC0 body writes Index, PageMask, EntryHi, EntryLo0 and
EntryLo1, then restores the low EntryHi word. The third body
adds TLBWI at byte 24 of the second line. Three NOPs precede
and follow it. The software hazard spacing follows the VR4300
manual. The timed path and its return use direct-mapped addresses
and never access the new TLB mapping.
[VR4300 User's Manual, Chapter 19 and Table 19-1](https://hack64.net/docs/VR43XX.pdf#page=620)

The first follower starts within the opening RDRAM row or at a
4 KiB boundary that also crosses a 2 KiB RDRAM row. The cache
controls cover all-resident execution, each cold follower by
itself, both cold followers after a resident or cold first
line, and a cold return target with the whole body resident.
The scorer checks the instruction tags before and after each visit.
The fixture stops VI after an empty field, keeps refresh enabled
and opens after a bracketed RI BANK edge. Its last memory request
before launch is an uncached prime to the first worker line's row.

A guarded DPC origin identifies the three CPU/RCP residues. Each
residue runs with both Count halves. Reads on the warm caller
and just before the return branch establish nominal departure
times. The first reads on both targets recover whole CPU clocks
for entry, the body and return. Count in each jump delay slot
separately records any deferral of that read when its target
is cold.

Outside the timed interval the ROM checks the staged CP0 values
and reads the indexed slot. It restores and verifies the full
caller staging registers and the original mapping. TLBWI
canonicalizes VPN bits hidden by the saved PageMask. IMR1 retains
the raw slot before and after restoration so that normalization
can be inspected. Default runs the complete matrix. Parameter 1
reverses the visit order.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 imr1.z64 2846 1
python3 -B tools/check_indexed_map_refill.py mailbox.bin --check --json imr1.json
```

[Original-console qualification](qualification/cpu.md#imr1-indexed-cp0-setup-and-instruction-refills)

### Individual MTC0 issue costs

#2846 parameters `2` and `3` use the same IMR1 runner and a
resident, 24-instruction KSEG0 body. The NOP control and each
MTC0 recipe share the PCs, register setup, Count samples and return.
Single writes to Index, PageMask, EntryHi and both EntryLo registers
run on either side of the first I-cache line boundary. The matrix
also includes unchanged Status, TagLo, zero-source writes, repeated
and distinct adjacent/spaced pairs, and a six-write sequence with
the original IMR1 register order. The EntryHi controls include an
unchanged ASID and a pair that changes the ASID and then restores it.

The guarded DPC origin selects all three CPU/RCP residues with both
Count halves. An RI BANK bracket and the same-row uncached prime
precede the Count gate. The ROM verifies the resident I-cache tags
before and after each visit. The timed worker keeps its sample data
in registers. Its return delay slot reads TagLo after the closing
body samples, with enough separation from the last write to verify
the scratch register. The other CP0 values are read back after the
warm return.

Only the staged registers and scratch tag are changed. All accesses
use KSEG0 or KSEG1, and the worker leaves the installed TLB, Count
and Compare alone. Status writes reproduce the live value. The
fixture restores and checks the caller staging registers, Status
and both cache tag registers. Table 19-1 supplies the spacing for
CP0 readback. The measured quantity is the added cost of the write
sequence over the identical NOP body. The original-console score
requires a 23-clock resident baseline plus one CPU clock for
each MTC0, including adjacent repetitions and mixed sequences.
[VR4300 User's Manual, §§5.4.1–5.4.4, 5.4.8, 6.3.3 and Table 19-1](https://hack64.net/docs/VR43XX.pdf)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 imc1.z64 2846 2
python3 -B tools/check_indexed_mtc0_issue.py mailbox.bin --check --json imc1.json
```

### Sequential refill across a register-only stall

SIS1 (#2850) executes a fixed prefix, a warm line with one
selected instruction, its sequential successor and a warm
suffix. It places the selected instruction at each of the
eight word indices. The NOP control has the same executable
path. The CP0 arm writes the current PageMask back to itself.
The arithmetic arm multiplies 1.5 by 2.5 in single precision
and checks the result after the closing Count triplet. The
worker reserves a full successor and suffix before reading
PageMask or the floating-point result, and the test restores
the original CP0 and COP1 state.
[VR4300 User's Manual, Table 19-1](https://hack64.net/docs/VR43XX.pdf#page=620) ·
[§7.5.6](https://hack64.net/docs/VR43XX.pdf#page=233)

The tested line starts at `0x801d0e80` for within-row
visits and `0x801d0fe0` for a successor at the 4 KiB
boundary. The selected successor is the only cold instruction
line in the miss arm. The ROM checks the instruction tags at
both ends. It stops VI after an empty field and aligns to a
bracketed RI BANK edge with refresh enabled. The final memory
access before the timing gate is an uncached prime in the
tested line's RDRAM row.

The opening samples check the phase relative to the guarded
DPC origin. Both Count halves run for every CPU/RCP residue.
The warm and cold visits at each position reveal the refill
increment independently of the resident instruction cost.
Default runs the full matrix. Parameter 1 reverses the order.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sis1.z64 2850 1
python3 -B tools/check_sequential_issue_stall.py mailbox.bin --check --json sis1.json
```

[Original-console qualification](qualification/cpu.md#sis1-sequential-refill-across-a-register-only-stall)

### Instruction fetch and execution overlap

#2850 selectors `0x02` and `0x03` run FXO1 in opposite
orders. They execute the same aligned SIS1 body with a NOP
control or an independent operation in word 6 or 7. The
operation is MULTU, full-latency MUL.S, signed MULT, DMULTU,
DIVU, ADD.S, or a write to an alternate legal PageMask.
The warm RDRAM arm measures the operation's resident cost.
The cold RDRAM arm invalidates exactly the sequential successor
in the same row. KSEG1 RDRAM and halted SP IMEM and DMEM
serve the same instruction stream through their uncached ports.
An extra MULTU arm in each SP bank puts the instruction in the
JR delay slot leading to the resident observer.

The copied sampler warms the relevant code, brackets a rising
RI BANK edge, and primes the tested RDRAM row. The opening
Count triplet stays in resident code before the jump, and the
closing triplet runs after the worker returns to resident code.
The guarded DPC origin selects all six openings. Scanout is
closed and DMA is idle. The ROM checks the BANK bracket,
instruction tags, code and guards, and the HI/LO, COP1 and
PageMask witnesses. Operand setup and result reads stay
outside the timing interval.

Compare each arm with its source's NOP control. For an
arithmetic operation in word 6 followed by a cold refill,
the ROM uses the NOP response at the phase shifted by the
resident execution cost. It retains the same-opening difference
and scores the remaining visible cost against the warm arm.

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 fxo-forward.z64 2850 2
python3 -B tools/scope_mailbox.py select accu64.z64 fxo-reverse.z64 2850 3
python3 -B tools/check_fetch_execution_overlap.py forward.bin reverse.bin --check --reciprocal
~~~

[VR4300 User's Manual, Table 3-12](https://hack64.net/docs/VR43XX.pdf#page=76) ·
[Table 7-14](https://hack64.net/docs/VR43XX.pdf#page=233) ·
[Original-console qualification](qualification/cpu.md#instruction-fetch-and-execution-overlap)

### First consumer after a CP0 read

#2847 uses MFC0 to read Status, PRId, Cause or Count, then issues a
consumer at a fixed cached PC. It compares independent OR, OR with the
new GPR as either input, in-place OR, a write to the same GPR using only
independent inputs, and independent and dependent ADDIU. BEQ and BNE
provide matched untaken and taken controls. They compare against a
synthetic 64-bit value that no sign-extended MFC0 can produce. The
initial GPR holds that value so a stale operand would reverse the
branch decision. The delay slot sets a marker, and the taken path
skips the next marker assignment.

The sampler selects all six opening phases relative to the guarded
DPC Count origin and verifies the realized phase in every arm. A
marked gap moves MFC0 one word earlier while the consumer stays in
place. Separate Count triplets resolve both timestamp halves. All
instructions from warming through the last stamp live in one fixed
scratch image. The measured path uses registers only. The test
masks interrupt entry during the sweep and restores Status after it.
The fixed-source witnesses ignore Cause.IP, which may change even
with interrupts masked. The Count witness comes from the opening
stamp, its half and the MFC0 position.
[VR4300 Count, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[MFC0, ch. 16](https://hack64.net/docs/VR43XX.pdf#page=469)

CRU1 retains the two timestamp triplets, requested phase, case
identifiers, gap and branch markers, and register witnesses for all
528 samples. Default and an explicitly selected scope run the same
matrix. The ROM checks each sample and scores the exact elapsed clocks.
All four sources add one CPU clock for an adjacent true dependency,
including the branch. With a gap, every form matches its independent
control at eight clocks, or seven on the taken branch that skips a word.
The destination-only overwrite also takes eight clocks with either gap.

An adjacent Count consumer can use the earlier Count sample while
the destination GPR retains the sample one CPU clock later. With the
opening in the first Count half and no gap, that additional clock
crosses a Count tick. OR and ADDIU consume the earlier sample while a
later store of the unchanged MFC0 destination sees the incremented
value. The ROM checks these witnesses separately. In the other opening
half, both samples belong to the same Count tick.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 cru1.z64 2847
python3 -B tools/decode_cp0_read_consumer.py mailbox.bin > cru1.json
```

## VI register read timing

The standalone register probe aligns and warms each timed body. Two
matched producer slots issue zero, one, or two uncached `LW` operations.
An ALU instruction fills each unused slot. The one-read control visits
both slots separately. An `ADDU` consumes both results either immediately
after the second producer or after the middle Count read and two NOPs.
The initial, middle, and final Count positions are fixed across arms.
The packet retains all three stamps, both operands and the sum.

Each of VI_CURRENT, VI_WIDTH and MI_VERSION runs 32 reciprocal visits
with the format off and with the beam advancing behind a closed
horizontal window. The NTSC geometry is held fixed, width reads
320, and the two other readback checks use the beam field and the
stable MI version. The device snapshots verify idle SP, DPC, AI,
PI and SI around each sweep. The timed body performs no VI line
alignment or polling.

```sh
# USB commands on accu64.z64: RUN 1400, then RAW 1400
python3 tools/check_vi_read_clock.py report.bin --summary
```

Read the cartridge's raw USB packet through the shared console queue.
The decoder shows the Count intervals to the middle and final stamps,
signed differences from the ALU arm, the marginal second read, and
adjacent-minus-spaced timing. Omit `--summary` for the individual visits.
After a rising refresh BANK edge and a 128 Count settling interval,
the gate selects the second CPU half of each of the three Count
phases in both trial orders. Each arm starts at the same phase.
This keeps the two-read MI interval from rounding down at the
first half of a Count tick. Use `--check-timing`
to compare every pair of middle and final read costs
against the two cold NTSC boots' bands. The decoder still reports all
sample ranges.
[Console qualification](qualification/timing-state.md#vi-register-read-timing)

## VI_CURRENT read sample versus Cause.IP2

VCS1 uses a progressive NTSC beam with V_SYNC 525, H_SYNC 3093,
equal LEAP fields, and empty fetch windows. VI compare is 192.
Only VI is enabled in MI. CPU Status.IE and interrupt mask bits
stay clear while the guest reads Cause.IP2. The saved VI mode
and MI mask are restored after acknowledging the test's VI latch.
[N64 RCP register reference](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm) ·
[VR4300 manual §6.4.18](https://hack64.net/docs/VR43XX.pdf#page=199)

The timed sampler uses a single warmed instruction address for
`MFC0 Cause` or an uncached `LW` of VI_CURRENT or MI_INTR.
Different visits run each source independently. The Count
brackets enclose each read and its dependent mask. A VI_CURRENT
read near line 190 provides an absolute field anchor outside the
timed window. MI readback, Cause readback, and VI acknowledgement
surround each trial. No handler runs during the measurement.

Send `RUN 1584` followed by `RAW 1584` for the reciprocal sweep.
The dense poll retains both the last old and first new samples
at different Count gates. The one-shot visits use the same
VI_CURRENT instruction and advance the gate by two Count. This
checks the transition without repeated VI_CURRENT loads. Absolute
Count stamps, raw line values, and field skips are retained.
Default #1585 uses two fields per dense observer and one shot at
each end of the sweep. The ROM scores return brackets and checks
whether a common field clock permits the qualified relative cutoffs.

The decoder fits one field period across the source blocks. It
reports separate cutoffs at the opening and closing Count stamps.
Cause.IP2 is the CPU-visible VI interrupt reference. The MI and
Cause paths can have their own propagation delays.
[Original-console qualification](qualification/timing-state.md#vcs1-vi-current-read-sample-versus-causeip2)

```sh
python3 -B tools/check_vi_compare_sample.py vcs1.bin --check --rows
```

## VI compare wakeup from an idle branch

**#2544** checks interrupt delivery while a cached branch jumps to
itself with a NOP delay slot. A matched loop increments a register
before branching back. Both use the same resident instruction line,
successive fields of progressive NTSC timing, empty fetch windows,
and VI compare at half-line 210. The six fields use idle, active,
active, idle, idle, active order.

The worker brackets VI_CURRENT changing from 206 to 208. It opens
interrupt delivery at a fixed Count age from the closing stamp, then
records a second Count before transferring to the selected loop. Only
VI is enabled in MI. CPU delivery enables IP2 and the IP7 watchdog.
The worker admits either Count half and does not steer to a CPU/RCP
phase. Neither loop reads memory or polls the pending bits.

The cached general vector stamps Count in the handler jump delay slot.
The handler records Cause, EPC, Status, loop progress, MI_INTR and
VI_CURRENT. It acknowledges VI at VI_CURRENT, clears the watchdog by
writing CP0 Compare and returns through a common ERET continuation.
The grade checks that the saved EPC and BD describe an instruction in
the selected loop and that only the active loop made register progress.

For each VI delivery the ROM checks arrival against the preceding line
bracket, one regular NTSC line later. The watchdog sits 4,096 Count
ticks from the bracket's closing stamp, after the expected compare and
before another line can finish. A seventh field moves VI compare beyond
the beam and requires IP7 to recover the same idle loop. IP7 fails a VI
arm even when the watchdog successfully recovers it. Cleanup
restores the vector, EPC, cache-tag registers, Compare, VI configuration,
MI mask and Status through the usual guard.
[VR4300 User's Manual §§6.3.3–6.3.7, 6.4.9 and 6.4.18](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[RCP register reference](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 vi-idle.z64 2544 0
python3 -B tools/check_vi_idle_wakeup.py --check vi-idle.bin
```

### Cached Count/Compare interrupt entry

**#2875 IP71** delivers the CPU timer interrupt to the same warmed
two-clock idle branch and three-clock register-counting loop. It uses
the free-running CPU Count as its phase reference. Two three-clock
Count pairs identify the Count half before phase selection and just
before the loop. The worker adds zero or one clock to select the
requested starting half, then adds an independently selected offset
of zero through one or two clocks, respectively. The ROM checks the
realized lead-in against both observations. Each loop runs its entire
phase sweep in Default. Parameter 1 reverses that sweep.

Compare is programmed 256 or 257 Count ticks ahead of the base sample.
The extra tick cancels a two-clock difference when the base sample
lands on the second Count half and the unshifted launch stamp needs
the first. Each requested half and shift has one match distance.
The vector stamps Count in the cached jump's delay slot. The handler
keeps the Compare readback, Cause, EPC, BD, and register work. The
blank NTSC VI field supplies the later recovery deadline at half-line
300. The opening beam guard leaves at least 24 half-line units before
that deadline. The timed arms require IP7 as their sole pending
hardware interrupt at entry. A separate control masks IP7 delivery
and requires VI to recover the idle loop with the timer still pending.
The ROM grades the vector stamp three Count after Compare, then
checks EPC, BD and work against the timer match's position in the loop.
[VR4300 User's Manual §§6.3.3–6.3.7](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[Original-console qualification](qualification/timing-state.md#ip71-cached-cpu-timer-entry).

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 ip7-scope.z64 2875 0
python3 -B tools/check_ip7_cached_entry.py --check mailbox.bin
```

### Straight-line Count/Compare interrupt redirect

**#4174 IPV1** arms IP7 during ordinary cached execution. The worker
finishes the CP0 writes before a bounded Count phase gate, then takes
three Count samples at 3/5-CPU-clock spacing. The last sample is one
slot before a 64-instruction register-counting runway. The opening half
and Compare readback identify the exact match slot. Count runs freely
through the entire visit, including the match.
[VR4300 User's Manual §§6.3.3–6.3.7](https://hack64.net/docs/VR43XX.pdf#page=164)

The first vector Count read is either the first instruction, the
instruction after an independent integer increment, or the delay slot
of a jump to another warmed line. Each form then takes two further
reads three clocks apart. The ROM checks the stamp spacing and uses the
decoded halves to compute elapsed CPU clocks. A control masks IP7 and
branches to the same vector after all 64 runway instructions. It checks
the ordinary branch and stamp spacing while requiring IP7 to be pending.

The interrupt path requires the match-slot increment to retire, EPC to
name the next instruction, and Cause to show IP7 with BD and ExcCode
clear. The ROM grades six CPU clocks from the last retired instruction
to the first vector instruction. Five issue slots lie between those
instructions. The delayed forms add one slot to the first stamp, which
the calculation removes. The fixture uses no external timer or reset.
Default checks both Count halves over four match slots in all forms.
Parameters 1 and 2 extend the sweep to eight slots in forward and
reverse order.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 ip7-vector-scope.z64 4174 1
```

### Interrupt recognition after a Status write

**#4200 SIR1** opens CPU interrupt eligibility during a warmed integer
runway. The source is already pending at the `MTC0 Status` instruction.
Separate arms raise IE, raise the source's IM bit, raise both, or clear
EXL with IE and IM already set. IP0 and IP1 are driven through Cause.
IP2 comes from the SP interrupt latch through MI, with only the SP bit
unmasked at MI. IP7 comes from a completed Compare match. Matched
controls hold IE clear with the source pending, or open IE and IM7 with
no source pending.

The guarded DPC origin and the opening 3/5 Count triplet identify the
chosen phase at the measured write. The 3/3 triplet starts in the fixed
exception vector or immediately after the masked runway. Nothing in
that interval accesses memory for data. Raw Cause, Status, EPC and the
runway marker are captured before recovery. Acknowledgement is checked
afterward at both the MI latch and CPU pending bits.

Every active straight-line visit retires exactly the first younger
marker, with EPC at slot 1 and BD clear. With a taken branch in slot 0,
EPC names that branch, BD is set and the delay-slot marker remains
clear. Cause reports an interrupt with CE zero in both cases. The first
vector Count tap is 11 CPU clocks after the last opening tap, eight
clocks after the Status write. The masked and absent-source paths
complete in 13 clocks for the straight-line body and 12 for the branch.

Default covers each source and Status change at all six phases using
the straight-line body and the short settle interval. Parameters 1
and 2 add the branch and the longer settled-source arm. Parameter 2
visits the same cases in reverse order. These results cover sources
already pending at the write. The live match during an eligible runway
has a separate control in #4174.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 status-irq.z64 4200 1
```

[VR4300 User's Manual §§6.3.3–7, 6.4.12 and 6.4.18](https://hack64.net/docs/VR43XX.pdf#page=164)

### Timer interrupt retirement during an uncached fetch

**UTR1** uses the same sixteen straight-line integer instructions in
halted SP IMEM (#4175), warm cached RDRAM (#4176) and uncached RDRAM
(#4177). Each word toggles its own register bit. Two alternating
destinations keep adjacent writes independent. The hot exception vector
stamps Count before the handler reads both marker registers, EPC,
Cause and Status. After acknowledging IP7, the handler resumes at the
captured EPC. The completed bit pattern exposes skipped or repeated
words on that return. With IP7 masked, the same stream runs to completion
and the caller verifies that Compare asserted IP7.

The guarded DPC origin defines six CPU opening residues. A fresh rising
RI BANK bracket and the free-running Count set the absolute opening.
Count samples spaced 3/5 CPU clocks before launch and 3/3 at the vector
recover both halves. This lets the ROM tie the match slot to the marked
prefix and grade the vector timestamp in individual CPU clocks.
[VR4300 User's Manual §§6.3.3–6.3.7](https://hack64.net/docs/VR43XX.pdf#page=164)

On original hardware the halted-SP retirement plateaus are 30 CPU
clocks apart. Within each plateau the next unretired word is restartable
and the vector stamp stays fixed as Compare moves. The cached control
retires at one clock per word, with the vector six clocks after the
match. The uncached RDRAM sweep grades the 33-clock plateaus of the
refresh-paused control. Automatic refresh moved individual RDRAM
cutoffs during calibration. The shared guard drains and resumes refresh
around each RDRAM visit, while both other streams keep refresh enabled.
All three run with VI stopped after an empty field.

Default visits both sides and the interior of four uncached transitions
at each opening residue, plus the masked control. The cached row checks
four deadlines at each residue. Parameters 1 and 2 run contiguous
Compare sweeps in forward and reverse order at two BANK-relative ages.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sp-timer-scope.z64 4175 1
```

### Timer interrupt retirement across a register jump

**TRD1** uses UTR1's guarded six-phase opening and warmed Count vector.
Eight source markers precede a register jump with a marked delay slot.
Four destination markers precede a return to the launcher. Each route
has its own result row.

| ID | Source | Destination |
| --- | --- | --- |
| 4181 | Hot cached RDRAM | Hot cached RDRAM |
| 4182 | Hot cached RDRAM | Halted SP IMEM |
| 4183 | Halted SP IMEM | Hot cached RDRAM |
| 4184 | Halted SP IMEM | Halted SP IMEM |
| 4185 | Uncached RDRAM, refresh paused | Hot cached RDRAM |

The ROM checks the exact marker prefix, EPC, BD and vector entry at each
Compare slot. The vector captures EPC and Cause before acknowledging IP7.
For a delay-slot exception, ERET restarts at the jump recorded in EPC. The
final bits check that the slot and every other marker execute once across
the interrupt. A masked visit checks the uninterrupted duration and
pending IP7 in each phase.
[VR4300 User's Manual, exception processing](https://hack64.net/docs/VR43XX.pdf#page=199)

With a hot source, the IMEM destination holds the delay-slot exception
across 29–30 CPU clocks. The hot destination holds it for one clock.
At a matched Compare slot, the IMEM route still reports EPC at the
source jump with BD set while the hot route reports EPC at its first
destination instruction with BD clear. Both prefixes contain zero
destination markers. With an IMEM source, the hot destination also
shortens the final pre-slot plateau from 30 CPU clocks to one. The
uncached RDRAM holdout retains its 33-clock body period and has the
same one-clock plateau at the jump.

Default visits adjacent Count ticks around the source and early
destination boundaries in all six phases. Parameters 1 and 2 sweep
each Count tick through the marked interval in forward and reverse
order at different BANK-relative ages. The hot-destination sweeps
end before an exception could report the unmarked launcher as EPC.
The same opening triplets, refresh checks and restoration checks run
in Default and the expanded scopes.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 timer-redirect.z64 4182 1
python3 -B tools/check_uncached_timer_redirect.py timer-redirect.bin --check
```

### First destination timing after a hot register jump

**TRF1** uses TRD1's Count gate, marked stream and warmed exception
vector. Tests #4186–4189 jump from hot RDRAM to hot RDRAM, halted
IMEM, halted DMEM and refresh-paused uncached RDRAM, respectively.
Entry moves back by zero, one or two warmed instructions. Those
instructions toggle separate bits and leave the original body,
JR, delay slot, destination addresses and markers in place.

The timer visits bracket the JR, the first replacement of the BD
frame by a destination EPC, and the first destination retirement.
The guard retains the launch and entry Count triplets, EPC, BD, both
marker registers, Compare and the return stamp. Masked visits grade
the uninterrupted duration and pending IP7. Two other visits put a
syscall at the first or second destination word with IP7 masked
and Compare beyond the measured interval. The ROM checks the
syscall's EPC, marker prefix and exact vector entry time.

After subtracting the hot prefix, the hot syscall entries are 17
and 18 CPU clocks from the opening. Both SP banks measure 45/74,
46/76 and 45/75 across the three effective phases. In the first
phase the two synchronous observations are 29 clocks apart.
Extrapolating backward by the steady 30-clock SP period from the
second observation predicts 44, one clock earlier than both the
first syscall and the corresponding timer vector. Each added hot
instruction rotates the effective phase by one. Uncached RDRAM
measures 50/84, 50/83 and 49/82 under the refresh pause. These are
CPU-visible vector timestamps.

Default visits the transition brackets and runs masked and syscall
controls with zero extra markers. The uncached RDRAM Default limits
its timer coverage to the delay-slot cutoff. Parameters 1 and 2
expand the local brackets and the controls to all three prefix
lengths, at two BANK ages and in opposite orders.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 timer-first-redirect.z64 4187 1
```

### Synchronous exceptions on a hot path

**HSR1** uses the hot TRF1 launcher, Count gate, vector and return
trampoline. IP7 stays masked and Compare stays ahead of the test.
Each case places its instruction at the first destination word, the
second word after a marker, and that same second word in the delay
slot of a taken branch. A branch target marker and a separate
fallthrough marker distinguish the committed paths.

| Test | Instruction | First word | Second word | Delay slot |
| --- | --- | ---: | ---: | ---: |
| 4190 | SYSCALL | 17 | 18 | 18 |
| 4191 | BREAK | 17 | 18 | 18 |
| 4192 | Reserved SPECIAL function | 17 | 18 | 18 |
| 4193 | Taken TEQ | 18 | 19 | 19 |
| 4194 | Signed ADD overflow | 18 | 19 | 19 |

The entries are CPU clocks from the opening tap with the optional
leading marker clocks removed. SYSCALL, BREAK and the reserved
encoding share one observed timing. Taken TEQ and signed overflow
reach the vector one clock later. At the same faulting word,
the taken branch changes EPC and BD while leaving the vector
timestamp unchanged. The ROM checks the raw saved frame and prefix.
The local handler exits through ERET and the fixed abort address.
Its separate recovery interval is 45 CPU clocks from vector entry
to the exit tap. The measurements distinguish visible latency
classes. The internal detection stages remain inferred.
[VR4300 User's Manual, CPU exception processing](https://datasheets.chipdb.org/NEC/Vr-Series/Vr43xx/U10504EJ7V0UMJ1.pdf#page=181)

The uninterrupted controls exit at 19 clocks for the straight path
and 18 for the taken branch, which executes the delay-slot marker
and skips the fallthrough marker. The conditional case checks both
not-taken TEQ forms against the matching marker controls. Default runs
every layout at six DPC-relative openings. Parameters 1 and 2 include
one and two leading markers in forward and reverse order with
different RI BANK-relative ages.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 hot-exception.z64 4193 1
python3 -B tools/check_uncached_timer_redirect.py hot-exception.bin --check
```

### Count stamps after a hot jump

**FRT1** (#4195–4198) uses the TRF1 opening gate and register jump into
hot RDRAM, halted SP IMEM, halted SP DMEM and refresh-paused uncached
RDRAM. Each visit runs four destination words before jumping back to
warmed code. The control body contains four NOPs. Single-tap bodies
replace one word with `MFC0 Count`, using a separate destination
register for each slot. Compare is set beyond the closing sample and
the ROM checks that the vector was never entered.

The guarded DPC origin and opening Count triplet identify both the
effective RCP phase and the Count half. Visits with the same phase and
prefix run in opposite Count halves. Adding their Count deltas resolves
the CPU clock of each tap. The ROM grades each raw Count delta against
its own half and checks the hot closing stamp, prefix and unused
destination registers on every visit.

These are CPU clocks from the opening with the zero-, one- or two-word
hot prefix removed. The columns give the first Count stamp, the spacing
between adjacent slots and the hot closing stamp. Effective phase is
the opening phase plus the number of leading words, modulo three.

| Destination | Word 0 by phase | Slot spacing | Close by phase |
| --- | --- | ---: | --- |
| Hot RDRAM | 13 / 13 / 13 | 1 | 19 / 19 / 19 |
| SP IMEM and DMEM | 98 / 100 / 99 | 30 | 191 / 193 / 192 |
| Uncached RDRAM | 111 / 110 / 109 | 33 | 213 / 212 / 211 |

Single and spaced dual taps preserve the NOP closing time. The direct
branch to the same hot destination also reproduces the register-jump
stamps. The first-to-second Count interval equals the later intervals
in every phase. The SP first-word stamp occurs more than one 30-clock
service period after TRF1's first syscall vector stamp, so this local
Count observation leaves the earlier first-return transient unresolved.

Default runs the NOP and four single-tap bodies in both Count halves
for each effective phase. Parameters 1 and 2 cross all three prefixes
with every phase. They add taps in slots 0 and 2, taps in slots 1 and 3,
and the hot direct-branch control. Parameter 2 reverses the order and
uses a later BANK age.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 first-fetch-imem.z64 4196 1
```

### Synchronous faults during a register jump

**RFS1** (#4201–4203) reuses the TRF1 opening, warmed JR, marked delay
slot, Count triplets and vector. Separate rows target hot RDRAM, halted
SP IMEM and refresh-paused uncached RDRAM. Each case keeps Compare
masked and beyond the measured interval. It replaces just one marker
with SYSCALL, true TEQ or false TEQ, at the JR delay slot or at either
of the first two destination words. A fully marked control checks
uninterrupted retirement and the closing clock.

Default visits both Count halves at all three effective phases.
Expanded selectors `1` and `2` cross them with the zero-, one- and
two-word hot prefixes. Selector `2` reverses the order and increases
BANK age. The guarded DPC origin, opening triplet and BANK brackets
establish the effective phase at the fixed JR.

The table gives CPU clocks from opening to the vector tap with the hot
prefix removed. Each triplet is ordered by effective phase.

| Route | Delay-slot SYSCALL | Word-zero SYSCALL | Word-one SYSCALL | Word-one true TEQ |
| --- | ---: | --- | --- | --- |
| Hot RDRAM | 16 | 17 / 17 / 17 | 18 / 18 / 18 | 19 / 19 / 19 |
| SP IMEM | 16 | 45 / 46 / 45 | 74 / 76 / 75 | 104 / 106 / 105 |
| Uncached RDRAM | 16 | 50 / 50 / 49 | 84 / 83 / 82 | 117 / 116 / 115 |

Delay-slot true TEQ matches word-zero SYSCALL, and word-zero true
TEQ matches word-one SYSCALL. On the hot route this is a one-clock
shift. On the cold routes it reaches the following response boundary
while retaining the earlier fault EPC and retirement markers.
Word-one TEQ adds the independently measured FRT1 slot spacing to
word-one SYSCALL. The false controls retain the marked body's close,
and fault recovery takes 45 clocks after the vector tap.

The ROM grades exact entry and close timing, EPC, BD, cause,
retirement and final markers, timer state and restoration. These
observations locate the response boundary visible to each exception.
The individual bus grant and pipeline release signals remain inferred.
[VR4300 User's Manual §§4.1, 4.4, 6.4.10 and 6.4.14](https://hack64.net/docs/VR43XX.pdf#page=90) ·
[Scoped qualification and raw captures](</Volumes/TAS-Mini External/Accu64Validation/runs/cold-redirect-fault-stage-4690a717e2e2-scoped/README.md>)

### RI BANK sampling versus the raw VI interrupt

**#2855 BSC1** compares the result of one `RI_REFRESH` load, one
`VI_CURRENT` load, or one `MFC0 Cause` at the same warmed instruction
address. The observers run in separate visits. The common reference
is the VI compare at line 210 (208 to 210 in VI_CURRENT). The worker
brackets the preceding and following VI transitions and checks the actual
opening Count and CPU half at the observation. Pre- and post-compare
reads retain the BANK and CURRENT states outside the timed window. Only
VI is enabled in MI, and CPU interrupt delivery stays masked.

The fixture uses progressive NTSC 525/3093, equal LEAP, closed H_START,
and enabled RI refresh. It compares PDR1's configured V_START window
`0x002501ff` with an empty V_START window. Each window starts by holding
V_SYNC at zero through a falling BANK observation, then resuming at
525 and checking that the progressive field bit is zero. A full sweep
keeps the field clock running through consecutive line-210 samples and
reverses the window, opening and observer order on the second pass.

The ROM fits one field period per continuous window from the VI edge
brackets. Within that field clock, a last-old sample and a first-new
sample bound each observer's opening and closing cutoffs, in CPU clocks.
Rising and falling BANK have separate fits. When the BANK endpoints hold
the same value the ROM checks that value and keeps the visit in the trace.
The timing grade uses the transitions actually observed. The cutoffs
refer to what the CPU reads. The delay from the VI comparator through MI
to Cause and the absolute time of an RDRAM refresh grant remain unresolved.
[VR4300 User's Manual §§6.3.3 and 6.4.18](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[N64 RCP register reference](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)

Default uses both vertical windows and three openings per observer. The
middle opening at line 210 comes after raw Cause and between the two BANK
cutoffs. The early and late controls use later lines of that same field
to keep the complete case under 200 ms. Parameter 1 runs the full
reciprocal sweep. Parameter 2 starts with the opposite order. Use
`RAW 2855` to export either capture.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 bsc1.z64 2855 1
python3 -B tools/check_vi_ri_cutoff.py bsc1.bin --check --rows
```

### VI_CURRENT and MI_INTR read cadence

VRC1 keeps the VCS1 observer at `0x801ea140`. `RUN 1584 00000001`
compares a dependent AND, an independent AND, and an adjacent Count
stamp after the same uncached LW. The branch and mask after the Count
close stay in the same slots. Each of eight warmed issue shifts has
last-old and first-new brackets and three independently sampled
pre-transition brackets. The line transition is always 190 to 192.
VI_CURRENT is also measured with the interrupt compare moved to 194.
The original parameter-zero VCS1 and #1585 remain available.
[VR4300 pipeline and interlocks, §§3.2.1 and 4.6](https://hack64.net/docs/VR43XX.pdf#page=61)

`RUN 1584 00000002` keeps the HVR1 scanout origin at physical
`0x560000`, with ordinary progressive NTSC vertical scanout and H_START
108. The H_END sweep covers 0, 32, 160, 320 and 640 pixels in both
orders. The poll loop uses the HVR1 adjacent Count/LW/Count body. Its
original deadline slots carry an iteration count and a bounded poll
limit. The guest stores samples after the edge. The independent MI
control uses the same loop with the line-192 interrupt latch as its
endpoint. The early and late starts are approximately +64 and +576
Count from the previous line edge. Actual apertures are recorded.

Default #2421 runs the transition controls at one shift. Default #2422
runs the empty and 640-pixel cases for both registers with an Expansion
Pak. Both require NTSC. The full sweeps use reciprocal fields and
additional phase, width and issue-age coverage. Programming, IRQ
acknowledgement and RI checks are outside the measured windows.

```sh
# Send RAW 1584 after either parameterized run.
python3 -B tools/scope_mailbox.py select accu64.z64 vrc-edge.z64 1584 1
python3 -B tools/scope_mailbox.py select accu64.z64 vrc-train.z64 1584 2
python3 -B tools/check_vi_register_cadence.py vrc-edge.bin vrc-train.bin --check
```

### VI CONTROL, CURRENT and WIDTH return timing

**#2454 VCP1** runs independent, aligned KSEG1 word loads from a copied
and prefilled KSEG0 worker. For the adjacent aligned pair,
`MFC0 Count; LUI; LW CURRENT; LW CONTROL; MFC0 Count` fits on one
32-byte instruction line. CONTROL is the VI status/control register
at physical `0x04400000`. Both loads use the same base, with distinct
destination registers. There are matching single-slot and all-NOP
bodies. The pair arms also exchange the register order or read the
same register twice, with 0, 1 or 4 intervening NOPs.

A 320-wide progressive NTSC beam runs either with closed H_START
and an empty V window or with an ordinary active window. The worker
records the previous and current half-line boundary, opens at a late
relative age on an ordinary visible-range line, and leaves VI
register writes to setup and restore. Both Count triplets resolve
the CPU-clock duration. Every result retains the register values,
raw RI snapshots and beam observations on both sides.

The shifted layout puts the adjacent pair's closing Count read on
the following instruction line. Pre- and post-capture tags verify
its warm or deliberately invalid starting state. In a separate
aligned arm, four uncached stores to adjacent RDRAM words replace
four NOPs before the aperture. A preceding Count stamp and the
opening triplet distinguish the prefix time from the measured VI
body. The settled words and neighboring guards verify the stores.

The single-slot measurements include CPU issue and return through
the closing Count read. The paired interaction subtracts both of
those costs using the matched NOP scaffold. The decoder requires a
common actual CPU phase and intersecting half-line-relative opening
ages across the four arms. The cartridge scores the full window and the matched pair interaction in CPU clocks.
The CPU brackets leave individual
bridge request and response timestamps unresolved.
[VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[§12.5.4, uncached transfers](https://hack64.net/docs/VR43XX.pdf#page=305) ·
[N64 RCP register reference](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)

`RUN 2454` uses the Default phase subset. `RUN 2454 00000001`
sweeps all six programmed phases. `RAW 2454` exports the packet.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 vcp1.z64 2454 1
python3 -B tools/scope_mailbox.py extract mailbox.bin vcp1.bin --rom vcp1.z64
python3 -B tools/check_vi_control_pair.py --json vcp1.bin
```

### VI posted write train across one cached load

**#2462 VWT1** runs a fixed 13-store sequence from warmed KSEG0 code on
NTSC. The three groups write offsets `04 08 14 18 1c`, `20 24 28` and
`2c 0c 30 34 00`. Within the sequence, the stores occupy slots
`0 4 8 10 12 15 17 24 32 42 46 48 50` starting at `0x801a6264`.
The feeder at `0x801a62c0` is either a NOP with the value already in a
register or a cached LW immediately feeding the store to V_START.
The LW at physical `0x1b0800` hits the resident line or replaces a
clean or dirty tag at `0x1b2800`. Both tags share a D-cache index. The
reciprocal control replaces all 13 MMIO stores with NOPs at their original
PCs while retaining the feeder and the Count and drain instructions.

The cartridge retires an empty vertical field before using 320-wide
progressive NTSC timings with H_START closed. CPU interrupts stay masked,
VI_INTR is 1023 and RI refresh stays enabled. Copies, stack operations
and tag preparation finish before the Count-phase gate. The worker
opens well after the rising refresh bank edge and retains beam and RI
samples on either side. The paired grade requires a common Count phase
and intersecting opening-age brackets.

A Count stamp follows each store group. Two resident cached stores
and another stamp follow the last group. One ordered VI_CONTROL LW
supplies its own return bracket and verifies the final CONTROL value.
The next stamp follows SYNC. Cache tags, exact VI register echoes and
the settled sink, victim and guard words are checked after the window.
The group intervals measure CPU progress through the writes. The
VI_CONTROL return includes the read latency and any outstanding drain.
The individual peripheral acceptance times remain unobserved.

The quiet NOP scaffold predicts 7, 6 and 13 Count to the three closes
for register or resident LW visits. Uncached stores and dirty writeback
can share the CPU write buffer. The manual describes its operation and
uncached read ordering. The VI adapter timing is measured on the console.
[VR4300 User's Manual §§4.9 and 11.3.2](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[§9.3](https://hack64.net/docs/VR43XX.pdf#page=254) ·
[N64 RCP register reference](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)

`RUN 2462` covers two Count phases with 32 visits in Default.
`RUN 2462 00000001` sweeps all six phases across 96 visits.
Use `RAW 2462` or the cold mailbox to retrieve the packet.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 vwt1.z64 2462 1
python3 -B tools/check_vi_posted_train.py cold-a/mailbox.bin cold-b/mailbox.bin
```

[Original-console and emulator qualification](qualification/timing-state.md#vwt1-vi-posted-write-train-across-one-cached-load)

### Sparse VI store admission and ordered read drain

**#2521 VSD1** and `RUN 2462 00000002` reuse the VWT1 image at
the same scratch PCs. Store positions 0, 4, 8, 10, 12, 15 and 17
appear in independent prefixes cut immediately after stores 5,
6 and 7. A closing Count triplet in each image resolves CPU clocks
at the cut. The NOP arms keep the first stamp and cut at the same
PCs. Differences between successive VI-minus-NOP cuts give the
extra CPU time exposed at stores 6 and 7.

The intact 13-store path keeps the two cached sink stores. It runs
register, hot LW and clean-miss feeds at gaps of 0, 1, 2 and 4
clocks before the original ordered VI_CONTROL read sequence.
A 64-clock gap supplies a drained reference. At each gap a separate
image closes immediately before the read. The intact image retains
the original single Count read there and uses a triplet at the return.
Matching issue and intact apertures gives the issue time, read
duration and total in CPU clocks. The packet also retains zero-gap
NOP read controls for each feed.

Both visits cover all six CPU phases, with the second reversing the
measurement order. H_START stays closed, DMA and SI are idle, and
Count is free running. The RI rising-edge bracket, valid cache tags,
VI and MI state and backing guards qualify each pair. These intervals
show CPU progress and return timing. VI service itself is empirical.
[VR4300 User's Manual §4.9](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[§9.3](https://hack64.net/docs/VR43XX.pdf#page=254) ·
[§11.3.2](https://hack64.net/docs/VR43XX.pdf#page=280)

The register NOP control has one 26-clock read in each three-phase
cycle. It anchors the guest's phase bands when the raw Count epoch
changes. The guest checks each prefix and its incremental excess,
then the issue, read and total intervals of every matched pair.

Use `RAW 2521`, or `RAW 2462` after parameter 2, and decode with
`python3 -B tools/check_vi_sparse_drain.py CAPTURE`.

#### Fixed-PC release sweep

`RUN 2521 00000001` starts with the forward visit and
`RUN 2521 00000002` starts with the reverse visit. Both visit all six
opening phases in both orders. The register-fed train keeps the
13 VI store slots and two cached sink stores at their original PCs.
The paired NOP train keeps the same cached stores. Both use one
fixed branch through a warmed NOP runway and issue the dependent
read at the original 64-clock arm's LW PC, `0x801a6440`.
The runway adds 9, 16, 24, 30–49, 56 or 64 CPU clocks before the
original pre-read stamp. MI_VERSION uses the same LW destination
and dependent consumer as VI_CONTROL.

The DPC phase sampler supplies a Count origin before the per-visit
cache setup. The worker gates and checks its timed opening against
that origin. It brackets RI BANK around the burst and matches
overlapping RI-relative opening ages for each group of paired reads.
The same VI geometry, target tags, interrupt checks, marked sink
words and backing guards qualify these visits.

VSD1 version 3 retains three independent timing endpoints in each
visit. A pair of Count samples immediately after the last cached
store resolves its completion aperture. A second pair resolves the
LW issue clock. A triplet after the dependent consumer resolves
completion and the total from the opening stamp. The single Count
sample immediately after the last VI store also gives a two-clock
bracket for that store's distance to the read's issue. A trailing
SYNC is timed before any trace stores. These are CPU aperture
measurements. See the [VR4300 write buffer §4.9](https://hack64.net/docs/VR43XX.pdf#page=120)
and [Count register §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164).

On NTSC hardware the VI_CONTROL read takes 52 CPU clocks at the
9-clock runway setting, then loses one clock for each added delay
until it reaches the phase-dependent 24–25 clock quiet band at
36–37 added clocks. MI_VERSION reaches its 13–14 clock quiet band
at 39–40 added clocks. An unrelated MI read therefore also sees a stall
after the VI train. The ROM scores the train interval, per-read and
total timing, and the phase-adjusted store-minus-NOP contrast.
Parameter zero and the #2462 parameter 2 alias use the version 2
scope described above.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 release.z64 2521 1
python3 -B tools/check_vi_sparse_drain.py CAPTURE --summary --check
```

### Posting across idle RCP targets

**#2468 MPT1** uses the VWT1 scratch entry with an independent
16-slot sequence starting at `0x801a6264`. A burst of 4, 5, 6, 8
or 16 adjacent stores ends at the same PC in every arm. Leading
NOPs hold the opening and closing stamps fixed. The 8- and
16-store crossover changes targets after store 4 or 5 in both
directions for VI_WIDTH and SP_STATUS, and for an uncached RDRAM
scratch word and VI_WIDTH. Separate visits read from either end of
each route. The all-NOP arm retains the same dependent read for
each target.

Homogeneous bursts repeat the current VI_WIDTH value, write a zero
action mask to SP_STATUS, MI_INTR_MASK or DPC_STATUS, or write a
marked value to the guarded scratch word or an idle DMEM word.
The DMEM word is restored after the scope. The test masks CPU
interrupts, keeps H_START closed through an empty vertical window,
and verifies the raw MI pending and mask bits, SP/DP status, idle
DMA state, and memory guards. It neither acknowledges pending bits
nor changes RI programming. The independent PAS1 case supplies the
[active PI command control](memory.md#pi-commands-following-a-posted-rdram-store).
[N64 RCP register definitions](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)

The Count triplet beginning at `0x801a62a4` brackets CPU progress
immediately after the final store. A second triplet follows the
dependent uncached read at `0x801a62c0`. The final Count stamp
follows SYNC. The triplets resolve CPU clocks for the issue and
readback intervals. The ROM compares each arm to the same-phase
read-only control with an intersecting rising-RI opening bracket.
The readback is an ordered CPU observation. The individual
peripheral acceptance times remain unresolved.
[VR4300 User's Manual §4.9, write buffer](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[§6.3.3, Count](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[§9.3, uncached ordering](https://hack64.net/docs/VR43XX.pdf#page=254)

Default uses two Count phases across the entire matrix. `RUN 2468 1`
sweeps all six phases and retains 816 visits. Use `RAW 2468` or a cold
mailbox ROM to export the packet.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 mpt1.z64 2468 1
python3 -B tools/check_rcp_mixed_posting.py cold-a/raw.bin cold-b/raw.bin
```

[Original-console qualification](qualification/timing-state.md#mpt1-mixed-rcp-register-posting)

#### MI and VI posted writes in the same window

Parameters 2 and 3 extend #2468 in reciprocal orders at all six
CPU phases. They hold the MPT1 sampler, warm 16-slot window,
right-aligned last SW, and ordered read PCs fixed. MI_INTR_MASK
receives zero action bits and VI_WIDTH receives 320, its current
value. The MI pending state and mask stay fixed through each
ordered-read visit. H_START stays closed and the RI edge brackets
qualify issue, read, and through-read comparisons.

Each of the 4-, 5-, 8- and 16-store groups has homogeneous, blocked,
and alternating schedules. For the 8- and 16-store mixed groups
the two targets have equal counts. The 5-store permutations all
use two VI and three MI stores. Both read destinations get their
own read-only control. CPU admission stalls can move between the
issue and readback brackets even when total time agrees.
[VR4300 User’s Manual §§4.9 and 9.3](https://hack64.net/docs/VR43XX.pdf#page=120)

Independent Cause visits compare a zero-action final mask store
with a real SP mask enable. The SP interrupt is already pending
on both arms and CPU interrupts remain masked. The observer uses
one CP0 Cause read without a preceding ordered MMIO read and
samples the original read slot or a later fixed offset. The ROM
verifies the final mask and IP2, restores the original SP pending
bit and MI mask, and exports the sampled Cause separately from
the ordered readback. Samples bracket CPU-visible delivery.
[VR4300 User’s Manual §6.3.6](https://hack64.net/docs/VR43XX.pdf#page=171)

Parameter 1 retains the original MPT1 matrix. Default adds the
8-store crossover and a focused Cause control to the original
two-phase checks. The decoder retains both read endpoints and
directional contrasts.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 miv.z64 2468 2
python3 -B tools/check_rcp_mixed_posting.py cold-a/raw.bin cold-b/raw.bin
```

[MI/VI console qualification](qualification/timing-state.md#mi-and-vi-posted-writes)

#### MODE and MASK writes within MI

**#2681 MMD1** reuses the MPT1 warmed store window and phase gate.
The CPU executes homogeneous, grouped and alternating writes to
`MI_MODE` and `MI_INTR_MASK`. MODE writes carry the current seven-bit
length with all action bits clear. MASK writes have zero action bits.
The fixture crosses an empty VI field, stops VI fetch, keeps DMA idle
and leaves RI refresh programmed as before. It checks that MODE,
pending interrupts and the interrupt mask retain their expected values.
[N64 RCP register definitions](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)

Each 4-, 5-, 8- and 16-store schedule has its own phase-matched
read-only controls. The 5-store mixed schedules use three MASK and
two MODE writes. The 8- and 16-store schedules use equal counts.
The gap sweep inserts one through eight idle slots between the two
four-store groups while keeping the last store PC fixed.
VERSION, MASK and MODE each get a separate dependent read.
The issue-only arm replaces that read with register operations.
The reported CPU-clock total includes the six fixed issue-to-read
stamp clocks. Comparisons use the same read endpoint and intersecting
refresh-opening brackets.
[VR4300 User's Manual §4.9](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[§9.3](https://hack64.net/docs/VR43XX.pdf#page=254)

A separate pair holds the SP interrupt latch pending with CPU service
disabled. The last store either enables its MI mask or has zero action
bits. One Cause read samples IP2 at a fixed offset from the normal
read slot before any ordered MMIO read. The test scores the phase-specific
delivery edge and verifies the final mask, Cause and pending latch
before returning the saved interrupt state.
[VR4300 User's Manual §6.3.6](https://hack64.net/docs/VR43XX.pdf#page=171)

Default uses the 8-store schedules and selected Cause taps in three
phase classes. Parameters 1 and 2 sweep all six phases in reciprocal
orders, including the gap sweep and finer Cause taps.
Use `RAW 2681` for the current packet or select a cold mailbox scope.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 mmd1.z64 2681 1
python3 -B tools/check_mi_mode_mask_drain.py forward/raw.bin reverse/raw.bin
```

[Original-console qualification](qualification/timing-state.md#mmd1-mode-and-mask-ordering)

### Posted VI words before a demand I-cache refill

**#2469 VIF1** pairs a warm and cold fall-through at `0x801a62a0`
after 0, 1, 4, 5 or 6 idempotent VI_WIDTH stores of 320. Every arm
executes the same instruction footprint and Count reads. The NOP arm
has the same addresses as both store placements. The last store slot
is `0x801a6298` in the adjacent arm and `0x801a6280` in the six-NOP
gap arm. The opening triplet begins at `0x801a6240` and the single
pre-boundary Count read is at `0x801a629c`.

The installed worker prefills its instructions and invalidates either
the successor or an otherwise unused line in the same page. It records
the predecessor, successor and following tags before and after the
measurement. From the final phase gate through the ordered return
stamp all live data is in registers. VI_CONTROL is read at
`0x801a62bc`, with a dependent use before its closing triplet. The
worker takes the pre-boundary and first successor stamps even on a
cold line. A fetch interlock can already affect the pre-boundary
instruction, since fetch precedes execution.
[VR4300 User's Manual §4.6.3, instruction cache busy](https://hack64.net/docs/VR43XX.pdf#page=108) ·
[§4.9, write buffer](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[§6.3.3, Count](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[§11.3.3, I-cache refill](https://hack64.net/docs/VR43XX.pdf#page=282)

The test uses VWT1's closed horizontal aperture and normal enabled
refresh, with an empty vertical window to isolate scanout memory
traffic. It records the actual RI edge bracket, both beam readings,
raw MI and Cause.IP2, and setup, live and restored VI registers.
The original CONTROL value and register state are restored without
issuing a VI acknowledgment. The independent VWT1 and PWI1 fixtures
cover the original VI sequence and posted RDRAM words.

The ROM scores absolute CPU clocks to the first successor stamp and
through ordered readback, as well as the separate read window and
same-phase cold-minus-hot effects after subtraction of the NOP pair.
The single pre-boundary stamp is retained in raw half-rate Count.
These observations distinguish where latency appears on the CPU
path. They leave the exact overlap between RDRAM transfer and VI
write service unresolved.

Default and `RUN 2469 00000001` both visit all six phases for every arm,
first in forward order and then in reverse. The reference is the
worker's three-read Count gate after the bracketed RI BANK transition.
The opening stamp and Count half identify the realized phase, and
each quartet requires intersecting refresh-age intervals.

Use `RAW 2469`, a saved failure trace or a cold mailbox to retrieve
the VIF1 packet. It retains version 1, a 324-byte big-endian header
and 140 bytes per row. The header's words at offsets 12, 16 and 28
give the expected row count, captured row count and profile.
Default declares 216 rows and profile 0, for a complete payload of
30,564 bytes. Profile 1 declares the same row count. The decoder also
accepts archived Default packets with 72 expected rows and phases
0 and 3. The first six words of a row are visit, plan, store count,
gap, cold-successor flag and guard flags. Word 10, counted from zero,
holds the phase. Each six-phase visit has 108 rows ordered by store
plan, phase, then warm or cold successor. Visit 0 follows this order
and visit 1 reverses it. Absolute windows and matched NOP comparisons
retain their per-phase measurements.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 vif1.z64 2469 1
python3 -B tools/check_vi_posted_ifetch.py cold-a/raw.bin cold-b/raw.bin
```

[Original-console qualification](qualification/timing-state.md#vif1-vi-posting-and-a-demand-i-cache-refill)

### VIF1 final store-to-boundary sweep

`RUN 2469 00000002` moves a four-store train through every gap from zero
to six instructions before the pre-boundary Count stamp. A second
schedule pins the first three stores at `0x801a6274` through
`0x801a627c` and moves the fourth through the same final store PCs.
Both schedules use the same gap-six placement. A no-store arm
and a single-store sweep retain the matching warm and cold controls
at all six opening phases in both traversal orders.

The worker image, instruction count, late VI aperture, boundary
and ordered readback PCs are the same as in the original schedules.
Only the selected store slots replace NOPs. The decoder keeps the
actual opening phase, the exact store PCs, the predecessor and
boundary Count intervals, and the CPU-clock successor and read
windows. It reports the fixed-first-three minus whole-train
difference at the same final store PC with an intersecting RI
aperture. Parameters zero and one retain the original schedules and
timing bounds.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 vif-spacing.z64 2469 2
python3 -B tools/check_vi_posted_ifetch.py --json mailbox.bin
```

### VIF1 taken branch to a demand refill

`RUN 2469 00000003` compares sequential fetch and a taken non-linking branch
to the same 32-byte line at `0x801a62a0`. Both paths have the same
number of instruction slots between the opening triplet and the
successor. The branch at `0x801a6498` skips a resident fallthrough
line. The sequential path places the last store at the same issue
distance from the target as the branch's delay slot, the slot before
the branch, or one slot earlier. Each path has its own NOP controls.
The worker installs and warms the complete image, invalidates either
the target or a dummy line, then checks the branch, fallthrough and
target cache tags. The final phase gate, stores and stamps use only
registers through the ordered VI_CONTROL read at `0x801a62bc`.
[VR4300 User's Manual §4.2, branch delay](https://datasheets.chipdb.org/NEC/Vr-Series/Vr43xx/U10504EJ7V0UMJ1.pdf#page=94) ·
[§4.6.3, instruction cache busy](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=108) ·
[§11.3.3, I-cache refill](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=282)

The one-store train writes WIDTH. The four-store train adds three
fixed earlier writes to ORIGIN, X_SCALE and Y_SCALE. Their initial
and final readbacks witness each store. VI crosses an empty field
before the fixture stops scanout. H_START stays closed, V_START
stays empty, and normal RI refresh stays enabled. Both paths use
the same programmed VI state and overlapping openings at the
requested issue phase. [VI register map](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)

The packet keeps the predecessor Count
stamp, first successor stamp, ordered read and total. The decoder
pairs each hot/cold train with the NOP arms of the same path and
also reports the difference between the two NOP-relative effects.
The ROM checks the absolute timing windows, each signed
NOP-relative effect and the equality of those effects across paths
with a shared opening aperture.

The six-phase scope uses both visit orders. Compact Default #2528
checks the same schedules at phases 0 and 3 in both orders. The
original VIF1 schedules are available through #2469 parameters
zero through two.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 vif-redirect.z64 2469 3
python3 -B tools/check_vi_posted_ifetch.py --json mailbox.bin
```

[Original-console qualification](qualification/timing-state.md#vif1-taken-branch-parameter-3)

### VIH1 posted VI stores with hot data loads

**#2469 parameter 5** uses the VIF1 sequential successor at `0x801a62a0`
with VI stopped and both visible windows closed. The two prior writes use
X_SCALE and Y_SCALE at slots −4 and −2. An optional write at slot 0
updates WIDTH. The ALU, independent LW, and adjacent load-to-store
schedules provide identical store values. The three cached reads at
−5, −3, and −1 come from one clean D-cache line. The shorter arms
retain one or zero prior writes, with and without the slot-zero store.
A separate arm isolates one write at −2 and one D hit at −1 against
the same hit without the write.

Slot +1 is an independent ALU operation. The first closing Count stamp
is at +2 and the following triplet resolves its Count half. Both warm
and cold arms use the same ordered VI_CONTROL read. The worker verifies
all written and untouched VI words, the load operands, the ALU result,
and instruction and data tags. It primes the instruction row by a
fixed uncached read after the RI BANK edge, outside the measured
interval. The shared DPC sampler supplies the CPU/RCP phase origin for
the six opening residues. The RI bracket checks the separate refresh
aperture.

The ROM scores the opening-to-successor and ordered-read spans in CPU
clocks for every phase. Matched quartets separately check the change on
the warm path and the change in cold-minus-warm cost. The two traversal
orders retain every interval, even when the result row reports a
mismatch.
[VR4300 pipeline interlocks and write buffer](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=106) ·
[Instruction cache refill](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=282)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 vih1.z64 2469 5
python3 -B tools/check_vi_posted_ifetch_hot.py --check mailbox.bin
```

[Original-console qualification](qualification/timing-state.md#vih1-posted-vi-stores-with-hot-data-loads)

### Posted-store widths to scratch memory

**#2470 PSW1** issues aligned SB, SH, SW or SD from an installed and
prefilled KSEG0 worker at `0x801a6000`. Its 16 fixed instruction
slots begin at `0x801a6264`. Every store slot has the same
eight-byte-stride address for all widths. Shorter trains occupy
the last slots, keeping the final destination common. The RDRAM
addresses are in one 2 KiB page starting at physical `0x1b0a00`.
The halted SP DMEM arm has the same low address bits at
`0x04000a00`. The scratch spans have two guard words at each end.

RDRAM covers 0, 1, 3, 4, 5, 6, 7 and 16 stores. DMEM covers
0, 1, 4, 5, 7 and 16. The RDRAM 5-, 7- and 16-store mixes replace
the first SW with SD or the first SD with SW. Independent 5- and
16-store SW/SD pairs, with their empty controls, substitute NOP
at the SYNC PC in each memory. All comparisons share one installed
layout. The opening phase uses the same rising RI bracket as VWT1.

The issue triplet begins at `0x801a62a4`, immediately after the last
store slot. SYNC or NOP at `0x801a62c0` and the following triplet
provide a separate window. A dependent uncached LW from the
last destination at `0x801a62e0` provides the ordered CPU readback.
No sample stores, stack accesses or code changes enter the timed
path. The VR4300 manual describes four address entries with up to a
doubleword per entry and specifies a single data cycle for ordinary
1–4-byte writes versus a block request for an aligned doubleword.
It specifies SYNC as a NOP. The N64 service at each width is measured
by the qualified comparisons.
[VR4300 User's Manual §4.9](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[§12.6.3, processor write requests](https://hack64.net/docs/VR43XX.pdf#page=309) ·
[§16, SYNC](https://hack64.net/docs/VR43XX.pdf#page=524)

RDRAM writes check the modified lanes and every untouched byte.
DMEM checks its full-word effect for SB and SH and the upper word
of SD, with the other word untouched. #1262 independently exercises
SP access width behavior. The scope saves and restores the entire
DMEM span and the original VI settings, keeps H_START closed
with an empty vertical window, and preserves interrupt state.
No partial stores target device registers.
[SP access-width fixture](../src/memory/memory_bus.c)

The ROM grades absolute issue, SYNC and ordered-read clocks, the
matched NOP excess, width and first-store contrasts, and the
7-to-16 issue slope. It also checks identical timing for the
same-slot SYNC and NOP pairs. Default runs the full arm matrix at
two launch phases. `RUN 2470 1` uses all six. The packet retains
all Count stamps, readback, settled words and guards, RI and
beam samples, and code tags. Use `RAW 2470` or a cold mailbox.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 psw1.z64 2470 1
python3 -B tools/check_posted_store_widths.py cold-a/raw.bin cold-b/raw.bin
```

[Original-console qualification](qualification/timing-state.md#psw1-posted-store-widths)

### Store width and the next CPU read

**#4061 SWR1** uses a warmed KSEG0 worker with a fixed NOP, SW or
SD slot. The aligned target is halted SP DMEM or a primed RDRAM
row. An independent KSEG1 LW to MI_VERSION or to a separate RDRAM
bank follows after zero to 16 cached ALU instructions.
In each matched visit the LW and its ALU replacement
use the same PC. The next slot consumes their result. Padding after
that dependency keeps the timed footprint and closing PC fixed.
The route from the opening Count triplet to the closing triplet has
no intermediate timer, barrier, stack or trace accesses.

The guarded DPC Count origin rotates the opening through three RCP
phases and both Count halves. With VI stopped after an empty field,
the worker brackets a rising RI BANK transition before separately
priming the peer and sink rows. A displaced peer-row primer provides
the read-only control. The test verifies the RI aperture, cached code
tags, both primer values, the successor result, both settled words
and four guards. SW to either sink writes the low register half.
SD publishes the upper half in the first word, and the second word
receives the low half in RDRAM.

The signed interaction is the combined span minus the store-only and
load-only spans plus the ALU-only span, in CPU clocks at the same
opening phase. The bus protocol describes one write address and two
outgoing data cycles for an aligned SD. The fixture measures when the
CPU can complete the successor path. Individual SysAD signals are
outside the observation. [VR4300 User's Manual §§12.6.2–4, 12.7.2](https://hack64.net/docs/VR43XX.pdf#page=306)

`RUN 4061 1` and `RUN 4061 2` traverse the MI_VERSION and peer-RDRAM
matrix in opposite orders. Selectors 3 and 4 replace peer RDRAM with
guarded disjoint IMEM, and 5 and 6 use halted SP_STATUS. Each pair
retains the ALU-only, store-only and MI_VERSION controls. The SP
fixture verifies the status word and restores the three seeded IMEM
words. Version 3 of the raw packet records the initial and final
SP_STATUS and the saved, seeded and restored IMEM words.

Default retains the original transition neighborhoods and adds both SP
successors at gaps 0 and 5 for DMEM, and 0 and 13 for RDRAM. The ROM
scores exact absolute spans, signed interactions and the open-versus-closed
read contrast at each matched phase.

The table gives the first gap with zero interaction at every phase.

| Store | MI_VERSION | Open RDRAM | IMEM and SP_STATUS |
| --- | ---: | ---: | ---: |
| DMEM SW or SD | 9 | 6 | 6 |
| RDRAM SW | 15 | 12 | 12 |
| RDRAM SD | 16 | 13 | 13 |

IMEM takes six clocks longer than SP_STATUS throughout the sweep,
and the two SP successors have identical interaction curves. Although
each phase's first zero arrives three slots earlier than for MI_VERSION,
every constant shift leaves an active part of the curve unmatched. The
one-clock residuals at a three-slot shift follow the reference and
successor slot phases. Open RDRAM has the same first zeros as the SP
reads and matches MI_VERSION at a three-slot shift throughout the
shared grid. The CPU-visible interaction leaves the point of CPU-side
acceptance and the contribution of downstream backpressure unresolved.

At gap 16, selectors 3–6 pair each read-only arm with a version that
first uses the value after the closing Count triplet. The read takes
10–11 clocks for MI_VERSION, 21–22 for SP_STATUS and 27–28 for IMEM
relative to the same ALU sham. Consuming the word in the adjacent slot
adds one clock for all three ports. These costs measure CPU-visible
response in the read-only fixture. The first zero in the store/read
matrix measures where a prior store stops extending that path.
[Phase-matched spans and first sampled zero interactions](../tools/check_sysad_width_read.py)

#### Posted word across unrelated endpoints

**#4061 SWE1** extends the fixed cached SWR1 worker in selectors `0x0f`
and `0x10`. The reciprocal orders sweep zero through twelve independent
slots and a 64-slot control. The unchanged PIF word, stopped VI_WIDTH,
halted SP_PC, DMEM and primed uncached RDRAM each use the same SW at
`0x801a631c`. MI_VERSION, DPC_CLOCK and VI_WIDTH are independent load
addresses. The VI_WIDTH, DMEM and RDRAM visits also check the newly
written word through a same-address readback. A separate pre-drained
control issues and settles the same store before entering the worker.

Each phase has a prefix visit that closes just before the LW, a read
visit that closes immediately after retirement at selected gaps, and
a visit that consumes the result. The clock triplets bracket these
cuts without adding any instructions to the tested SW-to-LW interval.
The matched two-slot case replaces both ALUs with MFC0s. The prefix
measures one extra CPU clock in that case, so the quiet successor
baseline uses the resulting arrival phase. The traces retain the DPC
Count origin, both CPU Count halves, RI BANK brackets, full load and
dependent results, and the early SI_STATUS and eventual raw MI.SI
witness for PIF writes. DPC_CLOCK uses a 24-bit forward interval for its
value check. [VR4300 User's Manual §§6.3.3, 12.6.2–4, 12.7.2](https://hack64.net/docs/VR43XX.pdf#page=306)

The ROM scores exact CPU spans in the guarded fixture. A single posted
word follows the later of the quiet load path and an occupied timing
floor indexed by SW phase. The RDRAM store extends the observed floor
by six CPU clocks for all three external read selections. The PIF and
DMEM adjacent two-word arms contribute fixed prefix, data and quiet
endpoint checks. Their early return times are independent holdouts.
The prefix proves where the CPU reaches the next instruction in the
absence of an uncached load. The full read spans and public SI state do
not expose individual internal bus grant or sampling cycles.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 swe-forward.z64 4061 0xf
python3 -B tools/scope_mailbox.py select accu64.z64 swe-reverse.z64 4061 0x10
python3 -B tools/check_sysad_endpoint_crossing.py mailbox.bin --check
```

### Uncached successor width after a posted word store

**#4067 SRD1** extends the SWR1 cached worker with a fixed NOP or SW to
halted DMEM or to a primed RDRAM row. The independent successor is an
ALU sham, LB, LHU, LW, LWU or LD of the same guarded eight bytes of an
open peer RDRAM row. At each gap the opcode patch uses one common
cached PC and the next slot consumes the result. The packet keeps all
64 destination bits and both data guards. Signed LB and LW use the
negative high word and distinguish their result from the zero-extended
LHU and LWU. [VR4300 User's Manual §17.3](https://hack64.net/docs/VR43XX.pdf#page=553)

The guarded DPC Count origin supplies the three RCP phases and the two
Count halves. Each opening is checked against a fresh rising RI BANK
bracket before the warmed worker enters the timed slots. VI is stopped
after an empty field. The only timed changes are the fixed SW slot,
the width-selected read/use slots, and an independent MI_VERSION read
or register sham two slots after the first LW or LD. The read and its
consumer precede that MI slot, so the first read's measured delay
determines the inferred MI issue phase. An ALU plus MI arm checks the
case where the MI request itself is the first successor to the store.
[VR4300 User's Manual §§12.6.2 and 12.7.2](https://hack64.net/docs/VR43XX.pdf#page=306)

The ROM grades the absolute spans and the signed store-plus-read
interaction against the same-phase ALU, store-only and read-only
controls. It grades MI_VERSION separately at the phase inferred from
the paired no-MI span. Selectors `1` and `2` run the peer-RAM widths
in reciprocal order. Selectors `3` and `4` use disjoint halted IMEM
for the independent LW timing control. Aligned local IMEM LD can hold
the CPU, as the dedicated #1298 terminal scope shows. Default uses
a representative adjacent, transition and drained cut for each
store target and retains both following-MI endpoints.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 srd1.z64 4067 1
python3 -B tools/check_sysad_successor_width.py mailbox.bin --check --json decoded.json
```

[Original-console qualification](qualification/cpu.md#srd1-uncached-successor-width-after-a-posted-word-store)

### Paired stores and CPU read admission

**#4061 SWP1** brackets two adjacent independent SW slots with the
same Count phase gate as SWR1. Each slot is either a KSEG1 SW or a
NOP. The destinations are separate aligned 64-bit words. Two RAM
destinations share a primed row. DMEM destinations use halted SP.
The second store PC stays fixed. For each gap the successor LW to
MI_VERSION or SP_STATUS and its ALU sham use the same PC, with
padding elsewhere in the straight-line body to keep the closing
triplet fixed. The first result dependency follows the successor.
[VR4300 User's Manual §§12.6–12.8 and figures 12-26/27](https://hack64.net/docs/VR43XX.pdf#page=307)

All six openings use the guarded DPC origin and retain both Count
triplets. The worker observes a rising RI BANK with stock refresh
enabled and VI stopped after an empty field, then primes the RAM
rows. The guest checks the refresh aperture, prewarmed code tags,
both primers, the successor value and both settled 64-bit words.
It checks the untouched words in both possible sinks and restores
the saved DMEM and VI state.

The comparison uses the read-minus-ALU span for each store arm.
Subtract the same span from the empty train for the net occupied
cost, or subtract either single-store span to isolate the paired
increment at the same measured opening phase. The ROM grades
each absolute span and these increments after checking that the
BANK age brackets intersect. The Count intervals measure read
admission as seen by the CPU. They leave the separate outgoing
address and data-bus transitions unresolved.

`RUN 4061 7` and `RUN 4061 8` sweep the two same-sink orders in
reciprocal traversal. `RUN 4061 9` and `RUN 4061 0a` sweep the two
mixed orders. Each route steps through the corresponding transition
neighborhoods and includes a 48-slot quiet control. Default and
parameters 1–6 continue to use the single-store SWR1 body.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 swp1.z64 4061 7
python3 -B tools/check_sysad_paired_store.py --check --json swp1.json forward/mailbox.bin reverse/mailbox.bin
```

[Original-console qualification](qualification/cpu.md#swp1-paired-store-read-admission)

### Store trains and CPU read admission

**#4061 SWC1** keeps the successor at `0x801a647c` and sweeps zero
through five consecutive KSEG1 stores to guarded words in halted DMEM
or one primed RDRAM row. Earlier pad slots are independent ALUs. Moving
the train within the pad sets the gap after its last store. Four cold
selectors cover both sinks in both orders. The gap grid includes zero,
one and two clocks, adjacent cuts around each release boundary, and an
80-clock control.

Independent visits close their Count triplet just before the successor,
after the successor, after its dependent consumer, or after a later
common MI_VERSION load and use. The initial successor is ALU,
MI_VERSION, SP_STATUS or a warmed D-cache hit. The timed image contains
only the opening and closing stamps. At gap two, a separate arm replaces
the two ALUs with `LUI` and `ORI` that form the successor address.

The guarded DPC origin establishes all six opening phases. The worker
warms the code and resident D line, crosses a rising BANK, primes both
RDRAM rows, and checks the same quiet interval after closing. The ROM
grades the settled payload and guards, returned values, phase and
absolute spans. It also subtracts the matched store-only cut and looks
up the isolated successor at the resulting CPU phase. The resident hit
and ALU pay no additional delay after that subtraction. A later
MI_VERSION read can still pay for the train after either of those arms.
The same later read follows the isolated three-phase return pattern
after a preceding uncached read and use.

The store-only cut gains one or two CPU clocks at depth five. The
table gives gap-zero read excess after subtracting that cost and the
isolated successor, followed by the first zero gap across phases.
The zero brackets retain the preceding positive clock for each
rotation with the last nominal SW kept in phase.

| Sink | Depth | MI_VERSION excess | SP_STATUS excess | First zero MI / SP |
| --- | ---: | ---: | ---: | --- |
| DMEM | 1 | 8–9 | 4–6 | 8–9 / 5–6 |
| DMEM | 2 | 18 | 15 | 17–18 / 14–15 |
| DMEM | 3 | 27–29 | 24–25 | 27–28 / 24–25 |
| DMEM | 4 | 36–38 | 33–35 | 36–37 / 33–34 |
| DMEM | 5 | 45 | 42 | 44–45 / 41–42 |
| RDRAM | 1 | 14–15 | 10–12 | 14–15 / 11–12 |
| RDRAM | 2 | 30 | 27 | 29–30 / 26–27 |
| RDRAM | 3 | 45–47 | 42–43 | 45–46 / 42–43 |
| RDRAM | 4 | 60–62 | 57–59 | 60–61 / 57–58 |
| RDRAM | 5 | 75 | 72 | 74–75 / 71–72 |

Two address-building instructions give the same read spans as two
independent ALUs at the same cuts. Aligning the first SW and adding
back the store-only cost gives a regular series of read endpoints
through depth five. A serialized model with 10.5 clocks per DMEM word
or 16.5 per RDRAM word fits those endpoints within half a CPU clock.
The fifth-SW stall is compatible with a finite FIFO. The measured
completion spans leave internal occupancy and the separate outgoing
address and data edges unresolved. The processor specification
describes four outgoing entries and one read reference. It guarantees
an empty outgoing buffer at uncached read completion.
[R4300 specification §5.7](https://ultra64.ca/files/documentation/silicon-graphics/SGI_R4300_RISC_Processor_Specification_REV2.2.pdf#page=35) · [R4300 specification §7.6.1](https://ultra64.ca/files/documentation/silicon-graphics/SGI_R4300_RISC_Processor_Specification_REV2.2.pdf#page=64)

Selectors `0x0b` and `0x0c` cover DMEM, and `0x0d` and `0x0e`
cover RDRAM. The compact Default row uses SWR1.
[Original-console qualification](qualification/cpu.md#swc1-store-train-read-admission)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 swc1.z64 4061 b
python3 -B tools/check_sysad_store_capacity.py forward/mailbox.bin --check --reciprocal reverse/mailbox.bin --json swc1.json
```

### CPU read-to-store handback

**#4062 SRW1** times a cached straight-line caller that reads
MI_VERSION or halted SP_STATUS and then issues an independent
KSEG1 SW to a primed RDRAM row or halted SP DMEM. Cached ALU
shams replace either instruction. The first load moves to
leave 0–8 or 48 ALU slots before the fixed store PC. A second
MI_VERSION load observes queued work immediately after the
store or after 48 ALU slots. Moving the witness within the
padding preserves the total instruction count and closing PC.
Both loads provide checked data. The store address and value
are independent of the first load.
[VR4300 User's Manual §12.7.3, figure 12-27](https://hack64.net/docs/VR43XX.pdf#page=323)

The guarded DPC origin selects all six launch residues. The
worker brackets a rising RI BANK with VI stopped after an
empty field. The two Count triplets enclose the full caller.
The same body with an ALU in the witness slot measures the
first load's standalone cost. Adding that cost to its launch
residue selects a no-first-load control at the inferred store
issue phase. The four-arm contrast subtracts the store-only
and read-only spans from the combined span and adds back
the sham. The early and delayed witness contrasts show how
long the store affects the subsequent CPU read. The packet
records CPU-visible spans and the BANK bracket.

`RUN 4062 1` and `RUN 4062 2` sweep reciprocal orders. Default
keeps a smaller selection at all six phases. Use `RAW 4062`
or a cold mailbox for the per-arm timings, load and settled
words, and phase and cache witnesses.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 srw1.z64 4062 1
python3 -B tools/check_sysad_read_write.py --check --json srw1.json forward/mailbox.bin reverse/mailbox.bin
```

[Original-console qualification](qualification/cpu.md#srw1-phase-matched-cpu-read-to-store-handback)

#### RAM word, doubleword and clean fill handback

Selectors `4062 3` and `4062 4` retain the halted DMEM SW,
MI_VERSION witness and reciprocal SRW1 schedule. They use the
same store, witness and Count PCs with 0–5 or 48 ALU slots
between the first read and SW. At each gap the first read
and its ALU control also share a PC. The read is MI_VERSION,
SP_STATUS, uncached RAM LW or LD, or cached LW at byte 0 or
12 of the same RAM line in the hit and clean fill states.
The two uncached widths use the same aligned address.

The copied worker writes back and invalidates the chosen D
index before the BANK anchor. The hit arms seed it with a
cached read. The tag snapshots check the invalid-to-resident
fill, resident hit and uncached cases. The final RAM primer
opens the same row for every arm. The RAM payload, both LD
halves, settled DMEM and their guards remain checked. The
timed path retains the original DPC Count and RI BANK
references. It offers the store independently of the load
value. [VR4300 User's Manual §§11.3.2, 12.6.8 and 12.7.3](https://hack64.net/docs/VR43XX.pdf#page=280)

The isolated RAM word takes 32 / 32 / 31 clocks beyond the
ALU sham by first-read residue. The doubleword and either
clean fill take 33 / 34 / 33 clocks. A cached hit adds zero.
Uncached and hit arms also have zero store interaction
throughout, after reindexing to the inferred store phase.
Both offsets give the following clean-fill interactions.

| Gap before DMEM SW | Early MI_VERSION | MI_VERSION after 48 further slots |
| --- | --- | --- |
| 0 | 1 / 3 / 3 | 3 / 3 / 3 |
| 1 | 1 / 2 / 2 | 1 / 3 / 3 |
| 2 | 1 / 0 / 0 | 0 / 1 / 1 |
| 3–5 and 48 | 0 / 0 / 0 | 0 / 0 / 0 |

The no-store arm with a single NOP before the immediate
MI_VERSION read adds 2 / 0 / 0 clocks at gap zero after
subtracting the two isolated read costs. A separate arm
puts the MI_VERSION LW directly after the first load and
measures 2 / 1 / 1 clocks of excess for either fill.
Other first reads have zero excess in that adjacent arm.
The later store witness retains a three-clock penalty in
all phases at gap zero. These are CPU-visible intervals.
The first critical word, full line completion and SysAD
direction changes are outside the individual observations.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 srw-fill.z64 4062 3
python3 -B tools/check_sysad_read_write.py --check --reciprocal forward/mailbox.bin reverse/mailbox.bin
```

#### Successor ports and store widths after a clean fill

Selectors `4062 5` and `4062 6` use the same sampler and DPC
Count reference in reciprocal order. The first slot is an ALU
sham, a cached LW hit, or a clean cached LW or LD miss at byte 0
of the same line. The second operation uses the fixed store
slot. It reads MI_VERSION, halted SP_STATUS, or an uncached word
in the other primed RAM bank. The store arms send SW to DMEM
or SW or SD to that other bank. The RAM read and store use
disjoint words. Both MI_VERSION observation positions, including
the 48-slot delayed witness, separate posting from subsequent
read service.

Gaps 0–3 and 48 cover both halves of each of three launch phases.
The source tag, both LD halves, read and prime words, settled
store words, and guards are checked. The RAM SD writes zero in
its upper word and the SW pattern in its lower word. The
opening and closing Count triplets bracket each complete span,
and comparisons require overlapping RI BANK apertures at the
reindexed issue phase.

The ALU-only span takes 108 clocks. With no fill, the three
successor residues give these complete spans.

| Second operation | Complete span by slot phase |
| --- | --- |
| MI_VERSION LW | 120 / 120 / 119 |
| SP_STATUS LW | 130 / 131 / 130 |
| Other-bank RAM LW | 141 / 141 / 140 |
| DMEM SW, early MI_VERSION | 128 / 128 / 129 |
| Other-bank RAM SW, early MI_VERSION | 134 / 134 / 135 |
| Other-bank RAM SD, early MI_VERSION | 135 / 136 / 136 |
| Either store sink, late MI_VERSION | 120 / 119 / 120 |

Both misses add 33 / 34 / 33 clocks by first-read phase in
the isolated arm. The hit adds zero. After either miss, a
two-clock read hold or a three-clock store hold, each reduced
by the intervening slots, predicts every measured span when
using the target's no-fill service at the delayed phase.
The three read ports agree on the hold despite their different
return costs. SW and SD agree on the hold despite their
different early RAM witness costs. The common hold supports
a CPU-side constraint in this fixture. These intervals leave
the individual SysAD pin transitions unresolved.
[VR4300 User's Manual §12.7](https://hack64.net/docs/VR43XX.pdf#page=321)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 srw-ports.z64 4062 5
python3 -B tools/check_sysad_read_write.py --check --reciprocal --json ports.json forward/mailbox.bin reverse/mailbox.bin
```

#### Implicit dirty replacement before an independent read

Selectors `4062 7` and `4062 8` require NTSC and the Expansion Pak.
Both use SRW1's original opening, cached LW and successor PCs in
reciprocal visit orders. The demand address stays fixed. The victim
has the same D-cache index and a different physical tag, in a
different RDRAM bank from the demand. The clean and dirty arms cache
the same victim data. The dirty arm stores the same word back into
that cached line. Both arms then write a marker to the uncached
backing before priming the RAM rows. The invalid arm leaves the cache
index empty, and the hit arm caches the demand instead.

The measured window has an ALU sham or the demand LW and an
independent read in the original store slot. The successors are
MI_VERSION, halted SP_STATUS, open-row RDRAM in a third bank,
and a primed row that shares the victim's bank. The guest checks
the D tags, first-load value, successor value and primer words.
After draining, only dirty replacement must have replaced the marker
with the cached victim word. It checks the rest of the victim line
and both backing guards as well. The DPC Count origin selects all
six opening phases, and the fresh RI BANK bracket covers the
opening and closing Count triplets while VI is stopped.

The hit adds zero isolated clocks. Invalid, clean and dirty misses
all add 33 / 34 / 33 clocks by first-load issue phase. Charge each
state its own measured isolated increment and reindex the successor
by that increment. Invalid and clean have the same follower spans,
including the two-clock effective hold for an immediately adjacent
read. Dirty replacement changes all four followers. The local MI
read fits a 29-clock effective hold and the halted SP and disjoint
RAM reads fit 26 clocks, reduced by the intervening gap in each case.
The victim-bank follower fits the 26-clock hold plus a different
row-service profile. At the drained gap of 48, only the victim-bank
read retains an excess, 10 or 11 clocks depending on phase.
The ROM checks the absolute spans and the contrasts against
phase-reindexed ALU controls in overlapping BANK apertures.

The MI_VERSION delay puts part of the effect before ordinary
external RAM service. The persistent victim-bank excess is
consistent with the writeback turning that bank away from the
follower row. Equal isolated spans still allow the early parts of
the fill and writeback to overlap. The observations establish
CPU-visible timing, without identifying the order of individual
SysAD pin transitions.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 srw-victim.z64 4062 7
python3 -B tools/check_sysad_read_write.py --check --reciprocal --json victim.json forward/mailbox.bin reverse/mailbox.bin
```

#### Allocating demand after older DMEM posts

#4062 selectors `0x0f` and `0x10` sweep the same cases in opposite
orders on NTSC with the Expansion Pak. They reuse the conflicting
victim at physical `0x404a40`, the demand at `0x1b0a40`, the
three bank primers, and the warmed SRW1 Count worker. The DPC origin
selects all six CPU opening phases. A fresh rising RI BANK bracket
guards each visit with VI stopped and refresh enabled.

Zero, two, three or four uncached SWs go to distinct guarded DMEM
words. They issue immediately before the cached LW or allocating SW
at `0x801a63c0`. The spaced control places the last SW 48 slots
before the same demand PC. All unused post slots are warm ALU
instructions. The hit and conflicting-tag arms use the same demand
data. The clean and dirty conflicting lines contain the same cached
words and start with the same backing marker. The dirty arm modifies
the cache state by storing the existing word.

The store-only cut substitutes a Count triplet at the demand PC to
measure the realized approach to that slot. The recovery arm consumes
the LW result and measures through the late closing triplet. The SW
uses the same warm instruction route and closing triplet. Separate
visits add a dependent consumer of MI_VERSION or halted SP_STATUS
after the demand. Subtract each arm's isolated span before comparing
the follower. A no-demand ALU control times the older posts with and
without the same register reads.

The ROM audits the I and D tags, Count and BANK brackets, posted
words, both cache lines and the guards. It reads the incoming
line's backing and cached result after the closing triplet, before
variable-index report accesses can evict the dirty merger.
The timing grade checks the fixed demand cut, the full spans by phase,
and matched contrasts for clean versus dirty, LW versus SW, and
adjacent versus spaced posts.

The store-only cut takes 80 CPU clocks in every arm. Adjacent posts
add 15 clocks for two posts, 24–25 for three, and 33–35 for four to
first miss recovery. Those costs are the same for LW and SW and for
clean and dirty misses. SW allocation recovers three clocks later
than LW for each phase. Spaced posts match the zero-post controls.
The hit's isolated spans also match the zero-post controls.

After accounting for the isolated recovery and the local read's issue
phase, the clean miss adds no follower hold. Dirty LW adds 27 clocks
for MI_VERSION or 24 for SP_STATUS. Dirty SW adds 24 or 21 clocks
respectively. The three-clock difference in first recovery is absent
at the close of the dirty follower runs.

The sham register reads measure the effective full-drain wait from
their own issue slot. At two, three and four posts their reindexed
MI holds span 15–17, 25–26 and 34–36 clocks. The miss pays almost
the same cost before first recovery, with no separate dirty penalty
at the two-to-three boundary. A refill waiting behind the older
transactions and an earlier admission whose transfer waits behind
those same transactions can produce the same CPU-visible spans.
The test cannot distinguish those internal schedules.
[VR4300 User's Manual, §11.3.2](https://hack64.net/docs/VR43XX.pdf#page=281) ·
[R4300 specification, §§5.4 and 5.7](https://ultra64.ca/files/documentation/silicon-graphics/SGI_R4300_RISC_Processor_Specification_REV2.2.pdf#page=35)
[Original-console qualification](qualification/cpu.md#srw1-cached-demand-after-older-dmem-posts)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 srw-posts.z64 4062 f
python3 -B tools/check_sysad_demand_posts.py --check --json posts.json mailbox.bin
```

#### Dirty-demand follower release

#4062 selectors `0x17`–`0x1a` extend the zero-post SRW1 arm. Selectors
`0x17` and `0x18` prime a sibling row in the victim's bank and run
opposite orders. Selectors `0x19` and `0x1a` prime the victim's own
row and run the same two orders. The cached demand still issues at
`0x801a63c0`. The zero-gap follower issues at `0x801a63c8` and the
closing triplet starts at `0x801a6430`. VI is quiet and stopped, the
SP is halted, and automatic refresh stays enabled.

The instruction after the demand consumes the LW result or runs the
same ALU instruction after SW allocation. Warm ALU slots then delay
the MI_VERSION or SP_STATUS follower. Each sweep includes gaps 0, 1
and 3, one-clock samples through each crossover, and a 48-clock tail.
The cut at the demand PC takes 80 CPU clocks in all six DPC opening
phases. A separate demand-only run measures when the follower could
issue. The no-demand controls measure isolated follower service at
that realized phase. The ROM grades both the absolute Count spans and
these matched residuals, with the fresh BANK bracket and the settled
data, cache tags, guard words and store merge.

Dirty LW and SW reach the same plateau for each port and opening
phase even though SW recovers three clocks later. Relative to the opening
triplet, the follower and its use complete at these CPU clock offsets.

| Victim bank primer | MI_VERSION, phases 0–2 | SP_STATUS, phases 0–2 |
| --- | --- | --- |
| Sibling row | 156, 157, 157 | 164, 164, 165 |
| Victim row | 149, 149, 150 | 156, 157, 157 |

Phases 3–5 repeat the three-clock service pattern. The own-row primer
advances the fitted release by eight clocks for both demands and both
ports. The measured completion advances seven or eight clocks after
the port's phase-dependent service. The same release rule holds through
each crossover with a three-clock split between MI and SP. A clean
victim and the 48-slot tail carry zero residual at the realized phase.
The common plateau follows the dirty-victim path and is consistent
with a release tied to the fill. The observable ends at the CPU
follower use and cannot locate an internal fill or writeback edge.
[Original-console qualification](qualification/cpu.md#srw1-dirty-demand-follower-release)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 srw-release.z64 4062 17
python3 -B tools/check_sysad_dirty_demand.py mailbox.bin --check --json release.json
```

#### Dirty-demand release to a first cold instruction fetch

#4062 selectors `0x1b`–`0x22` use the same zero-post demand at
`0x801a63c0` with a successor at `0x801a63c8 + 4 × gap`. The
allocator and victim occupy separate RDRAM banks. The jump target
at `0x80201b18` uses the independently primed third bank. The cold
and warm visits jump to the same instruction and differ in the
first target line's I-cache residency. The second line stays warm
and holds the remaining Count taps and the return to the recorder.

| Allocating demand | Sibling row, forward / reverse | Victim row, forward / reverse |
| --- | --- | --- |
| SW | `0x1b` / `0x1c` | `0x1d` / `0x1e` |
| LW | `0x1f` / `0x20` | `0x21` / `0x22` |

Each traversal needs NTSC and an Expansion Pak. It visits every
cached gap from 0 to 32 and the drained gap of 48 in all six DPC
opening phases. It also visits a pre-demand cut and the early and
late no-demand and clean-victim controls. The guarded RI BANK
bracket, quiet stopped VI, cache tags and data audit remain in
force. No uncached transaction intervenes between the demand and
the follower.

A standalone cut at the successor PC measures its earliest issue
clock. The delay-slot Count tap on a cold redirect stalls with the
first destination instruction. The destination's first instruction
and the two ensuing taps measure exact return timing. The ROM grades
absolute spans and subtracts the no-demand cold-minus-warm span at
the realized issue phase to grade the cold-fetch excess. It chooses
the nearer no-demand cut and requires overlapping projected BANK
brackets. It also grades the MI_VERSION and SP_STATUS excesses at
that phase.

Relative to the earliest zero-gap successor issue, the fitted dirty
release floors are as follows. After each floor the successor takes
its isolated service time at the resulting phase. A warm redirect
completes in two CPU clocks at every gap.

| Primed row | Demand | Cold I fetch | SP_STATUS | MI_VERSION |
| --- | --- | ---: | ---: | ---: |
| Sibling | SW | 20 | 21 | 24 |
| Sibling | LW | 23 | 24 | 27 |
| Victim | SW | 12 | 13 | 16 |
| Victim | LW | 15 | 16 | 19 |

LW recovers three CPU clocks earlier than SW, giving them the same
absolute release floor for each follower. Priming the victim's own
row advances each floor by eight clocks. The cold I fetch takes
45 or 46 clocks in isolation, depending on the issue phase, which
can mask one clock of overlap at a crossover. These are CPU-visible
timing fits. The fixture observes the successor and its completion
with Count.
[Original-console qualification](qualification/cpu.md#srw1-dirty-demand-release-to-a-first-cold-instruction-fetch)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 srw-first-fetch.z64 4062 1b
```

#### Single-store turnaround to a cached demand

#4062 SDT1 places one uncached SW or its ALU sham before a fixed
slot at `0x801a63c0`. Selectors `0x13` and `0x14` use halted DMEM.
Selectors `0x15` and `0x16` use a primed RDRAM row in a different
bank from the cached demand. Each pair reverses the complete visit
order. The gap grid covers 0–16, 20 and 48 CPU clocks. Moving the
store within the warm ALU pad keeps the demand PC and nominal
opening-to-demand span fixed.

Independent Count cuts measure issue, recovery without a follower,
and a later MI_VERSION read. The recovery arm ends after the use
of an ALU, MI_VERSION, SP_STATUS, or clean cached LW result. The
allocating SW uses the same recovery slots. The later arm adds
two ALUs, then reads and consumes MI_VERSION. Together the guarded
DPC origin and rising BANK bracket provide six measured opening
phases. The issue cut supplies the phase for the isolated sham
comparison. The recovery cut supplies the phase for the later
read comparison.

At gap zero the post-only cut still takes 80 CPU clocks. The
reindexed recovery excess depends on the demand and sink as shown
below. The first-zero triplets use the opening phase relative to
the nominal post position. Each triplet repeats in the second
Count half, and the immediately preceding clock still has a delay.

| Earlier SW | Demand | Gap-zero excess | First zero, in CPU clocks |
| --- | --- | ---: | --- |
| DMEM | MI_VERSION | 9 / 9 / 8 | 8 / 9 / 8 |
| DMEM | SP_STATUS, cached LW, allocating SW | 6 / 6 / 4 | 5 / 6 / 5 |
| Open-row RDRAM | MI_VERSION | 15 / 15 / 14 | 14 / 15 / 14 |
| Open-row RDRAM | SP_STATUS, cached LW, allocating SW | 12 / 12 / 10 | 11 / 12 / 11 |

Cached LW recovers exactly 12 CPU clocks after SP_STATUS at every
matched cut. Allocating SW adds three more clocks. Subtracting those
isolated costs gives the same release curves for all three arms.
Changing the earlier post from DMEM to open-row RDRAM shifts both
release families by six clocks. The ALU recovery has zero excess,
so its later MI_VERSION read can still see the older store. After
an external demand recovers, the later read follows its isolated
timing at the new phase.

The ROM checks absolute spans and matched contrasts together with
the cached-line tags, distinct bank primers, posted data and both
sets of guards. The fixed audit reads the cached and uncached aliases
before retiring the allocating-store line. The equal SP_STATUS and
miss curves establish a shared CPU-visible release boundary. Separate
command admission and transfer schedules can still fit those spans.
[R4300 specification §5.7](https://ultra64.ca/files/documentation/silicon-graphics/SGI_R4300_RISC_Processor_Specification_REV2.2.pdf#page=35) ·
[Original-console qualification](qualification/cpu.md#sdt1-single-store-turnaround)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sdt1.z64 4062 13
python3 -B tools/check_sysad_demand_release.py forward/mailbox.bin --check --reciprocal reverse/mailbox.bin --json sdt1.json
```

#### Local register return after implicit writeback

Selectors `RUN 4062 0000000d` and `RUN 4062 0000000e` run the clean and dirty
conflicting-tag arms of SRW1 in reciprocal orders on NTSC with the
Expansion Pak. They keep the first LW, successor LW and its consumer
at the same relative slots for each gap. The successors are MI_VERSION,
MI_INTR, MI_INTR_MASK, halted SP_STATUS and RI_REFRESH. The ROM checks
that each read returns the fixture's expected register value, that the
pending and mask snapshots agree before and after the sweep, and that
the cache, BANK and backing witnesses satisfy the replacement checks.
The timed read of RI_REFRESH agrees with the BANK-high value that
brackets the measured opening and close.

The first LW adds 33 / 34 / 33 CPU clocks at the three issue phases
for both clean and dirty victims. Removing this cost and reindexing
against each successor's no-fill spans, including its consumer,
gives the following effective holds. The hold contributes one extra
CPU clock for each gap slot before its boundary.

| Follower | No-fill increment by issue phase | Clean hold | Dirty hold, opposing row | Dirty hold, same row |
| --- | --- | --- | --- | --- |
| MI_VERSION | 12 / 12 / 11 | 2 | 29 | 21 |
| MI_INTR | 12 / 12 / 11 | 2 | 29 | — |
| MI_INTR_MASK | 12 / 12 / 11 | 2 | 29 | — |
| SP_STATUS | 22 / 23 / 22 | 2 | 26 | 18 |
| RI_REFRESH | 22 / 23 / 22 | 2 | 26 | — |

The opposing-row sweep samples gaps 0, 25 through 30, and 48.
The same-row control samples 0, 17 through 22, 25, and 48. It changes
the victim-bank primer to the guard in the victim's own row and
retains the demand-bank primer. Both holds move eight clocks earlier,
with the same three-clock separation. A single effective hold cannot
explain the five opposing-row curves after accounting for each port's
no-fill timing. The measured holds describe CPU-visible completion and
leave the timing of individual SysAD signals unresolved.
[VR4300 User’s Manual §11.3.2](https://hack64.net/docs/VR43XX.pdf#page=280)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 srw-local.z64 4062 0000000d
python3 -B tools/check_sysad_read_write.py --check --reciprocal --json local.json forward/mailbox.bin reverse/mailbox.bin
```

#### Cached fill and successor operand interlocks

**#4062 SRH1** keeps the SRW1 cached fill worker, the guarded DPC
Count origin and the fresh RI BANK bracket. The first cached LW
can hit or fill the same clean word. At 0, 1 or 3 intervening ALUs,
the fixed successor slot holds MI_VERSION LW or an independent DMEM
SW. A read can use the just-loaded base or overwrite its destination
using the independently prepared base. The store cases use the
loaded datum or loaded address separately and place the MI_VERSION
witness 48 ALU slots after the SW. Each operand comparison uses
the same initial word, effective address, stored value and code size.
[VR4300 User’s Manual §§4.6.5–7](https://hack64.net/docs/VR43XX.pdf#page=110)

The producer-only stubs measure the first load cost in each aperture.
The ROM uses that cost and the predicted overlap of the port wait
and operand interlock to reindex the ALU-first controls. It checks
the projected BANK brackets and grades both the resulting span and
the absolute timings. The host decoder retains candidate wait lengths
and predicts the consumer's phase from the known cached tail after
MI_VERSION. Equal completions can admit multiple issue offsets when
the MI latency changes with phase. In the same-destination case the
second LW overwrites the first result. Its matched isolated producer
checks the original word alongside the timed arm's cache tags and
the overwritten register checks.

`RUN 4062 00000009` and `RUN 4062 0000000a` select reciprocal orders
on demand.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 srh1.z64 4062 00000009
python3 -B tools/check_sysad_fill_hazards.py --check --json srh1.json forward/mailbox.bin reverse/mailbox.bin
```

[Original-console qualification](qualification/cpu.md#srh1-cached-fill-and-operand-interlocks)

#### Cache allocation across source widths and register files

Selectors `RUN 4062 0000000B` and `RUN 4062 0000000C` substitute a
single instruction at SRW1's first load PC. LW, LD, LB, LBU, LH, LHU, LWU, LWC1, and
LDC1 all read the same aligned word and doubleword. The word has a
negative byte, halfword, and word at offset zero. Both the invalid-index
and resident-line starts run an isolated load, an independent
MI_VERSION LW, and a DMEM SW followed by the delayed MI_VERSION
witness. A gap of two is sampled for SW and its isolated control.
The other arms use gaps zero, one, and three. The ALU shams preserve
the same issue positions.

CU1 and FR are enabled for the entire sweep, including the integer and
ALU controls. The sampler reads the COP1 result after the closing Count
triplet and restores the original FPR. The packet retains both halves
of the GPR or FPR result. LWC1 checks its defined low word, and LDC1
checks both words. The ROM verifies the D tags, warmed I tags,
primed row values, store payload and guards, and successor return.
The guarded DPC Count reference selects all six opening phases.
The RI BANK aperture must overlap after reindexing each successor by
the measured isolated load cost and proposed hold.

All nine allocating loads add 33 / 34 / 33 clocks in isolation by
first-load issue phase. The resident controls add zero. An allocating
load leaves an effective hold of two clocks before a read or three
before a store, reduced by the intervening gap. The same equation
predicts the byte, halfword, word, and doubleword cases in both
register files. The guest checks exact combined spans and subtracts
the reindexed ALU control at the delayed issue phase.

A separate resident-only comparison puts the same LW data at the
neighboring D-cache index. Both indexes use the same RAM destination,
payload, early and late MI witnesses, and ALU controls for SW and SD.
The resident LW matches the ALU span for both store widths at gaps
zero and one, at either index.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 srw-width.z64 4062 0000000B
python3 -B tools/check_sysad_read_write.py --check --reciprocal --json width.json forward/mailbox.bin reverse/mailbox.bin
```

### MI local read reply cadence

**MRR1 #4089–#4091** uses the warmed SRW1 caller to time a
train of MI_VERSION word reads. The first demand is held at
`0x801a635c`. Zero through four independent demands use distinct
destination registers. Unused demand slots execute ALU shams.
The gaps contain zero through three ALU slots and every arm has
the same instruction count and the same opening and closing PCs.
There are no stores or intermediate timer reads in the train.

| Row | Qualified check |
| --- | --- |
| #4089 | An all-ALU span takes 108 CPU clocks. Each MI_VERSION load adds 11, 11, or 10 clocks by its projected issue phase. The ROM checks the absolute span and the difference from the train with one fewer load. |
| #4090 | Consuming the first MI_VERSION word in the next instruction to calculate the second address adds 1, 1, or 2 clocks by opening phase. The independent control uses the same two address-generation instructions with a preloaded word. A separate adjacent-pair control adds one clock when it consumes the second word immediately, reproducing the SRW1 sham pair. |
| #4091 | Substituting halted SP_STATUS for the final MI_VERSION adds 11, 11, or 10 clocks by the final read's projected issue phase. The same delta applies with zero through three preceding MI_VERSION reads. |

The guarded DPC origin and rising RI BANK bracket align the
opening while refresh remains enabled. VI is stopped after
an empty field. Both Count triplets identify the CPU Count
halves, and the ROM checks all four result registers, the row
primers, I-cache tags, and the untouched DMEM words. An
overlapping BANK-age bracket is required for each contrast.
The phase projection adds the delays of preceding reads to
the nominal instruction position. The checked differences
separate a per-demand cadence from an extra delay on operand
use. The Count observations measure the ends of the CPU
instruction span. EValid assertion and interface handback
remain outside the individual observations.
[VR4300 User's Manual §4.6.5](https://hack64.net/docs/VR43XX.pdf#page=110) · [§12.6.8](https://hack64.net/docs/VR43XX.pdf#page=317)

Default runs all visits. Selectors 1 and 2 sweep the same
visits in reciprocal orders. The decoder retains the raw Count
triplets, the realized opening phase, the BANK ages, the
readbacks and the adjacent-length or paired differences.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 mrr1.z64 4089 1
python3 -B tools/check_sysad_mi_read_reply.py --check forward/mailbox.bin
```

[Original-console qualification](qualification/cpu.md#mrr1-mi-local-read-reply-cadence)

### SP DMA competition with a clean D-cache fill

**SRC1 #4092–#4094** uses the warmed SRW1 CPU worker and primes the
same two RDRAM rows before every visit. The guarded DPC origin
selects the CPU/RCP phase of the RSP release. An ordered SP_STATUS
readback and cached runway separate that release from the demand
at `0x801a63a0`. The RSP enters at different points in a NOP runway
to vary the offer of a single eight-byte SP DMA at one fixed
`MTC0 SP_RD_LEN` PC. The same-row and disjoint-bank DMA sources carry
the same payload. Shams start the same RSP program with the write
slot replaced by a NOP.

| Row | Observation |
| --- | --- |
| #4092 | The first dependent use of any of the four LW words in a clean 16-byte D-cache fill. A resident hit uses the same instruction slots. |
| #4093 | An independent MI_VERSION successor or an immediately dependent read of the next word in the same line. Each has its own absolute sham clock and signed DMA excess. |
| #4094 | A local RSP SP_DMA_BUSY sample at a specified slot after the offer. The CPU makes either the clean miss or an ALU sham. Independent visits bracket the final busy slot in both arms. |

Both Count triplets identify the actual half-clock positions. The
ROM also checks the RSP release triplet, overlapping RI BANK
brackets, the D-cache tags before and after each miss or hit,
the warmed code tags, every loaded value, and the DMA payload
and its DMEM guards. RI and SP MMIO remain quiet through the last
scored tap. VI is stopped after an empty field, and refresh
stays enabled. CPU successor measurements have no SP_BUSY polling.

Selectors 1 and 2 run reciprocal traversals. Default samples
the start and end of the CPU delay window, both banks, a resident
hit, and the later SP completion window. The two windows identify
observable competition and its direction for this schedule.
The individual SysAD return-word presentation and EValid
transitions are outside the software observations.
[VR4300 User's Manual §12.6.8](https://hack64.net/docs/VR43XX.pdf#page=317)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 src-first.z64 4092 1
python3 -B tools/check_sysad_refill_compete.py forward/mailbox.bin reverse/mailbox.bin
```

[Original-console qualification](qualification/cpu.md#src1-clean-fill-and-sp-dma-competition)

### Posted DMEM writes during SP DMA

**SIP1 #4098–#4100** crosses zero through five posted stores to halted
DMEM with an SP read from RDRAM. The SW and SD bodies address the same
upper words eight bytes apart from `0xa4000a00`. The target words have
the same expected written values in both widths. The lower words of
the SD destinations retain their seeds, as in SWR1.

The CPU offers 64 or 320 DMA bytes from physical `0x246010` into DMEM
at `0x0400`. That range is disjoint from the CPU posts. The fixed
cached image starts at `0x80216000`. Different runways move the DMA
offer relative to the same first store PC. Quiet, in-flight, settled
and spaced visits retain the Count brackets around the offer and the
actual opening and close. A separate SP_STATUS visit samples BUSY
without adding an MMIO read to the timed store body.

The three rows use independent ALU instructions, MI_VERSION and a
disjoint uncached RDRAM store at `0x1b0a00` as successors. Each has a
store-only cut, a cut after the successor and a cut after a later
SYNC and MI_VERSION read. The guarded DPC origin and a fresh rising
refresh BANK bracket identify the opening while refresh is enabled.
VI is stopped after crossing an empty field. The ROM checks the two
Count halves, code tags, the DMA source and destination, both cursor
endpoints, the post destinations and the RDRAM store and guards.
The RDRAM successor's drain cut reads a verified same-page primer at
`0x1b0a10` after the BANK edge and before the DMA offer. This fixes the
page setup for the later SYNC and MI read. The opening and closing
positions and timing bounds are unchanged.

The immediate 320-byte read leaves earlier posted words at their
original seeds while the last word is written. At depths three and
four the phase-matched MI_VERSION span increases by 3–5 CPU clocks
while the store-only cut remains unchanged. The short read can also
leave earlier words at their seeds with no MI_VERSION timing change.
The independent RAM store's close is unchanged at each matched phase.
Its later drain can take longer with no preceding DMEM posts, providing
an isolated RDRAM contention control.
The CPU observations constrain local write service and the later
ingress separately. The receiver's EOK state and the individual
grant and return times remain unresolved.
[VR4300 User's Manual §4.9](https://hack64.net/docs/VR43XX.pdf#page=120) · [§12.6.4](https://hack64.net/docs/VR43XX.pdf#page=311) · [§§12.7.1–2](https://hack64.net/docs/VR43XX.pdf#page=321)

Default runs a compact selection. Selectors 1 and 2 run the full
matrix in reciprocal order. The decoder includes signed differences
at common realized phases and keeps the prefix and later cuts separate.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sip1.z64 4099 1
python3 -B tools/decode_sysad_ingress_pressure.py mailbox.bin
```

### Single indexed writeback and the next MI read

**IVW1 #4101** places one `CACHE 0x01` or matching
`CACHE 0x19` in the warmed SRW1 layout. The victim at
`0x404a40` is clean or dirty. An independent uncached
primer selects its row or a sibling row in the same bank.
Both cases start with the same cached address, code,
Count phase and instruction positions. The issue-only
visit closes immediately after CACHE. In separate visits
a NOP runway places an MI_VERSION read or an ALU sham
after the CACHE. No timer tap or SYNC splits the sequence.

The ROM checks the issue cut, the matching ALU cut, the
absolute MI closing time, and the signed residual against
the phase-matched no-CACHE read. Both Count halves are
observed. In this layout the clean indexed operation adds
six CPU clocks to the issue span, and clean hit writeback
adds four. With a dirty line both add ten. The dirty
operations then share a region of early MI completions
that stay at the same absolute close as the gap increases.
Priming the victim row advances that close by seven or
eight clocks. At later gaps MI_VERSION takes its isolated,
phase-dependent service time.

**#4102** adds a preceding uncached SW to halted SP DMEM
at the instruction immediately before CACHE. The matching
no-store arms keep the same positions. The store leaves
the issue span unchanged and moves the dirty follower
plateau three or four clocks later. The clean and no-CACHE
arms retain the shorter store-only delay.

The measured path stays within a checked rising BANK
aperture, with VI stopped after an empty field and refresh
enabled. Tags distinguish retained and invalidated lines.
Four distinct payload words and guarded backing distinguish
a real writeback from a clean or sham arm. The DMEM word
and its neighbors are also checked in #4102. The payload
readback follows the closing timer and does not set the
release verdict. The observations measure CPU-visible
issue and successor timing.
[VR4300 User's Manual §4.6.8](https://hack64.net/docs/VR43XX.pdf#page=112) · [CACHE](https://hack64.net/docs/VR43XX.pdf#page=404)

Default retains the early, boundary and settled checks in
both row preparations. Selectors 1 and 2 run the sibling-row
sweep in reciprocal orders. Selectors 3 and 4 use the
victim row in those orders. These scopes use the Expansion
Pak scratch placement from SRW1.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 ivw1.z64 4101 1
python3 -B tools/check_sysad_indexed_writeback.py --check forward/mailbox.bin
```

[Original-console qualification](qualification/cpu.md#ivw1-single-indexed-writeback-and-follower-release)

### Moving a preceding store before indexed writeback

**PGV1 #4108** keeps IVW1's CACHE and immediate follower at fixed
PCs and moves a single uncached SW backward through zero to sixteen
intervening instruction clocks. A 32-clock cut checks a settled
predecessor. The three destinations are a halted SP DMEM word, the
origin register of stopped VI, and a RDRAM word below the victim's
Expansion Pak address. The no-store control uses the same CACHE and
follower positions. Clean, dirty and no-CACHE visits each have an
issue-only or an immediate MI_VERSION cut. A separate dirty ALU
cut measures the same register-only suffix without the MI access.

The DPC Count origin and rising RI BANK gate qualify each opening.
Independent primers select the victim's own row or its sibling.
The checked backing words and tag demonstrate the effect of CACHE.
Readbacks after the closing timer check the SW destination and the
untouched destinations and guards. VI crosses an empty field with
its comparator parked before scanout stops.

DMEM and VI give the same timing curve. Their adjacent SW moves
the dirty MI close three to five CPU clocks later, with the last
affected cases at a gap of three. The adjacent RDRAM SW moves that
close sixteen to eighteen clocks later. At a gap of sixteen, some
RDRAM cases still show a delay. All three stores leave the measured
CACHE issue and dirty ALU cuts unchanged. The exact close follows
the predecessor's phase-conditioned timing until the ordinary
follower close is later. Internal bus handshakes remain unmeasured.
[VR4300 User’s Manual §§12.2.3–5 and §§12.6–7](https://hack64.net/docs/VR43XX.pdf#page=292)

Parameters 1 and 2 use the sibling row in opposite order.
Parameters 3 and 4 use the victim row in opposite order.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pgv1.z64 4108 1
python3 -B tools/check_sysad_pre_victim_gap.py --check mailbox.bin
```

### SP writes around an interposed RAM store

SIG1 (#4107) uses SDP1's aligned A, gap and B instruction slots during
the same 320-byte incoming DMA. It sweeps every CPU-clock runway from
28 through 64 at all six guarded opening phases. Selectors 1 and 2 use
DMEM then IMEM in reciprocal order. Selectors 3 and 4 reverse the
destination banks and repeat both orders. Default runs the DMEM-first
transition, representative live cuts and the quiet controls.

The gap is a NOP, a VI compare write, or one uncached RDRAM write. The
original RAM arm has no deliberate prime. Three more RAM arms read
and verify the word at physical `0x1b0a10` after the rising RI BANK
edge. They then write `0x1b0a00` (same page), `0x1b1200` (different
2 KiB page) or `0x201a00` (a different RDRAM region). The addresses
describe the experiment without assuming a device mapping.

In the live sweep, NOP and VI retain only B. All four RAM arms first
retain both writes at runway 39 for opening residue 1 and 40 for
residues 0 and 2. The exact score checks both words, their neighbors,
the RAM and VI gap effects and the DMA payload. The A-only and B-only
controls check independent publication. All store pairs and singles
take five CPU clocks between the Count cuts.

Separate visits replace B with a dependent SP_STATUS read. This
visitor sees BUSY through 32 in the RAM arms and sees it clear at 40.
It can wait behind A and the gap, so its return brackets the status
sample without dating the B store's acceptance. The ROM checks BUSY
separately and records raw IO_FULL. Placement moves some of these read
returns even though it leaves the pair publication boundary fixed.
See the VR4300 User's Manual §§12.6.3–4 and 12.7.1–2 for write
requests and the separate read protocol.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sig1.z64 4107 1
python3 -B tools/decode_sp_post_interleaved.py forward/mailbox.bin
```

### RSP-local BUSY during the CPU post pair

AOW1 (#4109) extends the interleaved post experiment with a resident
scalar RSP witness. The copied CPU sampler brackets SP release and
the 320-byte incoming DMA offer after the same RI BANK edge and
checked RDRAM prime. The A, gap and B instruction addresses stay
fixed. Both posts target DMEM to keep the executing IMEM bank out of
the crossover. Every gap arm shares the prime at physical
`0x1b0a10`. The RAM stores target `0x1b0a00` and `0x1b1200`.
The other gaps are NOP and a stopped-VI compare write.

The RSP folds 64 local DMA_BUSY reads into two scalar registers at
four instruction slots per sample. The dry program uses a scalar
zero in the same slots. The parked control writes SET_HALT in the
same CPU release slot. Each has visits with and without the CPU
posts. The worker stores its two histories and report guards in
DMEM after the sampled window. BREAK then raises a sticky MI.SP
interrupt with CPU interrupts masked. The CPU brackets that marker
after the timed post train and acknowledges it after the sample.

Use the independent release and offer brackets when comparing RSP
instruction slots. The terminal IRQ checks total worker progress.
It does not timestamp each local COP0 read. The CPU post aperture
and the final local words are retained separately from RSP progress.

At leads 32 and 38, the RAM gap prolongs the local BUSY history
with or without the CPU posts. With posts enabled, that longer
history disappears when A begins to survive at lead 39 or 40.
With posts disabled it persists through 48. Both RAM placements
show the same change, and at 56 the RAM and NOP histories converge
within the sampling resolution. The CPU publication map agrees
across the parked, dry, and observing modes. The dry versus
observing IRQ brackets overlap, leaving smaller worker timing
differences unresolved.

Selectors 1 and 2 cover the full matrix in reciprocal order.
Default samples the quiet control, both sides of the publication
edge, and the early and late RAM gaps. The ROM scores the exact
local words and issue clocks, the BUSY run shape and qualified
offer-relative offsets, and the presence of a two-sided terminal
marker bracket. Keep the index-to-Count conversion separate from
an exact estimate of the internal DMA retirement clock.

The [RSP Programmer's Guide, pp. 43, 82, 96](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=43)
documents the MFC0 load-use spacing, DMA_BUSY and the single-ported
local banks. The [VR4300 User's Manual, §§12.6–7](https://hack64.net/docs/VR43XX.pdf#page=309)
describes the external CPU write and read protocols.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 aow1.z64 4109 1
python3 -B tools/decode_sp_post_witness.py forward/mailbox.bin
```

### SP post publication across a DMA source boundary

SBB1 (#4110) keeps SIG1's same-page RAM primer and A, RAM, and B
instruction slots fixed. It holds the DMEM DMA destination at `0x0400`
and varies the RDRAM source and transfer length. Parameters 1 and 2
walk the legacy source with three lengths and a within-page alignment
control in reciprocal orders. Parameters 3 and 4 reverse the order of
the two near-boundary placements and their matched shortened transfers.
Default covers the edges for all eight geometries and keeps the quiet,
settled and single-store controls at the legacy placement.

The first runway that retains A and B is 39 or 40 CPU clocks at all
three lengths from `0x246010` and at 320 bytes from `0x246040`. It
moves to 36 or 37 at `0x2467c0` and 41 or 42 at `0x2467a0`, in each
case at both tested lengths. The first-slot SP_STATUS visit sees the
final BUSY clear move as the length changes. The third-slot visit
preserves A and the RAM store and sees its BUSY edge move with the
publication edge. The two visits record separate status samples.
The third-slot load can wait behind the two earlier stores.

The score checks every post and guard word, the RAM write, the DMA
payload and final cursors, and the exact phase-dependent publication
and BUSY states. The fixed store train takes five CPU clocks between
the Count cuts. Status-return duration and IO_FULL are recorded for
inspection. The source-placement and length controls distinguish the
publication crossover from the final DMA drain. No console sample
identifies an individual RDRAM packet grant. See the
[qualification record](qualification/cpu.md#sbb1-sp-post-publication-across-a-dma-source-boundary).

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sbb1.z64 4110 3
python3 -B tools/decode_sp_post_packet_boundary.py --check mailbox.bin
```

### Which SP DMA source word samples the interposed CPU write

GSW1 (#4111) reuses AOW1's fixed CPU slots, RSP sampler and guarded
pre-offer prime at `0x1b0a10`. The incoming transfer still copies 320
bytes from `0x246010` to DMEM `0x0400`. The middle CPU slot writes
`0x2468acf1` to the original RAM word, a same-source-page nonalias at
offset +320, a packet-two word at +152, or a packet-three word at +256,
+280 or +312. All variants use the same source setup sequence and leave
the two optional DMEM posts at their original disjoint addresses.

The packet-two control copies the CPU value at runway zero and the old
value from 32 onward in the sampled schedule. At all three packet-three
offsets the first runway that copies the old word is 40/39/40 for
opening residues 0/1/2 with CPU posts, or 49/50/49 with the gap alone.
The earlier visits copy the CPU value and retain the longer RSP BUSY
history. With posts, A starts surviving at the same runway as the old
DMA word. At lead 32, the gap-only visitor still sees prolonged BUSY at
both packet-two and packet-three targets. The second packet has already
sampled its old word while the third can sample the new word.

The ROM checks the entire DMA destination and its sentinels, the CPU
source write and the untouched source words, the A/B publication map,
five CPU issue clocks, and the separate sampled BUSY bands. Parked RSP
visits give an independent payload and publication control. The active
observer samples BUSY concurrently and retains its history beside the
settled payload. The checks leave individual RI grants and arrival
times unresolved. See the [qualification record](qualification/cpu.md#gsw1-incoming-sp-dma-source-witness).

Parameter pairs 1/2 through 11/12 use the six gap targets above in order,
with each pair running reciprocal visits. Default retains both sides of
the measured transitions, the packet-two comparator, and the original
DMA geometry with representative parked, quiet and settled views.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 gsw1.z64 4111 7
python3 -B tools/decode_sp_gap_source.py --check mailbox.bin
```

### Packet-two source sampling and the ordered third-slot return

P2W1 (#4112) keeps the GSW1 CPU slots, parked RSP, fixed primer at
`0x1b0a10` and 320-byte transfer from `0x246010` to DMEM `0x0400`.
It sweeps each CPU-clock runway from zero through 32 at the packet-two
offsets +152 and +248, with and without A/B. The first old word arrives
at 11/11/12 with both posts issued and 20/21/21 with the gap store alone, in
opening residues 0/1/2. The packet-one +24 control already copies the
old word at zero. Packet three at +280 repeats the GSW1 edges. The +320
nonalias leaves the full DMA data unchanged. The test checks the source
store, every copied word and guard, the A/B map, and five issue clocks.

GRT1 (#4113) keeps SBB1's A and RAM write and puts a dependent SP_STATUS,
MI_INTR or stopped VI_V_INTR read in the B slot. Same-page and conflicting
RAM stores share the same pre-offer primer. Each live read is compared
with its no-DMA read at the same placement, receiver and realized phase.
The ROM also grades the quiet and settled clocks, returned register word,
the independent SP BUSY bit, A publication and DMA and RAM guards.

All three receivers move to a later return at runways 11/11/12 and
40/39/40. The first transition occurs with SP_STATUS still busy. SP and
stopped VI have identical cut durations. Adding the runway to the cut
duration and matching launch phase identifies a 28–29 CPU-clock jump
at the first transition on all receivers. At
the second it shifts by 13–14 for SP/VI and 16–17 for MI with the
same-page write, and by 18 for all three with a conflicting write.
The observable ends at the dependent return. The captures leave the
individual write-service, read-preparation, and RI grant times unresolved.

P2W1 selector pairs 1/2, 3/4 and 5/6 give reciprocal +152, +248 and
control sweeps. GRT1 selector pairs 1/2 and 3/4 give reciprocal same-page
and conflicting-page sweeps. See the
[qualification record](qualification/cpu.md#p2w1-packet-two-source-and-grt1-ordered-return).

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 p2w1.z64 4112 1
python3 -B tools/scope_mailbox.py select accu64.z64 grt1.z64 4113 3
python3 -B tools/decode_sp_gap_followup.py --check mailbox.bin
```

### Row preparation before the ordered third-slot return

GRR1 (#4115) fixes the GRT1 gap store at physical `0x1b0a00`.
The 320-byte incoming SP DMA, the A store and the dependent
SP_STATUS, MI_INTR and stopped-VI read visitors keep their original
issue slots. Before the offer, a separate cached prelude reads a
primer at `0x1b0a10`, `0x1b1210` or `0x201a10`. The last address
supplies the remote control. The test records placement without
assigning addresses to RDRAM devices.

The clean and dirty conflict visits share `0x1b1210`. Only the dirty
arm changes the neighboring cached word at `0x1b1214`. The sampler
verifies the old backing word before Hit Writeback, then runs SYNC
and a register-only dwell before the phase gate. It records the
physical D-cache tag on both sides of writeback. The final backing
read checks the new sacrificial word and all three neighbors.
The tag establishes cache identity and validity. The old and new
backing witnesses establish the dirty publication separately.
See the [VR4300 User's Manual, §5.4.8 and Figure 5-18](https://hack64.net/docs/VR43XX.pdf).

Selectors 1 and 2 sweep the four primers in reciprocal order.
Default covers the first three primers, the three main active
regimes, lead 39, and the no-DMA and settled references. Each cut
retains all six DPC-origin opening phases. The ROM checks the
independent SP BUSY sample, every dependent return word, the A-only
post map, the RAM sink and the DMA data. It grades exact closing
clocks when the independent read/writeback primer bracket has its
ordinary duration, up to 21 Count for clean and 24 for dirty. Some
receiver and lead groups also repeat with the longer primer and
keep their exact grades in that class.

In that scored subset, the dirty conflicting page adds three CPU
clocks over the clean conflicting page during both quiet and active
service. The clean different-page contrast still changes sign and
size with the receiver and active regime. The order-dependent longer-primer
returns and the remote control retain their clocks and enforce the
exact functional and setup checks.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 grr1.z64 4115 1
python3 -B tools/decode_sp_gap_row_release.py forward/mailbox.bin
```

### Staging a dependent read after the SP and RAM stores

SRT1 (#4114) uses GRT1's A and RAM stores and separately reads MI_INTR
and stopped VI_V_INTR. Their load and dependent use move through warm
NOP slots between the same opening and closing Count taps. Every added
slot before the load removes one slot after the dependent use. The ROM
keeps the full fixed-cut measurement. The decoder also subtracts the
scheduled post-use slots to show the approach to the receiver's
ordinary per-instruction rate.

The 320-byte same-page controls use DMA runways 6, 24 and 48. At lead 6
the MI and VI plateaus begin to depart at spacings 45–46. MI has
rejoined its quiet curve by spacing 45, and VI incurs a separate
three-to-five-clock delay beginning at spacing 53–54. VI stays on its
quiet curve from spacing 62–63. Extending the transfer to 352 bytes
preserves that entire early curve, including the extra VI delay. At
lead 48, the same length change moves both initial return plateaus and
their release six CPU clocks later. The observations separate a
transfer-length-dependent delay and a later VI-only interval at lead
6. The cuts leave individual packet grants and read preparation times
unresolved.

At lead 24, replacing A with a neutral slot changes the no-DMA
plateaus and preserves both active return curves. The conflicting
2 KiB page uses the same pre-offer primer and moves MI's active
plateau one to two clocks later and VI's one to two clocks earlier. Quiet controls
match the spacing, receiver, store treatment and realized opening
phase. The score checks the complete return curves, returned register
words, A and RAM publication, DMA payload and guards.

Selector pairs 1/2, 3/4 and 5/6 run the three main leads in reciprocal
orders. Pairs 7/8, 9/10 and 11/12 use the longer lead-48 transfer,
the conflicting page, and the neutral A slot, respectively. Pair
13/14 uses the 352-byte lead-6 control. See the
[qualification record](qualification/cpu.md#srt1-staged-mi-and-vi-returns).

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 srt1.z64 4114 1
python3 -B tools/decode_sp_staged_return.py mailbox.bin
```

### A full SP DMA packet with and without a queued successor

GLB1 (#4116) uses GRT1's A store, uncached RAM store and dependent
MI_INTR or stopped VI_V_INTR read at fixed instruction slots. Each pair
keeps the same full 128-byte packet at the contested boundary and changes
the descriptor by one octbyte. Leads of 6, 24 and 48 CPU clocks use
128/136, 256/264 and 384/392 bytes, respectively. The first two leads
also include longer continuations. The 64-byte final packet of GRT1's
320-byte DMA gives a separate comparison for the third-packet result.

For each of the three full packets, the extra octbyte adds exactly
three CPU clocks to the same-page VI cut. The conflicting-page VI cut
and both MI cuts keep their timings. The VI conflict-minus-hit contrast
changes from positive to negative. MI's stays positive. This isolates a
receiver- and placement-specific effect of the successor descriptor in
the complete dependent return. The interval includes the preceding
stores and the dependent use of the returned word.

The ROM grades each active cut against a no-DMA cut at the same
realized opening phase, placement and receiver. It checks the quiet
and settled timings directly. The Default row covers every geometry and
all six phases. Selectors 1 and 2 run the complete forward and reverse
orders. See the [qualification record](qualification/cpu.md#glb1-queued-sp-dma-successor).

### Short terminal packets at matched source ends

STT1 (#4117) uses GLB1’s unchanged adjacent A/store/load slots,
its uncached `0x1b0a10` primer and its matched gap destinations at
`0x1b0a00` and `0x1b1200`. Separate MI_INTR and stopped-VI visits
retain all six realized opening phases. The RSP stays halted and
the incoming DMA uses the fixed DMEM destination. The score checks
the full source and destination span, including bytes outside the
descriptor, both terminal cursors, the read value and the A and RAM
writes.

Selectors 1 and 2 sweep both orders. Lead 48 covers 256 bytes plus
a terminal packet of 8 through 128 bytes in eight-byte steps.
Repeated lengths start at physical `0x246010`, `0x246018` and
`0x246050` where applicable. The 320-, 312- and 256-byte descriptors
at those respective starts all end at `0x246150`. Leads 6 and 24
also compare short and full packets with the same dependent reads.
Default covers representative lengths and the quiet and settled
controls. The settled control confirms DMA completion and both
terminal cursors before the sampler reacquires RI BANK and primes RAM.
It checks the same quiet return clocks while retaining the transferred
payload and its guards.

| Terminal bytes at lead 48 | Conflict minus hit, CPU clocks |
| ---: | ---: |
| 8–40 | 7–8 |
| 48 | 6 |
| 56 | 4–5 |
| 64 | 3 |
| 72–128 | 1–2 |

The three equal-end descriptors above give +3, +4–5 and +1–2
clocks, respectively. Equal lengths at the sampled source offsets
give the same returns in both orders. At leads 6 and 24, a 64-byte
terminal packet also gives +3 clocks at every phase. The exact
scorer expresses the linear length-dependent return and the
short-length floor before projecting the CPU Count phase. The
clock cuts bound the ordering seen by the CPU and leave the
individual MI address and RI activation events unresolved.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 stt1.z64 4117 1
python3 -B tools/decode_sp_gap_followup.py forward/mailbox.bin --check
```

### How long a queued SP packet affects a delayed read

CRW1 (#4119) keeps GLB1's lead-six offer and the A and RAM stores in
their original slots. It moves only the load and its dependent use
through preloaded NOPs, with SRT1's fixed closing slot. The same clean
primer precedes each hit and conflict. The 128-byte descriptor ends at
the first packet, the 136-byte descriptor adds one octbyte, and the
256-byte descriptor adds a full second packet.

The active read follows a phase-specific closing floor until the
ordinary load/use timing reaches that floor. Adding the successor
raises the same-page VI and SP floors by three CPU clocks. Both
conflicting-page floors and the two MI floors are insensitive to the
successor in these visits. The 136- and 256-byte returns agree wherever
they are sampled together. After quiet timing resumes, SP_STATUS can
still read BUSY, including at the final sampled spacing for 256 bytes.
The 320-byte SRT1 control shows a separate later VI delay. The shorter
descriptors follow their own quiet cuts over that interval.

Default samples the adjacent cut, the first recovery, and the archived
late-delay interval at all six phases. Selectors 1/2 and 3/4 sweep the
same page at spacings 0–34 and 35–70, respectively. Selectors 5/6 and
7/8 repeat those windows with the clean conflict. In each pair the
second selector reverses the order. See the
[qualification record](qualification/cpu.md#crw1-queued-continuation-read-window).

### The SP local write latch after DMA release

IFL1 (#4122) uses the lead-six CRW1 setup with a DMEM post, an IMEM
post to a guarded unused word, or a NOP in the A slot. It scores
`SP_STATUS.IO_FULL` and `DMA_BUSY` independently, using the guarded
DPC origin and the observed rising RI BANK edge. [RCP status register definitions](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm#L236)

With a 136-byte transfer, the DMEM post keeps IO_FULL set three
CPU spacing slots beyond the BUSY fall. The IMEM post keeps it
set seven to eight slots longer than BUSY. Neutral A keeps
IO_FULL clear. The 128-byte terminal, no-DMA and settled
controls have both bits clear at the sampled cuts.

The 256-byte control compares a first SP_STATUS read with an
omitted first read. A Count pair immediately before the second
load identifies its actual issue age, including the stall from
the first read. At matched ages a first read that returns
IO_FULL set leaves it set for the second read.

A separate arm replaces the status tap with B, a local write to
the opposite bank and a distinct word. A begins to survive one
spacing slot after the IO_FULL fall. Near the transition, B's
data can appear at A's address, while some IMEM A cuts leave
both seed words intact. The ROM checks both words and their
guards. The observations resolve CPU-visible status and
publication and leave the internal release event unresolved.

Default samples single reads, matched-age second reads and the
two-write transition. Selectors 1/2 sweep the single reads,
3/4 cover the first-read control and 5/6 sweep the second write.
The even selector reverses each order. See the
[qualification record](qualification/cpu.md#ifl1-sp-input-latch-release).

### Reciprocal DMA destination for SP input-latch release

IFX1 (#4127) keeps the IFL1 A, RAM-store and observer slots, the
six-slot launch lead and the guarded DPC Count and RI BANK opening.
It mirrors the 136-byte transfer from physical `0x246010` between
DMEM `0x0400` and IMEM `0x1400`, with the RSP halted. The CPU
still posts to either `0xa4000a00` or `0xa4001a00`, or annuls A.
The staged local address and the inherited SP cursor are recorded
separately. Both local DMA spans and both post neighborhoods have
independent data and guard checks.

A one-clock sweep reads SP_STATUS once per visit. The raw word gives
separate BUSY and IO_FULL checks. Independent visits place B in the
same observer slot and check A's survival, B at its own address or
B substituted at A's address. The no-DMA case, the clean conflict
and the 256-byte transfer have separate controls. In the longer
case the warmed primer and close move outside the late tap region
while A, the launch lead and the observer slots keep their placement.

Changing the DMA destination preserves the measured BUSY and
IO_FULL edges and the post map in the 136-byte same-page sweep.
The DMEM post's gap is 3/3/3 slots and the IMEM post's gap is
8/8/7 across both destinations, indexed by realized opening residue
0/1/2. In each post arm A first survives one sampled slot after
IO_FULL clears. These differences describe guest-visible samples.
The observations leave the exact private port-release clock open.
[SGI RSP Programmer’s Guide, p. 95](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=95)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 ifx-forward.z64 4127 1
python3 -B tools/scope_mailbox.py select accu64.z64 ifx-reverse.z64 4127 2
python3 -B tools/decode_sp_latch_reciprocal.py mailbox.bin --check
```

### The quiet issue floor after a short SP DMA

SIF1 (#4118) keeps STT1's 264-byte transfer from `0x246010` to
DMEM `0x0400` and its ordered MI_INTR and stopped VI_V_INTR reads.
The A slot contains either the original DMEM SW or a warm NOP. The
RAM SW, read, dependent use and Count taps stay at the same PCs.
The RAM targets at `0x1b0a00` and `0x1b1200` use the same verified
primer at `0x1b0a10`. No-DMA and settled reads match each post,
placement, receiver and realized opening phase.

For 264 bytes the later launch-relative plateau begins at runway
40/39/40 with A and 49/50/49 with a neutral A slot, in opening
residues 0/1/2. Adding the runway to the return duration and
matching launch phase gives the same two plateau levels in both
treatments. With A, the active read matches the quiet clock count
from runway 67/66/67 onward. With A neutralized it matches from
76/77/76 onward. These phase-resolved crossings agree for both
RAM placements and both readers.

The 320- and 384-byte controls retain the two treatments and read
the same endpoints. The later plateau rises at the same-page
target with a 320-byte transfer, and at both targets with 384
bytes. The matching quiet floor stays fixed at each combination
of placement, post and receiver. The score checks the exact
return clock, dependent word, SP post and neighbors, RAM and DMA
data and terminal cursors. Individual service grants and the
CPU-side admission and preparation times remain unresolved.

Selectors 1/2 and 3/4 sweep leads 32 through 84 with neutral A
and A present, respectively, in reciprocal order. Selectors
5/6 cover the sparse length controls and extend to lead 93.
Default keeps the 264-byte transitions and a matched lead-48
anchor. See the [qualification record](qualification/cpu.md#sif1-short-terminal-issue-floor).

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sif1.z64 4118 1
python3 -B tools/decode_sp_issue_floor.py sif1/mailbox.bin
```

### SP continuation timing across a source page

SRE1 (#4120) compares CRW1's original source at `0x246010` with
aligned sources at `0x246700` and `0x246780`. Every first packet
fits within the same 2 KiB page. At the last source, a continued
descriptor places the second packet at `0x246800`. Both aligned
visits read the same word from the first page before the existing
clean CPU RAM primer. The 128-byte terminal visit controls
the effect of moving the source address.

The ordered read uses CRW1's fixed A and RAM store slots and moves
either SP_STATUS or stopped VI_V_INTR through warmed slots. The
source crossing adds 7–8 CPU clocks to the adjacent continued
returns. The 136- and 144-byte cuts agree at every matched spacing.
Both aligned sources already report idle in the adjacent ordered
SP_STATUS observation.

A second sweep reads SP_STATUS without the A and RAM stores and
varies the runway after the DMA offer. With a short continuation,
the crossing delays first idle by 7–8 CPU clocks. The earlier
status-only timing interval is identical for the two aligned
sources. The ROM checks the exact clock and BUSY predictions
independently, alongside the source primer, transfer contents and
terminal cursors.

Default samples the early delay, original BUSY split, and
aligned-source controls. Selectors 1 through 12 sweep the ordered
returns, and 13 through 18 sweep the status-only openings. Adjacent
selector pairs use reciprocal order. See the
[qualification record](qualification/cpu.md#sre1-sp-successor-restart).

### Which SP write survives a DMA overlap

**SDP1 #4103** uses SIP1's cached offer and 320-byte DMA into
halted SP memory. Two disjoint SWs carry `0x1357` and `0xace2`.
Their targets are the first slot at `0x0a00` and the second at
`0x0a08` within either DMEM or IMEM. Each bank pair has quiet,
active, and settled visits. Single-store controls exercise each
slot and both banks. The two mixed-bank pairs also place an
uncached SW to physical `0x1b0a00` in the gap between the SP
stores and compare it with a NOP in that slot.

The fixed first-slot PC and the Count bracket around the DMA
offer identify launch age. Separate SP_STATUS visits observe
BUSY at the first and third slots. The store train runs from
the warm image through its closing timestamp without a status
read or SYNC. The job checks the tag and BANK witnesses,
the completed DMA payload and cursor, both post words and
their neighbors, and the RAM word and guards. SP memory and VI
are restored during cleanup.

Parameters 1 and 2 sweep the runway in opposite orders with DMA
into DMEM. Parameters 3 and 4 mirror the transfer into IMEM.
During the early busy interval, the second store's address and
data survive in all four bank orders. Near release, the data can
land at the first address, both target words can retain their seeds,
or the upper neighbor of the second IMEM target can copy the seed
from its lower neighbor. These are phase- and bank-order-dependent
outcomes. An intervening RAM store makes both SP words visible by
the 56-clock runway in both mixed orders while the gap-only control
still publishes only the second word. The RAM word itself is checked.

The decoder reports both post words and all eight other lanes against
measured launch age. The [qualification record](qualification/cpu.md#sdp1-sp-post-publication-across-dma-release)
lists the observed windows. Internal queue placement and individual
SysAD acceptance events remain unresolved. [VR4300 User’s Manual §§12.2.3–5 and §12.6](https://hack64.net/docs/VR43XX.pdf#page=292)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sdp1.z64 4103 1
python3 -B tools/decode_sp_post_survivor.py sdp1-mailbox.bin
```

#### SP post publication with DMA in either direction

**SDR1 #4106** keeps the SDP1 offer, post and closing PCs.
It changes the offer between SP_RD_LEN and SP_WR_LEN, with
320- and 512-byte transfers that stay clear of the two post
addresses. Each scope sweeps DD, DI, ID and II pairs, each
single-post slot, both SP_STATUS cuts, and the two mixed-bank
NOP/RAM gap pairs. The fully expanded profiles repeat selected
cells with the DMA region in IMEM.

The live interval keeps the DPC Count origin and rising RI BANK
bracket. A separate status visit samples BUSY without issuing a
post. After the timed cut, the ROM validates all ten local
post and neighbor words, the RAM gap word and its guards, the
entire SP and RDRAM transfer windows, both sets of guards and the
terminal DMA cursors.

Each direction and length has its own phase-dependent release
map. Both directions publish the second address and data alone
early in a live transfer, and publish each single-post control.
Increasing the length extends that early behavior. Outgoing
transfers reach the observed release sequence earlier than
incoming transfers of the same size. The changes at release
include mixed address and data, missing post words and the
IMEM neighbor copy. Internal latch state and individual bus
acceptance events remain outside the software observations.

Default runs representative cases for all four configurations.
Selectors `1/2`, `3/4`, `5/6` and `7/8` run reciprocal
320-byte inward, 320-byte outward, 512-byte inward and 512-byte
outward sweeps. The decoder identifies the packet by test ID,
version and row width alongside the four-byte tag.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sdr1-out.z64 4106 3
python3 -B tools/decode_sp_post_reverse_dma.py --check forward/mailbox.bin
```

[Original-console qualification](qualification/cpu.md#sdr1-sp-post-publication-by-dma-direction)

### SP post isolation against device peers

**SPP1 #4104** keeps SDP1's cached offer and first issue PC
`0x802165a8`. The 320-byte DMA from physical `0x246010` targets
DMEM `0x0400`. The timed SP store writes `0x1357` to DMEM
`0x0a00`, outside the DMA destination. Single-post controls
put the store in either slot. The second store in the SP
bank controls carries `0xace2` to DMEM or IMEM `0x0a08`.

Other arms replace the second SP store with one word store
to physical RDRAM `0x1b0a00`, MI_MASK, VI_INTR, or SP_SEMAPHORE.
RAM and VI also run in the opposite issue order. The MI
command changes only the AI mask bit while AI is idle and CPU
interrupts are masked. Both VI compare values are outside the
NTSC field and scanout is stopped. A SP semaphore read seeds
the latch and the timed write clears it. The incoming mask,
semaphore, SP memory and VI configuration are restored.

During the early plateau, the first DMEM word publishes when
paired with RAM, MI_MASK or VI_INTR. RAM and VI preserve both
publications in either order. A following semaphore clear
suppresses the DMEM word through the 72-clock runway, and both
operations publish at 76. The second DMEM or IMEM store
suppresses the earlier word until the SDP1 release crossover.
That contrast distinguishes SP-directed replacement from a
general rule that every following uncached store discards the
first. Individual interface acceptance events remain unresolved.
[VR4300 User’s Manual §§4.9, 12.2.3–5 and 12.6.3–4](https://hack64.net/docs/VR43XX.pdf#page=292)

The guarded DPC origin, exact Count age from the trailing offer
tap, warm code tags and rising RI BANK bracket qualify each
opening. SP_STATUS uses independent first- and third-slot
visits. The ROM scores both Count halves, the slot-to-close
span, every target and neighbor, the peripheral readbacks,
the DMA source and destination, and both DMA cursors.
Default selects plateau and release controls. Parameters 1
and 2 run the full matrix in reciprocal orders.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 spp1.z64 4104 1
python3 -B tools/decode_sp_post_peer.py spp1-mailbox.bin
```

### SP word lanes at the DMA release boundary

**SPLN #4105** reuses the SDP1 cached image and the same
320-byte DMA offer. The two SW slots carry `0x2468acf1`
and `0xa01b0a00`. The DD and II sweeps independently vary
bits 2 and 3 of the second address, change the first half,
and post to the two halves of one doubleword in either
order. Additional controls move the whole pair by 32 bytes
or repaint the same local words. Each slot also runs alone.
The readback covers both aligned doublewords and the two
flanking doublewords in each bank.

Early in DMA, the last address receives the last data. At
release, a different cut puts the last data at the first
address, including when the two word addresses differ only
in bit 2. In the II copy window, the second address receives
the second data. Its companion half comes from the same
half of the first aligned doubleword. Changing the first
SW's half leaves that source selection unchanged. Changing
the second half flips both the destination and copied half.
Repainting follows the new seed, and the same-doubleword case
copies the seed onto itself. DD has no companion copy.

The ROM scores all sixteen local words and the independent
BUSY cuts. Parameters 1/2 sweep DD in opposite order and
3/4 sweep II. Parameters 5/6 repeat selected geometries for
all four bank orders with DMA into IMEM. Individual pin
events and the location of the internal latch remain open.
[VR4300 User’s Manual §§12.2.3–5 and §12.6](https://hack64.net/docs/VR43XX.pdf#page=292)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 spln.z64 4105 3
python3 -B tools/decode_sp_post_lanes.py spln-mailbox.bin
```

### RDRAM row turns and the next CPU read

**#4063 SRT1** uses the SWR1 cache-warmed sampler, including the same
store PC and first successor PC, with room for a 32-slot drain.
Every visit first reads a guard in the store's RDRAM row. A second
read selects that row, the adjacent 2 KiB row in the same bank, or
another bank. The conflicting-write profile changes the second
prime to an uncached SW and verifies its payload before restoring
the original seed. The test store itself is an uncached SW or an
instruction-slot NOP. The measured successor is ALU, MI_VERSION,
SP_STATUS, or a disjoint word in the store's row.

The guarded DPC origin selects all three CPU/RCP residues on both
Count halves. VI is stopped after an empty field. With refresh
enabled, each visit acquires a rising RI BANK bracket before its
two primes and retains that bank through the closing triplet.
The guest checks a shared BANK aperture across the compared arms,
the warm instruction tags, both prime values, the read result,
the settled store and its guards.
[VR4300 User's Manual §§4.9 and 12.7.2](https://hack64.net/docs/VR43XX.pdf#page=120)

The table gives the first measured gap from which the combined span
stays at its drained value. The RAM column uses the phase-matched
dry row-hit reference. A conflicting read adds 8 / 7 / 8 clocks
to the dry RAM follower across the three read-slot phases.
A conflicting write adds another three clocks. With a drained
store, the RAM follower returns to row-hit timing and the signed
store/read interaction becomes negative.

| Second prime | MI_VERSION | SP_STATUS | RAM follower against the dry row hit |
| --- | --- | --- | --- |
| Same-row read or other-bank read | 14 / 15 / 14 | 11 / 12 / 11 | 11 / 12 / 11 |
| Same-bank conflicting read | 22 / 22 / 21 | 19 / 19 / 18 | 19 / 19 / 18 |
| Same-bank conflicting write | 25 / 25 / 24 | 22 / 22 / 21 | 22 / 22 / 21 |

The clean conflict moves the MI_VERSION and SP_STATUS first-zero
cuts by 8 / 7 / 7. In their occupied portions the MI_VERSION span
increases by 8 / 7 / 7 and the SP_STATUS span by 7 / 8 / 8.
Each slope still loses one clock per gap slot. The two curves
require different phase-dependent shifts in their occupied
portions. The dirty conflict adds three clocks before clipping to
the drained phase cost. The RAM follower shares the SP_STATUS
drain cuts against the row-hit reference and independently
witnesses the row turn through its different dry span.

`RUN 4063 1` and `RUN 4063 2` traverse the clean matrix in
reciprocal order at gaps 0, 8–22 and 32. Selectors 3 and 4
traverse the conflicting-write matrix at gaps 0, 8–30 and 32.
Default keeps all arms at 0 and 32 plus representative clean and
dirty transition cuts. The guest scores exact absolute spans and
signed factorial excess. The raw packet and decoder retain the
priming, timing and phase-matched controls.
[SRT1 packet decoder](../tools/check_sysad_row_turn.py)

### Store-to-read timing with instruction fetches from halted SP RAM

**#4066 SPS1** runs one instruction image from IMEM, DMEM, and
preloaded KSEG0. A cached caller opens the store's RDRAM row,
then enters the image through a normal call. The store or matched
register operation, SYNC or NOP, and all intervening instructions
and optional loads execute in the selected placement. The image
returns through its fixed jump and delay slot. Count triplets in
the cached caller enclose the whole call and report CPU clocks
without sampling inside the instruction stream.

The MI_VERSION load can occupy the first slot after SYNC, an
intermediate slot, or a drained slot. An independent read at a
fixed late PC and a control with no data read reveal whether the
store moved the instruction stream itself or delayed its next
read. Each arm gets a fresh rising RI BANK bracket and covers all
six openings relative to the guarded DPC origin. VI crosses an
empty field before stopping, refresh stays enabled, and both SP
memory banks are restored on exit.
[VR4300 User's Manual §§4.9, 6.3.3, 12.7.2 and the SYNC entry](https://hack64.net/docs/VR43XX.pdf)

Selectors 1 and 2 use reciprocal traversal of the RDRAM matrix.
Default covers the immediate and drained gaps in all three
placements. In either SP bank, the store adds nine clocks even
with no data read. Each MI_VERSION read adds a separate twelve
clocks. The cached store leaves the no-read span at 42 clocks,
but adds 13–14 clocks to an immediate MI_VERSION read. That
cached excess first reaches zero at gaps 14, 13, and 13 for the
three CPU/RCP residues. The ROM scores the absolute spans and
the signed excess after subtracting the no-read store cost.

Selectors 3 and 4 select the reciprocal neutral serial holdout on
a direct cold boot. The latter offers only the already present
first PIF data word and rereads it at 11, 12, or 13 instructions
after the store. The 12-instruction cut includes the cached
control. A cached dependent read before the new BANK bracket
anchors the serial phase. The launch gate chooses six consecutive
clocks on that serial lattice and reaches the requested DPC
phase. The common return keeps the SP tail short. The serial
visit can reach the next falling BANK edge, and both BANK
observations are retained. The post-return cached read retains
the later reply phase. The ROM checks the complete PIF packet
against the saved packet.

After accounting for the measured opening, the typical
SP-resident store adds 32 service periods of 96 CPU clocks.
The cached control adds 35 periods. A reply can arrive one
period later with the same closing residue. One SP-resident
store and read returned another period and one CPU clock later
in a visit whose closing bracket reached falling BANK.
Selector 5 moves the 12-instruction SP pair later and requires
the posted arm to cross that edge in both banks. The no-store
SP reply can close two periods late at the expected residue
in both the early and late BANK apertures. The late aperture
miss also reproduced with the landed ROM and its previous
one-period bound.

The ROM grades the cached body timing, the SP earliest reply
and the later cached reply in every arm. A no-store SP return
joins CPU/RCP residue 2, so its expected serial residue is
projected from the measured relation between the DPC origin
and serial reference on each boot. The posted SP reply must
reach at least its phase-matched no-store floor plus 32 serial
periods. Whole-period SP delays and posted closing residues
remain in the raw packet.

Selectors 6 and 7 traverse post-boot cached and IMEM completion
visits in reciprocal order. Each visit uses the same neutral
data word, rising BANK bracket, serial reference, DPC phase gate,
and store PC. A store-only arm jumps to warmed code and samples
either SI_STATUS or MI.SI once at a selected delay. The Count
brackets enclose that MMIO observation. The matched reply arm
uses the original SP or cached LW with no preceding status tap.
Independent cuts replace the LW with a Count read at the same PC.

The IMEM store remains busy with MI.SI clear at the +1,856-clock
tap in the two traversal orders. Both signals show completion
at +1,888 in the initial visits. Other valid visits reach the
next serial slot. The ROM checks the earlier active taps and
the settled state from +1,984 in IMEM. The cached arm scores
active through +1,760 and settled from +1,888. The individual
IO_BUSY and MI.SI observation brackets overlap.
The following cached reply keeps its original phase check in
the untapped arm. The tapped arms retain that follow-up phase
for diagnosis. It can shift by one clock while the already
recorded status or issue cut stays fixed.

The middle IMEM LW issues about 2,492 CPU clocks after the
opening, after the last settled status witness. Its RCP-projected
reply floor is 5,657 clocks with the SW and 4,697 without it.
The drained LW at about 3,572 clocks has a reply floor of 5,753
in both arms. The middle arm therefore retains a store-dependent
delay after visible idle. The rebuilt ares source and matched
Mupen core both expose early store completion before the untapped
reply. These profiles are selected on a cold boot to establish
the neutral PIF packet and clean SI state.
[VR4300 Count and uncached transfers](https://hack64.net/docs/VR43XX.pdf)

#### Serial phase of the neutral PIF write

SPS1 selectors `0x08` and `0x09` move the opening through each CPU
clock of the 96-clock serial period in reciprocal order. Each
visit keeps the guarded DPC phase and measures the opening against
the preceding dependent PIF read. The original slot-76 launch
remains in the sweep. Earlier windows leave one extra serial
period between the BANK poll and launch so the same Count gate can
reach every phase.

A separate arm replaces the SW with a Count read at its PC. Its
bracket encloses the cached issue at +3 CPU clocks from the final
opening stamp and the IMEM issue at +89, +88, or +90 for the three
CPU/RCP residues. The other arms keep the neutral store and
either take one independent register sample or execute the
original untapped reply. The cache and IMEM paths have distinct
baseline reply times. Compare the one-period step in each path
after aligning their SW-PC brackets to the same serial epoch.

The earliest observed posted reply rises one serial period around
SW-PC phase 60 in both placements. Starting the cached body one
warm instruction earlier adds one CPU clock before the same SW
PC. Its reply step follows that clock and returns to the same
phase when indexed by the SW-PC cut. These observations support
a common serial acceptance aperture. The Count cut bounds CPU
issue, and the register taps bracket completion. The instant the
store is accepted on the serial interface remains unresolved.

The ROM grades the SW-PC bracket, the original slot-76 active
IMEM taps, independent settled SI_STATUS and MI.SI samples, and
the untapped reply floors. The late-offer floor adds one serial
period starting at projected SW-PC phase 66, a six-clock guard
past the observed edge. Nearby taps and excess whole periods are
recorded as observations. A three-clock shift of the earlier
serial reference can move both reply cuts by one RCP cycle. For
the shifted scopes, the reply floor allows this correction only
when the main and later cuts report the same shift. The packet
keeps the unadjusted timing. The ordinary Default row uses the
RDRAM matrix. The PIF arms require the cold selected fixture's
neutral packet and clean SI state.
[Original-console qualification](qualification/cpu.md#sps1-neutral-pif-serial-aperture)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sps-aperture.z64 4066 8
python3 -B tools/check_sp_serial_aperture.py mailbox.bin --check --json aperture.json
```

#### Instruction supply across the PIF write

SPS1 selectors `0x0a`–`0x0f` route the same neutral post through
a branch from warmed cached code or halted IMEM. Selectors
`0x0a/0x0b` start with the SW in an IMEM branch delay slot.
Selectors `0x0c/0x0d` start with the SW in the cached copy and
include a transition from IMEM to that cached branch. Selectors
`0x0e/0x0f` put the SW immediately before the IMEM branch.
Each pair uses reciprocal order. The branch targets are bytewise
copies in cached memory and IMEM. They return to the same
warmed observer after one or five neutral target instructions.

The preceding dependent PIF read supplies the serial reference.
The runner waits at least 2,048 Count ticks after that reference
before acquiring a fresh BANK bracket. The Count gate realizes
all six guarded DPC openings in each selected serial window.
Separate replacements measure the branch PC, SW PC
and first target PC. Each replacement preserves the rest of
its arm's instruction stream through that cut. The register
arms take one SI_STATUS or MI.SI load. The untapped reply takes
one PIF data load at the common cached gate, 439 CPU clocks
after the opening stamp. No-store controls perform the same
branches and reads.

In the delay-slot fixture, switching the target from cached
code to IMEM adds 58 clocks to the IMEM-source SW-PC cut.
The shift is 56–58 clocks from a cached branch. The branch-PC
replacement has no active target fetch, so its timestamp is
an independent control. With the SW before the branch, both
IMEM-source routes agree at +89, +88 and +90 clocks for the
three CPU/RCP residues. A posted SW adds four clocks to the
first IMEM target cut in the delay-slot fixture and three
clocks in the SW-first fixture. The first instruction after
the SW in that fixture is the IMEM branch. Its replacement
captures a four-clock posted delay with either destination.
The cached target cut has zero posted excess.

The SW-first routes both reach the 5,483-clock early reply
floor at projected offer 153 and the 5,579-clock floor from
offer 156 in the sampled transition. These absolute spans
use the common serial epoch and the same cached reply gate.
The measurements separate the target fetch penalty from the
earliest PIF reply. The short and long IMEM targets share
their early reply floors. Individual taps and replies near
the serial step remain observations. The ROM checks the
independent Count cuts, matched sham and settled status,
the original-slot busy taps on the IMEM delay-slot routes,
and the one-period reply floor past the phase guard.
The test uses the explicitly selected cold neutral-PIF
fixture. The compact Default row times the RDRAM path.
[Console qualification](qualification/cpu.md#sps1-instruction-supply-across-a-neutral-pif-write)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sps-after-offer.z64 4066 e
python3 -B tools/check_sp_serial_aperture.py mailbox.bin --check --json after-offer.json
```

### MI mask reads and the context-store dependency

**#2458 MIM1** compares MI_VERSION, MI_INTR and MI_INTR_MASK with the
same aligned KSEG1 load PC and a NOP scaffold on one warm KSEG0
instruction line. The next slot either uses an independent register or
immediately consumes the load. Additional MASK arms use an independent
taken branch followed by a SW in its delay slot, consuming either the
MASK value or a separate register. The same-slot NOP/context arm
controls the branch and store. The sink is resident before launch.
Indexed tags, the cached result, the pre-writeback backing word and the
settled word with guards are retained separately.

A zero command at MI_INTR_MASK immediately precedes the MASK load in
the posted arms. Zero contains no mask set or clear bits. The matched
zero-only and read-only arms separate the costs in the Count window.
The adjacent MASK pair and two corresponding single slots measure the
increment of a second independent read. All timed words and both
closing Count triples are copied into scratch before cache warming.

The sampler keeps H_START closed, uses regular progressive NTSC VI
geometry with an empty vertical window, and brackets the opening from
an early scanline edge. CPU interrupt delivery is masked. MI.VI is
enabled in setup and its previous state is restored during cleanup.
The two groups sample with the raw VI interrupt clear or held from
the real early half-line compare at 8. MI pending, mask, Cause.IP2, VI
beam and RI snapshots are retained. The guest scores absolute
CPU-clock spans and signed matched contrasts after all visits. The
window includes the CPU's read and return, so agreement across the
three registers leaves their internal bridge implementation open.

[VR4300 User's Manual §4.6.5, load interlock](https://datasheets.pl/elementy_czynne/IC/VR/VR4300.pdf#page=110) ·
[§12.5.4, uncached transfers](https://hack64.net/docs/VR43XX.pdf#page=305) ·
[RCP MI register reference](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)

Default takes both CPU half-phases in both reciprocal orders.
`RUN 2458 00000001` sweeps all six issue phases in the boot Count
basis. `RUN 2458 00000002` uses the guarded DPC STATUS reference also
used by #2459. It takes the reference with scanout stopped and refresh
enabled, then uses the same warm sampler and VI interrupt fixture.
The sampler converts each target to the current Count basis before
warming, accounts for Count wrap and checks the measured opening
against the requested DPC-relative phase. This profile scores exact
timing by phase for each single MASK slot and the adjacent pair.

`RAW 2458` exports the corresponding MIM1 packet. Version 2 adds the
raw reference Count after the captured rows. Each row keeps the raw
timestamps alongside the requested phase. The decoder reports both
the phase relative to the reference and the raw Count phase.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 mim1.z64 2458 2
python3 -B tools/check_mi_mask_context.py --check --json mailbox.bin
```

### MI mask delivery to Cause.IP2 during DMA

**#2676 MID1** holds a real raw VI interrupt with the horizontal
window closed and the beam stopped. CPU Status masks interrupt
service. The other five MI sources stay masked. One warm KSEG1
SW either sets the VI mask or clears it with IP2 initially high.
The no-action control writes zero to the same register. The ROM
checks raw VI, the mask and CP0 Cause on each side of the fixture
and restores the original mask and device settings.

On each visit, one MFC0 Cause replaces a NOP at a programmed
CPU-clock offset after the SW. Its value stays in a register
through both closing Count stamps. Only NOPs separate the SW
and that probe. A separate RDRAM load and dependent
use at the SW site measures pressure in another visit. The
measured bracket is bounded by the last CPU probe that saw the
old level and the first that saw the new one. It includes the
interrupt pin-to-Cause path and CP0 sampling behavior.
[RCP MI mask register](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm) ·
[VR4300 User’s Manual §§14.2 and 14.5.1](https://hack64.net/docs/VR43XX.pdf#page=356)

Paired visits stage the same SP or PI DMA while the bus is idle.
A rising RI BANK edge, a common RDRAM primer, and phase-gated
launch and issue points define the opening. The parked control
replaces the DMA offer with a no-action status write at the
same PC. The snapshot records busy and cursor values outside
the scored SW-to-Cause sequence. CPU checks verify the transfer
payload and completion independently, including PI's masked
completion interrupt. RI is read after the DMA has drained.

The SP scope samples near +192 and +208 Count from the launch
stamp. The PI scope samples near +1,170 and +1,190 Count around
its first RDRAM burst with cartridge-header Domain 1 timings.
Both scopes cover the six measured CPU phases, reciprocal set
and clear, and both orders. Default exercises phases 0 and 1,
one from each observed class, in both devices at their first selected openings.
The ROM grades the observed phase-specific slots and signed
contrasts, with separate checks for the pressure load and
functional controls.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 mid-sp.z64 2676 1
python3 -B tools/scope_mailbox.py select accu64.z64 mid-pi.z64 2676 2
python3 -B tools/scope_mailbox.py extract mailbox.bin mid.bin
python3 -B tools/check_mi_mask_ip2.py mid.bin
```

USB `RAW 2676` and the optical trace viewer export the same packet.
[Original-console qualification](qualification/timing-state.md#mid1-mi-mask-delivery-to-causeip2-during-dma)

## RI refresh BANK period with scanout off

ID 1230 requires idle SP, DP, AI, PI and SI, and masks CPU interrupts.
It checks the runner's blanked VI_CONTROL and programs H_SYNC
1023 and 2047 in turn, with both LEAP fields matching H_SYNC. At each
setting the observer brackets nine consecutive RI_REFRESH.BANK edges
with CP0 Count, clears RI_REFRESH.EN after the last observed edge
settles, and polls through a 16,384-Count hold. The disabled interval
requires a stationary BANK and EN readback clear. Re-enabling refresh
starts a second sequence of nine observed edges. Each enable window
has a bounded timeout and cleanup restores the inherited line timing.

The result scores the enable, disable, and resume witnesses and checks
that the two eight-interval spans separate in the expected direction.
The output retains the signed interval brackets and raw RI words.
This test polls RI with the bus idle and is independent of the
contention groups 1200–1229. It measures BANK transitions.
[Raw format](results.md#text) · [Console qualification](qualification/timing-state.md#ri-refresh-bank-period)

## RI BANK, beam and addressed REF_ROW

ID 1231 programs VI_V_SYNC 525 and H_SYNC 1023, with matching LEAP
and empty horizontal and vertical scanout windows. It restores the
inherited timing and windows during cleanup. SP, DP, AI, PI and SI
must be idle. The test crosses RI_REFRESH.OPT clear and set with
two sample gaps of at least 193 and 769 Count, interleaving the
four arms. Each arm samples with refresh enabled, disabled for
the same bounded hold, and re-enabled.

Each sample reads VI_CURRENT and RI_REFRESH before and after
the CPU reads the first addressed RDRAM device's REF_ROW at
`0xA3F00014`. Count brackets enclose the whole sample and the
REF_ROW read. The MI RDRAM-register mode is used only for that
read. The test scores gate readback, beam progression, stationary
disabled BANK and REF_ROW, and restoration. The enabled phase
relationship and spacing remain observations.
[Qualification](qualification/timing-state.md#ri-bank-and-ref_row-phase)

## VI setup and beam witness

ID 1232 samples the inherited VI mode twice. The harness first
records V_TOTAL, H_TOTAL, LEAP, scanout registers and eight bracketed
CURRENT reads before parking VI. The case then collects the same
passive snapshot at entry, before its own mode writes. A cold batch
captures the launcher state before the SDK initializes its display.
The qualified cold tuple is from the EverDrive X7 menu launch.
A targeted rerun captures the current SDK display setup. Those
values are observations.

The programmed arms all use V_TOTAL 525, H_TOTAL 3093 and LEAP
`0C150C15`. The visible arm selects a private RGBA16 buffer and a
small display window. The empty-window arm clears both windows
with the same pixel depth. The disabled arm keeps the empty windows
and sets VI_CONTROL to zero. The first two arms record a field wrap
and successive CURRENT values. The disabled arm samples CURRENT
after a short settle. All arms retain their Count brackets and the
fixture restores the entry registers. [Raw result format](results.md#text)
[Qualification](qualification/timing-state.md#vi-setup-and-beam-witness)

## VI short restart

ID 1233 programs the same NTSC raster timing as #1232 with both
windows empty. Each trial detects the transition from normalized
CURRENT 126 to 128, then writes CONTROL 0 and reads CURRENT once.
Only CONTROL changes during the stop and restart. The six short
holds request 0, 64, 256, 768, 1536 and 2752 Count. The 4096-Count
hold repeats #1232's longer disabled interval. The zero-delay arm
includes the MMIO and polling overhead needed for the disabled read.
Each hold runs four times.

The first CURRENT read after CONTROL 2, the next two line changes
and the first field wrap have separate Count brackets. After the
short holds, the first read can retain the starting line or show
zero. The next observed value can be zero or two. After the long
hold, the first read is already at normalized line zero. The score covers the
sampled latch, the two changes at the start of the field, the
field wrap and mode restoration. Raw parity and elapsed Count
remain observations. [Raw result format](results.md#text)
[Qualification](qualification/timing-state.md#vi-short-restart)

## VI CURRENT publication holdout

ID 1234 starts on the transition from normalized CURRENT 54 to 56
with V_TOTAL 525, H_TOTAL 2047 and LEAP `07FF07FF`. It repeats the
same writes with empty windows and with a private RGBA16 scanout
window that includes the starting line. The requested CONTROL-off
holds are 0, 64, 112, 144, 256, 1024, 1824, 2304 and 4096 Count.
Each mode and hold runs four times.

The copied worker brackets 54→56 and gates the CONTROL store against
the shared DPC Count origin. It retains the opening and closing Count
stamps and both halves of the CURRENT read. The compact row checks
the realized store phase and certifies that the first read closed
within 256 Count of the old side of the line bracket. Every immediate
read in that aperture must retain the starting line. The CPU then
samples CURRENT until the enable write is due and reads it again
immediately after enable.
Separate brackets retain an old-to-zero change observed while
disabled and one observed around enable. If zero is first seen on
the immediate enable read, the bracket can span the write. A missing
zero bracket comes with the raw samples and first two changes. The
first field wrap, raw parity and signed Count bounds are retained.

The existing first changes into a fresh field, the first wrap and
mode restoration remain scored. The compact mailbox packet is `VPD1`.
Each compact window also runs one guarded restart. Its independent
cutoff bracket comes from the original 4096-Count hold, whose old-to-zero
transition is observed entirely before the enable write.

Selectors 1 and 2 sweep H_TOTAL 2047 in opposite orders. Selectors 3
and 4 repeat the controls at 3093. Each window uses four disable
placements within line 56. CURRENT alone, both CONTROL/CURRENT orders,
a serialized CURRENT and a delayed CURRENT use separate visits.
The first load occupies the same copied opcode slot. CONTROL readback
records delivery of the posted write separately from the readable
CURRENT value.

The `VPS1` packet retains the timed store, the 54→56 bracket and
independent reads around the next two horizontal opportunities.
Running controls observe the corresponding increments without
disabling the beam. Reenable arms place the CONTROL store on both
sides of each opportunity and sample CURRENT either immediately or
after a delay. A sample's full read bracket and the uncertainty in
the beam reference select its expected value. The ROM obtains the original
line cutoff from stopped-only controls at the first horizontal boundary.
It fits each window separately and holds out the 1456-Count stop placement.
Every resolved resume read must return line 56 before that cutoff or zero
after it. Samples whose brackets span the cutoff remain diagnostic.

A guarded restart adds reciprocal CURRENT-first and CONTROL-first visits
for each stop placement and window. CONTROL enable targets 352 Count before
the original horizontal boundary at H_TOTAL 2047 and 416 Count before it
at H_TOTAL 3093. The independent stopped read and the immediate CURRENT
visitor see 56. The reciprocal immediate CONTROL visitor reads back 2
from the same opcode slot. The visits exchange ports 64 Count after the
store's closing stamp. The middle CURRENT read further brackets the
restart's effect. At +160 CURRENT has already cleared,
while the stopped-only cutoff still lies ahead. The last CURRENT is
zero beyond that cutoff and within the first full line measured from
enable. This distinguishes restart clearing from the stopped line's
expiry. Version 4 retains both additional read brackets and the original
phase witnesses. The compact CURRENT-first representatives use stop
placements 64 and 960.
[SGI `rcp.h`, Video Interface registers](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm#L476)
[Decoder](../tools/check_vi_publication.py)
[Raw result format](results.md#text)
[Qualification](qualification/timing-state.md#vi-current-publication-holdout)

Selectors 5–8 probe the first reenable at CPU-clock spacing with H_TOTAL
2047 and 3093 in forward and reverse order. Both windows are closed. The
same copied CURRENT load is used for the Count-only lead-in and the visit
that reads CONTROL first. Two warmed, disjoint I-cache ranges cover the
original disable worker and the reenable sampler. The neutral path has no
MMIO reads after the enable store and before CURRENT. Timestamps stay in
registers through the dependent end of that read. A NOP sled sweeps the
opening, and three-stamp Count sequences recover the CPU half of each
opening and closing bound.

The dense sweep covers all six enable phases. Shorter sweeps move the
disable from nominal +64 to +960 Count or move the enable 224 Count
earlier within the same old line. Independent stopped and running controls
bracket the original line's next edge. The ROM checks that the early
CURRENT aperture closes before the stopped reference and that a later zero
read comes after it, within the first new line. At neutral openings through
+23 CPU clocks from the enable store, CURRENT must still be 56. Openings
at +56 CPU clocks and later must return zero. The intervening reads retain
their full apertures because a single monotone cutoff in CPU issue time
does not fit all observed replies. The CONTROL readback must report pixel
type 2 and is checked in its actual position relative to CURRENT. The
same warmed worker waits for the late CURRENT read at +256 Count past
the predicted old-line edge. The ROM checks the late opening against
that deadline. Copying the visit into the report begins after all
three reads. The stopped-only reference and the original headroom
guards still grade the old and new line observations.
[SGI `rcp.h`, Video Interface registers](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm#L476)
[VR4300 User's Manual, Count register](https://hack64.net/docs/VR43XX.pdf#page=164)
[VRE1 decoder](../tools/check_vi_reenable.py)

### VRE1 follow-up cache conflict

#4006 runs a copy of the old VRE1 report store order with fixed
addresses. Physical visit 1106 in the original `VRE1` sweep placed
its 100-byte record at `0x8027b128`. Its first two destination lines
share D-cache indices with the live parameters and offer stamps at
`0x801eb120` and `0x801eb130`. The test uses the original address
and the aligned placement of visit 1110 in the same RDRAM page.
Each placement runs with clean and dirty live lines containing the
same cached data. It uses the original order of the four header stores
and the intervening stack store, then reloads and logs the first offer
word. The stack slot is fixed and uses a separate cache index.

The worker warms its complete instruction range. With refresh paused,
it reads the victim page and then the output page through KSEG1 before
the DPC-relative gate, with no data access between the final primer and
the first store. Paired Count cuts bracket the header stores, the
dependent offer-word read, the store of that word, SYNC, and the
following dependent VI_CURRENT return. The reported clocks include the
fixed instruction spacing of each cut. Prefix visits expose tags
after the header stores and after the offer-word load. Indexed tag
reads only distinguish a valid line and its tag. Separate uncached
backing reads inside the worker witness whether a dirty word was written
back. The ROM also verifies the reread value and the destination words.

At test entry the shared quiet-field guard crosses a vertically empty
field and stops VI before the RCP phase calibration. This gives the
timed VI_CURRENT read a known starting state after earlier display
activity. Default starts with the existing phase-zero header-only
control, before any timed CURRENT read. The first invocation of the
scratch worker can reach the opening later after the RI edge than the
subsequent invocations. The prefix control keeps its original grade
and lets the worker settle before a complete visit. Default covers
all six DPC phases, and parameter 1 reverses the same visits.

For all #4006 selectors the decoder gives each row's execution
`sequence` and `opening_from_ri_count`. The latter brackets the final
opening stamp relative to the upper and lower RI edge stamps in CP0
Count. Compare the same arm, phase and operation in reciprocal orders
to separate first-entry delay from time inside the measured cuts.

### Spacing the final access after the offer-word reload

Parameters 2 and 3 sweep the final access in opposite orders. Both
use the conflicting output placement with the original clean and dirty
initial live lines. They keep the header stores, stack store, offer-word
reload, two RDRAM primers, and the DPC-relative opening at the compact
fixture's PCs. The post-reload branch keeps its original slot and delay
slot. Its target selects 0, 1, 2, 3, 4, 6, 8, 10, 12, 15, or 18 warmed
integer instructions before the fixed successor PC. No sample stores
or other data accesses occur in the runway.

The successor either reallocates the just-evicted output line, stores
to an independent cold line, stores to that line already resident, or
loads the independent line cold. The alternate index is 64 bytes from
the output base, on the same RDRAM page. The worker prepares its tag
before the two primers and retains tags at the beginning and end of
the cut. The timed load has a dependent use immediately after it, in
the slot also present in the store arms. Readback and an uncached
backing sample distinguish the loaded word, cached stores, and the
two original dirty victim writes. The compact prefix-only visits
independently witness tags at the stops before the final access.

Parameters 4 and 5 warm the two output tags clean with the same
initial words. They replace the four timed output header stores
with independent instructions and keep the stack store. The reload
therefore sees the same two destination tags as in the main spacing
sweep and displaces a clean output line. The tags, backing words,
and unchanged address of the successor distinguish that control.

The two Count reads at the demand close identify the Count half. The
successor issues seven CPU clocks after the first closing stamp, plus
the selected spacing. The decoder reports that DPC residue and the
successor cut with the spacing and the added dependent-use slot
subtracted, so the zero-spacing store is comparable with VFC1's
original relog cut.

Let `g` be the spacing, `q0` the zero-spacing issue phase modulo
three, and `q = (q0 + g) % 3`. Both cold stores have a normalized
cut of `45 + (q == 1)` after a clean eviction and
`max(45 + (q == 1), 54 + q0 - g)` after a dirty eviction.
The cold load is three clocks shorter in each case. The resident
store always gives eight clocks. Both compact initial-header arms
evict a dirty output line during the reload and use the second rule
in the spacing sweep. The ROM separately grades the prefix, issue
phase, SYNC and VI_CURRENT brackets. These bounds describe the
measured service of the two accesses.

[VR4300 User's Manual, D-cache and cache state](https://hack64.net/docs/VR43XX.pdf#page=277)
[Write buffer](https://hack64.net/docs/VR43XX.pdf#page=120)
[Cache tag readback](https://hack64.net/docs/VR43XX.pdf#page=155)
[Count register](https://hack64.net/docs/VR43XX.pdf#page=164)
[VFC1 decoder](../tools/check_vi_reenable_conflict.py)

### Header-store recovery and demand spacing

Parameters 6 and 7 of #4006 run `VFH1` in reciprocal orders with
each combination of two clean or dirty victim lines. The first
allocating SW, its following hot stack store, and its Count triplet
stay at the compact fixture's addresses. The header sweep inserts
0, 1, 2, 4, 8, 10, 12, 14 or 16 resident ALU slots between the
stack store and the second allocation. The demand sweep holds all
header stores at their original PCs and adds 0, 1, 2, 3, 4, 6 or 8
resident slots before the dependent LW. Zero-gap alias visits use
the compact instruction sequence through the demand close. The
worker takes no Count samples within the header stores.

The scope pauses refresh after the rising RI BANK edge and checks
both disabled endpoints for BANK high. The independent demand uses
a distinct index on the same page as
the original victim load. It runs cold at every demand spacing and
resident at gaps 0 and 8. The worker prepares and checks the index
before the two original KSEG1 primers. It retains the tag and backing
word after the demand close. The output and victim tags distinguish
eviction of a just-written header line from service at the separate
index. Independent demand visits keep the same LW dependence and
closing stamps as the alias demand. The measured header-close Count
pair gives the actual demand issue residue, seven clocks plus the
selected gap after its first Count read. Results retain all six
opening phases and grade the two cuts individually.

The first header SW targets output `+8` and evicts the higher-address
victim line. With that line dirty, the header remains at 96, 95 or
96 clocks for the sampled gaps through 12, indexed by opening residue
modulo three. Longer sampled gaps meet the measured clean header
cost for the same opening and spacing. Dirtying only the lower-address
victim leaves the header at the clean cost. The second allocation
evicts that lower-address line. If it is dirty, a cold demand at
zero spacing pays three more clocks than its settled phase cost.
The independent cold LW follows the alias LW across the sweep.
The independently resident LW takes ten clocks after subtracting
the demand spacing at both tested gaps.

## Stopped VI interrupt latch

ID 2845 begins each arm with an empty NTSC field and brackets the
transition of VI_CURRENT from 62 to 64. It parks V_INTR at 1023
and compares CONTROL zero with V_SYNC zero, CONTROL zero with
V_SYNC 525, and a running blank beam with V_SYNC 525.

After an initial VI acknowledgement, the ROM samples raw MI_INTR,
CP0 Cause, and VI_CURRENT, each group bracketed by Count. It repeats
the sample after one and a third nominal fields and after three and
a half fields, then acknowledges VI and samples again. VI is the
only enabled MI source and CPU interrupt delivery is disabled. Each
quiet sample requires VI and Cause.IP2 clear and all other raw MI
bits unchanged from the first sample. RI refresh stays enabled
throughout.

The final arm programs comparator 192, brackets the beam's move
from 192 to 194, and checks that MI.VI and Cause.IP2 remain asserted
through a second observation and clear on acknowledgement. The ROM
restores the saved VI programming and MI mask. Default and parameter
1 run the same four arms with the three quiet arms in opposite orders.

```sh
# USB: RUN 2845, or RUN 2845 00000001 for reverse. Then send RAW 2845.
python3 -B tools/check_vi_stopped_interrupt.py raw.bin --check
```

[Original-console qualification](qualification/timing-state.md#vsi1-stopped-vi-interrupt-latch)

## VI field and line IRQ cadence across Count rollover

Select ID 1235 from the menu or send `RUN 1235`. It can wait up
to one free-running CP0 Count lap, about 92 seconds at the NTSC
CPU rate. Full batches report the targeted-only skip
`0x00080000`. The fixture leaves Count and Compare free-running.

The VI uses V_TOTAL 524, H_TOTAL 3093, LEAP `0C150C15`,
serration and empty fetch windows. All three captures start at an
even field boundary. On NTSC the ROM separates periods ending on
odd and even fields, separates the corresponding field-to-line phases,
and checks both signed live-minus-idle field and IRQ period brackets
within ±320 Count. IRQ periods use their own cadence band, including
the promotion follow-up.
The first and last use a halted RSP. The middle capture spans
Count zero while the RSP runs a counted DMEM-writing scalar loop.
Every arm queues the same two aligned 4,096-byte silent descriptors
at DACRATE 1520. AI samples verify FIFO occupancy, progress and
promotion while the RSP samples verify the matched idle or active
state independently.

Only VI is enabled in MI and CPU Status.IE stays clear. The first
observed line interrupt is held for at least 12,000 Count before
the guest acknowledges it. The beam must continue while raw MI.VI
is pending. Each capture retains three field transitions and four
line interrupts, their acknowledgements and the activity samples.
Raw CURRENT and its parity bracket each MI read. A warmed
scratch observer keeps successive samples in registers until a
field, IRQ, Count wrap or timeout is observed. The caller supplies
the Count budget before entering the observer. The emitters report
modular Count brackets for field and line periods, the field-to-line
phase and signed active-minus-idle period differences. The archive
also pairs measured intervals by the starting field parity. The
scoring bands check cadence continuity over a narrow fraction
of one Count lap.
[Qualification](qualification/timing-state.md#vi-cadence-across-natural-count-rollover)

### AI promotion and the first CPU interrupt

After the cadence workload drains, ID 1235 runs a reciprocal
promotion comparison with the RSP active in every trial. It
starts both 4,096-byte descriptors on an even field and programs
VI_INTR to 482. The fixture acknowledges the initial AI admission
and the preceding VI line before the measurement window. Only AI
is enabled in the MI mask. At +1,490,000 Count, one arm keeps CPU
Status.IE clear and the other enables it through promotion.

The enabled arm's first handler samples Count, Cause, EPC,
CURRENT and raw MI through a fixed scratch image and log. It clears
CPU Status.IE before returning and preserves the MI mask. The foreground brackets both raw
edges, reads FIFO promotion and RSP progress, and acknowledges
AI and VI separately. It observes the next VI line and checks
the restored vector word. Signed offsets retain the timing of
both device assertions and the first CPU handler.

[Qualification](qualification/timing-state.md#ai-promotion-and-vi-with-cpu-delivery-enabled)

## Refresh-free memory baselines

IDs 32–35, 700–763, 781–795 and 900–947 suppress automatic RDRAM refresh
while a baseline probe runs. Refresh and peripheral-contention groups keep
it enabled. Blanking scanout alone does not remove refresh: RI uses VI HSYNC
as its trigger, even with `VI_CONTROL = 0`.
[RI refresh timing](https://n64brew.dev/wiki/RDRAM_Interface#0x0470_0010_-_RI_REFRESH)

The [shared guard](../src/refresh.c) requires blanked scanout and idle bus
masters, then temporarily sets `VI_H_TOTAL = 1023` and both LEAP values to
1023. It witnesses 512 RI bank-bit transitions before sampling. Untimed
setup keeps refresh enabled at this faster cadence. Before each pause it
witnesses a bank transition, waits 2 µs for the in-flight operation to settle,
and clears only the enable bit. The qualified console uses clean/dirty
refresh delays of 52/54 MClock cycles, less than 1 µs at nominal clocks.
A completed pause must fit in 3 ms; after 2 ms since the last full sweep,
the next pause first performs another sweep. The index probe's assembly
includes untimed data checks, so its entire wrapper needs about 2.2 ms.
Other C data verification runs with refresh re-enabled.

Cleanup completes another fast sweep before restoring the inherited
horizontal timing and the test's ordinary device state. A handled exception
re-enables refresh in the exception handler, before unwinding to cleanup.
Polling is bounded, and an expired budget or failed restoration is a setup
failure. The host model checks row retention across repeated pauses and the
return to slower timing, Count wrap, timeout and exception paths.

The initial broad diagnostics raced RI state: even writing back an
already-enabled `RI_REFRESH` could sample and rewrite its asynchronous bank
bit around a refresh event. An accelerated-refresh control with those writes
stalled after seven cases; omitting them completed all 64 cache cases.
Edge-aligned pauses also completed all 64. Unsynchronized pauses then
produced a data mismatch in ID 701 and stopped the run. The guard therefore
avoids redundant writes and clears enable only after the witnessed event
has settled. The internal RI failure is inferred from these controls, not
from an electrical trace.

Calibration interleaved normal refresh, accelerated refresh, and aligned
refresh-free samples in one ROM, in both visit orders. Three delay seeds
exercised Count and CPU/RCP phases; the Count-to-Count instruction words
were unchanged. The NTSC console completed 1,092 visits. The first 24 quiet
index visits exceeded the original 2 ms wrapper budget and were excluded;
a 48-visit follow-up qualified that group with the corrected budget.
Both diagnostic boots passed deliberate exception/restoration checks.
[Measurements and ROM hashes](../tests/fixtures/refresh-free-timing.json)

That first calibration narrowed 63 of 83 timing bands and preserved the
other 20. Shared cache-family bands cover the phase-swept individual samples;
refill bands cover the twelve-sample medians; index bands cover every sample.
A one-Count guard is added unless the existing narrower band already covers
the measured envelope. Contrast bands use independent endpoint differences.

| ID | Unit | Previous band | Initial refresh-free band |
| --- | --- | --- | --- |
| 33 | Count | 2630–2688 | 2633–2636 |
| 703 | half Count (`x2`) | 9062–9142 | 9000–9022 |
| 730 | half Count (`x2`) | 5394–5512 | 5390–5402 |
| 783 | half Count (`x2`) | 6212–6284 | 6158–6166 |

These measurements used the NTSC N64 with Expansion Pak and X7. The prior
PAL captures used automatic refresh and remain historical evidence; their
cache values do not apply to the changed measurement contract. PAL still
needs a capture of this implementation. The CPU/RCP clock relationship is
shared across PAL and NTSC; refresh-free references are not split by TV flag.
The subsequent preparation and timestamp integration below supersedes the
cache/refill bands in that historical table.

## COP1 data-cache timing

The timed loops run `LW/LWC1`, `LD/LDC1`, `SW/SWC1`, and `SD/SDC1` over
128 distinct 16-byte cache lines. Each memory instruction is followed by an
independent integer `ADDIU`. The loop and final `SYNC` are identical across
opcodes. Before the timed window, the assembly invalidates the tested
indices, fills the target lines for the hot case, or fills the conflicting
tag 8 KiB away. The dirty case also modifies that tag. The guest masks CPU
interrupts and pauses VI scanout for sampling.
[Setup and controls](../src/cop1/cop1.c) · [Timed loops](../src/cop1/cop1_programs.S)

Preparation uses the [quiet VI/HSYNC window](access-state.md#quiet-cacherefill-windows)
and finishes with uncached reads of the first target word and a
private word 4096 bytes away, followed by three NOPs. The guest reconstructs
each interval in CPU cycles. Six Count readings
with known odd instruction spacings expose the half-tick phase and validate
the timestamp sequence; an invalid receipt fails with `50484153` (`PHAS`).
The timestamp prefix and suffix are explicitly warmed in I-cache. The
original instructions between the scored Count reads remain unchanged.
[Timestamp reconstruction and controls](timing-state.md#recovering-the-sub-count-phase)

Each row checks four visits, or eight when either arm evicts dirty lines.
Contrast rows remeasure both arms and alternate their order. Every paired
difference must pass independently. CPU-cycle units equal the legacy
half-Count (`x2`) units.
All eight hot opcode rows now require exactly **517 CPU cycles**; their four
COP1-minus-integer contrasts require zero. Every sample checks the final
load or store operand and checks the
target words in backing RAM after cleanup. The dirty-victim check reads the
donor words through the uncached alias before that cleanup.

| IDs | Timing measurement |
| --- | --- |
| 700–731 | Absolute cost per opcode, in invalid, hot, clean-conflict and dirty-conflict order |
| 732–747 | COP1 minus integer for each matched opcode pair, in the same state order |
| 748–763 | Invalid minus hot and dirty minus clean, for each opcode |

The current bounds use the quiet-window, phase-aware calibration and
[full-suite holdouts](../tests/fixtures/quiet-timing.json). The
[earlier PAL measurements](../tests/fixtures/pal-timing.json) and standalone
refresh-enabled experiments explain the change of contract: individual
NTSC dirty-load intervals spanned 4531–4572 Count, and PAL also exceeded the
old dirty medians. In the matched diagnostic, dirty LW's individual spread
fell from 39 Count with normal refresh to 6 without it; dirty SWC1 fell from
40 to 5. Hot arms stayed at 258–259 Count in all three modes. Refresh thus
accounts for a large component of the former variability. Later HSYNC
controls reduced the remaining spread further, as described in the
[access-state study](access-state.md).

The earlier refresh-enabled standalone boots measured 258–259 Count in every hot arm,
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
[Timing bounds](../src/cop1/cop1_cases.inc) · [Integrated qualification](qualification/cpu.md#earlier-cop1-qualification)

## COP1 single-precision issue timing

Each warm Count window has 128 iterations of 16 operation slots. The
matched NOP arm uses the same loop and register readback. In the independent
arms two source registers stay fixed and the operations rotate through
eight destinations. Each dependent arm feeds the output back into the
next instance of the same opcode. The guest reloads its inputs and sets
round-to-nearest before each sample. It checks all eight destinations
and permits only the FCSR inexact flag and cause. Rows 764–772 report the
absolute NOP, chain and independent costs. Each of four visits must
meet the exact cost in CPU clocks. Rows 773–780 check each paired
difference separately, reversing measurement order on alternate visits.

The assembly probe executes two warmup iterations through the loop and
readback, then reloads the operands and FCSR without returning to C.
The timed path uses only registers. Checked Count triplets at both
ends recover each sample's opening and closing half. The NOP control takes 4 opening
clocks, 128 × 19 loop clocks and 8 result transfers, or 2,444 CPU clocks
(1,222 Count). The 128-iteration contrasts below are in CPU clocks.

| Opcode | Independent-NOP ID | CPU clocks above NOP | Chain-independent ID | Additional CPU clocks |
| --- | --- | ---: | --- | ---: |
| ADD.S | 773 | 4,096 | 774 | 1,920 |
| MUL.S | 775 | 8,192 | 776 | 1,920 |
| DIV.S | 777 | 57,344 | 778 | 1,920 |
| SQRT.S | 779 | 57,344 | 780 | 1,920 |

The 1,920-clock difference is one CPU cycle per adjacent dependent pair
within the unrolled body. The inputs stay finite and normal. ADD.S uses
exact binary fractions and MUL.S and DIV.S alternate 1.03125 with its
rounded reciprocal. The dependent SQRT.S arm starts at 2.25 and converges
to 1.0. The independent arm repeatedly takes the square root of 2.25.
The bounds apply to these operands and the tested same-opcode schedule.
On the standalone guest, selected Mupen v21 reports zero for all eight
contrasts and selected ares v14 misses the additional chain cost.

The four absolute DIV.S and SQRT.S rows (#769–772) also score separate
2-, 31-, 32-, 64-, 95- and 96-iteration visits. Every visit enters the same warmed
loop at the same instruction and consumes all eight results at the end.
The prefixes change only the loop counter and add no observations inside
the train. Their spans include the same 12 opening and readback clocks,
467 clocks per independent iteration, and 15 more clocks per chained
iteration. The independent 31- and 95-iteration visits have odd CPU-clock
totals. The shorter checks can catch an emulator error that cancels before
the 128-iteration close. `RAW` after any of these four IDs retains all seven lengths as an ISP2
packet. [Packet format](results.md#cop1-issue-prefixes)

Both `reference-fpu-issue-n64-01/02` captures produced identical packets.
The standalone ROM SHA-256 was
`9684c79d5f5aa29cac45859ab7f1a4c549cbd558dc93256f3bb136baac6ef363` and the
packet SHA-256 was
`018649009f5e3418c4ca4e38ce881ba2d1fae2917dde1aa3c6acffe337078bfc`.
[Operands and result checks](../src/cop1/cop1.c) · [Timed loops](../src/cop1/cop1_programs.S)

## Mixed COP1 matrix packing

ID 796 packs 64 rows of four single-precision values into signed
16.16 fixed point. Each row stores two packed high-halfword pairs
and two packed low-halfword pairs. Signed, fractional and
sub-fixed-LSB operands rotate through the lanes. The test checks
each stored word, unchanged inputs, outside guards, conversion
flags and dirty-donor publication. Every arm produces the same
packed-data fingerprint.

The tight schedule runs LWC1, MUL.S, TRUNC.W.S and MFC1 for each
element before starting the next. The spaced schedule groups the
four loads, four multiplies, four conversions and four moves.
The instructions, register assignments, iteration count, integer
packing and stores match. Both instruction paths are warmed before
preparing the data cache. A resident Count gate sweeps all six
opening phases. Count triplets before the loop and after the
stores' SYNC resolve the half ticks.

Each schedule sweeps 64 input lines and 64 separate output lines.
The hot arm fills both sets before the sweep. The clean and dirty
arms install competing tags exactly 8 KiB away at the same indices.
Only the dirty arm mutates the first word of each donor line.
The six arms run in forward and reverse order over eight visits.
VI scanout is stopped, the other bus masters are idle and ordinary
RDRAM refresh stays enabled.

The resident loops score 4,357 CPU clocks for the tight schedule
and 3,653 for the spaced schedule. The cold arms keep the qualified
tight-minus-spaced, clean-minus-hot and dirty-minus-clean Count
contrasts. The timing row expresses those contrasts in CPU-clock
units. The USB report retains the coarse Count observations, and
`RAW 796` retains the six measured stamps and CPU-clock interval
for every arm.
[Console qualification](qualification/cpu.md#mixed-cop1-matrix-packing)

### Refresh-gated packing prefixes

**#796/1 and #796/2** run CPD1 in reciprocal order. The copied
worker uses the original tight and spaced packing instruction
bodies at the same scratch PC. The iteration counter selects 1,
2, 4, 8 or 64 rows. The input and output planes remain 1,024
bytes apart, regardless of length. Each short cut verifies the
untouched output suffix and checks backing publication for all
evicted donors. First and last input and output tags are sampled
on each side of the measured body.

Each visit brackets an RI BANK rise with refresh enabled and VI
stopped. The last uncached read primes the last donor page in
both cold arms. The Count-only gate selects the same CPU/RCP
residue against the guarded DPC origin at leads of 192 and 2,760
Count from the closing BANK stamp. The packet retains both
opening and closing Count triplets and the RI state after the
last timed stamp. The ROM requires intersecting refresh-relative
opening brackets for the three cache preparations before scoring.
[VR4300 Count §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[Cache busy and write buffering §§4.6.5–4.6.7 and 4.9](https://hack64.net/docs/VR43XX.pdf#page=110) ·
[Cache-line replacement §11.3.2](https://hack64.net/docs/VR43XX.pdf#page=280)

At the early gate the dirty victim adds exactly 3, 15, 39 and
87 CPU clocks at 1, 2, 4 and 8 rows, respectively. The 1- and
2-row cuts retain those differences at the later gate. The
late 4- and 8-row cold spans and the 64-row cold spans are
retained as observations. The original 64-row CPK1 verdict
remains a separate holdout. The resident comparisons keep both
schedules' absolute clocks at every prefix length.

Default #796 also runs the 1- and 8-row early-gate comparison in
all six phases. Its raw report stays CPK1. **#796/3** exports the
same compact CPD1 cohort on its own.

### Independent input and output victims

**#796/4 and #796/5** run the CPS1 crossover in reciprocal order.
They keep the CPD1 input and output addresses, tight and spaced
instruction PCs, and all six DPC-relative phases at the early
192-Count refresh gate. The four preparations install clean donor
lines at both indices, then dirty the input donors, the output
donors, both, or neither. The 1-, 2- and 4-row cuts follow the
original loop through SYNC. Each quartet pairs its actual opening
brackets. The signed interaction is both minus input minus output
plus neither, in CPU clocks.

The one-row pre-store visit uses the same binary prefix and puts
the first closing Count read at the original first SW's PC. It
verifies all four MFC1 words, the input donor's backing publication,
the retained output tag and unchanged output memory. A separate
output-donor flush verifies the prepared dirty word after the cut.
This interval includes the loads and conversions and the first
three integer packing instructions. It can resolve the first
load-side contrast independently of the store tail. Longer cuts
use the unmodified backedge and continue through the output
stores.

Across the six phases and both schedules, the pre-store interval
has zero dirty-victim contrast. The complete 1-, 2- and 4-row
cuts add 3, 6 and 12 clocks for input victims and 0, 9 and 27
for output victims. The contrasts add exactly. The complete
one-row interval already includes the input cost after the first
store aperture. Each added row contributes three input clocks
and nine output clocks. The latter requires a following row in
this loop. These checkpoints leave the exact stalled instruction
within the row boundary unresolved.

The VR4300 manual describes dirty load and store misses as
replacements with write buffering. The store miss also merges the
new data into the fetched line. The N64 RDRAM service interval
and the overlap of those requests with later rows are measured
here. [VR4300 User's Manual §4.9](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[§11.3.2 and Table 11-1](https://hack64.net/docs/VR43XX.pdf#page=280)

**#796/6** exports the compact CPS1 comparison. Default runs
it at one gated phase for both schedules with the one-row
pre-store cut and the one- and four-row complete-loop cuts.
Its raw report remains the original CPK1 packet.
[CPS1 console qualification](qualification/cpu.md#cps1-independent-cop1-victims)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 cpd1.z64 796 1
python3 -B tools/check_cop1_pack_scope.py mailbox.bin --check > decoded.json
```

[Console qualification](qualification/cpu.md#cpd1-dirty-victims-in-packing-prefixes)

#### First miss after output allocation

**#796/7 and #796/8** run CPN1 in reciprocal order. They use the CPS1
clean and output-only dirty arms at the 192-Count gate for both schedules
and all six phases. Both arms use the same prewarmed image and instruction
addresses at each cut. The row-one branch selects how many independent
integer instructions execute before the fixed first LWC1 in row two.
The first cut puts the closing Count read at that load's PC. The next cut
follows the LWC1 with a dependent MFC1 and integer move before reading
Count, and verifies the transferred word. The two-row cut continues through
the packing loop and SYNC. The original unpadded two-row loop is a control.
All cuts check the BANK opening bracket, tags, output and sentinels.

Original hardware gives the same signed output-dirty minus clean times
in both schedules and all phases.

| Extra integer slots | Before LWC1 | Through LWC1 and transfer | Two rows |
| ---: | ---: | ---: | ---: |
| 0 | 0 | +9 | +9 |
| 3 | 0 | +6 | +6 |
| 6, 9, 12, 18, 27 | 0 | +3 | +3 |

Times are CPU clocks. The first nonzero contrast appears in the
load-and-transfer interval. Six clocks are hidden by six independent
slots. Three clocks remain through the longest tested gap and through
the two-row cut. The cuts resolve the load-and-transfer interval as a
whole, with individual RDRAM commands inside that interval unmeasured.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 cpn1.z64 796 7
python3 -B tools/check_cop1_next_miss.py mailbox.bin --check
```

### Single-edge packing holdouts

ID 797 retains the 64 four-value rows and mixed COP1/stores of
#796. Each 60-slot loop moves just one first-lane producer/consumer
gap through zero, one and six intervening NOPs. The other two gaps
stay at six. NOPs move from a reserve after MFC1, keeping the
remaining lanes, loop control and integer stores at fixed offsets.
Each timed body is warmed after preparing the data cache.

| Case | Edge | Operand |
| --- | --- | --- |
| 0 | LWC1 to MUL.S | First word of each input line |
| 1 | MUL.S to TRUNC.W.S | Power-of-two multiplier 65,536 |
| 2 | MUL.S to TRUNC.W.S | Ordinary finite multiplier 98,304 |
| 3 | TRUNC.W.S to MFC1 | +0.0 conversion input |
| 4 | TRUNC.W.S to MFC1 | +37.625 conversion input |

The two multiplier arms keep the same input. Their products are
0.3125 and 0.46875. The conversion cases use a direct conversion
input and a matched independent multiply. Positive zero converts
to 0 and 37.625 converts to 37. Each case retains the same packed
words at every gap. The other three lanes carry rotating
signed fractions. Each arm verifies every packed word, input and
guard, the multiply result, FCSR and dirty-donor publication.

Hot and clean/dirty 8 KiB alias states match the #796 geometry.
A fourth state for case 0 misses on the first input load of each
row and keeps the output lines hot. Each of four visits contains
the full matrix, with the order reversed on alternating visits.
Refresh remains enabled while scanout and the other bus masters
stay idle. Count triplets recover the opening and closing half-ticks
for the exact hot times. The one- and six-NOP controls take 5,125
CPU clocks with the power-of-two multiplier, load edge or conversion
treatments. Adjacent use adds 64 clocks, and the finite multiplier
adds 192 clocks at each gap. USB retains signed Count contrasts for
all cache states.
[Console qualification](qualification/cpu.md#cop1-packing-single-edge-holdouts)

### Paired FR modes for COP1 packing

ID 699 runs #797's five hot packing cases with zero or one
intervening NOP under both FR=0 and FR=1. Each pair uses the
same compiled 64-row kernel, input bits and cache preparation.
All COP1 operands in the timed loops are single-precision or
word operands, using even-numbered registers throughout.
Four visits alternate which mode and case order runs first.
ID 797 uses the same even-register kernels and retains its
six-NOP and alias controls. [NEC VR4300 instruction manual](https://hack64.net/docs/VR43XX.pdf#page=611)

Each sample checks the fixed-point output words, input and
guards, donor backing and independent product and FCSR
readbacks. Status records the entry value, both measured
modes and restoration. The full 64-bit contents of all ten
affected FPRs are saved in FR=1, restored on both exit paths,
then read back for a bitwise comparison. FCSR is restored and
checked independently.

Each FR mode is scored against the same exact hot times as #797.
USB gives absolute Count and signed FR=1 minus FR=0,
adjacent minus one NOP and finite minus special-operand
contrasts. [Console qualification](qualification/cpu.md#paired-fr-modes-for-cop1-packing)

### Mixed memory and arithmetic issue

Use `RUN 797 00000001` for the stopped-scanout CMX1 scope and
`RUN 797 00000002` for the visible NTSC scope. Export the packet with
`RAW 797` or use [the cold mailbox](development.md#cold-run-scope-mailbox).
Decode packets with `tools/check_cop1_mixed.py`.

Each of eight reciprocal visits runs the full matrix. A warmed
64-iteration loop uses the same input and output addresses, memory
instruction PCs, branch, arithmetic and pointer operations throughout.
Each load and store touches its own 16-byte line. The warm target,
clean conflicting tag and dirty conflicting tag use the same addresses
and indices. The dirty arm changes a tagged word per donor line and
verifies every donor word in backing RDRAM after the loop. All arms check
the loaded register, exact ADD.S and MUL.S result bits, FCSR, output
lines and untouched words, including both edge canaries.

The integer-load dependency runs through MTC1. The COP1 direct
schedule does integer pointer work either before ADD.S or immediately
after it, and assigns the same otherwise idle MTC1 slot afterward.
The COP1 bridge schedule keeps MTC1 in the same position as the integer
arm. In independent visits both arithmetic operations read a
preloaded register with the same input bits. The store uses the same
preloaded value in a GPR and an FPR. The two ending Count stamps
separate loop issue and the subsequent SYNC.

Quiet visits run after an empty vertical field with scanout stopped.
Visible visits start from a bracketed halfline-192 transition with
a fixed RGBA16 plane. CP0 Status and Cause, raw MI, the diagnostic
MI mask, idle-device guards and RI refresh readbacks are retained.
The decoder reports signed within-visit counts and the subset of visible
comparisons with intersecting measured opening brackets. The guest
scores the data and setup guards in both scopes and the hot issue
differentials in the stopped-scanout scope. Refill and visible-scanout
timing are observations.

### Dependent descending cache triples

Select **Descending cache triples** under #797 or send
`RUN 797 00000003` followed by `RAW 797`. DCT1 visits 32 generated
80-byte records with an LW and two dependent LWC1 instructions.
The descending arm uses offsets 32, 16 and 0 in each record.
The ascending arm visits the same three lines in the opposite
order and both advance by 80 bytes to the next record.

Both directions run the same copied and warmed assembly. The LW
returns the line pointer used by the two scalar loads. Four issue
slots separate the first two loads, including a cached spill and
reload through a private stack word. Seven issue slots separate
the scalar loads. The resident, clean alias, middle-line-dirty
alias and all-dirty alias arms run the same code. Physical demand
and alias bases are `0x1BC1C0` and `0x1BE1C0`; the independent
scanout plane is at `0x1CED80`.

Two reciprocal orders cross the cache preparations with visible
320-wide NTSC RGBA16 AA0 and an empty vertical window. Both leave
the beam running and open from a bracketed halfline-192 edge.
The Count stamps separate issue and SYNC, with a beam sample
before issue and after ordering. CPU interrupt delivery is masked,
SP, DP, AI, PI and SI are quiet, and RI refresh remains enabled.
The packet retains the exact tag identity for each active line,
the integer, scalar and spill checksums, and the demand and victim
backing hashes. TagLo exposes validity. The guest verifies the
dirty preparations through their changed backing words after eviction.

The decoder reports signed order, residency, victim and scanout
contrasts for shared opening apertures. The scope grades setup
and functional witnesses and retains the Count outcomes as
measurements.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dct1.z64 797 00000003
python3 -B tools/check_cop1_cache_triples.py --check cold-a/mailbox.bin
```

## LW refill history and load-use timing

The four schedules measure one isolated LW, an ordered 128-line walk,
the same 128 addresses interleaved across two source pages, and the
ordered walk with an adjacent dependent ADDU. The interleaved walk
rotates the seven-bit line index to visit 0, 64, 1, 65, and so on. The
guest changes only the follower's source-register field when selecting
dependency. The measured LW and ADDU execute at the same addresses in
every arm. The Count window matches the standalone assembly. A later
checksum uses each loaded word after the first-use slot.
[Timed assembly](../src/memory/refill_program.S)

The probe uses private RAM with the standalone fixture's offsets within
the D-cache and RDRAM pages. Assembly prepares the invalid or hot data
lines, then reads the first target word and a common uncached prime word,
followed by three NOPs before the timing branch. These two reads reduce
ordered/dependent refill variability without changing the scored loop.
The guest warms the exact patched instruction window on every visit.
Each result uses twelve intervals for each arm, alternating forward and
reverse visitation order. The checks cover the order-dependent checksum,
follower accumulator, final loaded word and uncached prime. Sampling
pauses VI scanout and masks CPU interrupts. Skip reason 1 indicates the SP
or RDP was already active. [Sampling and controls](../src/memory/refill.c)

| IDs | Measurement |
| --- | --- |
| 781–788 | Absolute cold and hot costs for isolated, ordered, interleaved and dependent schedules |
| 789–792 | Cold minus hot for those four schedules |
| 793 | Interleaved cold excess minus ordered cold excess |
| 794 | Dependent minus independent follower on hot lines |
| 795 | Dependent cold excess minus independent cold excess |

The rows report CPU cycles, numerically equal to the legacy half-Count
(`x2`) units. Six Count reads recover and validate the CPU half-tick phase.
Each of the twelve repetitions must pass independently. Contrasts use the
arms from the same repetition, including both cold and hot pairs for the
interleave and follower effects. The original instructions between scored
Count reads are unchanged.

Automatic refresh is disabled for each bounded probe and enabled for C
verification. Cache and refill probes now also blank vertical fetch state,
align after a fresh long-HSYNC line edge, and stop VI before priming/scoring.
Ordered, interleaved and dependent cold bands are 6160–6163, 6917–6920 and
6163–6166 CPU cycles respectively. These include a one-cycle margin around
measurements from ordinary and upper-RAM buffer placement.
[Quiet-window controls and remaining variance](access-state.md) ·
[Physical calibration and holdout](qualification/cpu.md#lw-refill-calibration-and-holdout)

These historical standalone measurements had refresh enabled:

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

### Two uncached setup reads before one cached load

**#2520 UCP1** uses the isolated #781/#782 body at its original scratch
PCs. A control runs the original adjacent uncached loads, three NOPs,
and warmed Count prefix. The observed arms stamp Count before either
load and reuse the prefix triplet to close the setup interval. Replacing
the second load with a NOP measures the first alone. All samples stay
in registers until the cached load and its closing triplet finish.

The target and first uncached load use physical `0x1ba400`. The second
load uses `0x1ba408` on that page or the original `0x1bb000` on another
page. The timed cached load hits, fills an invalid line, or evicts a
dirty victim at `0x1bc400`. The packet retains the cache tags, donor
writeback, primer words, setup and loop stamps, and half-Count phases.
The shared quiet fixture empties and stops the VI window, pauses refresh
for each visit, and restores it before checking the data. SI stays idle.

The nominal three-NOP gap is intact. A warmed detour adds four through
nine intervening clocks while keeping the two load PCs and Count prefix
fixed. Default covers gaps 3, 4, and 5. Arguments 1 and 2 include all
seven gaps in opposite starting visit orders. Each gap uses both Count
halves of the same DPC-referenced opening residue. Changing the gap
covers all six launch phases of the cached body in the full sweep.
The ROM checks exact setup clocks for each primer and exact body clocks
at the measured launch phase. Count runs at half the CPU clock. The
decoder subtracts the fixed instructions from the setup interval and
retains the signed changes in launch phase and loop cost. This measures
CPU-observed intervals. The individual SysAD request edges remain open.
[VR4300 manual §6.3.3, Count](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[§11.3.2, data replacement](https://hack64.net/docs/VR43XX.pdf#page=280) ·
[§§12.5.2–12.5.4, cached misses and uncached loads](https://hack64.net/docs/VR43XX.pdf#page=304)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 ucp1.z64 2520 1
python3 -B tools/check_uncached_pair.py --check raw.bin
```

[Original-console qualification](qualification/cpu.md#ucp1-two-uncached-setup-reads)

## Clean refills across 2 KiB RDRAM pages

IDs 798 and 799 run separate 64-line KSEG0 sweeps with LW and
LWC1. Each layout pairs hot and clean, invalid cache lines.
There are no timed data stores or dirty donors. Six independent
instructions separate each load from its result use. A common
uncached prime outside the Count window sets recent RDRAM
history, and the timed instructions are warmed after setup.

| Layout | First physical address | Load order |
| --- | ---: | --- |
| 0 | `33A400` | Consecutive lines within the first page |
| 1 | `33A800` | Consecutive lines within the second page |
| 2 | `33A600` | 32 lines before the boundary, then 32 after it |
| 3 | `33A600` | The same crossing addresses, alternating pages |

All layouts use the same loop for a given opcode. The guest
checks the loaded words through an order-sensitive hash and
last-word readback, and verifies the prime and source afterward.
Eight visits alternate forward and reverse. Each reports raw
Count, signed cold minus hot, the crossing excess relative
to each within-page control, and interleaved minus crossed
on the exact same addresses. Each visit must pass the cold-minus-hot
check for each layout and the added interleaving cost. The single-crossing differences are
reported with their observed ranges.

Assembly clears all 64 indices, fills the hot arm, and preloads the
entire gate and timed path before selecting the opening. ID 798 uses
stopped scanout and ordinary RDRAM refresh, anchored to a BANK rise.
ID 799 uses a fresh VI line edge and stops VI. Both prime the same
third page and wait 192 Count from the closing edge stamp. The ROM
requires an edge bracket no wider than 128 Count and a measured start
age of 192–204 Count including loop exit and register setup.
ID 799 repeats the same matrix in the bounded quiet window,
restoring refresh after each probe. It reports the stage and
reason if setup or a timed-window precondition fails. Both IDs
record AI_STATUS/LEN/STATUS and raw MI before the outer guard
and after entering or rejecting quiet setup. The outer guard
allows zero AI_LEN with FULL clear. Quiet entry also requires
raw BUSY and FULL clear before changing refresh. A setup
rejection or timeout can leave zero measured Count intervals.

The cold scope can select 798 directly, before the startup display.
Parameter `0` preserves the inherited H_SYNC. Parameter `1`
programs H_SYNC 3093 while VI is stopped and restores the inherited
value at cleanup. Both use the 192-Count wait, leave RI programming
untouched and use the same per-visit timing checks. Cold selection of
799 provides the quiet companion with the original wait.

The RPG1 capture pairs each timed row with its opening bracket.
ID 798 also records a BANK read immediately after the closing Count
stamp and ten consecutive observed BANK changes before the matrix.
The changes show the effective period under each H_SYNC. Each
post-window read provides an endpoint state for that trial. The
timed loop itself contains no RI reads.
[AI startup qualification](qualification/ai.md#quiet-refill-ai-startup)
[Console qualification](qualification/cpu.md#clean-refills-across-2-kib-rdram-pages)


### Sustained four-word clean refills

ID 1505 runs in the main ROM with an Expansion Pak. It times
four integer loads and four dependent signature updates per line.
The immediate and three-slot-spaced templates execute at the same
cached address. The load, branch and Count instruction PCs are
identical. The instruction stream is primed and the timed body has
no MMIO, stack accesses or data stores.

The long cold arm reads 65,536 contiguous 16-byte lines at physical
`500000` with refresh enabled. The resident control executes the
same 65,536 iterations over 256 primed lines. A 256-line crossing
and four 64-line layouts run with refresh on and with a bounded
refresh pause. The small ordered and interleaved visits use the
same addresses, rotating between two 32-line halves. The partner
starts at `500800` for the adjacent layout and `502800` for the
nonadjacent layout, preserving cache indices and low row offsets.

Before measuring, the guest crosses a field with the vertical
aperture empty and stops VI. It checks idle DMA and an empty AI
queue. Every arm starts with invalidated D-cache indices, primes
the resident footprint when applicable, and reads a fixed uncached
word in a separate page before starting Count. NTSC short
refresh-enabled arms wait for a bank transition and open 1,152–1,279
Count after the sampled edge. This fixes the refresh aperture across
hot and cold reciprocal visits. Version 3 retains the observed edge
timestamp and verifies the bank transition in the existing packet
fields. The short refresh pause is bounded to 24,000 Count, checked by
register readback, and followed by at least 45 ms of recovery. Cleanup
restores refresh and device state on faults.

The guest checks the result signature, final word and address,
iteration count, full backing pattern, guards and copied code.
The ROM scores resident duration, the cold-minus-resident excess,
the long consumer contrast, the short refresh contrast and the
interleaving penalty with refresh paused. With refresh enabled the
ordered and interleaved refill costs are scored individually. Their
signed difference retains the observed refresh-phase spread.
The result bits `0x20` through `0x200` identify resident, long,
short, refresh and page-order timing failures. PAL and MPAL run the
same fixture and score the functional and resident timing controls.
With those controls passing, the result row reports the observed
Count interval spanning the two long, cold, immediate visits. The
cold timing limits apply on NTSC. For calibration, send `RUN 1505`
and then `RAW 1505` before running another test.

```sh
python3 -B tools/check_refill_stream.py report.bin > decoded.json
```

The packet retains opening and terminal Count, the raw refresh
words and gate interval, and the absolute timings. The decoder
reports cold-minus-resident, immediate-minus-spaced, refresh
off-minus-on and interleaved-minus-ordered signed differences.
[Console qualification](qualification/cpu.md#sustained-four-word-clean-refills) ·
[Refresh pause qualification](qualification/cpu.md#bank-synchronized-refill-stream-refresh-pauses)

#### Clean refill spacing

The same test also runs a short two-line sequence with a direct
load/consume continuation and instrumented register-only gaps. The
instrumented body keeps both load PCs and all four Count PCs fixed.
The first return stamp follows a dependent use and the next request
stamp precedes its load by one issue slot. The closing stamp follows
the second dependent use. These are CPU observations around the
loads. The direct continuation carries only the two outer stamps.

The ascending same-page and crossing pairs use physical
`5007E0→5007F0` and `5007F0→500800`. The `500810→500800`
pair shares the second demand with the crossing arm. Each pair
varies independently whether the first and second lines are
resident. Before the timed body, each arm warms the code and
reads the same two uncached words from other pages. Visit order
reverses. Each arm waits for RI BANK to rise with refresh enabled,
reads the two uncached words and opens 192–207 Count after the
upper edge stamp. Both demand indices are written back and
invalidated before warming the selected lines.

The spacing rows retain the four hardware timestamps, both loaded
words, execution length and refresh readback. The trace uses the fixed shared
probe buffer and is available through the usual last-test RAW command.
Timing bit `0x400` reports spacing failures. The guest scores the
resident intervals on every region. On NTSC, it also scores the
matched-destination contrasts at every measured gap in both orders. The decoder
reports each load interval, measured return-to-request gap,
cold-minus-hot demands, the interaction with primary residency,
and crossing-minus-same-page differences for both comparisons.
It can still read the original stream-only packets.
[Spacing qualification](qualification/cpu.md#four-word-refill-spacing-follow-up)

#### Four-word spacing across an RI refresh edge

Default row #1527 runs 96 visits with an Expansion Pak. It keeps both
address orders, both refresh states and all three launch ages. Each
age uses three cold gaps and the resident control.
The same ROM checks apply to the measured pairs. Fast omits this row.
Use `RUN 1527` and `RAW 1527` for its RRF1 packet.

Use **R Edge** with #1505 selected in the results list or in its
[optical trace view](results.md#diagnostic-traces)
for the short refresh profile, or send `RUN 1505 00000001` followed by
`RAW 1505`. The profile requires an Expansion Pak and idle DMA.
It uses H_SYNC and both LEAP values of 2047 on NTSC, 2088 on PAL and
2045 on MPAL to keep the physical line period approximately constant.
VI crosses a field with an empty horizontal and vertical aperture before
it is parked.

The assembly loads four words on each of four consecutive 16-byte
lines. One address order sits inside a 2 KiB page. The other
crosses the page boundary between lines two and three. Six amounts
of register-only work between lines cover the direct continuation
and gaps on both sides of 64 Count. The instruction layout stays
fixed. Separate all-resident zero-gap visits are the hit control.
The first load and its dependent use on each line are bracketed
in registers, with a final Count after all 16 loads. No observers
access MMIO or memory inside the timed body. First-word Count
includes the adjacent dependent use and the two Count endpoints.

Both refresh arms use a preceding RI.BANK observation and the
same launch ages of 384, 1712 or 1832 Count from its upper bound.
The first visit always targets BANK 0 and the second targets BANK 1.
This controls bank parity and time since the edge. The internal refresh
row and offset from console RESET are still unmeasured.
The pause clears only refresh enable after settling that edge.
It restores refresh before publishing results and allows 45 ms
recovery. The guest caps the aperture at 4096 Count and has an
exception cleanup path. It retains the preceding edge, the
pre- and post-body RI read brackets, the first following observed
transition, and actual opening and demand ages. An in-body bank
change is bounded by the two RI reads. Bank parity alone does not
count completed refresh transactions.

The score checks data, warm hits, state and overlapping launch-age
windows at each phase on all regions. The quiet-age and resident arms
share a CPU/RCP opening phase. The launcher uses a common Count origin,
and RRF1 version 4 records the adjacent Count stamp that verifies the
opening half. The NTSC score also checks quiet
cold service and requires a matched late pair with extra aggregate and
first-word Count at both later ages in each visit. PAL and MPAL retain
the cold intervals for calibration. The raw record keeps each lane and
every signed pair. The refresh capture also records whether VI parked
and AI emptied, and the raw RI refresh register before and after the
experiment, including when a prerequisite fails. Use the stream reader
for the ordinary **A Run** run and the refresh reader for **R Edge**.

```sh
python3 -B tools/check_refill_stream.py trace-1505-CRC.bin > stream.json
python3 -B tools/check_refill_refresh.py trace-1505-CRC.bin > edge.json
```

[Original-console and ares results](qualification/cpu.md#four-word-refill-spacing-across-a-refresh-edge)


## Quiet RDRAM returns across CP0 Count writes

On an NTSC Expansion Pak console, send `RUN 1512` and then
`RAW 1512`. The assembly measures single uncached reads and two
back-to-back reads of the same or next word at a fixed physical
address. A matched NOP and three Count seeds hold the instruction
path constant. The rollover controls start near `FFFFFFFF`, and
the probe restores the running Count origin before returning from
each visit.

Two short quiet reads infer the pre-write phase independently of
Count's numeric label. The ROM checks both Count halves and all
three pre-write phases, the minimum return class of each cohort, and
whether the rollover seeds span all three post-write residues.
The seeded apertures also check their absolute opening label
`written + 5` at Count half zero.
`tools/check_count_write_read.py` decodes the labels, phase
witnesses and slower samples.

The default run first collects 2,016 samples. If a required
cohort lacks its minimum return class, or a rollover seed lacks
a phase, a bounded follow-up samples only the affected read and
write modes across the six launch slides. The raw packet keeps
the original observations and any additional samples. The same
minimum and rollover requirements apply to the combined packet.

### Count visibility immediately after MTC0

Send `RUN 1512 0000000C` and then `RAW 1512`. The quiet profile
patches a fixed warm MTC0 slot with a Count write or NOP. A pair
of MFC0 reads occupies the selected slots after zero, one, two,
three, five or eight NOPs. A second pair stays at a fixed PC
after the window. Three seeds differ only in numeric value.
Eight reciprocal visits vary six launch slides.

Two quiet uncached LW witnesses before the gate and two after
the stable pair reconstruct the device phase within each
unchanged Count epoch. Comparing their extrapolated endpoint
phases measures elapsed clocks modulo three across the gate.
The absolute Count labels and the device phase shift have
separate checks. The packet retains all anchors, including
slower returns that cannot resolve a phase.

```sh
python3 -B tools/check_count_write_read.py report.bin --json decoded.json
```

## Cached CPU work after normal SP completion

Send `RUN 1346` and then `RAW 1346`. A short RSP program raises
MI.SP and halts. A temporary CPU handler acknowledges it and
returns to a warmed assembly worker. Reciprocal visits cross primed
and cold input lines, idle and queued audio, and two VI-relative
launch windows. The worker, its IRQ handler and the exception
vector occupy disjoint I-cache indices while the timing code runs.

The ROM checks the raw interrupt, ACK, return PC, cache residency,
payload and live AI control. Cache preloading precedes SP release.
Each primed worker must take 2,646 CPU clocks. Both arms start with a writeback
and invalidation of every input index. The CPU reads the uncached
input alias before enabling the IRQ. Each cold seed must
take 3,733–3,734 CPU clocks in both orders, audio states and windows. `tools/check_sp_resume.py` reports ACK-to-work,
cold-minus-primed and queued-minus-idle measurements.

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
Each sweep records its snapshots in a fixed scratch slot within one
RDRAM page. This keeps the last store before Count from crossing a
page boundary when the retained report moves in the linked ROM.
For the 128-dirty-line case, eight uncached reads after the snapshots
give each sweep the same final access sequence. The reads use the page
after the first writeback page and finish before Count starts.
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
[Standalone holdout timings](qualification/cache-writeback.md#standalone-activity-holdout)

Adjacent Count reads resolve both endpoint halves. The clean loop in
#32 takes exactly 5,123 CPU clocks. On NTSC, #33 and #34 cross an empty
VI field and park scanout. A rising RI.BANK bracket supplies the
horizontal phase reference before refresh is paused. The warmed guard
projects the next line with the fast period for #33 and the native
period for #34. It waits to launch well inside the line, primes the
adjacent page with a dependent uncached read, and selects the same
CPU/RCP opening phase. The scoring window allows 1/512 relative
clock error, including period rounding, and the full BANK bracket.

For #33–35 the [BANK poll](../src/refresh.c) preloads all six instruction
cache lines before reading RI. It holds the timeout and timestamps in
registers and leaves 32 CPU clocks between polls for RI service. Even
when the first sample is high, the poll must see a low sample followed
by a high one. The bracket starts before the last low read and ends
after the first high read. A width above 128 Count ticks invalidates
the projection. See the [hardware controls](qualification/cache-writeback.md#indexed-writeback-bank-poll).

The guarded NTSC totals are 5,267 clocks in #33 and 6,499 in #34.
In both rows, dirty iterations 1–4 take 14 clocks each, iteration 5
takes 17, and the rest of the dirty prefix takes 21 per iteration.
Clean iterations take 10 clocks each. The measured prefix includes a
fixed three-clock opening interval. The ROM measures prefixes in
separate fully prepared sweeps and compares each prefix to its exact
cumulative score. It completes the remaining CACHE operations and
verifies backing data even in a prefix visit.

#33 checks all 16 dirty iterations and the first clean iteration
in its normal run. #34 checks the first six and the 128→129 boundary.
`RUN 34 00000100` checks all dirty prefix positions and the first
clean iteration. Both rows also score all four full sweeps. The
profile values are individual CPU-clock checks; the raw Count report
remains available for comparison with older captures.

#35's 512 dirty operations outlast one line even at H_SYNC 4095.
The NTSC full score retains thirteen consecutive Count witnesses per
sweep in registers, with no stores between the first and last CACHE.
Overlapping sweeps cover all 511 internal boundaries. Each window
runs on complementary Count halves with the same relative RCP
phase. Each sweep has its own rising BANK bracket and exact CPU
clock span from the closing Count pair.

The variable cost follows the VI horizontal edge through the writeback
train. Scanout is parked and automatic RDRAM refresh has already settled
and been disabled. RI.BANK supplies a phase reference taken while refresh
is still enabled. On the NTSC console, moving the launch relative to that
reference moved the delayed CACHE iteration with it, even at the same
CPU/RCP opening phase. A line-synchronous interruption in memory
service could briefly back up the saturated writeback train. The Count
witnesses locate the delay in CPU progress. The responsible internal RCP
event remains unidentified.
[Matched launch-phase controls](qualification/cache-writeback.md#matched-launch-phase-and-row-turn-controls)

The scorer projects the next horizontal edge using the full BANK
bracket and a 1/512 clock-error budget. It allows one saturated
writeback interval on either side for service latency. The exact
nominal timeline applies before that window. After the window the
timeline carries the HSYNC delay. At the third page turn, iteration 388,
a carried delay of two or five clocks drops by exactly one clock. This is
consistent with the delayed stream reaching a different phase of the
memory service cadence at the row turn. The observed recovery is part of
the exact timing model. Intermediate witnesses are compared to the raw
Count values implied by those exact CPU-clock expectations on each half.
Only witnesses in the window
can differ from that timeline. The full sweep takes 10756–10762 CPU
clocks, including the one-clock closing offset of the witness loop.
RI and VI are sampled before the guarded interval, and the whole
writeback train remains continuous through the window.

`RUN 35 00000100` checks selected prefixes through the first two
page turns within a quiet line. The extra 11 and 10 clocks are due
at iterations 132 and 260 respectively. An explicit prefix parameter
of 256 plus the requested iteration selects one prefix on #33–35.
In #35 the full 512-index selection runs the same phase-aware score
as Default. Intermediate #35 prefixes from 264 to 511 remain
observations. The fallback outside NTSC retains the original
full-sweep Count timing checks.
[VR4300 write buffering and indexed CACHE](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=120)

USB retains all four counts and resolved clock spans, the data mismatch
totals, both peripheral snapshots, and a signed twice-median offset in
Count. The failure word uses bits 0–3 for the four data checks, bit 4 for
peripheral state, bit 5 for DPC cursor movement and bit 6 for an invalid
Count half witness, bit 7 for a failed CPU/RCP phase, and bit 8 for
an insufficient horizontal timing margin.
[Raw report format](results.md#text)
[Snapshot placement qualification](qualification/cache-writeback.md#fixed-snapshot-placement-landing)

The original standalone ROM SHA-256 was
`39da47ad9ff33f4f31c119b45d3fc63e20d79c40fcbec73c51f3bb9a738b152f`.
The first N64 packet SHA-256 was
`1e95f51b9d93f1bff2b0bafcab7d605b443a38f77307a0f89ef27f70915dd862`
and the activity holdout packet SHA-256 was
`6289add3490432b1433a0dc05f5db181bca5200d7ec5a11feecdf4c0e8149238`.
[Console qualification](qualification/timing-state.md#refresh-free-baseline-timing)

[Further timing-state experiments](timing-state.md) compare row preparation,
clock alignment, RI clock stopping and self-checked sub-Count timestamps.
The subsequent [access-state controls](access-state.md) integrate checked refill
timestamps and quieter VI/HSYNC preparation into the production calibration.

#### Indexed writeback closing Count destinations

`RUN 35 00000001` compares the closing sequence after 64 clean
indices and after all 512 dirty indices. Each train runs both
Count halves at the same guarded CPU/RCP phase in reciprocal
order. Both destination arms use the same CACHE, branch and
closing PCs. In the distinct-destination arm,
the final branch-delay MFC0 writes `$t1` instead of `$t9`,
and the sampler saves that stamp after the closing pair.
All remaining indices in the short arm are swept and checked
after the timed window.

The quiet train takes 644 CPU clocks with the original
destination and 643 with the distinct destination. The full
dirty train uses the existing per-sweep HSYNC timing model with
floors of 10,756 and 10,755 clocks, respectively. The test checks
the intermediate Count marks and the retained terminal stamp's
one-clock spacing from the first closing read. The quiet arm
shows the one-clock difference with clean lines. The compact
#35 score uses the original closing sequence.
[VR4300 Count register, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 index-close.z64 35 1
python3 -B tools/check_index_wave_close.py index-close.bin --check
```


#### Indexed writeback startup and the 2 KiB row turn

`RUN 33 00000001` selects IWP1 and `RAW 33` retrieves its packet.
Each visit runs the same 16 iterations of the #32–35 CACHE 0x01
loop. Within a page, the dirty prefix has one, two, three, four
or sixteen lines. A sixth train moves its first index to the last
eight lines of that page, then continues for eight more in the
next page of the same bank. Every dirty arm has a clean arm with
the same addresses, loop and phase. These cases complement the
short-gap #1361 sweep and the placement and ordering arms of #1468.
[Short indexed writeback spacing](memory.md#short-indexed-writeback-admission-spacing)

VI crosses an empty field before stopping. The refresh helper
brackets a rising RI bank edge and pauses automatic refresh for
the bounded visit. The setup snapshots and the saved registers share
one fixed RDRAM page. Once the entire copied sampler is resident,
a dependent KSEG1 load primes the same first page in every visit.
The register-only phase gate covers all six opening phases in two
reciprocal orders. The Count triplets resolve full CPU clocks.

The first closing bracket ends the issue span. A dependent KSEG1
read of a third page supplies a separate ordered suffix. Its span
includes the read and the fixed Count scaffold. The guest verifies
the read value, all train and guard words, the invalidated tags, and
the resident guard tags. Its timing score subtracts each clean arm
and compares the same-page and crossing trains at each phase.
[VR4300 User’s Manual §4.9](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[Index Writeback Invalidate](https://hack64.net/docs/VR43XX.pdf#page=404)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 iwp1.z64 33 1
python3 -B tools/scope_mailbox.py extract mailbox.bin iwp1.bin --rom iwp1.z64
python3 -B tools/check_dcache_index_page.py iwp1.bin
```

[Original-console qualification](qualification/cache-writeback.md#iwp1-indexed-writeback-startup-and-row-turn)

#### Indexed writeback startup and saturation

`RUN 33 00000002` selects IWK1. It keeps the IWP1 same-page
placement at physical `0x1ba680`, the 16-iteration CACHE loop at
`0x801a6230`, and the ordered load at `0x801a6260`. The dirty
prefix covers 4, 5, 6, 7, 8, 12 or 16 lines. The five- and
eight-line trailing controls move the cached stores to the final
indices before the sampler warms and primes the same page.

Every trial includes the original refresh and VI preparation,
one of the six Count phases, and a separate issue and dependent-read
measurement in CPU clocks. The decoder subtracts each matched clean
train. It compares successive prefixes and makes a separate
trailing-minus-leading comparison at five and eight lines. The
ROM scores the absolute clean spans and both signed costs per
calibrated phase. The ordered suffix includes the load and its
Count scaffold. A change in the issue span measures a cost within
the bracketed train, with the individual grant times still unresolved.
[VR4300 User’s Manual §4.9](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[Index Writeback Invalidate](https://hack64.net/docs/VR43XX.pdf#page=404)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 iwk1.z64 33 2
python3 -B tools/scope_mailbox.py extract mailbox.bin iwk1.bin --rom iwk1.z64
python3 -B tools/check_dcache_index_page.py --check iwk1.bin
```

[Original-console qualification](qualification/cache-writeback.md#iwk1-indexed-writeback-startup-and-saturation)

#### Full indexed writeback train

Select **Full indexed writeback train** under #33 or use
`RUN 33 00000003` and `RAW 33`. IWL1 runs all 512 indices with
a 16-byte step over four consecutive 2 KiB pages. It compares
128, 256, 384, 508 and 512 leading dirty lines and a separate
508-line trailing population. Each has a clean visit at the
same addresses in the same opening phase. The 128-line steps
add one dirty page at a time. Moving four clean lines from the
end to the beginning keeps the 508-line population fixed while
making the last CACHE operation dirty.

The sampler uses IWK1's CACHE and ordered-read instruction
addresses. VI stops after crossing an empty field and each
visit pauses refresh through the existing rising-edge window.
A KSEG1 read opens the first writeback page, then the cached
sampler selects one of the six CPU/Count opening phases. The
ordered KSEG1 suffix reads from the page after the train and
has its own Count bracket. The entire visit, including
preparation and tag checks, uses the bounded refresh pause.

All 512 indices are occupied, so caching either adjacent
guard would displace part of the train. The worker checks the
512 invalid tags before returning to C, and C checks the two
physical guards and every payload word after refresh resumes.
The issue and ordered suffix are measured in CPU clocks
using IWK1's Count triplets. The ordered suffix includes its
read and the fixed Count scaffold. The ROM scores the clean
loop, dirty-minus-clean issue time at each population, the
128→256 and 256→384 issue increments, and the 34-clock
ordered-suffix contrast between the two 508-line populations.
The issue bands combine the two Count halves within each RCP
phase and allow variation in the sustained writeback train.
[VR4300 User's Manual §4.9](https://datasheets.chipdb.org/NEC/Vr-Series/Vr43xx/U10504EJ7V0UMJ1.pdf#page=120)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 iwl1.z64 33 3
python3 -B tools/scope_mailbox.py extract mailbox.bin iwl1.bin --rom iwl1.z64
python3 -B tools/check_dcache_index_page.py --check iwl1.bin
```

[Original-console qualification](qualification/cache-writeback.md#iwl1-full-indexed-writeback-train)

#### Equal-population page turn

Select **Full indexed writeback equal-population page turn** under #33
or use `RUN 33 00000004` and `RAW 33`. IWR1 uses the same 512-index
worker and Count stamps with leading populations of 96 and 128 dirty
lines. Each population has an aligned train at physical `0x1ba000` and
a train shifted by 1 KiB to `0x1ba400`. The shifted dirty prefix crosses
the first 2 KiB boundary after 64 lines. Both placements retain the same
number of clean tail operations and use the same physical primer
(`0x1ba040`) and ordered suffix (`0x1bc440`). Shifting the train rotates
the cache indices and changes the addresses written back. Subtract
each placement's clean arm before comparing equal dirty populations.
The raw packet retains all six opening phases in both visit orders,
with independent issue and ordered-suffix intervals and the same
backing, tag and refresh checks as IWL1. The ROM scores the clean
loop and suffix and each signed page-turn issue contrast.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 iwr1.z64 33 4
python3 -B tools/scope_mailbox.py extract mailbox.bin iwr1.bin --rom iwr1.z64
python3 -B tools/check_dcache_index_page.py --check iwr1.bin
```

#### Interrupted indexed writeback bursts

Select **Interrupted indexed writeback bursts** under #33 or run
`RUN 33 00000005` followed by `RAW 33`. IWB1 walks 20 indices at a
16-byte stride with IWP1's four-instruction CACHE loop and dependent
ordered load. The whole-clean, whole-invalid and continuous dirty
controls share the exact issue and ordered-read PCs. The split trains
use 2+2, 4+4 or 8+8 dirty lines with gaps of 1, 2 or 4 indices. Only
the gap changes between a clean and invalid pair. Idle visits use the
same invalid indices without dirty lines, so the direct invalid-index
cost can be subtracted from the observed mixed contrast.

The first dirty group is always at physical base `0x1ba680`. The
second group uses the corresponding index at `0x1ba680`, `0x1be680` or
`0x23a680`. This changes the physical tag, preserving the cache index
and offset within the 2 KiB page. The first two addresses share a
1 MiB region. The third is in a separate region. The scope records
these placements without inferring a controller bank map. A KSEG1 read
at `0x1ba040` primes the same page immediately before the phase gate.
The ordered suffix reads `0x1bb040`.

VI stops after a field with an empty vertical window. A guarded DPC
reference sets six Count openings. At each visit RI refresh is paused
using the existing rising-edge window. After warming, the sampler waits
until 5,120 Count after the upper edge bracket before issuing the fixed
primer and running the CPU/RCP phase gate. The recorded opening checks
that preparation completed in the gated window. Three Count triplets recover
the issue and ordered-suffix clocks independently. The packet retains
all 816 visits in reciprocal order, including the watched tags, backing
hashes, programmed and realized opening phase, and the RI edge bracket.
The exact guards verify the dirty words and all untouched words at all
three aliases. The ROM scores both clocks for the continuous controls and
clean gaps, plus the issue contrasts for idle invalid gaps and 2+2 dirty
bursts with invalid gaps. Ordered reads after invalid gaps and issue after
larger invalid-gap bursts remain observations at these opening phases.
[VR4300 User’s Manual §4.9](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[Index Writeback Invalidate](https://hack64.net/docs/VR43XX.pdf#page=404)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 iwb1.z64 33 5
python3 -B tools/check_dcache_index_burst.py mailbox.bin --check --json iwb1.json
```

#### Indexed writeback at a closed-H video line

Select **Indexed writeback at a closed-H video line** under #33 or use
`RUN 33 00000006` and `RAW 33`. IVW1 runs ten 16-byte indices at IWP1's
fixed CACHE PC. Ten dirty lines, four dirty lines followed by six clean
lines, and an all-clean train share the issue loop and dependent ordered
read. All use the same physical page and uncached primer. The ROM checks
the settled backing words, the invalidated train, and both cached guards.
[VR4300 User’s Manual §4.9](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[Index Writeback Invalidate](https://hack64.net/docs/VR43XX.pdf#page=404)

Progressive NTSC 320-wide RGBA16 runs with H_START closed and automatic
RI refresh enabled. The passing and empty V windows place the target
well away from a vertical boundary. Each visit uses the same target
line in a new field. With CPU interrupts masked, VI compare latches at
CURRENT 190 and 194 bracket CURRENT 192. A register-only Cause poll
timestamps each compare. The worker reads VI_CURRENT to verify the
line and records bracketing RI_REFRESH reads outside the timed spans.
The launch bracket interpolates the two neighboring compares and
includes Count rounding. It is separate from the retained post-body
VI_CURRENT and sampled BANK polarities.

The quiet DPC reference selects six physical CPU/RCP opening phases.
The reciprocal sweep includes starts before the edge, starts crossing
the first dirty grants, and settled starts after the edge. Count triplets
retain CPU clocks for issue and the ordered suffix separately. The ROM
scores their quiet baselines, the combined edge curves, and the signed
ten-line vertical contrasts at overlapping openings and equal leading
BANK polarity. At the rising blank-window clean cut, the ordered read
can precede the line edge. Its checked bracket selects which outcomes
are admissible there. The decoder also pairs the reciprocal orders for the
four-line comparisons. It retains the intersection of the four opening
brackets and the two sampled BANK polarities from each observation.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 ivw1.z64 33 6
python3 -B tools/check_dcache_index_vertical.py mailbox.bin --check --json ivw1.json
```

#### Posted words before a row primer

Parameters 7 and 8 of #33 select IPR1, a quiet companion to IVW1.
The primer uses IVW1's uncached word at physical `0x1ba040` (B).
The train writes one or four words beginning at `0x1bd028` (A),
another 2 KiB row of the same bank. Controls move only the stores,
to `0x1ba428` in the primer's row or `0x222028` in another bank.
The fixture primes the same local and remote rows before every
visit. It stops scanout after an empty field and keeps RI refresh
enabled.

The shared DPC Count origin gates the copied sampler. The runway
is hot and contains no stack accesses, MMIO or packet writes.
The last store reaches the fixed `LW` with 0, 1, 2, 4, 8, 12,
16 or 256 independent slots between them. The register-only control
occupies the same slot as the `LW` and preserves the complete train.
At short gaps subtracting its enclosing interval measures the extra
CPU wait attributable to the read without adding instructions at
the store/read boundary. The 12-, 16- and 256-slot gaps also keep a
direct opening triplet within their existing slots. After the primer
closes, the worker waits in registers for 96 Count before opening the
separately timed witness. Separate visits read A or B first so a
witness cannot change the row seen by its peer.

The quiet sweep grades the exact register-control interval and the
primer curves at each launch residue. It also checks the absolute
witness clocks and the signed A-minus-B row contrast. Parameter 8
moves a single store, or its zero-store control, across the next
projected BANK opportunity. The first and final RI samples retain
the observed bit change and the projected aperture. The ROM checks
the settled witness and a service band that covers reads on either
side of the transition. These probes measure CPU wait and surviving
row state. The time and order of individual RAM grants remain
unobserved.
[VR4300 User's Manual §4.9, write buffer](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[§12.5.4, uncached loads and stores](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=305)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 ipr1.z64 33 7
python3 -B tools/check_index_posted_primer.py mailbox.bin --check --json ipr1.json
```

[Original-console qualification](qualification/cpu.md#ipr1-posted-words-before-a-row-primer)

#### Direct-boot refresh window and visible refill edge

`RUN 1456` and the controller’s ordinary rerun retain the IRF1
packet and the existing bounded refresh procedure. The
decoder's `--check-contrasts` retains the historical fixed −12
Count check. `--check-window-contrasts` allows independent
measurements of the passing-window and refresh effects at
−12, 0 or +12 Count. It pairs only intersecting projected
opening brackets within a visit and uses both far controls.
The raw per-phase results remain available for either comparison.

`RUN 1456 00000001` selects **Visible and data edge** (IRF2).
It uses DFC1's RGBA16 scanout origin `0x560000`, scale and
progressive NTSC geometry, and anchors on entry to halfline
192. The projected transition is 192→194. The passing-window
I-fetch visits compare H_START zero with `006c02ec`.
The inverted-window I-fetch and the two clean D-load visits
keep H_START zero. The same 13 requested offsets include both
±168 controls. AI runs with an empty queue and automatic RI
refresh stays enabled in all five modes.

The I-fetch visits copy the original Count/JALR sequence into a
fixed warmed observer. The D
comparison uses a fixed warmed assembly image with one cached
LW and an immediate dependent XORI, reading the first word at
`0x80240030`. Its warm and cold visits establish the same
clean backing line, then the cold visit invalidates that line.
The packet keeps the actual Count open and close, the raw
beam and AI brackets, and the last-old/first-new read pair
for the first VI transition after the demand's closing beam
sample. The following-edge loop runs in the same warmed image.
The preceding recorded demand's mode and warm/cold
preparation are explicit fields. The decoder retains observed
192→194 brackets when the reads straddle it, and reports
projected and observed opening intersections separately.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 irf2.z64 1456 00000001
python3 -B tools/check_ifetch_refresh_edge.py cold-a.bin cold-b.bin --check
```

## Cached COP1 load spacing

Select **Cached load spacing** under #797, or send
`RUN 797 00000004` followed by `RAW 797`. The cold mailbox selects
the same CLS1 profile. The timed wrapper uses cached address `801AB600`
and the eight instruction slots start at `801AB700`. It prepares both
instruction and data cache state before opening the Count bracket.

Each body has the same operation order and length across spacing choices.
The adjacent bodies put the unused NOPs after the operations. The spaced
bodies put one NOP between successive operations. Slot seven supplies
an independent NOP follower. The resident measurements repeat a
two- or four-load body twice and 32 times with a register-only loop branch. LWC1
and integer LW have separate same-destination and distinct-destination
arms at byte strides 4 and 16. Independent LWC1/SWC1 and SWC1/LWC1
pairs use a preloaded FPR as the store source. Their memory operands
are distinct words.

In the directed first-miss arm, the wrapper warms all four split-line
operands and invalidates just the first before one timed iteration.
A rising RI BANK edge and an uncached read of the first operand fix
the refresh aperture and open row. The read leaves its D-cache index
invalid. An idle DPC reference selects three CPU/RCP residues in each
order, with complementary Count halves. A one-iteration resident
pair uses the same timed instructions.
After the measured body the wrapper reads Count after SYNC and records
all raw FPR and GPR results. The packet retains Index Load Tag readings
for all four operands on either side of the body. Guest checks validate
the prepared and final cache states, the touched words, untouched backing
guards and the instruction bytes. VI crosses an empty field before the
test stops scanout, DMA remains idle, and refresh stays enabled.

Adjacent Count reads recover the opening and closing halves while the
timed slots keep their original PCs. The resident spaced path takes
25 clocks for two iterations and 355 for 32. An adjacent same-destination
load adds one clock per repeated destination. The adjacent independent
SWC1-to-LWC1 pair also adds one clock per iteration. Each warmed arm
scores its exact span. With a cold first line, the spaced body takes
49, 50 and 49 clocks by residue. The adjacent body takes one more
clock at each residue for either LW or LWC1. The ROM scores each
cold visit. The decoder retains its contrast with the one-iteration
resident control.

```sh
python3 -B tools/check_cop1_load_spacing.py 797.bin > decoded.json
```

[Qualification](qualification/cpu.md#cached-cop1-load-spacing)

## Cross-bank cached load issue

The ordinary #764 NOP issue baseline also scores CLX1. Use `RUN 764`
followed by `RAW 764`, or select #764 in a cold mailbox ROM.
The original CLS1 packet is independently available through
`RUN 797 00000004`.

CLX1 warms and pins a six-slot body at `0x801ab720` and uses
CLS1's quiet VI setup and cache operand window. The body compares
LW→LWC1, LWC1→LW, LW→LW and LWC1→LWC1. The mixed paths use both
equal and distinct numeric register indices across GPR and FPR banks.
The second load uses a preseeded address or the true GPR result
of the first LW. The paired schedule moves one NOP from the end
to the space between the loads. The first and second operands lie
either in one 16-byte line or in two adjacent lines.

The one-iteration mixed controls invalidate the second clean
line and retain a matched resident visit. A separate composition
uses the same two LW pointer reads, the two LWC1 through those
pointers, and a finite MUL.S in every arm. The only operation
that changes order is an independent ADDIU, placed after load
two, three or four. The guest keeps both Count triplets, the
post-SYNC stamp, instruction words, raw register values, cache
tags and backing guards for both reciprocal orders.

The manual predicts one CPU clock for an independent cached
load and one additional clock when the following instruction
uses the loaded operand. The 512-iteration pair therefore
predicts zero signed Count for independent loads and +256
Count for the adjacent loaded-base dependency. For the
composition, ADDIU after load four separates the final LWC1
from MUL.S. The manual predicts that ADDIU after load two and
after load three have the same latency and both take +256
Count over the after-four schedule. The decoder reports the
measured residual from each predicted warm interval.
[NEC VR4300 manual, load scheduling](https://hack64.net/docs/VR43XX.pdf#page=61) ·
[Section 4.6.5, load interlock](https://hack64.net/docs/VR43XX.pdf#page=110) ·
[Section 7.5.6 and Table 7-14, COP1 timing](https://hack64.net/docs/VR43XX.pdf#page=230)

```sh
python3 -B tools/check_cop1_cross_bank.py 764.bin
```

## Dependent triple issue and writeback

Select **Triple issue and writeback** under #797, or send
`RUN 797 00000005` followed by `RAW 797`. The DTI1 profile uses
DCT1's 32 records, 80-byte stride, dependent addresses, fixed spill,
both issue directions, and its halfline-192 Count and beam observer.
`RUN 797 00000003` selects the original DCT1 profile.

Two reserved NOP slots extend the companion loop to 19 instructions.
The first block relocates those NOPs independently between the first
LW and the independent spill SW and between the spill SW and its
same-address LW. At the last load, the existing NOP moves from before
LWC1 to between LWC1 and MFC1. MFC1 and the consumer ADDU retain their
PCs. All five spacing schedules share the same length, memory order
and data addresses. Both isolated gaps and the three-gap combination
use identical output and backing guards.

The spacing sweep crosses resident demands, clean aliases, and invalid
indices. The first-only miss and last-only miss use clean aliases on that
demand and warm the other two. Each has adjacent and locally spaced
controls. With all three demand lines replacing aliases, the writeback
arms dirty only the first, middle or last victim in issue order. An
all-dirty arm and the matched clean aliases provide reference endpoints.

Both video conditions run the NTSC 320-wide RGBA16 AA0 beam, with an
empty or passing V window, through the same launch gate. The packet
keeps Count and beam stamps, SYNC completion, RI refresh and raw MI,
returned checksums, and pre/post tags for the first and last physical
records. The guest checks all 96 pre- and post-tags and both backing
regions on each visit. The timing grade uses the resident measurements
and their signed spacing contrasts. The phase-matched refill, dirty
placement and scanout differences are available for analysis in DTI1.

```sh
python3 -B tools/check_cop1_triple_issue.py 797.bin > decoded.json
```

[Qualification](qualification/cpu.md#dependent-triple-issue-and-writeback)

## Triple replacement timing

Select **Triple replacement timing** under #797, or send
`RUN 797 00000010` followed by `RAW 797`. DTR1 uses the first eight
ascending DTI1 records, with resident, first-only and last-only clean
replacement, all-clean replacement, and first-only and all-dirty
victims against the clean triple. Each treatment runs adjacent, with
one slot from LW to SW, and with one slot from final LWC1 to MFC1.
The scratch copy is 16 KiB above DTI1's copy, so the body keeps the same
I-cache indices and relative instruction addresses. MFC1 and the
consumer retain fixed PCs within all DTR1 visits.

The VI horizontal window is open and the vertical window is empty.
Each visit warms the copied worker, prepares its D-cache tags, observes
halfline 192, and then brackets a rising RI BANK edge. The last
deliberate RDRAM request before the timed train reads the leading guard
through KSEG1 on the demand's 2 KiB page. The reciprocal passes gate
three DPC-relative CPU phases at separate early and late RI ages.
Each packet keeps both physical brackets, the Count triplets,
the independent post-SYNC stamp, and the tag and backing witnesses.

The guest grades the elapsed CPU clocks and the signed clean-minus-resident
and dirty-minus-clean costs at the same phase and spacing. All 24
measured cache lines are checked before and after the train, and both
full backing allocations retain their data and guard checks. DTI1
retains the 32-record, two-direction and visible-scanout coverage. RSO1
and the recurrence profiles vary later load and backedge timing.
DTR1 requires a field-aligned visit per treatment and is selected
separately from the compact Default #797 row.

[VR4300 manual §4.6.5, load interlock](https://hack64.net/docs/VR43XX.pdf#page=110) ·
[§7.5.6, COP1 timing](https://hack64.net/docs/VR43XX.pdf#page=230) ·
[§11.3.2, cache-line replacement](https://hack64.net/docs/VR43XX.pdf#page=280)

```sh
python3 -B tools/check_cop1_triple_replacement.py 797.bin > decoded.json
```

[Qualification](qualification/cpu.md#triple-replacement-timing)

## Demand I-cache refill locality

Select **Demand refill locality** under #1513, or send
`RUN 1513 00000002` followed by `RAW 1513`. The IDL1 cold profile
exports the same packet. It uses the IDR1 JR helpers at word zero,
with A followed by B. The wrapper warms its own instructions and
visits A and B once before the timed pairs. The conflicting
placement leaves B resident. The relocated control keeps both
helpers resident.

With VI stopped after an empty field, each placement measures
1, 2, 4, 8 and 16 pairs. The original `24000` and `80000` byte
separations have A at physical `1a0400`. The two `10000` byte
separations begin at `1a0400` and `1f8400`. The latter crosses
the `200000` physical-address boundary. Each relocation moves B
forward `200` bytes within its 2 KiB page. The placements
describe addresses and cache indices.

Separate one-pair stopped visits bracket an uncached read from
the page of A, the page of B, or an unrelated page. Every prime
uses byte offset `500` in its page, and the relocated control for
each prime uses the same physical word. The demand opening follows
the load and a dependent register use. The sham follows the same
number of instruction slots. The packet contains the prime address,
raw data, issue and closing Count, and the opening and closing
Count of the demand loop.

The two original placements also run one and sixteen pairs with
settled visible 320-wide NTSC RGBA16 AA0 and an enabled empty
vertical window. They use the same horizontal geometry. The launch
gates are 0, 8, 16, 24, 32, 40, 48, 80, 112, 144, 224 and 768 Count
after the later stamp of the 190-to-192 halfline edge bracket.
These are programmed ages. IDL1 records the actual opening aperture,
post-run VI_CURRENT and the programmed horizontal window. The
visible-minus-empty contrast tracks the observed service effect
across the apertures.

The guest checks the helper returns, copied instruction bytes,
prime words, scanout plane and surrounding device state. The
timing grade covers all relocated spans and each placement and
length's minimum stopped collision-minus-relocated penalty across
the reciprocal observations. The decoder retains each signed
pair, its opening intervals, excess beyond one pair, the prime
contrasts and the phase-matched visible-minus-empty results.

```sh
python3 -B tools/check_icache_demand_locality.py 1513.bin > decoded.json
```

[Qualification](qualification/cpu.md#demand-i-cache-refill-locality)

## Cached COP1 load to arithmetic spacing

Select **Load to arithmetic spacing** under #797, or issue
`RUN 797 00000006` followed by `RAW 797`. The controller trace
viewer exports the same CLA1 packet. The default #797 and the
load-only CLS1 profile retain their original timing tests.

The cached runner moves a group of one or four distinct-register
`LWC1` instructions by one slot within the same instruction line.
An adjacent group ends immediately before a fixed arithmetic PC.
The spaced group ends one slot earlier, leaving one NOP before
that PC. Each visit executes the same number of instructions at the
same addresses. An integer increment, counter decrement, branch,
and NOP delay slot follow the arithmetic slot.

The arithmetic is `MUL.S` or `ADD.S` with a preloaded first
operand, the first loaded register in the four-load case, or the
last loaded register. The preloaded operand matches the first
load's value. The second operand is 65,536.0 or 2.5. Two matched
load-only controls replace arithmetic with NOP. All cases run in
both orders with VI stopped, H_START and V_START closed, other
requesters quiet, and normal refresh enabled.

The runner warms the entire installed instruction image and four
distinct operand lines. Before and after the timed loop, it reads
the tags for those D-cache lines and the four I-cache lines
containing the Count brackets and loop. It verifies loaded values,
arithmetic results, FCSR, loop count, and operand and guard backing.
The packet keeps three Count stamps at each edge; the duration uses
the last opening stamp and first closing stamp. The decoder reports
the signed adjacent-minus-spaced Count difference per 64 iterations
and per iteration, and reconstructs CPU clocks when both Count
triples support that conversion.

```sh
python3 -B tools/check_cop1_load_arithmetic.py 797.bin > decoded.json
```

[Qualification](qualification/cpu.md#cached-cop1-load-to-arithmetic-spacing)

## Consecutive refill spacing and overlap

Select **Refill spacing overlap** under #797, or send
`RUN 797 00000007` followed by `RAW 797`. The cold mailbox
and controller trace viewer export the same RSO1 packet.

This companion uses DTI1's ascending 32-record traversal, fixed
80-byte stride, spill slot, and demand and victim addresses. It
always executes the same instruction slots. The last LWC1 can
move 0, 1, 2, 3, 4, 6, or 8 slots earlier within nine reserved
positions. The middle load, its MFC1, the spill store and reload,
and the final MFC1 stay at fixed PCs. In the independent control,
the final MFC1 consumes a preloaded zero and the last LWC1 still
executes. The runner reads that loaded FPR after the loop.

The empty vertical window runs the full spacing sweep with warm,
all-clean replacement, middle-and-last clean replacement, and
last-only clean replacement states in both consumer modes.
Two more sweeps leave either the middle victim or both the middle
and last victims dirty, with all three demand lines missing.
The visible subset repeats the adjacent and eight-slot endpoints
with the three all-miss victim states, at +256 and +896 Count
relative to the later halfline-192 edge stamp. Each pass reverses
the visits from the other pass.

The first closing Count stamp ends the loop. A cached LW then
demands the unused final record line, whose invalid tag is verified
at launch. Its Count close precedes SYNC. The loop, cold load and
SYNC intervals are reported separately. The cold load witness
includes fixed timestamp and consumption instructions. It can
show a remaining cost after the loop completes. Raw beam brackets,
RI and MI snapshots, sampled tags, observer results, and the
backing and demand guards and checksums are in the packet. The
guest checks all 96 operand tags in each pass.

The ROM grades the warm controls. The decoder keeps the replacement
timings, signed differences from the adjacent schedule, interaction
with warm and lower-miss cases, and dirty and consumer contrasts. It retains the intersecting opening
aperture for each comparison where the observed brackets overlap.

```sh
python3 -B tools/check_cop1_refill_overlap.py 797.bin > decoded.json
```

[Qualification](qualification/cpu.md#consecutive-refill-spacing-and-overlap)

### Visible refill prefixes

Use #797 parameters `0x11` and `0x12` for the forward and reverse
prefix sweeps. Both keep the zero-advance RSO1 loop at `0x801ab820`,
with its 80-byte stride, resident spill slot and clean victim addresses.
Only the iteration limit changes between prefixes of 1–8, 16 and 32
records. Separate visits keep the operands resident as a matched CPU
control. Each profile covers both +256 and +896 Count after a
halfline-192 edge, with the same horizontal window in visible and
empty vertical scanout.

The launch observer brackets VI CURRENT and the most recent change to
RI BANK. It continues sampling BANK up to the final setup so a turn
between the VI edge and the offer remains visible. An uncached read
of the same leading demand-page guard primes the row in every arm.
The shared Count gate selects phase 2 from the measured DPC origin.
The opening triplet verifies the realized phase. The loop then runs
without observer instructions. After the loop, the fixed cold tail
probe reads the original final guard line and the runner verifies
the traversed and untouched operand tags, sums, data and guards.
[VR4300 User’s Manual, §11.3.2 and Table 11-1](https://hack64.net/docs/VR43XX.pdf#page=281)

The RSO2 packet reports the loop, tail and SYNC durations separately.
It retains the recent RI edge and the BANK samples before launch and
after close. The decoder reports visible-minus-empty results with
the common beam and refresh apertures when they overlap. A BANK
stamp can predate the current line in a visible visit. The packet
keeps that age separately from the measured duration.

The ROM grades resident prefixes in both windows and clean empty
prefixes through 16 records. At +256 it grades the first clean
record and the delayed 8-, 16- and 32-record visible prefixes. The
nearby transition cuts and the later visible launch carry the raw
timing and the same setup and data checks.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rso-prefix.z64 797 11
python3 -B tools/check_cop1_refill_overlap.py raw.bin > prefixes.json
```

[Prefix qualification](qualification/cpu.md#rso2-visible-refill-prefixes)

#### Visible refill bank placements

Use #797 parameters `0x13` and `0x14` for the reciprocal RSO2
placement profiles. The worker, dependent loads, tags, same-page
primer, fixed cold tail, Count phase and halfline-192 +256 launch
are the same as in the prefix sweep. Each cell has two independent
field visits. The horizontal window, AA0 control, scales, pitch
and framebuffer words are common to empty and visible V.

The split-page origins are physical `0x1ced80` and `0x0ded80`,
the original origin and the first-device placement used in
[#1594 RPB1](#vi-primer-response-across-framebuffer-placements).
They keep the low 16 bits and place the source in opposite 1 MiB
regions of the first 2 MiB of RDRAM. The CPU demand at
`0x1bc1c0` stays fixed. This comparison covers 1, 2, 8, 16 and
32 records in resident and all-clean replacement states.

For the one- and two-record cuts, two companion origins
`0x1cea00` and `0x0dea00` shift the image by −`0x380`.
As in [BBR1](rsp.md#shared-vi-row-prefixes), the previous, center
and following 640-byte source lines for the nominal opening then
fit in a single 2 KiB page. The isolated cold tail is the same
after the all-clean and resident lead-ins. The guest scores the
deterministic prefix controls and checks the relocated geometry,
launch, tags and data on each visit. Placement contrasts and the
issue-versus-tail boundary remain raw observations.
[N64 Performance Tuning Guide, video filtering](https://ultra64.ca/files/documentation/nintendo/Nintendo_64_Programming_Manual_NU6-06-0030-001G_HQ.pdf#page=513)

The version 3 packet records the checked physical scanout origin for
every row. The decoder calculates visible-minus-empty and placement
differences separately for issue, tail, SYNC and total. A matched
contrast shares opening phase and intersecting VI and RI brackets
and has the same observed refresh BANK before launch. Refresh BANK
describes the sampled refresh state. The placement comparison uses
physical addresses to vary the scanout region.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rso-bank.z64 797 13
python3 -B tools/check_cop1_refill_overlap.py raw.bin > placement.json
```

[Placement qualification](qualification/cpu.md#rso2-visible-refill-bank-placements)

#### Mirrored visible refill tap splits

Run #797 with parameter `0x15` or `0x16` for the reciprocal orders.
Both keep the RSO2 demand, tags, cold tail, fixed worker, DPC-relative
opening phase 2, and halfline-192 +256 Count launch. The matrix checks
all-clean and resident 8- and 16-record prefixes with empty and visible V
for each scanout origin. Each clean cell has four planned field visits
and each resident cell has one.

| Geometry | Original 1 MiB region | Other 1 MiB region | Initial pages in tap order |
| --- | --- | --- | --- |
| Higher tap on the next page | `0x1ced80` | `0x0ded80` | 0, 0, 1 |
| Lower tap on the preceding page | `0x1ce780` | `0x0de780` | 0, 1, 1 |
| All three taps on one page | `0x1cea00` | `0x0dea00` | 0, 0, 0 |

The mirror shifts by −`0x600`, keeping the full framebuffer inside its
reserved range. The three-line VI filter uses nominal source row 77 at
halfline 192 with this vertical window and unit vertical scale. With a
32-byte preload, the center starts at page offset `0x620` in the
original arm and `0x020` in the mirrored arm. Both arms hold their
respective page splits over the first 15 nominal 32-byte groups. These
are source-address calculations. The fixture brackets CPU service from
the VI line edge and retains both issue and SYNC closes.
[N64 Performance Tuning Guide, video filtering](https://ultra64.ca/files/documentation/nintendo/Nintendo_64_Programming_Manual_NU6-06-0030-001G_HQ.pdf#page=513)

The version 4 RSO2 decoder forms low-minus-high and one-row-minus-high
contrasts after subtracting each origin's own empty-V control. It also
reports the other-region contrasts separately for each layout. To
interpret a matched contrast, use the common VI and refresh aperture,
the shared CPU phase and BANK witness, and the raw closes. The ROM
checks through-SYNC timing in each clean arm. At 16 records, the
same-bank high split has a higher through-SYNC band than the other
placements. The same timed worker and Default dispatch are used.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rso-mirror.z64 797 15
python3 -B tools/check_cop1_refill_overlap.py raw.bin > mirror.json
```

[Mirror qualification](qualification/cpu.md#rso2-mirrored-visible-refill-tap-splits)

#### One-row refill launch sweep

Run #797 with parameter `0x17` or `0x18` to sweep the other-region
one-row placement at 8 and 16 clean records. The 16-record controls
are the other-region high split and the same-region one-row placement.
Each placement uses its own empty-V control, and the two selectors
reverse the placement, window, prefix and launch orders. They retain
the mirrored worker's AA0 geometry, scan contents, same-page guard
read, and cold tail address.

With CPU interrupt dispatch disabled, the observer acknowledges VI
at halfline 190 and enables VI alone on MI. It brackets the fresh
halfline-192 compare through CP0 Cause and masks the source again
before the row prime. It retains the surrounding CURRENT samples,
latest RI BANK bracket, and the DPC origin. The first timing stamp
opens in phase 2, within two Count of the scheduled age relative to
the upper Cause bracket. The first load follows two Count later.
The scheduled ages are 240, 248, 256, 264, 272 and 288 Count.
The +256 cut preserves the older nominal delay. The +288 cut
also samples within the older observer's realized opening window.
[VI interrupt and CURRENT registers](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)

The ROM checks setup, phase, data, tags, and empty-V issue and total
timings. The 16-record other-region one-row arm checks the interval
from issue close through SYNC at +272 and +288, and the issue band at
+288. Its issue band uses the empty-V floor and the existing upper
limit. Matched VI and refresh apertures can still yield different
amounts of visible issue delay. Earlier observed placements and the
measured visible excess stay available in the raw packet.
The version 5 decoder matches each cut separately and retains the
underlying launch and refresh brackets for cross-machine comparisons.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rso-beam.z64 797 17
python3 -B tools/check_cop1_refill_overlap.py raw.bin > launch-window.json
```

[Launch qualification](qualification/cpu.md#rso2-one-row-launch-window)

#### One-row refill prefixes at late launch

Run #797 with parameter `0x19` or `0x1a` for clean prefixes of
1 through 16 records at the scheduled +272 and +288 Count cuts.
These selectors reuse the compare-edge observer and the other-region
one-row origin `0x0dea00`. Both empty and visible V run twice per
prefix and age. The reverse selector reverses the window, prefix,
and launch orders. Neither selector adds work to Default.

The timed worker keeps the same three demand instructions per
record, same-page guard read, and fixed cold tail. Only the existing
loop count selects the endpoint. The version 5 packet retains the
issue, tail and SYNC durations for every visit, the Cause and RI
brackets, the realized DPC-relative opening phase, and the data and
tag witnesses. The first load opens two Count after the last
opening stamp. The ROM applies the existing quiet timing checks to
each prefix and the established late checks to prefix 16.
[VR4300 User’s Manual, Count and data cache replacement](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[§11.3.2 and Table 11-1](https://hack64.net/docs/VR43XX.pdf#page=281)

The decoder reports visible-minus-empty for each prefix and a
second difference between consecutive prefixes. An eligible
comparison shares opening phase, overlapping VI and RI brackets,
and the same observed launch BANK. Prefixes are independently
replayed. Their second difference localizes changes in the cost of
the measured intervals while allowing the cold tail to move relative
to a VI grant. These comparisons remain observational.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rso-one-row.z64 797 19
python3 -B tools/check_cop1_refill_overlap.py raw.bin > prefixes.json
```

[Prefix qualification](qualification/cpu.md#rso2-one-row-prefixes-at-late-launch)

#### One-row refill prefixes with shorter horizontal windows

Run #797 with `0x1b` or `0x1c` for the reciprocal H-end sweep. Both
selectors keep the preceding scope's worker, compare edge, clean
refill addresses and one-row origin. H starts at 108. Widths 48, 80
and 640 have visible and empty V visits at +272 Count for prefixes
2, 5, 6, 7 and 8, and at +288 Count for prefixes 4, 5 and 6. Width
96 has both V visits for prefixes 2, 5 and 6 at +272. Additional
visible-only H ends locate steps between these controls. Widths
are differences between the programmed start and end in
`VI_H_START`, with scale and pitch fixed.
[N64 RCP register definitions, `VI_H_START_REG`](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)

The version 6 packet retains the checked horizontal register value,
the first-access aperture and launch BANK, and the separate issue,
tail and SYNC intervals. The decoder uses a same-width empty-V
control where present and the full-width empty-V control otherwise.
It also reports direct differences or differences of excess between
widths with overlapping opening and RI apertures and equal observed
launch BANK. The ROM checks the phase, register and data guards and
the existing empty-V timing. The visible widths are observational.
Both selectors are on demand.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rso-h-end.z64 797 1b
python3 -B tools/check_cop1_refill_overlap.py raw.bin > h-ends.json
```

[H-end qualification](qualification/cpu.md#rso2-one-row-horizontal-end-sweep)

#### One-row refill H-end thresholds

Use #797 parameters `0x1d` and `0x1e` for the forward and reverse
threshold sweeps. Both use the same one-row AA0 origin, H start 108,
fresh VI compare at line 192, +272 Count launch and DPC-relative
phase 2 as the H-end sweep. Each width has its own empty-V control.
The six-record cut covers widths 60–64 and 92–96. The eight-record
cut also covers 92, 94 and 96 to observe service that can occur
after the shorter issue close.

With integral alignment, RGBA16 AA0 and X step 512, the
[line-buffer model](vi-line-buffer.md#horizontal-selection)
puts the next two candidate crossings at widths 62 and 94. The
version 7 packet retains the checked H register and both bus-phase
apertures. The decoder compares consecutive widths within each
window and the outer pair, using each width's own empty-V reference.

The ROM scores every six-record visible visit from width 60 through
64. Widths 60–61 have an issue band of 401–408 Count. Widths 62–64
have an issue band of 411–421 Count. The compact witness is
parameter `0x1f`. It runs the width 60 and 64 endpoints with both
vertical windows using the same grader and phase witnesses. Default
dispatch is unchanged. The later crossing remains observable in the
raw issues and closes. It can race the CPU, so the verdict requires
neither a grant ordering nor an occurrence count there.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rso-threshold.z64 797 1d
python3 -B tools/check_cop1_refill_overlap.py raw.bin > thresholds.json
```

[Threshold qualification](qualification/cpu.md#rso2-horizontal-end-crossing-witness)

#### One-row refill under translated horizontal windows

Use #797 parameters `0x20` and `0x21` to move both VI horizontal
endpoints together. At each start from 105 through 111 the six-record
cut compares widths 93 and 94, with three visits per width and
vertical window. Starts 107 through 109 also run width 61 at six
records and widths 93 and 94 at eight records, with two visits per
arm and window. The reverse selector reverses the starts, widths,
vertical windows and record cuts.

Both orders retain the one-row origin, AA0, pitch, scale and fixed
CPU worker. Each H range settles across an empty field. Each visit
checks the H register before and after the worker and opens at the
line-192 Cause edge +272 Count gate and DPC-relative phase 2. The
ROM checks setup, data, tags, opening phase and empty-V issue and
through-SYNC timing.

The version 8 packet keeps the raw CURRENT, Cause and RI edge
brackets and the issue, tail and SYNC stamps. The decoder groups
comparisons by H start and record count. It reports visible issue,
tail and SYNC changes between widths 93 and 94, both directly and
after subtracting the same-width empty-V controls. A matched
comparison shares realized phase, launch BANK and overlapping VI
and RI ages. These comparisons locate where the extra delay can
occur within the tested range of openings.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rso-translate.z64 797 20
python3 -B tools/check_cop1_refill_overlap.py raw.bin > translated.json
```

#### First horizontal request across early refill prefixes

Run #797 parameters `0x22` and `0x23` to translate a width-61
horizontal window across H starts 104–112 in reciprocal orders.
The one-row AA0 worker opens at DPC-relative phase 2 after the
line-192 +272 Count gate. The two-record cut closes after six
demand loads and then takes the fixed cold probe. The three-record
cut keeps the seventh demand and continues through the third
record before taking the same probe. Both retain an independent
SYNC stamp. This tests where the visible-minus-empty delay moves
as the first horizontal request crosses the CPU demands.
[N64 RCP register definitions, `VI_H_START_REG`](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm) ·
[VR4300 User’s Manual, §11.3.2](https://hack64.net/docs/VR43XX.pdf#page=281)

All H ranges have their own empty-V control. At H starts 105 and
110, width 29 runs the same cuts as a short-window control. Six
records are also measured at starts 105 and 109–111. The version 9
packet preserves the checked H endpoints, VI and RI brackets and
launch BANK. The decoder forms signed differences between matched
widths, prefixes and neighboring starts. The ROM scores the
existing fixture guards and empty-V bounds. Visible delays remain
observational. Both selectors are on demand.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rso-first-group.z64 797 22
python3 -B tools/check_cop1_refill_overlap.py raw.bin > first-group.json
```

[First-request qualification](qualification/cpu.md#rso2-first-horizontal-request)

#### First horizontal request across finer CPU launches

Use #797 parameters `0x24` and `0x25` to hold the first-group
window at H start 111 and width 61. Both use the one-row AA0
origin, cold refills, fixed probe and line-192 Cause compare from
the first-request sweep. Schedule two- and three-record trains
at +266, +269, +272, +275 and +278 Count from the upper Cause
bracket, all at DPC-relative phase 2. The +272 gate also samples
phases 1 and 3 with the same phase gate and a six-record train
at phase 2. Each arm runs in four consecutive fields per V
window. The reverse selector reverses the V windows, launch and
phase cells, and lengths.

The version 10 packet retains the checked H register, witnessed
phase, prelaunch BANK, CURRENT, Cause and refresh brackets, and
the issue, tail and SYNC stamps. The guest checks setup, phase,
tags, data and empty-V timing. The decoder subtracts the empty-V
control for each length, gate and phase. It also reports the
two- and three-record excess tuples together when all four visits
share a launch BANK and intersecting VI and RI age brackets.
The timed CPU train and its separately timed cold probe put
the delay at different places in the two prefixes. Overlap of
the time brackets does not identify an exact grant sequence.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rso-first-launch.z64 797 24
python3 -B tools/check_cop1_refill_overlap.py raw.bin > first-launch.json
```

[Launch qualification](qualification/cpu.md#rso2-first-horizontal-request-at-fine-launch)

## Grouped conversion interlocks

Select **Grouped conversion interlocks** under #797, or send
`RUN 797 00000008` followed by `RAW 797`. The controller trace
viewer and cold mailbox export the same GCI1 packet.

The profile copies the warm tight and grouped #796 loop bodies.
Both use the same finite four-lane operands, 65,536.0 multiplier,
integer packing tail and 64 iterations. These two controls have
a single post-loop padding slot to reach the common SYNC and
Count close. A matched 37-instruction series moves one NOP from
the packing tail to each of the four group boundaries or after
the first instruction of each four-instruction train. An
even-register repeat changes only the lane FPR assignments.

Independent and producer-dependent MUL.S → TRUNC.W.S and
TRUNC.W.S → MFC1 pairs use the same finite inputs and result
within each comparison. The arithmetic producer stays at the
first slot, and the consumer moves by one slot. The unused body
slots are NOPs and both pairs use the same integer loop control.

The runner warms the copied instruction image and every input
and output line before opening Count. The guest checks I-cache
tags spanning both timestamp sequences and the loop, validates
all 128 data tags on both sides, and verifies the entire packed
output, input, guards, FCSR and isolated results. The capture
retains the Count triples, tag samples and signed comparisons
in both reciprocal orders. The grade allows either Count rounding
of each calibrated CPU-clock span. Scanout is stopped, refresh
stays active, and DMA is quiet.

```sh
python3 -B tools/check_cop1_grouped_interlocks.py 797.bin > decoded.json
```

[Qualification](qualification/cpu.md#grouped-conversion-interlocks)

## COP1 refill recurrence phase

Run #797 **Refill recurrence phase** from the controller options, or send
`RUN 797 00000009` and `RAW 797` over USB. This on-demand NTSC profile
uses the consecutive-refill fixture's 80-byte records, cache-tag preparation,
quiet devices and empty scanout at half-line 192 and a +256 Count launch
gate. It crosses final-load advances 0, 1, 2 and 4 with dependent and
preloaded MFC1, and with warm, final-line clean miss and three-line clean
miss preparations.

The branch PC and delay slot stay fixed. Its taken target can enter a
warmed NOP runway zero to five CPU clocks before the fixed loop entry.
All visits issue eight common entry NOPs before their first record, which
moves that first demand four Count after the previous profile's body at
the same launch gate. The zero-advance single-record visits share this
entry and the fixed following cold LW with the 32-record visits. They never
take the backedge. The guest verifies the backing data, tags of visited and
unvisited lines, FPR and integer witnesses, and following-demand tag and
data. The grade checks functional guards and the warm issue band, including
the half-Count rounding of odd total backedge padding.

The 360-visit RRP1 packet keeps both visit orders, the raw beam and Count
brackets, tag observations and issue, SYNC and following-demand stamps.
`tools/check_cop1_refill_recurrence.py` exports the raw observations and
signed contrasts. It subtracts the matched warm difference from each
recurrence and advance contrast, and reports the common opening bracket
where the compared visits intersect. The earlier RSO1 profile remains
available under #797 parameter 7.

See [the two-boot qualification](qualification/cpu.md#cop1-refill-recurrence-phase)
for the matched hardware and sealed-emulator comparisons.

## Integer refill recurrence

Select **Integer refill recurrence** under #797 or send
`RUN 797 0000000A` and `RAW 797`. IRR1 uses the RRP1 scratch image,
data addresses, quiet device checks, half-line 192 and +256 Count gate.
It compares the original preloaded MFC1 with a one-slot integer move
that returns the same zero. A third arm also replaces both LWC1s
with LWs to independent GPRs, keeping the middle result move and last
load witness in their original slots. The final consumer remains
independent of the last load in each arm. The following cold LW still
targets the same line, including on the short visit.

Both reciprocal orders cover 8 and 32 records, zero or one slot of
final-load advance, zero, one or three backedge NOPs, and warm or
three clean replacements per record. The 144-visit IRR1 packet keeps
both opening beam brackets, raw Count, tag and payload witnesses, and
the following-demand and SYNC stamps. Timing is observational and
the grade uses the functional checks. The separate RRP1 profile retains
its original schedule and grade.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 irr1.z64 797 0000000A
python3 -B tools/check_cop1_refill_recurrence.py 797.bin > decoded.json
```

Compare advance 1 minus advance 0 for the three-clean preparation,
minus the same warm difference. The decoder retains the common opening
aperture for each signed contrast.

See [the two-boot qualification](qualification/cpu.md#integer-refill-recurrence)
for the matched hardware and sealed-emulator comparisons.

## Independent conversion throughput

Select **Independent conversions** under #797 or send
`RUN 797 0000000B` and `RAW 797`. ICT1 times 64 repeats of
1, 2, 3, 4, 5 or 8 independent TRUNC.W.S instructions. Eight
finite inputs are preloaded into FPRs before the Count opening.
Each conversion has its own destination FPR. The 37-instruction
body keeps its loop control and Count close at fixed addresses,
using tail NOPs for unused slots. The four-conversion arm also moves
one tail NOP to each of the three internal boundaries.

The grouped control copies the original GCI1 load, multiply,
convert, transfer and pack slots, with the tail NOP or one of the
same three internal placements. It visits both the original mixed
and even-only register assignments. Its precomputed-product companion
loads scaled operands directly into the product FPRs from the same
warm addresses and fills the multiply slots with NOPs. It retains
the conversions, MFC1s and the full packed-output witness.

The guest checks the converted and unused destinations after the
standalone window, as well as operand data, sentinels, I-cache and
D-cache tags and FCSR. The 50-visit packet retains both visit orders
and the original Count triples for CPU half-phase recovery. The
reported intervals include the loop and the closing SYNC. The new
profile grades the functional checks. GCI1 keeps its original
calibrated timing score under parameter 8.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 ict1.z64 797 0000000B
python3 -B tools/check_cop1_grouped_interlocks.py 797.bin > decoded.json
```

See [the two-boot qualification](qualification/cpu.md#independent-conversion-throughput)
for absolute train latencies and signed NOP-placement comparisons.

## Conversion boundary subtractions

Select **Conversion boundary** under #797 or send
`RUN 797 0000000C` and `RAW 797`. CBS1 tests the effect of moving the
tail NOP to immediately after the first TRUNC.W.S in the ICT1
precomputed-product loop. Every visit uses the same four scaled values
from ICT1's operand table, repeated across 64 records so the no-load
arm can preload the same inputs. The varied-operand loop remains
available through ICT1.

The 37-slot body uses ICT1's mixed FPR assignment, fixed loop-control
addresses and Count sample locations. It compares the full body, removal
of the four LWC1s, removal of the four MFC1s with the same integer values
preloaded, and removal of the packing operations with the MFC1s live.
Two more arms remove the transfers and packing together, then also
remove the loads. All removals fill the original instruction slots with
NOPs. The final arm swaps only the first two conversions, preserving the
last conversion's distance from its first possible integer consumer.

Each NOP placement runs in both visit orders. The guest warms and checks
the cache tags, verifies the packed output or its untouched sentinel,
and checks the converted values after the timed window. The decoder
preserves the Count triples, reports whole CPU clocks where the samples
resolve both halves, and computes signed NOP-placement and subtraction
interactions. The scope grades the functional checks.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 cbs1.z64 797 0000000C
python3 -B tools/check_cop1_grouped_interlocks.py 797.bin > decoded.json
```

See [the original-console qualification](qualification/cpu.md#conversion-boundary-subtractions)
for the reciprocal hardware and native comparisons.

## Integer refill pair phase

Select **Integer refill pair phase** under #797, or send
`RUN 797 0000000D` and `RAW 797`. IRP1 reuses the integer
IRR1 image, demand and alias addresses, scratch spill, and
half-line 192 +256 Count gate with an empty VI window. The
three load positions are first, middle, and final in program
order. The register values and address links stay fixed.

For each 8- and 32-record train, cache preparation makes
the first and middle, first and final, or middle and final
loads miss. The other line stays resident. Warm and final-only
controls use the same assembly. Each preparation runs at
recurrence 0, 1 or 2 and final-LW advance 0 or 1. A separate
one-record sweep moves the final LW from its original slot through
five neighboring runway slots with the total instruction count held fixed.
The same copies of the spill, integer consumer, following
cold demand and SYNC execute, and the backedge falls through.

The 180 visits follow reciprocal orders. The report preserves
the beam-edge and opening brackets, the raw launch and issue
stamps, the following demand and SYNC, and cache tag and backing
data witnesses. The decoder reports absolute Count and signed
differences with intersecting opening windows, including advance
minus advance zero with the matched warm difference removed.
The timing is observational.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 irp1.z64 797 0000000D
python3 -B tools/check_cop1_refill_recurrence.py 797.bin > decoded.json
```

See [the two-boot qualification](qualification/cpu.md#integer-refill-pair-phase)
for the per-pair and isolated-record comparisons.

### Conversion operands and FPRs

Select **Conversion operands and FPRs** under #797, or send
`RUN 797 0000000E` and `RAW 797`. COV1 uses the CBS1 conversion-only
loop at the same cached address. It moves the same NOP from the tail to
immediately after the first conversion. The 64 repetitions keep the
Count brackets, loop length and branches fixed.

The first two preloaded values, encoded source FPRs and encoded destination
FPRs can each be swapped. The eight combinations include the original
first-pair instruction swap and a source-register swap that preserves
the operand sequence. Uniform tuples also cross the sign and exactness
of the operands. The two-active-lane reference replaces the last two
conversion slots with NOPs and checks that their destination sentinels
survive. Three matched two-lane arms read f8 then f9 and write f0→f2,
f4→f2 or f2→f0. They isolate whether writing f0 in the first slot
changes the benefit of spacing with the same operands and PCs.
Each visit checks f0 through f4, FCSR, the
operand arrays, backing guards and cache tags.

The decoder retains the original Count triples, recovered half phases,
register order, source and destination words, and the signed gap-minus-tail
clock difference. The guest verdict checks only the functional results.
See [console qualification](qualification/cpu.md#conversion-operands-and-fprs)
for the signed comparison with the sealed references.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 cov1.z64 797 0000000E
python3 -B tools/check_cop1_grouped_interlocks.py 797.bin > decoded.json
```

### Integer refill and backedge

Select **Integer refill and backedge** under #797, or send
`RUN 797 0000000F` and `RAW 797`. IRB1 extends the integer-only IRP1
schedule. The first load sees two identical link words at offsets +0 and
+4. The first-load factorial crosses those offsets with the original
spill SW/LW and a register copy plus NOP in the same slots. Each combination
retains its warm, first-only clean miss and last-only clean miss trains
at zero, one and two backedge NOPs. A register-only arm with three
NOPs extends the sweep so each spill arm also has a register control
with one more recurrence NOP and a matching observed warm period.

The redirect comparison runs two or 32 records with one recurrence NOP
and final-load advance zero or one. In the paired body, the first branch
falls through its original delay slot and one NOP into a copy of the
body. The second branch still takes the backedge between pairs.
Alternating tag preparation independently selects the final clean miss
of the even record and the first or middle clean miss of the odd record.
The single-body and paired visits have separate warm controls. Both
prewarm the full scratch image at the original I-cache indices.

The packet records the actual opening, issue, following demand and ordered
Count stamps, both body placements, the even and odd cache masks, the
odd-record tags, and the original checksum and backing guards. Signed
timing remains diagnostic. See [console qualification](qualification/cpu.md#integer-refill-and-backedge)
for the phase-matched contrasts.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 irb1.z64 797 0000000F
python3 -B tools/check_cop1_integer_backedge.py 797.bin > decoded.json
```

### VLP1 progressive field and LEAP timing

Select **Progressive H_SYNC and LEAP** under #1400, or run
`RUN 1400 00000001` followed by `RAW 1400`. The baseline runs
NTSC progressive with V_SYNC 525, H_SYNC 3093, both LEAP halves
3093, and H_START closed. The reciprocal sweep includes LEAP −16,
+16 and +128, H_SYNC +1, an H_SYNC-only 1023 calibration, and a
repeated baseline. The VI geometry and register readbacks are
retained, and cleanup restores the caller's VI state.

The guest records raw VI_CURRENT samples on each side of nine
transitions per field, including 190→192→194 and
520→522→524→0→2→4. Every visit retains 64 field intervals.
The baseline and short-H_SYNC calibration visits continue the
single line-192 observer to 128 intervals. The waits are bounded.
The guest checks transition order, completion, register echoes, and
restoration. Timing analysis uses the raw brackets and keeps the
observed periods separate from any assumed VI-to-Count ratio.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 vlp1.z64 1400 00000001
python3 -B tools/check_vi_leap_period.py mailbox.bin --check > decoded.json
```

## Count in a jump delay slot

**cpu.count-delay-slot-target-refill** (#1556, CTR1) runs in Default
with refresh enabled. **cpu.count-delay-slot-target-refill-guarded**
(#1557) repeats the same sampler in bounded refresh pauses. It requires
explicit selection because it pauses RI and allows at least 45 ms of
refresh recovery per visit. Both require NTSC and park VI with an empty
vertical window. They run from their own ROM overlay.

For #1557, CTR1's `edge_lo` and `edge_hi` bracket the BANK change before
the pause. The guard waits at least 2 µs after the upper stamp and requires
the synchronized disable before 512 Count from the lower stamp. Its
`window_open` is the pre-store deadline check. The pause budget excludes
the wait for BANK. #1556 still uses its edge to time the jump itself.

The direct jump at `0x801A6224` reads Count in its delay slot. It lands
at `0x801A4400` or 16 bytes into the same I-cache line. Sequential
controls read Count just before a line boundary or within a single line.
The resident, disjoint-fill sham, and same-index displacement visits
use the same timed instructions. With refresh enabled, the scratch runner
warms the code and records the cache tags before waiting for a rising RI
BANK edge. After a 256 Count wait, it selects the requested Count half
and requires overlapping launch-age brackets for the displaced visit
and its sham. The first target instruction consumes Count in a register
or writes it to a primed D-cache line at `0x801B1C00`.
A later copy of the same value, enclosing Count triplets, and before
and after cache tags establish where the elapsed time appears. Both
Count phases are exercised twice in reciprocal order.

The ROM grades the signed cold-minus-sham enclosing interval, the
portion visible to the immediate consumer, and the absolute warm and
delayed-to-closing intervals in CP0 Count. The diagnostic keeps the
individual sweeps, phase stamps, and RI pause and recovery stamps.

```sh
# Over USB, run one of these pairs:
# RUN 1556 followed by RAW 1556
# RUN 1557 followed by RAW 1557
python3 tools/check_count_target_refill.py report.bin --check --rows
```

[Console and reference qualification](qualification/cpu.md#ctr1-count-in-a-jump-delay-slot)

### Resident JR target and displaced successor

**#2465 CTS1** uses a warmed `JR` at `0x801a6224` with
`MFC0 Count` at `0x801a6228`. Its target is at +16, +24 or +28
in the 32-byte line starting at `0x801a4400`. A register-copy
arm consumes the slot Count in the first target instruction.
A second arm executes an independent `LW` at the same PC from
the warmed stack word at `0x801b1d00`. Each arm later copies
the architectural slot value. The worker restores the guarded
caller's stack pointer after the timed interval.

The next line at `0x801a4420` starts with a separate Count
read. A closing triplet begins at `0x801a442c`, after the late
copy. With the opening triplet it records the enclosing time
in exact CPU clocks and retains the source Count halves.
The jump and warm setup, as well as every stamp and the load
operand, keep fixed addresses across the residency matrix.
The two prepared fills independently select a disjoint sham
or a matching-index alias for the target and its successor.
Pre- and post-visit tags attest the jump, both landing lines,
the closing line, and the live and stack data. CTR1 remains
the independent direct-jump and sequential control.

The 96 visits cover both CPU halves in reciprocal order.
They keep refresh enabled, wait on a rising RI bank edge
after code and tag preparation, and stop VI after crossing
a field with an empty window. The ROM checks that other DMA
is idle. It scores enclosing CPU clocks and signed contrasts
with overlapping RI opening brackets. At +28 it also requires
exactly one Count between the architectural slot value and the
successor stamp. A timed-out edge retains diagnostic stamps
with an unanchored fixture flag.

The processor manual describes the instruction-cache miss
interlock and the 32-byte refill, as well as the CP0 Count
register clock. The sampler measures how those delays are
reflected in separate Count reads and in the consumer.
[VR4300 User's Manual §4.6.3](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=108) ·
[Instruction-cache refill](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=282) ·
[§6.3.3 Count](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=164)

Use `RUN 2465` and `RAW 2465`, or select 2465 in a cold
mailbox ROM.

```sh
python3 -B tools/check_count_target_successor.py --json cts1.bin
```

[Original-console qualification](qualification/cpu.md#cts1-delay-slot-count-and-the-successor-line)

#### CTS2 phase-conditioned line returns

Parameters 1 and 2 of **#2465** exercise the +28 register copy and
the +24 control at all six CPU/Count/RCP phases. Both parameters
visit warm, target-displaced, successor-displaced and both-displaced
arms in reciprocal order. Parameter 2 starts in reverse order.
They retain the original timed JR, its Count delay slot, and the
target and successor instructions.

The scope measures the controlled RCP origin with the idle DPC
reference. Each visit warms its complete runner, prepares the
cache tags, and waits for the rising RI bank edge. The warmed
gate then selects zero to five extra CPU clocks ahead of the
opening triplet. The ROM checks the realized phase and opening
half, the tag witnesses, and a common refresh opening window
for each group of four arms. It scores the joint enclosing
CPU-clock count, immediate copy, delayed copy and crossing
stamp for every visit. The raw packet retains the Count halves,
RI brackets and JR issue-age bracket inputs. The parameter-zero
profile continues to use the original CTS1 matrix.

At +28, the warm target's immediate copy is +1 Count from open.
With the target displaced it is +26 or +27 at the corresponding
phase, independent of successor residence. With both lines
displaced, phases 1, 2, 4 and 5 add 94 CPU clocks and phases 0
and 3 add 93. All six show a −22 Count bypass. See
[VR4300 Count](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=164)
and the [I-cache miss interlock](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=108).

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 cts2.z64 2465 1
python3 -B tools/check_count_target_successor.py --json raw.bin
```

### Count forwarding across cached and SP redirects

**#4068 CRF1** puts `MFC0 Count` in the delay slot of a fixed `JR`
from a cached or halted-IMEM origin. The destination is a warmed
cached instruction, the same instruction with only its successor
line displaced, or the matching PC in halted IMEM or DMEM. The first
instruction sits at byte +28 in every target. The first two ALU slots
select an immediate copy of the Count destination, an independent
control, or a copy after one independent instruction. A later copy and
the final architectural register value are captured separately. A
target Count and the enclosing CPU-clock span keep service timing
independent of the sampled Count value.

The guarded DPC origin and warmed Count gate select all six opening
phases. Two Count triplets resolve the opening and closing CPU halves.
The visit keeps refresh enabled, waits on an exterior RI BANK bracket
and runs after a field with an empty window. Cache tags before and
after each visit verify that the first cached instruction remains warm
and that only the selected successor line is displaced. Both SP ports
use the same target image. No SI DMA or Reset forms part of this test.

Default and selector `0` run all 144 visits in forward order. Selector
`1` reverses the same matrix. Both paths grade the enclosing clocks,
the independently observed target Count, the forwarded or one-gap
sample, and the later register value for every realized phase. The
one-gap copy agrees with the later read in its own visit. The immediate
copy can differ by 14–15 Count for SP targets and 25–26 for the
displaced cached successor. Where the two integer samples coincide,
that visit cannot distinguish which value was forwarded.

Use `tools/check_count_redirect_forward.py --check` with the USB
mailbox. [VR4300 Count, §6.3.3](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=164) ·
[I-cache miss interlock, §4.6.3](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=108) ·
[Console qualification](qualification/cpu.md#crf1-count-forwarding-across-redirects).

### SP target Count dependencies and entry phase

**#4069 STD1** shares CRF1's guarded launcher and closing triplets. It
moves the first useful instruction within halted IMEM from
`0xa400181c` to `0xa4001800`. At both addresses the same six-opcode
target crosses an independent register OR, an immediate dependent OR
with either source field, a dependent `ADDIU` by zero, a one-gap OR,
and a constant overwrite of the Count destination. The overwrite
checks the captured word independently of the Count and elapsed
stamps. Three companion visitors run the original independent, OR
and one-gap cases from a halted IMEM origin.

The cached entry can land on the JR or one NOP before it. Both paths
use JR at `0x801a4804` and the same delay-slot MFC0 at
`0x801a4808`. The spacer gate opens one CPU clock earlier, then the
scorer moves the reference forward by that clock and expects an
extra clock in the raw span. The guarded DPC phase and both Count
halves are retained. Each phase requires a common bracket from
the settled, refresh-enabled RI BANK observations.

The immediate copy, late value, independent target Count and
enclosing span match the CRF1 joint tuples exactly for both target
offsets and both histories. Operand order and ADDIU share the
immediate OR tuples. The overwrite retains its constant and
follows the same closing span. Phase 2 grades the immediate word
at +16 Count and phase 5 grades the late word at +31, with 183
CPU clocks in each phase from the compensated reference. The
one-gap copy checks the later word at each phase. These witnesses
leave the first internal IMEM response and register writeback
clocks unresolved.

Default and selector `0` run the 162-visit dependency matrix and
the response-shift and store-distance controls below. Selector `1`
reverses the combined visit order with the same exact grades. Use
`tools/check_sp_target_dependency.py --check` with the mailbox.
[VR4300 Count, §6.3.3](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=164) ·
[Console qualification](qualification/cpu.md#std1-sp-target-dependency-and-entry-phase).

#### Delay the SP response at a fixed cached JR phase

**STS1** holds the cached JR and its delay-slot MFC0 in one warmed
line. A six-instruction prefix has either six NOPs or five NOPs
and one posted SW to `0xa4000400`, immediately before JR. The
target is either warmed cached code or the same instructions in
halted IMEM at `0xa400181c`. The compensated reference is three
Count ticks beyond the launch stamp in either prefix. That keeps
the DPC-relative opening phase and Count half. The rising RI BANK
brackets must overlap at each compensated phase. The observer
keeps its timestamps and values in registers through the close.
The disjoint DMEM store, adjacent words and SP state are checked
outside that window and the original SP memory is restored.

The independent, immediate OR and one-gap OR arms grade the
normalized copy when present, both late samples, the third
target Count and enclosing CPU clocks. The warm target has the
same complete tuple with and without the store. On IMEM the
store adds three CPU clocks at phases 0, 1, 3 and 4, and six at
phases 2 and 5. At phase 2 the immediate copy advances by two
Count from the unposted result, and the third stamp advances by
three. At phase 5 the immediate and independent late readings
coincide after the store. They differ by one Count without it.
After the store the one-Count late difference appears at phases
0 and 1. These are observable dependency and response changes
at a fixed launch phase. The internal port grant and register
writeback times remain unresolved.

The additional unposted IMEM XOR enters at JR without the prefix.
Its forwarded Count is recovered by inverting the XOR with the
known operand and checked with the same unposted joint tuple.
This checks XOR directly, alongside the existing OR and ADDIU
visitors. Select `2` or `3` for the 78-visit STS1 matrix alone
and use `tools/check_sp_target_shift.py --check` to decode it.
[Console qualification](qualification/cpu.md#sts1-posted-store-sp-response-shift)

#### Separate operand release from enclosing span

#4069 selectors `4/5` rotate the store through all six positions in
the same cached prefix. The JR, its Count-reading delay slot, and the
first instruction in the SP target stay fixed. A NOP prefix controls
both the independent and immediate-OR targets at each of the six
phases. Both the code and the guarded store destination can use
either halted SP bank. The store destination is at offset `0x400`,
and the instruction target starts at offset `0x800`. The fixture
checks the posted word, adjacent guards, target text and restoration.

The ROM checks the normalized first copy, both late words, the third
target Count and the enclosing CPU clocks as one phase-matched tuple.
At DMEM store distance four, phases 0 and 1 gain one Count in the
immediate copy at the same enclosed span. The other half of the Count
period exposes the residual in the late words at phases 3 and 4.
Distance five retains the effect at phases 1 and 4. At distance six
the DMEM store gives the NOP tuple in all six phases.

The IMEM destination extends the observed response in both execution
banks. Selectors `6/7` extend the fixed prefix to twelve instructions
while holding the JR and target addresses fixed. Distance six is the
overlap control. The launcher warms both prefix lines before the BANK
guard and adds six Count ticks to normalize the twelve-slot opening.
The IMEM store changes some tuples through distance nine. All six phases
match the NOP tuple at distances ten through twelve. These comparisons
place the sampled response and operand changes before the corresponding
recorded stamps. The internal arbiter state remains unresolved.

Default adds 84 visits to the original tuple checks. It covers DMEM
distances four through six, the IMEM distance-one control, and an IMEM
distance-nine/ten contrast with a twelve-slot NOP prefix. The same
phase and BANK guards apply to each Default visit.
[VR4300 write buffer and Count](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[Console qualification](qualification/cpu.md#sts1-operand-release-distance)

### Posted words before a demand I-cache refill

**#2466 PWI1** runs 216 reciprocal visits across all six CPU/RCP opening
phases on NTSC. Four fixed slots
starting at `0x801a6220` issue zero, two or four uncached word stores
to `0x001b3600`. The two-word arm keeps the first and last store PCs
and fills the middle slots with NOPs. After a hot stack load, the
warm `JAL` at `0x801a6238` stamps Count in its delay slot. Its target
starts 16 bytes into a resident instruction line at `0x801a4400`.
Its first instruction reads Count again to resolve the delay-slot half.
The target executes a hot stack load at +20 and a cached `SW` at +28.
The closing Count triplet starts at +4 within the successor line at
`0x801a4420`.

The successor is prepared with a disjoint fill or displaced by a
matching-index alias. The `SW` at +28 always targets `0x001b2a00`.
That index contains either its own line or the clean or dirty
conflicting line at `0x001b4a00`. Both stack reads use the warmed
line at `0x801b1d00`. The worker keeps timestamps in registers
through the close. It then checks code and data tags, uncached
backing values, posted words, and surrounding guards. The RI edge
bracket is taken after cache setup with normal refresh enabled.
VI stops after crossing a field with an empty vertical window.

The ROM grades an exact eight CPU clocks before the delay-slot stamp.
The absolute return grade depends on the realized launch residue and
the data and instruction cache states. With a store hit and a resident
successor, the path takes 14 clocks for every posted-store count. A data
allocation or cold successor exposes 28, 29 or 29 clocks for two posted
words and 61, 62 or 62 for four, by launch residue. After data allocation
the cold successor adds exactly 51 clocks for every matched phase and
both victim states. The decoded contrasts locate the posted cost on the
first tested path that needs memory service. The individual buffer drain
and bus grant times remain unresolved.
[VR4300 User's Manual §4.9, write buffer](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[§11.3.2–3, cache replacement](https://hack64.net/docs/VR43XX.pdf#page=281) ·
[§6.3.3, Count](https://hack64.net/docs/VR43XX.pdf#page=164)

Use `RUN 2466` and `RAW 2466`, or select the test for a cold mailbox boot.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pwi1.z64 2466
python3 -B tools/check_posted_irefill.py pwi1.bin
```

[Original-console qualification](qualification/cpu.md#pwi1-posted-words-before-a-demand-i-cache-refill)

### Posted pair across two instruction refills and a dirty stack allocation

**#2519 PDF1** combines the fixed posted-store slots of PWI1 with
a DSC1-style late entry into an instruction line. It uses original
instructions in scratch RDRAM. Two adjacent uncached word stores
or two NOPs precede five hot instructions, counting the jump and
its delay slot. The first target enters at byte 24. Byte 28 is a
cached SW to a fixed stack word. The next line jumps to the final
destination with MFC0 Count in its delay slot. The original matrix
also takes a Count sample in the first instruction at byte 24, before
the cached SW. The marker increment from that slot moves to the final
destination. Three Count reads there recover the closing half.

The first pair occupies physical `0x1a0400` and `0x1a0420`.
The incoming stack word at `0x1a2980` is on another page in the
same 1 MiB region. The final target at `0x220800` and dirty
victim at `0x222980` occupy different pages in a second region.
The posted pair writes separate eight-byte beats at `0x3ba480`
and `0x3ba488` on one page in a third region. The sampler primes
the two code regions on pages away from the targets. The no-store
and two-store arms retain the same instruction addresses.

The test crosses a warm pair, two cold lines, and a cold entry
with a warm follower against warm or cold final destinations
and a D hit or dirty replacement. It checks the pre- and post-path
cache tags, both primer values for the code regions, the sink
guards, and victim backing before explicitly writing back the
incoming stack line.

The fixture resets VI, passes an empty field at H_SYNC 2047
and stops scanout. Refresh remains enabled. The timed window
starts well after a witnessed rising BANK edge and closes
before the next flip in the measured cadence. The original matrix in
Default covers all three CPU/RCP residues in each order, with
complementary Count halves. Argument 1 covers all six phases in each
order and adds a second BANK-relative age. Argument 2 starts the
full matrix in the opposite order.

The ROM scores the exact whole-path span and the three BANK-matched
interactions by phase. It projects the predicted CPU-clock timing of
the first instruction and redirect slot onto each visit's measured
Count half. The two halves together distinguish adjacent CPU clocks
at those checkpoints. A resident entry takes eight clocks. The two
posted stores add 22–24 clocks by the first cold instruction, before
the cached SW or follower can contribute. A cold follower adds 43
clocks at the first-instruction stamp. The redirect stamp is two
clocks before the final stamp, including when the final instruction
line is cold. This locates when the delay is visible to Count sampling.
[VR4300 manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[§11.3.3](https://hack64.net/docs/VR43XX.pdf#page=282) ·
[§12.6.3](https://hack64.net/docs/VR43XX.pdf#page=309)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 scope.z64 2519 1
python3 -B tools/check_posted_double_refill.py raw.bin --check
```

[Original-console qualification](qualification/cpu.md#pdf1-posted-pair-before-two-refills)

### Posted words after RDRAM bank refresh

**#2851 PBC1** uses an NTSC Expansion Pak and parks all other bus
masters. Its cached worker at `0x801a6000` posts zero, one or two
uncached words at physical `0x406100` and `0x406108`. Each arm
uses the same two instruction slots and the same redirect to
`0x801a0400` on a separate RDRAM device. The worker prepares that
target with a warm I-cache line or a cold line over the same DRAM
row. It keeps all Count samples in registers through the redirect
and return. One Count stamp is in the redirect delay slot and its
companion is three CPU clocks later, in the target. The first target
stamp is one CPU clock after the delay-slot stamp even on cold visits.

The same-row, clean-other and dirty-other controls prime the sink
after two observed rising RI BANK edges. The other row starts at
`0x406900` in the same bank. Four refresh arms prime one of the two
rows before the edges, initially clean or made dirty by a same-value
store. Two independent first-load visits distinguish the retained
row identities. Each visit starts about 420 Count after the second
observed rising edge and closes within 1,000 Count of its lower
bracket. The score checks the guarded DPC opening phase, BANK
brackets, controller dirty bits, tags, data and paired clock
differences for every visit in forward and reverse order.

On the qualified console, a clean row change adds 7–8 CPU clocks
relative to the same-row controls with one or two posted stores. A
dirty row change adds another 3. Ordinary refresh clears prior
dirty status while preserving the first-access timing associated
with the primed row. Profile 1 disables RI refresh optimization
after an observed edge and restores it in cleanup. The two initially
dirty histories retain the dirty turn cost when the request changes
rows in that profile. Both
settings preserve distinct first-read signatures for the two
initial rows. An independently confirmed untagged bank remains an
open measurement.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pbc1.z64 2851
python3 -B tools/decode_posted_bank_closure.py raw.bin
```

### Precursor stores before a posted cold refill

**#2530 PPH1** uses PDF1's cold entry at physical `0x1a0418`,
the stack SW at `0x1a041c` and final cold destination at
`0x220800`. A preceding four-word store stream targets
`0x1b3400`, either resident or replacing the dirty line at
`0x223400`. Its last SW is followed by a not-taken branch with
an integer update, then a direct jump with Count in its delay
slot. The settled arm executes 128 warm ALU instructions before
that jump. The two uncached store slots start after two warm ALU
instructions and write adjacent words at `0x3ba484` and
`0x3ba488`, across an eight-byte boundary.

The BANK phase gate opens before the precursor stores. Starting
the allocating or padded path earlier keeps the later jump in
the same BANK aperture. An independent Count read before the
fourth precursor SW and the Count in the jump's delay slot
recover the realized opening half. The redirect-slot and final
destination stamps then bracket the cold refill sequence. The
ROM scores the prefix and post-stamp intervals and matches
signed comparisons by actual launch phase and overlapping BANK
brackets. Profiles 1 and 2 retain the original reciprocal scope
at both BANK ages. Default keeps the early age, both orders and
all six prefix phases for those comparisons.

The sink region receives its own uncached primer before the
precursor sequence, at `0x3ba580` in the sink page or
`0x3bad80` in a different page. The incoming and outgoing PDF1
stack lines stay at `0x1a2980` and `0x222980` in every arm.
Tag snapshots and backing checks are outside the measured
path. [VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[§11.3.2](https://hack64.net/docs/VR43XX.pdf#page=281) ·
[§12.6.3](https://hack64.net/docs/VR43XX.pdf#page=309)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pph1.z64 2530 1
python3 -B tools/check_posted_refill_history.py raw.bin --check
```

[Original-console qualification](qualification/cpu.md#pph1-precursor-stores-and-posted-refill)

Profiles 3 and 4 sweep 0, 3, 6, 9, 12, 18 and 128 warm ALU
slots with the sink on its primed page. A patched branch enters
the existing warm block at a chosen offset. The launch
Count stamp, both posting slots, cold entry, stack allocation,
redirect delay slot and final Count triplet use the same PCs
across the sweep. The branch delay slot independently stamps
Count three clocks after the near stamp to resolve the launch
half for odd spacings. All samples stay in registers through
the final triplet.

The zero-post control runs both slots warm. The one-post arm
stores at the first slot and leaves the second warm. The
two-post arm keeps the original stores across the doubleword
boundary. Each visit checks the original cold tags, live dirty
stack allocation, outgoing backing and unmoved guard words.
The decoder keeps the redirect-slot and closing stamps and
reports the signed dirty-minus-hot posting interaction for
0→1, 0→2, and 1→2 stores. It compares actual launch phases
and intersecting BANK-relative windows within a delay and
visit. The ROM scores every prefix and post-stamp span and
each matched interaction, with both Count halves required
for every contrast. Default adds the complete seven-spacing
matrix at the earlier BANK age to the original controls.
[VR4300 User's Manual §4.9](https://hack64.net/docs/VR43XX.pdf#page=120)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 spacing.z64 2530 3
python3 -B tools/check_posted_refill_history.py raw.bin --check
```

[Spacing qualification](qualification/cpu.md#pph1-precursor-spacing)

#### Cold and resident successors after a posted word

#2530 profiles 5 and 6 retain the preceding hot or dirty
precursor and the cold stack allocation. They hold the first
posted SW at `0x801a65a8` and use one post or a warm NOP.
They add 0, 4, 8, 16 or 32 warm ALU slots after the posting
window, before the jump to `0x801a0418`. The cold and
resident arms execute the same instructions at the same PCs.
Pre-entry tags verify whether the entry, follower and final
destination need instruction refills. Both arms replace the
dirty stack victim. Only the scratch trace publication and
return code move to make space for the warm redirect padding.

A separate resident control replaces the unused second posting
slot with a Count read. This observes the CPU just after the
first post and before the redirect or the stack allocation.
The redirect delay-slot stamp and exact final span are retained
in every arm. The aperture around the extra stamp gives
Count-resolution evidence of CPU progress past the post.
[VR4300 User's Manual §4.9](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[§11.3.2–3](https://hack64.net/docs/VR43XX.pdf#page=281)

The full profiles start at opposite ends of the same 792-visit
matrix. Both gate the earlier BANK age at six requested phases.
The ROM scores each absolute span, the redirect-slot Count
contrast, and the dirty-minus-hot interaction. It scores the
cold-minus-resident difference only when all eight openings
match in realized phase and overlap on the BANK axis. Both
Count halves are required. Default #2543 runs the 0, 8 and
32-slot gaps with all three precursor spacings and the
independent admission tap.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 successor.z64 2530 5
python3 -B tools/check_posted_refill_history.py raw.bin --check
```

[Successor qualification](qualification/cpu.md#pph1-after-the-posted-word)

#### First fetch after the precursor and posted word

**#2852** keeps PPH1's four precursor stores and two posting slots
and redirects to `0x801a0418`. Only the line containing the first
destination instruction can refill. The follower always stays
resident. The first destination instruction samples Count, followed
three and six CPU clocks later by two more samples. The redirect
delay slot also samples Count. The worker returns before the
original stack allocation and verifies that the dirty stack victim
remained resident. [VR4300 User's Manual §4.9](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[§6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

The precursor stores hit a resident line or replace a dirty line.
A warm block provides 0, 12 or 128 slots after the precursor.
Each lead crosses a resident or cold destination with zero or one
post and a same-row or clean conflicting sink primer. The immediate
lead also exercises two posts across the original doubleword
boundary. A guarded DPC origin sets the six opening phases and a
separate rising RI BANK bracket bounds refresh age. Comparisons use
the phase realized at launch after the precursor and overlapping
BANK-relative apertures.

Both paths score every visit and its matched dirty-minus-hot
contrast. Default starts in reverse order and profile 1 starts
forward. On the original console, each resident fetch takes
seven CPU clocks. At immediate lead the cold dirty-minus-hot
difference is 6–8 clocks without a post and 13–14 with one or
two posts. At 12 slots it is zero without a post and 1–2 with
one post. It is zero across the drained controls. The individual
expectations use the phase measured at launch.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 first-fetch.z64 2852 1
python3 -B tools/check_posted_refill_history.py raw.bin --check
```

##### Resident stores and the dirty-victim tail

#2852 profiles 2 and 3 keep the first precursor SW and replace
zero, two or three of its following resident stores with
register-only instructions at the same PCs. The near Count
stamp stays between the second and third trailing slots. The
dwell branch, launch jump, redirect slot and cold target use the
original PCs. The ROM checks every stored and untouched word,
the outgoing victim backing and the pre- and post-run tags.

Both profiles cross the six opening phases, hot and dirty
precursors, and zero or one post into the same primed sink row.
Profile 2 covers 0, 1, 2, 3, 6 and 8 dwell slots. Profile 3 covers
10, 12, 14, 16 and 24. Each runs its visits in both orders.
Default adds the 0- and 12-slot cuts to its original matrix.
The guarded DPC Count origin sets the phase of the first SW.
The near and branch-slot stamps recover the launch half, and
the rising RI BANK bracket checks the refresh aperture.

Zero, one and three trailing stores add zero, one and two
clocks to the prefix relative to the all-register slots. Equal
launch times and matched BANK brackets give the same redirect
slot and cold-fetch timing across store counts. The ROM checks
the exact prefix, redirect slot and first target intervals,
including the dirty-minus-hot difference at the realized launch
phase. The one-post residual persists at a longer dwell than the
zero-post residual. The stamps measure CPU-visible service of
the victim and post. Individual write-buffer grants remain
unobserved.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 short-dwell.z64 2852 2
python3 -B tools/scope_mailbox.py select accu64.z64 long-dwell.z64 2852 3
python3 -B tools/check_posted_refill_history.py raw.bin --check
```

[VR4300 User's Manual §4.9](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[§11.3.2](https://hack64.net/docs/VR43XX.pdf#page=281)

[Original-console qualification](qualification/cpu.md#pph1-trailing-stores-and-the-first-cold-fetch)

#### Posted stores before a warm-instruction allocation

#2519 arguments 3 and 4 use an all-hot instruction path. A fixed
32-slot extension to the posting window lets the last uncached
SW move earlier by 0, 4, 8, 12, 16, 24 or 32 instructions. The
original five hot instructions before the jump target still
follow the last SW at gap zero. A one-store visit uses the second
beat address so its store PC and destination agree with the last
store of the adjacent pair. The NOP control uses the same code
addresses and instruction count.

The demand always writes `0x1a2980`. The clean and dirty miss
visits prepare the same conflicting line at `0x222980`. The hit
visits prepare the demand line. All three RDRAM primers are issued
after cache setup in the original order. The full sweep keeps
both BANK ages, six opening phases, reciprocal visit order and
the stopped progressive VI setup. The redirect and destination
Count taps stay at the same addresses across the sweep. The raw
packet records the executed store PCs, Count brackets, tag
observations, and the victim and sink witnesses. Default keeps
all seven gaps and all six phases at the early BANK age in both
orders, alongside the original compact comparison. [VR4300 manual
§11.5.1](https://hack64.net/docs/VR43XX.pdf#page=284) ·
[§12.6.3](https://hack64.net/docs/VR43XX.pdf#page=309)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 warm-gap.z64 2519 3
python3 -B tools/check_posted_double_refill.py raw.bin --check
```

[Original-console qualification](qualification/cpu.md#pdf1-warm-instruction-posting-gap)

#### Victim row before the final cold fetch

#2519 arguments 5 and 6 enter the same first two cold instruction
lines with zero posts. The first entry is `0x801a0418`, the cached
SW is `0x801a041c`, and the follower jumps directly to the selected
final line. The two final lines occupy `0x220800` and `0x3bc800`.
They use the same I-cache index and 2 KiB page offset. Only the
former is in the victim's 1 MiB region. The incoming stack word
and victim stay at `0x1a2980` and `0x222980`.

After capturing the rising BANK bracket, the worker always reads
the same incoming and separate-region primers. It then reads
`0x222900` in the victim's page, reads `0x221900` in another
page of that region, or writes a distinctive word to `0x221900`.
The write arm verifies that word and its surrounding guards. The
three arms preserve the cached victim and establish different
last accesses in the victim region. Both directions of the sweep
use the same six opening phases, two BANK ages, and stopped VI.
The three cache states each have a hot final line and a cold one.

Argument 7 adds the first-age crossover with zero or six extra
ALU instructions in the follower. The final redirect and its
delay-slot Count tap stay within the same already fetched line.
The phase gate and final target PCs remain the same. Default uses
the zero-extra-slot crossover at the early age with two opening
phases and reciprocal order. [VR4300 User's Manual §§11.3.2–11.3.3
and §11.5.1](https://hack64.net/docs/VR43XX.pdf#page=281)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 victim-turn.z64 2519 5
python3 -B tools/check_posted_double_refill.py victim-turn.bin --check
```

[Original-console qualification](qualification/cpu.md#pdf1-victim-row-and-final-fetch)

#### Victim on a sibling bank or separate device

Argument `0x0a` keeps PDF1's two cold instruction lines, incoming
stack word and posted sink at their original addresses. It moves the
victim, final line and a different-row victim-bank prime together
between bank 0 and bank 4. Their physical addresses are `0x0de980`,
`0x0dc800` and `0x0dd900`, with `0x400000` added in bank 4.
The low 20 bits and cache indices match across placements. The
incoming bank is bank 1, so bank 0 is its sibling and bank 4 is on
another device. The posted sink and its primer use bank 3 in both
placements.

The copied runner uses the shared DPC Count origin and verified
rising RI BANK bracket. All six CPU-clock phases run at the early
384-Count gate in both visit orders. Each placement crosses zero or
two posts, a hot or cold final line, and a stack hit, clean replacement
or dirty replacement. It checks cache tags, primer payloads, backing
words and guards. The redirect's delay-slot Count read and destination
triplet distinguish the visible redirect wait from the entire path.
The sampler makes no device observations or output writes between
the opening and destination stamps.

The signed device contrast subtracts separate from sibling with
the other operands held fixed. The dirty contrast subtracts clean
from dirty within one placement. The ROM requires an overlapping
launch aperture for all arms in each phase and visit. It grades the
same exact elapsed clocks for both placements and requires one Count
from the redirect slot to the destination. Replacement adds 45 CPU
clocks over the stack hit. A dirty line adds another 24 when the
final line is cold, and zero when it is hot. These checks measure the
CPU interval from outside the RDRAM controller. The particular
recovery or grant sequence remains unresolved.
[VR4300 User's Manual §§11.3.2–11.3.3](https://hack64.net/docs/VR43XX.pdf#page=281) ·
[NEC µPD488170L device timing](https://manuals.plus/m/e69c82bd3633eeea30546165471b27ff13caa83820abf8a215b38070d8b779a0)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 pdf-device.z64 2519 a
python3 -B tools/check_posted_double_refill.py raw.bin --check
```

[Original-console qualification](qualification/cpu.md#pdf1-sibling-bank-and-separate-device)

#### Posted-pair distance to the first fetch

PDF1 arguments 8 and 9 move two adjacent uncached SWs earlier in a
fixed, warmed instruction path. Each distance has an identical
all-NOP control. The redirect and its delay slot are the two hot
instructions at distance 2. Distance 5 reproduces the original
spacing, and distance 66 supplies the long-spacing control.
The entry remains at byte 24, the cached SW at byte 28, and the
follower and final destination retain their original PCs and
Count observations.

The hit sweep uses distances 2, 3, 5, 9, 13, 17, 21, 25, 33 and
66 with a warm destination. At distances 2, 5 and 66 the early
BANK opening also uses the original dirty stack allocation and
cold destination. Both sweeps cross the warm pair, cold entry
with warm follower, and two cold lines. They visit all six
CPU/RCP phases in forward and reverse order. Argument 9 starts
with the reverse order.

The shared DPC sampler acquires the phase origin before fixture
setup. The worker brackets the rising RI BANK edge after cache
warming and uses the existing row primers and BANK-relative gate.
An MFC0 Count at the first instruction gives a two-value interval
in CPU clocks relative to the opening triplet. The triplets give
the exact whole-path CPU-clock span. The follower delay-slot stamp
separately brackets the later part of the path. These observations
locate timing at the CPU checkpoints. They leave internal write
retirement and memory grant timing unresolved.

The version 5 packet retains the 144-byte header and 152-byte
rows, with distance in each row's final word. It appends one
big-endian first-entry Count word per captured row in visit order.
The full packet has 1,656 rows and is 258,480 bytes. Profiles 0–7
keep their existing packet format.
[VR4300 User's Manual §4.9, write buffer](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[§6.3.3, Count](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[§11.3.3, I-cache refill](https://hack64.net/docs/VR43XX.pdf#page=282)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 distance.z64 2519 8
python3 -B tools/check_posted_double_refill.py raw.bin --check
```

[Original-console qualification](qualification/cpu.md#pdf1-posted-pair-distance-to-the-first-fetch)

## COP1 signed-zero store use

Default runs ZSU1 as part of **MUL.S independent-NOP x2** (#775) on NTSC
consoles. The original warmed multiply comparison runs first. ZSU1 keeps
two operands in FPRs and executes 64 passes through eight independent
destinations.
MUL.S covers ordinary finite inputs, ±1.0 and both signs of zero, with the
source order swapped. ADD.S uses ordinary and signed-zero
operands with the same timing scaffold. The outputs include signed-zero
results from zero multiplied by zero and zero multiplied by a power of two.

The dense, immediate SWC1, independent SWC1 and two-NOP spaced schedules
share the same body, backedge and Count bracket addresses. The independent
store reads an FPR preloaded with the exact product or sum. It writes the
same bits to the same cached word as the dependent store. An empty body and
a store-only body establish the loop and store costs. The worker begins at
`0x801A6000`, with the body at `0x801A6200` and the two hot store lines at
`0x801B1C10` and `0x801B1C20`. The harness crosses a field with empty
scanout, stops VI and checks that the other DMA requesters are idle.

The guest records both Count halves in reciprocal order, with enclosing
triplets, a separate post-SYNC stamp, exact result and store bits, FCSR,
and I-cache and D-cache tags. It grades absolute CPU clocks and the
signed ordinary-operand and store contrasts in-ROM. The decoder also
reports Count intervals relative to the empty and store-only controls.
[Console and reference qualification](qualification/cpu.md#zsu1-signed-zero-cop1-and-swc1)

```sh
# Send RUN 775, then RAW 775 over USB.
python3 -B tools/check_cop1_zero_store.py zsu1.bin --check --rows
```

## COP1 result interlocks across opcodes

**#1578** runs the CMR1 matrix in Default on NTSC. Use `RUN 1578`
and `RAW 1578` for the packet, or select #1578 through the cold
mailbox. The existing ZSU1, GCI1, ICT1 and CBS1 profiles are
independent controls for stores and conversion scheduling.

The worker copies its full instruction image to `0x801a6000`.
Each arithmetic or transfer pair starts at `0x801a6200` with
the same producer PC, loop backedge, closing Count and SYNC.
The adjacent independent consumer reads a register preloaded
with the producer's exact result. The spaced RAW moves one tail
NOP between the two operations. Inputs stay fixed and neither
result feeds the next iteration. One repetition measures the
pair and its loop overhead. A 512-repeat train checks sustained
issue and amplifies a one-clock dependency to 256 Count. The
empty loop provides the fixed overhead at both lengths.

ADD.S→MUL.S and MUL.S→ADD.S test FS and FT independently.
SUB.D→SDC1 tests the store's FT against a hot aligned word pair.
MOV.S→ADD.S checks a single-cycle producer. ADD.S followed by an
integer read of GPR 4, with the floating result in FPR 4, checks
the register-bank distinction. The BC1T/F arms keep the branch
PC, taken target and witnessed delay slot fixed. A compare moves
between the preceding two slots. A branch-only visit uses a
preseeded FCC, and the dependent visits seed the opposite FCC
so the first branch has to observe the compare result.

CVT.W.S→MFC1 uses round-to-nearest and covers both signed zeros,
1.0, 12,345.0 and 37.625. CVT.S.W→MOV.S covers 0, 1 and 12,345.
SQRT.S/D cover 2.25 and both signed zeros. SUB.S/D each cross
one zero source in either register with two nonzero inputs
that cancel. The ROM checks exact results, the store and branch
witnesses, FCSR, actual I-cache and D-cache tags, absolute CPU
clocks and phase-matched signed differences. Both Count halves,
both visit orders and the separate post-SYNC stamp are retained.

The manual predicts the arithmetic issue rates and an extra
clock for a subsequent floating result use. The transfer caveat
and convert shortcut description leave the SDC1, MFC1 and
operand-specific boundaries to hardware measurement.
[VR4300 manual §7.5.6 and Table 7-13](https://hack64.net/docs/VR43XX.pdf#page=230) ·
[Figure 7-9](https://hack64.net/docs/VR43XX.pdf#page=231) ·
[Table 7-14](https://hack64.net/docs/VR43XX.pdf#page=233) ·
[Qualification](qualification/cpu.md#cmr1-mixed-cop1-result-interlocks)

```sh
python3 -B tools/check_cop1_mixed_result.py 1578.bin --check --rows
```

## VR4300 multiply and divide operand timing

The existing **DIV.S independent-NOP x2** test (#777) runs the MDU1 sweep on
NTSC after its original comparison. Select `RUN 777` and then `RAW 777`
for the full packet. The independently qualified signed-zero MUL.S and
SWC1 case remains available through #775.

The sweep issues all eight integer and four COP1 multiply/divide opcodes
from a fixed scratch image. Its 372 operand pairs include reciprocal small
and large sources, integer width boundaries, signed and unsigned extrema,
integer divide by zero and minimum divided by −1, and normal COP1
significands and exponents. COP1 uses round-to-nearest, masked exceptions
and a clear flush bit. Its timed cases have finite inputs and normal or
signed-zero results. #1802–1803 separately check exceptional COP1
instruction behavior and exception state.

The NEC manual specifies whole-pipeline integer costs of 5 and 8 clocks
for word and doubleword multiply and 37 and 69 for word and doubleword
divide. It gives ordinary COP1 multiply rates of 5 and 8 clocks and divide
rates of 29 and 58. It predicts two clocks for multiplication by zero or
an exact power of two and for division whose zero result is known in the
first cycle. It also predicts one additional clock for immediate dependent
COP1 use. The hardware sweep checks those predictions across the encoded
operations, operand boundaries, and explicit result transfers.
[NEC VR4300 manual, Table 3-12](https://hack64.net/docs/VR43XX.pdf#page=76) ·
[Section 7.5.6, FPU execution time](https://hack64.net/docs/VR43XX.pdf#page=230) ·
[Table 7-14, COP1 timing and interlocks](https://hack64.net/docs/VR43XX.pdf#page=233)

Each pair runs in both orders through a 32-instruction dense body and
four eight-slot groups. The latter place MFLO and MFHI (or MFC1 and
DMFC1) immediately after issue or four instructions later. A same-value
independent FPR is the COP1 control for both spacings. The independent
integer-work arm replaces the four intervening NOPs with ADDIU. Every
integer consumer leaves two intervening instruction slots before the next
HI/LO writer. The final dependent read drains the result before the closing
Count triplet.
[NEC VR4300 manual, Chapter 16, MFHI and MFLO](https://hack64.net/docs/VR43XX.pdf#page=472)

The single-operation companion measures 28 representative pairs across
the same twelve opcodes. The producer has one fixed PC. The short bracket
ends after the result transfer and its first GPR use, with an equal-length
issue-only arm and an arithmetic-free control at each spacing. The COP1
independent transfer holds the GPR result constant. A later Count stamp
checks the final HI/LO or FPR read outside the short bracket. These visits
locate the CPU-visible issue-to-use delay separately from the sustained
issue interval the dense body measures.

The ROM grades the exact result bits, HI/LO, FCSR, observed Count halves,
absolute CPU-clock ranges, and signed differences against the same schedule
with arithmetic removed, including the final result-read spacing. The packet
includes the opening and closing Count triplets, the final drain, operands
and witnesses for both measurements. The decoder retains both Count and
CPU-clock units for every signed comparison. Its `--rows` output includes
the manual's predicted CPU-clock contrast and the separate measured residual.

```sh
python3 -B tools/check_vr4300_md.py mdu1.bin --check --rows
```

## Load-use interlocks across one refill

**#1579** runs SRU1 in NTSC Default. Use `RUN 1579` followed by
`RAW 1579` to retrieve the same packet on demand.

The six-slot body at `0x801a6280` places one cached load at
`0x801a6284` and reads `0x801bc140`. LW feeds ADDIU and LWC1 feeds
MFC1. Each dependency is tested adjacent to the load, one slot later,
and against a same-value independent register. The positions and
length of the opening and closing Count triplets are fixed. The ROM
prewarms the five instruction lines and checks their tags around the
bracket. It verifies the demand tag before and after each hit or
clean invalidation, and checks the loaded, consumed and backing values.

A second pair moves an independent `MUL.S` of 1.5 and 2.5 across the
same LW. Each placement has a `MOV.S` control with the product
already present in another FPR. The bracket measures the exposed
arithmetic cost at each placement, and the later SYNC stamp and
FPR check witness the settled result. The manual describes the
load-use delay as one CPU clock beyond a refill, permits independent
EX work during a DC stall, and lists five clocks for this MUL.S.
[VR4300 manual §4.6.4–5 and Figure 4-17](https://hack64.net/docs/VR43XX.pdf#page=109) ·
[§7.5.6 and Table 7-14](https://hack64.net/docs/VR43XX.pdf#page=233)

Every opening follows the same read-only RI bank-transition marker,
uncached prime of the demand address and register-only delay. The
prime preserves the prepared D-cache state. VI is stopped after
crossing a field with the vertical window closed. The packet keeps
the RI edge bounds, both Count halves, the original Count triplets
and the post-SYNC stamp for every reciprocal visit. The decoder
reports signed differences in CPU clocks and Count, along with the
observed RI aperture for each comparison. The warmed sampler
deliberately visits all six CPU phases relative to its Count origin.
In the cold independent LW controls, two of the three RCP-relative
phases take 41 CPU clocks and one takes 42. Each visit must follow
that phase law. The other cold paths use the same exact refill time
and account for the one-clock immediate load-use interlock. MUL.S
before LW adds four exposed clocks and shifts the load's phase
accordingly. MUL.S after LW overlaps the refill. A static bank bit
still exports the raw intervals and raises a setup failure.

```sh
python3 -B tools/check_single_refill.py sru1.bin --check --rows
```

[Original-console and emulator qualification](qualification/cpu.md#sru1-single-cached-refill-and-independent-arithmetic)

### Guarded RCP phase for the independent refill

**#2526 (SRG1)** isolates #1579's independent LW on an NTSC console.
It uses the same guarded DPC_STATUS origin as #2438 and reacquires
the reference after the sweep. The six opening labels come from
the measured Count difference from that origin and the opening
half decoded from the first Count triplet. The load at
`0x801a6284` and both timestamp triplets keep SRU1's instruction
spacing and scratch placement. The fixture stops VI after an
empty field and waits for the same rising RI BANK edge before the
uncached prime. [VR4300 manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[Data cache refill](https://hack64.net/docs/VR43XX.pdf#page=283)

The Default row sweeps the six openings on both warm and cold
cache states. Profiles 1 and 2 include a clean uncached prime at
`0x1bc940`, 2 KiB above the demand and original prime at
`0x1bc140`. The demand, hot controls, timing instructions and
tag checks stay the same. The two profiles start with reciprocal
orders and each covers both. The ROM grades the measured clocks
by their residue relative to the guarded origin. The packet keeps
the raw Count labels, both reference stamps, RI brackets, cache
tags and CPU clocks.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 scoped.z64 2526 1
python3 -B tools/check_guarded_single_refill.py --check mailbox.bin
```

[Console qualification](qualification/cpu.md#srg1-single-refill-with-guarded-rcp-phase)

## Dirty refill return and page handoff

**#1580** runs DPH1 in NTSC Default. Use `RUN 1580` and
`RAW 1580` to export its 768 visits. This is the single-demand
companion to [RSO1](#consecutive-refill-spacing-and-overlap) and
[DTI1](#dependent-triple-issue-and-writeback).

The fixed cached LW at `0x801a6300` misses at physical address
`0x1bc140`. Its prepared victim is `0x1be140`, 8 KiB away.
The independently addressed second LW reads either `0x1bc180`
or `0x1be180`. These addresses have the same 2 KiB page offset
and D-cache index and remain in the same 1 MiB address region.
The second victim is at `0x1ba180`. Physical placement makes no
assumption about RDRAM chip or bank selection.

The worker warms its instruction lines, validates the prepared
tags, observes an RI refresh-bank edge, and primes physical
`0x1bc240` through its uncached alias. VI crosses a field with
an empty vertical window before being stopped. Three clock
residues relative to the guarded idle DPC read and both Count
halves give six verified launch phases.
Two reciprocal passes cover 0, 12, 24, 32, 36, 40 and 48 NOPs
between the independent load slots. At each placement the
first-demand-only visit substitutes NOPs for the second and
trailing loads. This places a Count observation one clock
after the second load's would-be issue with the same register-only
runway. The active pair keeps the first-to-second gap free of
Count instructions. Subtracting the prefix bracket and adding
one clock retains the full second-access interval.

The active pair also measures the trailing cold LW at
`0x1bc1c0`. The 0- and 12-clock gaps repeat with a dirty second
victim and the same demand PCs. The packet preserves the Count
triplets, the trailing close and SYNC stamps, both RI edge
bounds, beam snapshots, cache tags and backing canaries. The
manual's write buffer can hold displaced data across the read
response. The ROM scores each access at its exact qualified time
for the opening phase, page and gap. [VR4300 manual §4.9](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[§4.6.5](https://hack64.net/docs/VR43XX.pdf#page=110) ·
[Original-console and emulator qualification](qualification/cpu.md#dph1-dirty-refill-return-and-page-handoff)

```sh
python3 -B tools/check_dirty_page.py dph1.bin --check --rows
```

## Warm exception-return stores

**#2437 (CRS1)** is the on-demand exception-return companion to LCR1.
Use `RUN 2437 00000001` for forward order or `RUN 2437 00000002` for
reverse order, followed by `RAW 2437`. Each order runs 372 visits on NTSC.

The same warm vector, handler, resume PC and stack frame serve every arm.
The first store precedes the timed EPC write slot. The second precedes the
return instruction. Each store can be replaced with a NOP at its original
PC. The one-slot gap controls use the same instruction count as their
shams. Independent-source stores use the older opening Count value at the
same store PCs. The main matrix crosses Status writes, warm register restores,
and a pre-installed EPC that leaves the timed EPC slot empty. A redundant
write to an already installed EPC is a separate control. Warm JR uses the
same target and includes its architectural delay slot. The Status witness
checks EXL before the JR cleanup. The EPC and Status paths leave the
intervening instructions required by the manual.
[VR4300 User's Manual Table 19-2](https://hack64.net/docs/VR43XX.pdf#page=625)

The guarded DPC origin sets six physical opening phases after VI crosses an
empty vertical window and stops. The first two opening Count reads and the
resume triplet recover the whole CPU-clock interval. The last opening read
keeps its raw value because a dependent store can see an earlier value.
The ROM grades the phase-specific pre-return bracket from the existing
Count read, including the value the dependent store consumed. The packet
keeps the store, CP0, register and stack witnesses for each visit.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 crs1.z64 2437 1
python3 -B tools/check_exception_return_store.py mailbox.bin --check --json crs1.json
```

## Posted store and SYNC across exception return

**#4064 (SSR1)** uses an ordinary SYSCALL and the guarded #2437
vector and restoration path. The warmed handler presets EPC before
the timed window. It then issues one independent uncached SW to a
primed RDRAM row at physical `0x1b0a00`, or executes an ALU sham at
the same PC. The following fixed fence slot contains SYNC or NOP.
The gap moves only the SW, with a 48-slot drained control. The same
exception also supplies a JR comparison. The JR delay slot writes
a witness and leaves EXL set through the observation. ERET clears
EXL and skips that slot.

The two landing images have the same instruction sequence at
`0x801a6480` in warmed RDRAM and `0xa4001800` in halted SP IMEM.
One Count read is their first instruction. Separate visits execute
an independent ALU or read MI_VERSION and consume its result before
the next Count cut. A common cached continuation takes a Count
triplet, resolving its CPU half. The other cuts retain their
one-clock uncertainty. The ROM validates cause, trap EPC, EXL,
return EPC, route and delay-slot witness, cache tags, the stored word,
both neighboring guards and the SP image. It restores the vector,
Status, EPC, SP contents and VI state.

The guarded DPC origin defines six opening phases. A fresh rising RI
BANK bracket anchors the quiet window after VI crosses an empty
vertical field. The post-window RI read supplies the closing BANK
sample and orders the store before checking its backing word.
The experiment records CPU-visible time across an ordinary,
fixed-PC exit and an independent follower. The R4300 flush-buffer
documentation gives the queueing rules. The timing grade uses the
observed phase-specific behavior of the return instructions and the
selected fence slot.
[R4300 specification §5.7](https://ultra64.ca/files/documentation/silicon-graphics/SGI_R4300_RISC_Processor_Specification_REV2.2.pdf#page=35) ·
[VR4300 User's Manual Table 19-2](https://hack64.net/docs/VR43XX.pdf#page=625)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 ssr1.z64 4064 1
python3 -B tools/check_sysad_sync_return.py mailbox.bin --check --json ssr1.json
```

Selector 2 reverses the full sweep. Default samples the adjacent
and drained endpoints for both return instructions and landing paths.
[Original-console qualification](qualification/cpu.md#ssr1-posted-store-and-sync-across-exception-return)

## Independent load trains across dirty replacements

**#2461 (DLR1)** is the cold companion to the resident context-return test
**#2437 (LCR1)**. NTSC Expansion Pak Default takes 144 reciprocal visits.
`RUN 2461 00000001` takes 792 visits across both victim placements, all six
Count phases and the three late-refresh openings. `RAW 2461` exports the
result.

The installed worker warms its I-cache lines and prepares the D-cache
tags without entering the measurement window. Each arm begins at cached
PC `0x801a6284`. A single LW or LD and dependent use measure first-use
latency. The independent trains load both halves of 2, 6 or 12 lines,
with one resident line between the first and second replacement. A
resident, clean-victim and dirty-victim visit share the instruction
stream for each width and prefix. The Count close immediately after the
body is followed by an independent cold LD and a second close. The
ordered stamp after SYNC records any remaining drain.

The demand train starts at physical `0x406100`, offset `0x100` in its
2 KiB page. Victims start at `0x432100` or `0x632100`, sharing the D-cache
indices with the demand. The second alias changes the 1 MiB address
region while preserving the low address bits. The trailing load uses
`0x406300`. These are physical address controls. VI crosses an empty
vertical window and is stopped with H_START closed. RI refresh stays on.
A bank transition sets the opening reference, and the RI read after
the ordered stamp witnesses phase at the end. No RI read occurs inside
the load train. The packet carries the before/after beam, full Count and
RI brackets, tags and loaded values. The ROM checks the tags, settled
writebacks and guard words. A DPC reference selects one CPU-clock
prediction at each of the body, trailing load and SYNC checkpoints
in the quiet window. Default samples all three CPU/RCP residues
in each order with complementary Count halves. Every visit projects
the three checkpoints onto its measured Count half. The late-refresh
profiles retain their original Count bands.

The VR4300 manual's load interlocks, buffered replacement and cache
operation timing describe the expected distinction between dependent use,
resident throughput and the trailing miss. The RDRAM intervals are
calibrated on the console.
[VR4300 manual §4.6.5](https://hack64.net/docs/VR43XX.pdf#page=110) ·
[§4.9](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[§11.3.2 and Table 11-1](https://hack64.net/docs/VR43XX.pdf#page=280)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dlr1.z64 2461 1
python3 -B tools/check_dirty_ld_context.py cold-a/mailbox.bin cold-b/mailbox.bin
```

[Original-console and emulator qualification](qualification/cpu.md#dlr1-independent-load-trains-across-dirty-replacements)

### Context width with horizontal blanking

DLR1 parameter 2 compares stopped VI with RGBA16 enabled.
Both treatments use width 320, X scale 512, NTSC H_SYNC 3093,
and H_START zero. The fixture crosses an empty vertical window
and programs the normal vertical range before approaching line
192 in both arms. The copied worker brackets the common beam
and rising RI BANK edges, selects the VI type, and waits for two
further rising edges before priming the chosen RDRAM row. Both
arms retain ordinary refresh and use the same DPC-relative Count
gate. The sampler resumes RI and VI observations after the
ordered stamp.

The LW and LD trains touch both halves of consecutive lines
at physical `0x406100`. Each cold line replaces a clean alias
from `0x432100`. The two primer addresses use the target row
or a different row of the same bank. A first-use cut, a four-line
train and a twelve-line train expose first-row service separately
from the subsequent fills. SW and SD have a first-store cut and
a four-line train. Each has a resident control. The same cold
trailing LD and ordered stamp follow each body.

The ROM checks the cache tags, both returned load operands, the
primer value, the store bytes after writeback and the surrounding
guards. It requires a shared RI opening interval for each width and
video cohort and scores all three checkpoints on the measured
Count half. Use parameter 1 for the existing near-refresh holdout.
The VR4300 documents the common 16-byte D-cache line and the load
and store miss interlocks. The timing checkpoints observe CPU-visible
service at fixed instruction addresses.
[VR4300 User's Manual §§4.6.5–4.6.7 and §11.2.2](https://hack64.net/docs/VR43XX.pdf#page=110)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dlr-blank.z64 2461 2
python3 -B tools/check_dirty_ld_context.py capture.bin --check --json
```

[Original-console qualification](qualification/cpu.md#dlr1-context-width-with-horizontal-blanking)

## Cached store allocation across a context-save train

**#4143 (DSA1)** reuses the DLR1 timing aperture with original
cached store sequences and their own result row. NTSC Expansion Pak
Default takes 72 visits. Parameters 1 and 2 take the full 684 visits
in reciprocal directions, including reversal of the six Count phases.

Each independent visit stores into one, two, four or six
consecutive 16-byte lines. The paired SD arms start with either
half and store the same bytes. The paired SW arm uses the same
instruction slots and addresses. The single-SD arm replaces each
second store with a NOP. The gap arms step over one line in a
high-half-first train, with a leading SW into a distinct preceding
line or a NOP at the same PC. Each shape crosses resident,
clean-victim and dirty-victim starting state.

The target starts at physical `0x406100`, the uncached primer is
`0x406080`, and the independent cold LD is at `0x406300`. Victims
are at `0x432100` and `0x632100`. They share D-cache indices with the
target. The latter changes the 1 MiB region while preserving low
physical address bits. The worker loads its operands and warms its
installed I-cache image before priming the target page. It opens in
the quiet part of a rising RI BANK interval with VI stopped and DMA
quiet, using the independently calibrated DPC Count origin.

The sampler brackets the entire prefix, the trailing LD, and the
ordered checkpoint after SYNC. A separate one-SD arm reads the
just-stored word with the same load placement as the cold trailing
LD. The store-to-load interval includes the NOP and Count aperture.
It measures exposed continuation alongside the independent prefix
throughput. ROM checks include full tag and data guards, the
continuation value, the refresh and launch aperture, and three
cumulative timing checkpoints projected onto the observed Count
half.

Data cache miss and busy interlocks require a store allocation.
The store data merges with the returned line, and a dirty
replacement can leave work buffered beyond the first store close.
[VR4300 User's Manual §§4.6.6–4.6.7](https://hack64.net/docs/VR43XX.pdf#page=111) ·
[§4.9](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[§11.3.2](https://hack64.net/docs/VR43XX.pdf#page=281)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dsa-forward.z64 4143 1
python3 -B tools/check_cached_sd_context.py cold-a/mailbox.bin cold-b/mailbox.bin --check
```

[Original-console qualification](qualification/cpu.md#dsa1-cached-context-save-store-allocation)

## Adjacent dirty replacement cadence

**#1589** runs ADR1 in NTSC Default. Use `RUN 1589` followed by
`RAW 1589` for the same comparison. The quiet NTSC preparation crosses
a field with the vertical window closed before stopping pixel output.
The short trains use the read-only RI BANK edge and Count-phase gate.
Every visit records its opening bracket, both Count halves, and the RI
and VI register values before and after the train.

The cached LW at `0x801a62a8` reads from physical `0x1bc000` at
16- or 64-byte stride. Each demand replaces a clean or dirty alias
starting at `0x1be000`, exactly 8 KiB away at the same D-cache index.
Both trains stay within the respective 2 KiB pages. A fixed uncached
read of `0x1bc7f8` primes the demand page before the opening gate.
These addresses and strides describe the placement without assuming
a RDRAM chip or bank mapping.

Two reciprocal passes retain six launch phases for 1, 2, 4 and 16
loads in each treatment. The four-slot body issues the independent LW,
counter decrement, conditional branch and pointer increment in the
delay slot. The paced branch adds 64 resident instruction slots
between successive loads. The LW and its immediate successor stay at
the same PCs. The 128-line tight 16-byte walk repeats the original
loop shape as a separate holdout, including both victim states. A
resident single-LW control measures the fixed contribution of the
four slots and Count runway.

The Count triplet closes as soon as the train falls through. A
separate triplet endpoint and post-SYNC pair retain the remaining
drain after that observation. The isolated one-load return and its
resident control estimate the exposed first-miss cost. Longer
prefixes retain the sustained cost with no intermediate timestamps.
The manual describes buffering dirty data across the load response
and an interlock on immediate use. The loop puts an independent
decrement in that slot, so the measured dirty penalty can be compared
with the separate drain. [VR4300 manual §4.9](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[§4.6.5 and Figure 4-17](https://hack64.net/docs/VR43XX.pdf#page=110) ·
[§11.3.2 and Table 11-1](https://hack64.net/docs/VR43XX.pdf#page=280)

The guest checks the warmed instruction lines, every prepared and
settled D-cache tag, every demand line and victim backing word, and
the surrounding guards. The packet retains raw first and last tags
and backing canaries. The decoder matches the programmed phase and
intersecting opening ages, then reports signed dirty-minus-clean,
stride and spacing contrasts in CPU clocks and Count.

The 128-line walks start the VI counter with both display windows empty.
The line-2 compare interrupt supplies a tighter opening reference while
automatic refresh continues. Both walks must open inside +184…195 Count
with intersecting brackets. The warmed sampler starts the VI counter
after the instruction fills and tag checks, ahead of the compare.
The ROM retains the 4,801–4,802-clock clean
band, the 9,051–9,057-clock dirty band and the paired delta against the
actual clean control. ADR1 version 3 records the VI compare bracket for
the long walks and the RI BANK bracket for the short trains.

Parameter `1` uses the same two-load path and moves a fixed 64-slot
budget across the second load. The four splits put 4, 16, 32 or 64
slots before that load and the balance before the final SYNC. The
first spacer slot and the branch delay slot immediately before the
second load hold optional Count reads. Both stamps stay in registers
through the closing Count triplet and SYNC. Each instrumented visit
has a matched NOP control, with all six independently referenced
CPU/RCP phases in both orders.

Parameter `2` compares stopped VI, running type-2 VI at scales
512/1024, and running type-2 VI at scales 0/0. All three use width
320, H_START zero, and V_START `0x03ff0000`. Each crosses an empty
field before the visits. The two passes reverse the video, length,
victim and phase order. The [RCP register definitions](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)
describe the window, pixel type and scale fields.

This scope keeps the original tight 16-byte-stride LW, page primer,
closing Count triplet and SYNC. It uses a shared DPC response origin
for the six CPU/RCP phases and observes a fresh rising RI BANK edge
after the sampler has warmed. The short visit must finish within
1,024 Count of that edge, inside the first programmed horizontal
period. The guest checks refresh and other device state and requires
a common rising-edge age within each video triplet. An additional
read-only BANK poll runs after the saved tag and timing samples. Its
timeout or next falling bracket is diagnostic. As in
[#2418](refresh.md#automatic-refresh-with-zero-vertical-total),
some opportunities can leave BANK unchanged.

ADR1 version 6 records the six sets of VI configuration echoes, the
first and last phase, the BANK observations, and the original tag and
payload witnesses for 288 visits. The ROM grades the exact loop
return and SYNC time at each phase. The decoder retains signed video
contrasts by length, victim state and phase. The separate parameter
`0` still provides the long 128-line holdout and short pacing controls.

```sh
python3 -B tools/check_adjacent_replacement.py adr1.bin --check --rows
```

### Locating refresh in the long dirty walk

Cold parameters `3` and `4` run the same clean and dirty prefix
matrix in opposite orders. Each visit uses the Default long-control
LW at `0x801a62a8`, the same demand and victim addresses, and the same
empty-window 3093/525 VI setup. The phase gate uses the in-fixture
DPC response origin and retains all six opening phases. The line-2
compare brackets the actual launch, independently of the
DPC-relative CPU phase. Visits cover the original gate and delays
of 8, 16, 24 and 32 Count at prefixes 72, 77–83, 96 and 128. The
separate 72-line quiet control launches 64 Count earlier.

The original Count triplets and SYNC pair bound the timed path.
The RI and VI observer runs after the assembly returns. Each
observed BANK toggle carries a Count bracket and the VI line that
identifies its position. A skipped toggle leaves a line gap in the
packet. Projecting observed edges to the first line after the
compare and intersecting their brackets narrows the candidate
refresh aperture. The projection tracks a nominal opportunity.
Its bracket can still contain more than one demand or victim phase.

The ROM grades the exact rounded quiet recurrence at confirmed
pre-refresh cuts, including the far control. The 39-clock phase-zero
first return is followed by 37.5 clocks per clean refill or 70.5
per dirty replacement. The DPC-relative phase fixes Count rounding.
Transition visits retain raw terminal and SYNC timing. The decoder
reports signed quiet-relative delays, the first sampled prefix with
excess, and whether the previous cut matches the actual opening
age and projected BANK bracket. The Default long-control grades
remain in force.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 adr1-collision.z64 1589 3
python3 -B tools/check_adr1_collision.py mailbox.bin --check
```

[Original-console qualification](qualification/cpu.md#adr1-refresh-collision-in-the-long-walk)

### Continuous refresh crossover

Cold parameters `5` and `6` run reciprocal ADR1 sweeps with VI
continuously enabled and both scanout windows empty. The sampler
retains H_SYNC 3093, V_SYNC 525, equal LEAP, and the original
page primer, dirty victim and four-slot LW loop at `0x801a62a8`.
It programs a nearby future VI compare after warming. A low CPU
Cause sample after acknowledgment precedes each new high sample.
The compare bracket and the original in-fixture DPC origin
independently constrain beam phase and CPU/RCP phase.

The 79–82 dirty prefixes and an 80-load clean control sweep 71
programmed opening slots at one CPU clock spacing. A cached NOP
runway targets the requested half-clock of CP0 Count relative to
the compare poll. The original Count triplets verify the realized
slot and time the return. The separate SYNC pair measures drain.
Far-early dirty prefixes and 128-load holdouts also use the unchanged
LW body. CP0 Count and Cause are described in the
[VR4300 manual §§6.3.3 and 6.3.6](https://hack64.net/docs/VR43XX.pdf#page=164).

Separate marker visits read RI_REFRESH before a nearby opportunity,
then time one RI_REFRESH LW at the demand PC. The packet retains each
value, issue or enclosing Count bracket, and the early marker PC.
Post-return BANK brackets retain their actual VI labels. Count gaps
unwrap the labels through field boundaries and identify opportunities
where BANK did not change. The decoder fits a common rate using the
sampled compare and BANK intervals and checks separately permuted
held-out marker visits against the training constraints. It retains
the register's full access aperture when using old/new outcomes to
constrain the public BANK edge.

The ROM checks fixture state, the phase-exact quiet recurrence and
SYNC, then scores the established early and plateau apertures against
the measured compare clock. The adjacent compare brackets select the
plateau without using the dirty return duration. Later long holdouts
are scored with the same independently inferred aperture. Transition
and ramp visits retain their exact relative costs for analysis.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 adr1-epoch.z64 1589 5
python3 -B tools/check_adr1_epoch.py mailbox.bin --check --table adr1-epoch.tsv
```

[Original-console qualification](qualification/cpu.md#adr1-continuous-refresh-crossover)

### Admission at the active refresh shelf

Cold selectors `7` and `8` visit the active and stopped treatments
in reciprocal order. The active block keeps the 3093/525 empty
type-2 VI running. The stopped block takes the same compare and writes
zero to VI_CONTROL before the opening. Both treatments write control at
the same PC and keep H_SYNC, LEAP, the page primer, warmed code, the
victim preparation, and the LW at `0x801a62a8`. The stopped treatment
restores type 2 after its post-terminal BANK observations so the next
visit can use a fresh compare.

The 79-load clean control and dirty prefixes of 80, 81 and 82 bracket
the crossover. The single clean LW samples admission independently of
a dirty predecessor. Interleaved RI_REFRESH markers have their own
visits, with every fifth marker held out of clock fitting. The CPU
retains both Count halves, the DPC-relative phase, the VI compare,
the VI_CONTROL write bracket and the first three observed BANK
transitions. A separate mask cohort samples RI_BANK_STATUS before the
untimed primer. The blind RAM visits first read the dirty mask after
the two post-SYNC stamps and before timing and tag logging.

The host decoder tries the independently characterized RI register
service and returned-bit constraints against the compare clock and its
held-out markers. It retains wider BANK intervals when the register
service constraints disagree. The stopped block uses per-visit
Count brackets across VI restarts. The timed LW is two CPU clocks
after the last opening Count read. With the existing phase correction
applied to that issue, the decoder maps each exact rational edge to the
first RCP slot on or after it, using
`ceil((edge - aligned_issue) / 3)` in half CPU clocks. The closed
projection retains exact lattice contacts; the scheduler keeps both
priorities where requests meet at the same slot. For each admissible
slot, the decoder applies the 47-slot recurrence, +12 read tail,
+27/+37 writeback interval and +40 next-demand point. The model
includes both 54- and 56-slot holds wherever the dirty mask at the
refresh itself is unobserved. The two sets of predicted clocks remain
separate, and the measured RAM duration is used only after prediction.

The ROM grades the phase-exact quiet recurrence, fixture state and
drain. The host retains the observed terminal and SYNC stamps,
independent slot intervals, all model predictions, and phase-matched
prefix and active/stopped comparisons. The mask, stack address and
both BANK polarities are recorded with the rest of the fixture.
With an independently checked service-marker fit, the host checks
each absolute return for which every admissible slot, priority and
hold yields one clock count. On the original selectors `5` and `6`,
the existing high-shelf check also grades absolute returns when the
entire independent interval falls at
+30…+33 RCP slots after the prior demand. The 54-slot hold yields
76 or 77 extra CPU clocks in this interior, depending on phase.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 adr1-admission.z64 1589 7
python3 -B tools/check_adr1_admission.py mailbox.bin --check --json admission.json
```

[Original-console qualification](qualification/cpu.md#adr1-active-admission-slots)
[Edge-slot replay](qualification/cpu.md#adr1-refresh-edge-slot-convention)

## Load return and resident store spacing

**#1581** runs LRS1 in NTSC Default. Use `RUN 1581` and
`RAW 1581` to export the same matrix. This companion to
[IRB1](#integer-refill-and-backedge) separates the resident
store from the following cached read.

The warmed body at `0x801a6300` runs the lead load at one PC.
The demand begins at physical `0x1bc200` and its prepared clean
alias at `0x1be200`. The lead loads either hit or replace that
clean line. The independent resident operation uses the next
16-byte line in the demand page, beginning at `0x1bc210`.
The integer ALU uses a preloaded register with the same value
as the resident LW. The resident SW writes a different verified
canary. The checksum reads and backing checks are outside the
load-to-store gap. The SW-plus-LW controls at gaps zero and two
read the same word immediately after the store.

Moving zero through four NOPs from the trailing runway to the
gap keeps the instruction count fixed. One-shot LW and LWC1
visits use both Count halves. Two independent 32-record LW
trains use the same body and closing stamp. One backedge starts
at the lead load and the other executes one extra warmed NOP
before it. The first opening is identical. Every visit retains
its RI and beam observations, the Count triplets and post-SYNC
stamp, the occupied tags, and load and settled-store witnesses.

The ROM grades warm absolute intervals, measured cold bands
and signed cold-minus-warm contrasts in each phase. The NEC
manual gives the cache occupancy for a warm store followed by
another cache access and distinguishes cache stalls from
load-use interlocks. The load-return recovery window and the
recurrence effect come from the console measurements.
[VR4300 manual §3.2.1 and Table 3-1](https://hack64.net/docs/VR43XX.pdf#page=61) ·
[§4.6](https://hack64.net/docs/VR43XX.pdf#page=106) ·
[Original-console and emulator qualification](qualification/cpu.md#lrs1-load-return-and-resident-store-spacing)

```sh
python3 -B tools/check_load_store_spacing.py lrs1.bin --check --rows
```

## Cached store in a branch delay slot

**#2849 SSI1** compares a warm SW or SD with a dry NOP at the same
instruction address. The preceding word is a NOP, an untaken BNE,
a taken BEQ to its natural fallthrough, or a taken BEQ to a
different warmed I-cache line. The BNE names that same redirect
target, so an unexpected redirect changes the path marker. The
branch and its slot end the source line. The follower blocks start at the same offset
within their respective lines and have identical schedules.

The independent follower is NOP, LW, SW, ORI, MFC0 PRId, JR, LD or SD.
The two cached operand lines have distinct D-cache indices and are
reset at the same addresses before each one-shot visit. A gap marker
can move the follower one instruction later. JR has a harmless
marked delay slot and skips padding. Branch markers, tag snapshots,
read results and both cached doublewords verify each visit, including
the adjacent word preserved by SW. Index Load Tag supplies residency
evidence. The data witnesses distinguish the store and dry cases.
[VR4300 TagLo, §5.4.8](https://hack64.net/docs/VR43XX.pdf#page=155) ·
[BEQ, ch. 16](https://hack64.net/docs/VR43XX.pdf#page=385) ·
[JR, ch. 16](https://hack64.net/docs/VR43XX.pdf#page=438)

Both Count triplets and the guarded DPC Count origin are retained.
The opening gate controls all six CPU/RCP residues and the ROM
verifies the realized residue on every visit. The dry bracket is
13 CPU clocks, or 11 and 12 for JR with zero and one gap. In all
four branch routes, an adjacent LW, SW, LD or SD after SW or SD
adds exactly one clock. A one-instruction gap removes the cost.
The register-only followers retain their dry timings. The ROM
scores the absolute clocks and each signed store-minus-dry contrast
at the same gap and phase. Default and the cold scope use the same
1,152-visit matrix. [VR4300 Data Cache Busy interlock, §4.6.7](https://hack64.net/docs/VR43XX.pdf#page=111)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 ssi1.z64 2849
python3 -B tools/decode_store_slot_issue.py mailbox.bin > ssi1.json
```

## Resident load/store address overlap

**#1592 RWO1** uses the LRS1 scratch placement and Count triplets for a
warm companion. The first load is at `0x801a6300` and the closing
stamp is at `0x801a6340`. A single pair or four unrolled pairs fill
the same 16 slots. The single-pair visit fills the other slots with
NOPs. Both retain one trailing NOP after the latest possible store
slot, so the following load cannot create a store-to-load interlock.
Moving the independent instruction by one slot preserves the paths
and Count window.

| Load physical address | Store displacements | Physical boundaries crossed |
| --- | --- | --- |
| `0x1bc200` | +32, +124, +148 | Same 2 KiB and 4 KiB pages |
| `0x1bc200` | +2760 | 2 KiB boundary within the same 4 KiB page |
| `0x1bcfc0` | +124, +148, +2760 | Both 2 KiB and 4 KiB boundaries |

For each effective-address pair, SW uses the original GPR base, a
different GPR with the same base value and displacement, or a
different GPR containing the target word address with displacement
zero. Both integer store-data forms write the same bits. The
independent form reads a preloaded GPR and the dependent form uses
the just-loaded value. An equal-length independent OR controls the
store slot. LWC1 with OR or independent integer SW changes the
load's destination register file and retains the data addresses.
CWP1 remains the separate same-word, same-line, and +32 control.
The physical page comparisons do not assume a RDRAM bank mapping.

The packet retains both Count halves in reciprocal order, the two
operand tags, the timed instruction tags, raw Count and SYNC stamps,
and the store word before and after explicit writeback. The ROM
checks every word on both operand lines. The absolute intervals
and signed comparisons distinguish exposed load-use delay from
repeated issue cost. The separate one-shot and four-pair windows
have the same fixed overhead. [VR4300 manual §3.2.1 and Table 3-1](https://hack64.net/docs/VR43XX.pdf#page=61) ·
[Figures 4-9 and 4-10](https://hack64.net/docs/VR43XX.pdf#page=101) ·
[§4.6.5 and §4.6.7](https://hack64.net/docs/VR43XX.pdf#page=110)

```sh
# Send RUN 1592 followed by RAW 1592, or select the cold mailbox.
python3 -B tools/check_resident_word_overlap.py rwo1.bin --check --rows
python3 -B tools/scope_mailbox.py select accu64.z64 scope.z64 1592
```

## Interleaved pointer reads and dirty refill pairs

**#2445 IPD1** extends the XDS1 cache fixture with a four-way timing
comparison. Every visit executes the pointer block and the store/refill
block. The pointer lines can start resident or invalid, and the store/refill
block uses either resident lines or a conflicting dirty pair.

The store uses `0x80206af0`. The load uses `0x801baaf0` for the conflict
and `0x801baaa0` for the resident control, in the same 2 KiB page. The
walker addresses start at `0x800ab000` and `0x800a5100` and advance by
16 bytes per iteration. Their indices are disjoint from the dirty pair,
spill line, and live trace. The first walk reads word 0 and spills and
reloads that word. The second reads word 1, spills it, then reloads a
different word from the resident spill line.

One iteration and the eight-iteration train run the same 61-slot loop.
With one NOP before each spill, the first two loads are five slots apart.
With three NOPs they are seven apart. From the second load to SW A there
are 24 slots plus the 0–3-slot sweep. SW A and LW B stay five slots apart.
At the one-NOP opening with zero extra slots, 27 slots separate LW B
from the next first load. The tail supplies the slots moved into the
opening and store gaps. The close PC stays fixed throughout.

The ROM checks the prepared and returned tags, both spilled pointer words,
the dirty values in backing RAM, and the last resident reads. The closed
horizontal VI aperture and a common uncached primer precede the Count
triplet. The timed loop runs from warm code and retains its witnesses in
registers. The decoder forms `combined − walk − dirty + resident` for
each phase-matched quartet in CPU clocks. The VR4300 manual describes the
cache-port interlock and refill ordering used in the controls.
[VR4300 User's Manual §§4.6 and 4.9](https://hack64.net/docs/VR43XX.pdf#page=106) ·
[Cache-line replacement §11.3.2](https://hack64.net/docs/VR43XX.pdf#page=280)

```sh
python3 tools/scope_mailbox.py select accu64.z64 ipd1.z64 2445 0
python3 tools/check_interleaved_dirty_walk.py --check --rows cold-a/mailbox.bin
```

## Pointer-dependent halfword allocation

**#2876 PHA1** walks eight generated 16-byte records. A cold LW
at node offset 8 supplies the destination. After one spacer, the
first store uses either SH or SW at offset 0. The next two slots
use either independent register operations or SH at offsets 2 and
4. A second LW reads the next node from offset 0. The store PCs
and loop body stay fixed across the one-, two- and eight-node cuts.
An independent one-node cut replaces the next-node LW with a
dependent destination readback. The register-only store control
isolates the walker cost. Resident controls quantify the loop cost
and the cadence of the three stores without cache allocation.
The warmed sampler invalidates the cold nodes by index after the
code copy and captures the final tags before returning to its caller.

The physical pointer and destination bases are `0x1c1400` and
`0x1c3a00`. Prepared victims at `0x1c5a00` and `0x203a00` have
the same destination D-cache indices. The first is in a different
2 KiB page of the same address region and the second is across
the 2 MiB boundary. Both pages
receive an uncached primer after a measured RI BANK transition.
The guarded DPC origin and opening triplet identify the CPU/RCP
phase. VI scanout is stopped after an empty field and AI is idle.

The cacheable store-miss path merges new bytes into an incoming
line and can move the old dirty line into the write buffer.
Both widths take that path. External memory service and the
following exposed pipeline delay require separate measurements.
The test measures the opening through the final pointer or
readback use, then through SYNC. Tag state, all destination
words and the outgoing victim are checked after the aperture.
Uncached destination data is checked before and after explicit
writeback, independently of the cached result. The cache tags
identify residency and the backing word witnesses dirty eviction.
[VR4300 User's Manual §§4.6.5–7, 4.9, 5.4.8 and 11.3.2](https://hack64.net/docs/VR43XX.pdf#page=280)

```sh
python3 tools/scope_mailbox.py select accu64.z64 pha1.z64 2876 1
python3 tools/check_pointer_halfword.py --check cold-a/raw.bin
```

Selectors 1 and 2 sweep six CPU phases and both BANK polarities
in opposite orders. Default runs the compact phase-zero cohort.

## First dirty pair and prior RDRAM access

**#2446 FDH1** keeps IPD1's resident walkers, three spill NOPs and
zero extra slots before SW A. The measured SW A and LW B stay at
`0x801a667c` and `0x801a6690`. Separate visits close after SW A,
after LW B, after one complete iteration, or after two. Prepared and
final tags, backing before explicit writeback, and settled line and
spill contents guard the comparison.

Before preparing the pair, the installed worker writes back and
invalidates both cache indices and reads the two uncached lines in
order. Each measured edge falls inside the active line range. The
empty-window control uses the same range of line numbers.

The opening Count triplet labels all six CPU residues relative to
the guarded DPC origin. A separate triplet records the phase before
preparing A and B. The reciprocal traversal shifts that incoming
phase by one clock in Default and by five clocks in the expanded
scopes at each matched launch phase. The worker timestamps the VI line
interrupt through CPU Cause before reading VI_CURRENT. After the primer
read, a six-clock polling loop retains the selected launch phase and
places the final opening tap 260–262 Count after the upper VI bracket.
A rising BANK bracket after the body and cache witnesses gives a separate
refresh reference. The ROM requires intersecting line-relative opening
and BANK apertures for every resident/dirty pair and for the original
one-versus-two-iteration comparison.

The last deliberate uncached read uses one of five addresses with the
same instruction and source word. The original primer is physical
`0x0a5800`. The A primers are `0x206c00` in the same 2 KiB page and
`0x207400` in another. The B primers are `0x1bac00` in the same page
and `0x1bb400` in another. Three additional profiles retain the original
primer and cross preparation before or after the measured beam edge
with the original or empty vertical window. H_START stays zero.
The packet records the actual VI half-lines, RI endpoints, and Count
stamps for preparing A/B, the primer LW, and the timed body. The page
assignments describe addresses and leave the device mapping open.

Default runs all four cuts for the original primer and the
one-iteration cut for the A-same-page, B-other-page and B-same-page
primers. Selector `1` runs all four cuts for these primers. Selector
`2` runs all four cuts for the other preparation and vertical
controls. Every cohort uses reciprocal orders and matched resident
and dirty visits.

The ROM grades resident spans, the phase-specific dirty-minus-resident
cost for one iteration, and the extra first-iteration cost with the
original primer. The original, A-same-page and B-other-page primers
take 90, 90 and 91 extra clocks in the three RCP-relative classes,
for both Count halves. The B-same-page control takes 82, 83 and 83.
The decoder reports the SW, LW and iteration contrasts and their
common beam-relative openings. The
VR4300's cache-port interlocks and dirty-victim buffering account for
why access completion and backing visibility have separate witnesses.
[VR4300 User's Manual §§4.6.5–7 and 4.9](https://hack64.net/docs/VR43XX.pdf#page=106) ·
[Data-cache line replacement §11.3.2](https://hack64.net/docs/VR43XX.pdf#page=280)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 fdh1.z64 2446
python3 -B tools/scope_mailbox.py select accu64.z64 fdh1-full.z64 2446 1
python3 -B tools/check_first_dirty_pair_history.py --check --rows mailbox.bin
```

[Original-console calibration](qualification/cpu.md#fdh1-first-dirty-pair-history)

## First dirty pair and VI framebuffer origin

**#2450 FDO1** reuses FDH1's 61-slot worker and four independent
cuts. A remains at physical `0x206af0` and B at `0x1baaf0`.
The SW and LW PCs are `0x801a667c` and `0x801a6690`. All four
framebuffers contain the same initialized RGBA16 words and share
their low 15 address bits. The test uses `0x1ced80` in B's 1 MiB
region, `0x21ed80` in A's, `0x0d6d80` in the other half of the
base 2 MiB interval containing B, and `0x4ded80` in Expansion Pak
memory. Each plane fits its reserved workspace and avoids the
measured pages. The addresses and the board's prior RI device
observations describe the physical placement. The active row and
the VI request schedule remain inferred.

The full profile measures both Count halves in reciprocal order at
each origin under three conditions. These are the passing vertical
window with the original disjoint primer, the empty vertical window
with the same primer, and the passing window with a B-same-page
primer. H_START stays zero and refresh remains enabled. The warmed
worker prepares A and B one line ahead of the opening and records
both edges, the actual preparation, the primer LW, the exact Count
triplets and the RI endpoints. Cache tags, backing, spill,
walkers, and full framebuffer contents are checked after capture.

The ROM grades the absolute resident spans, dirty excess through
SW and LW and through one iteration, the second-iteration increment,
and selected signed comparisons between origins with matching
launch and preparation apertures. Default measures the one-iteration
contrast between the original B and remote placements. It scores
all six matched openings across both Count halves. Every scored
comparison must have intersecting launch and preparation apertures.
The diagnostic decoder also subtracts independent
cuts to localize the excess within the first iteration. These cuts
observe when additional time becomes visible to the CPU. The
[VR4300 User's Manual §§4.6.5–7 and 4.9](https://hack64.net/docs/VR43XX.pdf#page=106)
and [§11.3.2](https://hack64.net/docs/VR43XX.pdf#page=280) describe
the separate cache interlocks, allocation and write buffering.

```sh
# RUN 2450 00000001 and RAW 2450 expose the full profile.
python3 -B tools/scope_mailbox.py select accu64.z64 fdo1.z64 2450 1
python3 -B tools/check_first_dirty_pair_origin.py --check --rows mailbox.bin
```

[Original-console calibration](qualification/cpu.md#fdo1-first-dirty-pair-and-vi-origin)

## Dirty refill and cold pointer recurrence

**#2447 DWR1** repeats IPD1's one-spill-NOP case at SW shifts 0 and 1.
It runs resident, cold-walk-only, dirty-only, and combined controls
at one, two, three, four, and eight iterations. For each SW shift,
both periods use the same entry and warmed memory-access PCs.
The SW PCs are `0x801a6674` and `0x801a6678`, and their LW B
successors are at `0x801a6688` and `0x801a668c`.
The 62-slot version adds one NOP before the loop counter decrement.
The 61-slot version uses the original image. The 2 KiB placements,
spill and returned data, dirty tags, and backing writeback checks are
those of IPD1.

Each visit measures one complete prefix with Count triplets and
observes tags and backing after the timed region. The decoder
subtracts adjacent prefix lengths within the same reciprocal order,
Count half, and intersecting beam-relative openings. It retains
the numerator and number of iterations for the four-to-eight
interval. For every cut it reports the four absolute clocks and the
interaction `combined − cold walk − dirty + resident`. The ROM
grades the resident costs, eight-iteration absolute spans, and
signed differences at the eight-iteration and four-to-eight cuts.

The VR4300 describes load-use and data-cache busy interlocks and
dirty-victim buffering. The experiment varies when the next
iteration arrives at those operations and measures the resulting
full-iteration cost. [VR4300 User's Manual §§4.6.5–7 and 4.9](https://hack64.net/docs/VR43XX.pdf#page=106) ·
[Data-cache replacement §11.3.2](https://hack64.net/docs/VR43XX.pdf#page=280)

```sh
# RUN 2447 and RAW 2447 also expose the packet.
python3 -B tools/scope_mailbox.py select accu64.z64 dwr1.z64 2447
python3 -B tools/check_dirty_walk_recurrence.py --check --rows mailbox.bin
```

[Original-console calibration](qualification/cpu.md#dwr1-dirty-refill-and-cold-pointer-recurrence)

## Dirty pointer walk across a VI line edge

**#2449 DLC1** executes three iterations of DWR1's 61-slot body at
shift zero. All four cache modes use the same warmed instruction
addresses, including SW at `0x801a6674` and its LW B successor at
`0x801a6688`. The test keeps the original address placements, tag
checks, hot spill and backing-data witnesses. H_START is zero and
RDRAM refresh remains enabled.

`RUN 2449 00000001` moves the opening in 12-Count increments before
half-line 194. The sweep has a no-crossing control, both CP0 Count
halves, reciprocal mode and window order, and passing and empty
vertical windows. Count triplets measure the body. An ordered stamp
and an independent beam sample follow the body. When the body has
already crossed the target line, the decoder estimates its edge from
the neighboring observed line brackets, with one Count of rounding
allowance.

The guarded profiles acquire the same idle DPC reference as #2438
before VI setup. The reference distinguishes all three CPU-to-RCP
residues at both Count halves. Profile 2 samples three primary
openings at programmed ages 768, 2,652 and 2,775 Count, plus the
2,700, 2,712 and 2,734 transition cuts. The last transition and
the late opening measure their ages from a register-only poll of
the VI compare interrupt. The late opening uses 2,775 Count with
the passing window and 2,783 Count with the empty window.
The worker checks the compare line with VI_CURRENT after closing
the interrupt aperture. Legacy profile 1 retains its original
CURRENT poll. Profile 3 adds 97 Count
to the phase gate's coordinate origin and compensates its requested
label. The actual opening stays keyed to the guarded reference.
Both profiles run reciprocal mode and window orders with line 192 as
the anchor and line 194 as the following edge. Default runs the
three primary openings and all six phases with the passing window.
Its cases use matched half-lines spaced within a few fields.

The ROM checks the exact resident span, the phase-matched no-crossing
durations, and each signed wait separately. The quiet controls
share an opening relative to their preceding line. Each quiet arm
also qualifies its own interval before the following edge. Crossing
comparisons require a shared opening relative to the line being
crossed. Stable before-edge and crossing brackets have separate checks. The dirty-only clock
transitions at 2,700 and 2,712 remain observational because
the short and long outcomes can share an opening bracket.
The decoder reports the
added wait for each mode and the signed difference of differences
with the observed opening and closing apertures. Whole-prefix
transitions locate the onset for each mode, with the individual
memory operation within that prefix still unresolved. The CPU
interlocks and dirty write buffer are described in the
[VR4300 User's Manual §§4.6.5–7 and 4.9](https://hack64.net/docs/VR43XX.pdf#page=106)
and [§11.3.2](https://hack64.net/docs/VR43XX.pdf#page=280).

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dlc1.z64 2449 2
python3 -B tools/scope_mailbox.py select accu64.z64 dlc1-shifted.z64 2449 3
python3 -B tools/check_dirty_walk_line.py --check --rows mailbox.bin
```

[Original-console calibration](qualification/cpu.md#dlc1-dirty-walk-across-a-vi-line-edge)

## Dense word stores and VI origin

**#2448 DWO1** keeps DWS1's cached stores at physical `0x406000`
and dirty victims at `0x402000`. It selects the VI origin at
`0x418000`, `0x518000`, or `0x618000`. The last two moves change
the 1 MiB or 2 MiB address interval at the same local offset.
Each image uses the same CPU-initialized RGBA16 words, 320-pixel
width, X/Y scales 512/1024, and AA mode 0. H_START uses zero or
`0x006c02ec` with the original vertical window. The test verifies
the image checksums after the visits. Pixel fetch is disabled for a Count-timed interval
in vertical blank before each configuration. This clears the
horizontal service history measured by VHS3.

Both body images start at the DWS1 scratch PC. The spaced image adds
24 independent NOPs after each four-store group. The full reciprocal
profile measures both images at 64 and 512 lines, early and late
line-relative openings, and closed and visible H_START.
Each cell uses a fixed half-line across origins and H_START.
The full profile launches both store patterns on half-line 96 for
64 lines and half-line 192 for 512 lines. Default samples the
64-line and 512-line late dense cuts at the two origins on
the same 2 MiB interval. The full profile also runs the spaced cuts
and the third origin.
Count stamps retain issue, SYNC, and a subsequent uncached read of
the written-back victim. The packet also retains the actual
origin, RI, MI, tags, and framebuffer and dirty-victim checks.

The VR4300's write buffer and critical-doubleword-first refill
separate store issue from completion of the outgoing dirty line.
[VR4300 User's Manual §§4.9 and 11.3.2](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[N64 Programming Manual, Video Interface](https://jrra.zone/n64/doc/pro-man/pro30/30-01.htm)

```sh
# RUN 2448 00000001 followed by RAW 2448 selects the full profile.
python3 -B tools/scope_mailbox.py select accu64.z64 dwo1.z64 2448 1
python3 -B tools/check_dcache_dense_word_origin.py --check mailbox.bin
```

[Original-console calibration](qualification/cpu.md#dwo1-dense-word-stores-and-vi-origin)

## Resident LW before JR and JALR

**#2444 RLJ1** compares a warm `LW` followed by `JR` or `JALR`.
The independent register and the loaded word resolve to the same warm
target. The two forms use the same jump PC, destination, load value,
instruction count and NOP delay slot. Moving one NOP between the load
and jump creates the one-slot gap. Count triplets resolve CPU clocks at
both opening halves. A four-hop unrolled version measures repeated
issue with no memory logging between hops.

An independent `ADDIU` fills the gap in a separate control. The link
destination case loads the register that the following `JALR` writes.
It verifies the surviving PC+8 link. The independent case checks the
same load word. A direct `J` with an adjacent or spaced warm `SW` uses
the same first jump PC and checks the stored word. The dry `J` supplies
its timing reference. The raw packet also retains each hop's load and
link values and the target visitation mask.

The processor manual describes a load interlock when the next instruction
requires the fetched data. A cache hit predicts one extra clock in the
adjacent target-dependent arm and no extra clock if the target comes
from an independent register or if one instruction separates the load
and use. [VR4300 User's Manual Table 3-1, §§3.2.1 and 4.6.5](https://hack64.net/docs/VR43XX.pdf#page=110)

```sh
python3 tools/scope_mailbox.py select accu64.z64 rlj1.z64 2444 0
python3 tools/check_resident_lw_jump.py --check --rows cold-a/mailbox.bin
```

### Resident loads before branches and register transfers

RLT1 (#2848) reuses the RLJ1 scratch code and operand reservations.
It moves the load between two slots before a fixed consumer at
`0x801a6288`. A NOP fills the other slot. The no-load control keeps
both slots and the same consumer. The copied worker fills its
instruction lines and reads both operand lines before the shared
Count gate. It verifies the cached tags for those lines. The
entry guard supplies the DPC phase origin. The test stops VI
after an empty field and keeps refresh enabled.

The conditional arms use BEQZ and BNEZ, taken and untaken.
The tested delay slot holds a NOP. Both paths reach the same
closing Count triplet through a second branch, whose delay
slot records the path marker. The loaded value and the comparison
register are distinct in the independent arms. The dependent
arms seed the load destination with the opposite condition so
that using the stale value would take the wrong path.

The straight-line controls compare LW to ADDU or MTC0 TagLo
and LD to MTHI or MTLO, with matched independent and dependent
sources. The independent cases also cover LW to MFHI, LD to LW,
and LW to LD. The load pairs use separate warm addresses in
the two operand lines. The ROM checks the full-width result,
HI and LO, the TagLo readback and the branch or linear marker.
The sampler restores HI, LO, TagLo, and TagHi and verifies their
readback outside the interval. The measured TagLo write changes
the staging register after cache preparation finishes.
[VR4300 User's Manual, §§4.2–4.3, Chapter 16 and Table 19-1](https://hack64.net/docs/VR43XX.pdf#page=94)

Default runs the complete matrix at all three CPU/RCP residues
and both Count halves. Parameter 1 reverses the entire visit
order. RLT1 retains six Count samples and the input, path
and restoration witnesses per visit.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rlt1.z64 2848 1
python3 -B tools/check_resident_load_transfer.py mailbox.bin --check --json rlt1.json
```

[Original-console qualification](qualification/cpu.md#rlt1-resident-loads-before-branches-and-transfers)

## Horizontal video state and return to a resident hit

**#1593 RHT1** retains LRS1's lead and closing PCs at `0x801a6300`
and `0x801a6338` with a fixed 14-slot body. Its separate worker
opens after a fresh NTSC half-line edge and recovers both Count halves.
Three RGBA16 320-wide modes share the same sync, origin and scales.
The empty vertical and horizontally closed modes use `H_START=0`.
The closed and visible modes use the ordinary vertical window.
LRS1 remains the independent stopped-VI control.

The lead LW goes to physical `0x1bc200`. The resident LW, LWC1, and SW
all use `0x1bc210` and have an independent register-only control. A
warm lead visit retains the instructions and address and uses the
same Count phase. The cold lead has a clean conflicting tag. The
successor moves over a zero- to four-slot gap by exchanging its
position with a runway NOP. The COP1 crossover uses a lead LWC1
into FPR 4 and an independent LWC1 into FPR 6.

The alternate lead at `0x1bca00` shares the same 2 KiB offset and
has the same bytes. The last deliberate uncached prime stays at
`0x1bc700`, and the resident successor stays at `0x1bc210`.
This crosses a 2 KiB address boundary without assuming a RDRAM
bank mapping. Independent first-demand visits take the closing
Count triplet immediately after the lead. The successor visits
time the full pair without those intervening reads. The linked
Count triplets, beam brackets, RI snapshots, cache tags and
backing guards are retained per visit.

The VR4300 manual distinguishes a cached store/load structural
interlock from a stall or a loaded-data dependency. The cold-minus-warm
control subtracts ordinary issue time and the ALU path controls
for the lead alone. The earlier one-shot LRS1 result predicts
3, 2, 1, 0 and 0 extra CPU clocks as the gap grows. The visible
window spans horizontal positions 108–280. It closes before the cold
demand so that late scanout traffic cannot mask the recovery cost.
Both phases must have intersecting beam openings in each quartet.
The ROM checks every lead and recovery interval in the scheduled
order, with no supplementary visits.
[VR4300 §3.2.1 and Table 3-1](https://hack64.net/docs/VR43XX.pdf#page=61) ·
[§4.6](https://hack64.net/docs/VR43XX.pdf#page=106)

```sh
# Send RUN 1593 and RAW 1593 for Default, or use 1594 in both commands for reciprocal visits.
python3 -B tools/check_horizontal_return_to_hit.py rht1.bin --check --rows
python3 -B tools/scope_mailbox.py select accu64.z64 scope.z64 1594
```

### VI primer response across framebuffer placements

`RUN 1594 00000001` runs RPB1 on an NTSC console with an Expansion Pak.
It uses the RHT1 isolated first-demand body and the same physical primer
(`0x1bc700`), primary (`0x1bc200`) and alternate (`0x1bca00`) operands.
Both cache states and Count phases run at a fresh line 192 in reciprocal
order. The three scanout modes use the same windows as RHT1.

The framebuffer origins are `0x1ced80`, `0x0ded80` and `0x3ced80`.
The first two cross 1 MiB address regions within the first 2 MiB.
The third crosses the 2 MiB boundary while matching the original origin's
low 21 bits. All three match in the low 16 bits. The comparison describes
these physical placements and leaves the internal bank selection open.

The worker preloads the beam timestamp line before the edge. This
keeps the beam store from changing the page history before the primer.
A common uncached read establishes the primer page 128 Count
before the selected precursor. That precursor uses either the warmed cached alias or
the uncached alias of `0x1bc700`. An independent two-Count shift changes
the post-edge primer gate while the cached demand keeps its original gate.
The packet captures both read brackets, the beam edge, and the actual
post-edge primer return-to-demand interval. The ROM grades each
primer response and isolated cold refill independently at each placement,
video mode and Count phase. Parameter zero retains RHT1.

```sh
# Send RUN 1594 00000001 and RAW 1594 for USB capture.
python3 -B tools/scope_mailbox.py select accu64.z64 rpb1.z64 1594 1
python3 -B tools/check_vi_primer_bank_selection.py rpb1.bin --check
```

### Clean return spacing under scanout

**#2424 CRS1** runs a reciprocal sequence at the RHT1 worker address.
It uses RHT1's adjacent-line observation, Count phase gate, and closed
and visible 320-wide RGBA16 modes. The visible window spans
horizontal positions 108–256 to end scanout traffic before the final
demand. Each phase and visit must pass with intersecting brackets
for the measured arm and its controls. SP, DP, and the other DMA
engines are idle. The final independent LW has a fixed PC and beam-relative
opening. Changing the middle gate moves B while the regular first A
gate stays fixed. An additional short-gap arm moves the first A
closer to B. The guest records the actual first and middle brackets,
the gap access, the final Count triples, VI_CURRENT, and RI endpoints.

The physical addresses are A at `0x4BC200`, B at `0x4BE200`,
the nonconflicting line at `0x4BE210`, and the same-index remote
line at `0x5BC200`. The framebuffer starts at `0x4CED80`. These
addresses preserve the original demand's page offset and D-cache
index and define the 8 KiB and 1 MiB separations. The test requires
an Expansion Pak and leaves the internal bank mapping open.

The delay uses registers and the Count reads in both arms. Two
additional forms issue one uncached LW from `0x4A8200` during
the gap. Each final demand has a resident shadow control at
`0x4BC220`. The shadow uses the same first and middle requests,
timing slots, and final LW instruction and returns the same word.
Pre- and post-window tags verify the clean victims and resident
shadow. Instruction tags across the warmed image and backing
canaries check the fixture separately. The nominal spacings
bracket 123 Count as a measurement guide.
[VR4300 D-cache indices and line size, §11.2.2–3](https://hack64.net/docs/VR43XX.pdf#page=277) ·
[VR4300 load delay, §4.3](https://hack64.net/docs/VR43XX.pdf#page=95)

```sh
# RUN 2424 and RAW 2424, or cold-select the same test.
python3 -B tools/scope_mailbox.py select accu64.z64 crs1.z64 2424
python3 -B tools/check_clean_return_spacing.py crs1.bin --check --rows
```

## Dirty replacement, resident hit and dependent spill

**#2413 DHR1** uses RHT1's copied worker. It crosses an empty vertical
field, stops scanout and aligns the page primer and demand to a rising
refresh BANK edge. The isolated and spill visits exercise both Count
halves. The train visits gate both incoming Count halves before the
seed and then exercise all six launch phases relative to the guarded
DPC_STATUS origin. Both workers keep the lead LW at `0x801a6300` and
the closing Count read at `0x801a6338`.
The demand, conflicting tag and independent hot word are physical
`0x1bc200`, `0x1be200` and `0x1bc210`. Both replacement treatments
load the demand first and then displace it with the conflicting tag.
The dirty treatment changes the conflicting word before the gate.
The last uncached primer remains at `0x1bc700`. The worker uses
registers and fixed scratch during the timed interval.

The isolated comparison moves an independent resident LW or ALU
instruction over zero through four intervening slots. The hot lead
and first-demand-only visits distinguish recovery after the refill
from the refill itself. A separate train alternates four conflicting
loads. It keeps the stores and independent successors in fixed slots.
The dirty train stores into the first tag before it is displaced.
The clean train stores to the adjacent word of the already resident
successor line, leaving both alternating victim tags clean. Default
runs the matrix in both orders. It scores each phase's absolute span
and requires the signed dirty-minus-clean contrast in every matched
pair. Pair members must share the incoming phase and launch phase,
have identical BANK snapshots and have overlapping BANK-relative
opening brackets with VI stopped.

The spill crossover uses a clean or warm lead, one or three slots,
then a resident SW of the loaded GPR or an independent GPR. The
reload treatment places a dependent-memory LW in the next slot.
The post-close SYNC stamp, backing canaries, cache tags and refresh
observations travel with the timing stamps. The decoder retains
the individual operands and shared refresh-relative openings behind
signed comparisons. DHR1 v4 adds the DPC-relative origin and incoming
Count stamps for the train visits.

The manual documents temporary buffering of a dirty victim and the
separate load-use and store-to-cache interlocks. The warm SW followed
immediately by LW predicts one extra PClock over the SW-only control.
The earlier RHT1 clean return-to-hit controls predict +3, +2, +1, 0
and 0 PClocks. The dirty-victim recovery and exposed dependency after
the refill are measured separately.
[VR4300 manual §§4.6.5–4.6.7](https://hack64.net/docs/VR43XX.pdf#page=110) ·
[§4.9](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[§11.3.2](https://hack64.net/docs/VR43XX.pdf#page=280)

```sh
# Send RUN 2413 followed by RAW 2413, or select the cold mailbox.
python3 -B tools/scope_mailbox.py select accu64.z64 scope.z64 2413
python3 -B tools/check_dirty_return_to_hit.py mailbox.bin --check > decoded.json
```

## RI register read cost versus BANK edge intervals

**#1588** runs RRE1 in NTSC Default. Use `RUN 1588` and `RAW 1588`
or cold-select the same test for a raw mailbox. The sampler runs from
warmed aligned cached code with a resident data line and both opening
halves of CP0 Count. Six fixed instruction slots contain two loads
at `0x801ea1a0` and `0x801ea1ac` and two AND consumers. The first slot
after each load holds either its dependent consumer or an independent
NOP. The load PCs and total
instruction count stay fixed. Both results and both consumers are
checked. Resident visits use two cached loads. The one- and two-port
visits substitute uncached `RI_REFRESH` or stable `RI_SELECT` reads.
The sampler checks I- and D-cache tags and compares dependencies at
overlapping ages and the same CPU-clock phase modulo three. Each pass
selects the RCP residue and each cell selects the Count half at the
same opening PC. The phase gate uses elapsed Count from the test's
origin across rollover. RRE1 version 2 retains the full requested phase
in the former target-half word.
[VR4300 manual §4.6.5 and Figure 4-17](https://hack64.net/docs/VR43XX.pdf#page=110) ·
[CP0 Count §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[RCP RI register addresses](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)

For the resident case, the manual predicts one clock per adjacent
consumer. The uncached measurements also include port service and
any pipeline delay exposed by the Count brackets. Each timed visit
records the original SRU1 zero-to-one edge aperture. The separate
register-only polling loop keeps the last two old BANK observations
and the first new one, with absolute Count brackets and raw RI words.
Adjacent pairs expose both stable states and both transition directions.
The decoder retains the intervals between adjacent opposite-direction
edges and between successive edges of each direction. The ROM checks
each read timing and each measured edge interval, including the existing
32,000-clock upper bound at H_SYNC 3093. It also checks every
available same-phase, overlapping load-use contrast. The packet records
how many nominal BANK opportunities passed without an observed change.

VI crosses a field with pixels suppressed before the test stops
scanout. The normal geometry uses H_SYNC 3093 and equal LEAP.
The second polling phase changes H_SYNC to 2047 with LEAP held fixed.
RI stays enabled and SP, DP, AI, PI and SI stay idle. A separate normal-H
comparison takes a single load or a resident sham near the next
predicted BANK opportunity. A separate RI read 192 Count after its
programmed gate checks whether the bit changed. The shot records retain
both the actual opening brackets and the reference BANK direction.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rre1.z64 1588
python3 -B tools/check_ri_read_edge.py mailbox.bin --check --rows
```

## Clean allocating word-store return phase

**#2419** runs CSW1 in NTSC Default. It warms a fixed instruction image
and compares clean-conflict and resident-hit stores at the same PCs.
The 32 consecutive 16-byte demand lines start at physical `0x1bc200`
and fit within one 2 KiB page. The clean seed uses the same indices at
`0x1be200`. Adjacent guard lines, prepared tags, and backing bytes
before and after ordered writeback are checked in the guest.

Each gap from zero to six independent NOP slots is replayed at six
CPU/RCP opening phases in reciprocal order. The guarded idle DPC read
provides the phase reference. The ROM checks the exact hit and clean-miss
interval for each opening. An isolated SW measures
its return to CPU issue. A four-store line is compared with one store
and three NOPs at the same addresses and slot count. Opening and closing
Count triplets yield exact CPU cycles between the bracket marks, which
include two fixed cycles beyond the instruction slots. A separate
post-`SYNC` mark records ordered completion. Setup settles both fetch
windows through an empty field. Each visit starts the beam counter to
bracket a line edge and stops VI before the timed window. H_START stays
zero throughout. The packet retains the beam samples, stopped control
readback and surrounding RI samples.

The VR4300 manual describes the data-cache miss and busy interlocks in
§4.6.6–7. A following data access can wait an extra CPU cycle for a
store's writeback stage, even with a warm line. Figure 5-18 specifies
that Index Load Tag reports both valid D-cache states identically.
The load-only preparation establishes clean victims independently of
that tag readback. [VR4300 User's Manual](https://hack64.net/docs/VR43XX.pdf#page=111)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 csw1.z64 2419
python3 -B tools/scope_mailbox.py extract mailbox.bin csw1.bin --rom csw1.z64
python3 -B tools/check_clean_sw_return.py csw1.bin
```

Use `RUN 2419` and `RAW 2419` for the same guest packet over USB.
The decoder's `--json` output includes each warm/miss pair, the
change in miss-minus-hit at every added gap slot, and the four-SW
interaction within the same visit and opening phase.

### Page state at the isolated SW

**#2419/1 and /2** run CSP1 in reciprocal orders. NTSC Default
also grades the full CSP1 matrix after CSW1. **#2419/3** exports
one representative visit at each of the three CPU/RCP residues.
The full scope retains both Count halves at each residue.

CSP1 keeps the CSW1 isolated SW at cached `0x801a6400`, its first
closing Count read at `0x801a6404`, and its demand line at physical
`0x1bc200`. With VI stopped, the warm worker brackets an RI BANK
rise and uses the guarded idle DPC origin to gate the opening.
A read primes the victim bank at `0x25c500` in every arm. A read
from the demand page at `0x1bc500`, or a read or word write to
`0x1bd500` in another page of that same bank, is the final primer.
A SYNC drains the primer before the register-only wait, opening,
store and first closing bracket.

| Final primer | Hit | Clean or dirty miss by phase modulo 3 | Extra over same-page miss |
| --- | ---: | --- | --- |
| Same-page read | 3 | 40, 40, 41 | 0, 0, 0 |
| Other-page read | 3 | 47, 48, 48 | +7, +8, +7 |
| Other-page write | 3 | 50, 51, 51 | +10, +11, +10 |

Times are CPU clocks. The dirty and clean arms use the same
old line at `0x25c200`. The dirty victim adds zero clocks at this
first post-SW cut. Its writeback still publishes the dirty word by
the backing check after SYNC. The ROM verifies the realized phase,
overlapping BANK brackets, resident instruction tags, victim and
target tags, prime words, adjacent guards and the committed SW.
The first cut measures return to CPU issue. The ordered timestamp
and backing checks follow it.
[VR4300 User's Manual §§4.6.6–7 and 11.3.2](https://hack64.net/docs/VR43XX.pdf#page=111)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 csp1.z64 2419 1
python3 -B tools/check_clean_sw_page_turn.py mailbox.bin --check
```
[Original-console calibration](qualification/cpu.md#csw1-clean-allocating-sw-return-phase)

## Demand I-cache refill across a closed VI line

#2414 runs the ICL1 matrix in Default on NTSC. Send `RUN 2414`
and `RAW 2414` to collect the same packet interactively. The cold
mailbox profile selects #2414 with argument zero.

The timed loop and the original near and far helper addresses come
from IDL1. Each arm warms the driver, runs both helpers, then times
one or sixteen call pairs. Each helper
returns through the CPU's jump delay slot and increments its
own register. Moving only B by `0x200` retains both I-cache lines
for the equal-instruction-count control. A remains at physical
`0x1a0400`. Near B is `0x1c4400`, and far B is `0x220400`.
These placements cross different physical address boundaries.
The test leaves their device mapping unspecified.

The beam runs in NTSC 320 RGBA16 AA0 with H_START zero, normal
RDRAM refresh, and a passing or empty V window. The test uses
successive scanlines to avoid changing the request cadence inside
the timed loop. The beam stays running between visits. Changes to
V_START settle across a full field with H_START still closed.
The two visits exchange the colliding and relocated order and
the V-window order. A longer gap between phase groups leaves
time to reinstall the helpers before the next anchor. Single-pair
cuts cover early and late openings near a measured line transition.
The edge-before cut programs 2,948 Count from the preceding line's
upper stamp to bring the pair into the closed-H service window.
Its reconstructed opening bracket can straddle the line edge.
The immediate post-edge arm polls Cause.IP2 with only the VI compare
interrupt enabled at MI. This removes RCP reads from the launch path.
The copied runner waits a fixed 26 CPU clocks after detecting the
interrupt and opens the pair 16–17 Count ticks after the upper tap.
The packet labels the post-edge aperture by its VI compare reference.
The late comparison enters the same helper line at byte 0 or 24. The sixteen-pair
comparison uses an opening before the transition and a late
opening that leaves the entire train in one line.

The packet retains absolute Count stamps, VI_CURRENT brackets,
RI snapshots, helper PCs and final I-cache tags. When a sequence
spans the target line edge, the decoder may interpolate the edge
bracket from the two adjacent line transitions in the same field.
The output labels this estimate and also retains the direct
post-loop VI_CURRENT. The signed increments subtract the late
collision-minus-relocated contrast for the same placement and
length. The entry-byte comparison uses the late byte-zero arm
as its reference. Passing-minus-empty comparisons carry the
intersection of the four actual opening apertures.

The early timing grade uses the measured opening uncertainty.
A single empty-V pair can finish before the periodic grant
affects it. The sixteen-pair crossing grade requires added
service with V empty and a positive passing-minus-empty
contrast. The settled and relocated controls keep their
tighter Count bounds.

The separate [#1456 single-branch control](#branch-demand-with-matched-refresh-and-vi-windows)
crosses the same H_START and vertical-window conditions with
bounded refresh pauses. Its pause results apply to that branch
fixture. ICL1 leaves normal refresh enabled throughout.

The VR4300 fetches a whole sequential line before retrying a
missed instruction fetch. The processor specifies 14–15 CPU clocks
per miss plus external memory service time. The one-pair contrast
bounds the added response time of two serialized demand fetches.
The sixteen-pair contrast retains the cost of sustaining the stream
through a line transition. See [VR4300
User's Manual §11.3.3, Instruction Cache Line Replacement](https://hack64.net/docs/VR43XX.pdf#page=282).

Arguments 1 and 2 select a far-only single-pair sweep. Both use
the byte-zero helpers and the original timed runner. Argument
zero keeps its own setup and schedule. Fourteen
openings advance in six-Count steps from 2900 to 2978 Count
after the preceding line's high stamp. The final reference is
768 Count into the target line. Argument 2 starts with the other
reciprocal order. The ROM checks the beam, refresh, helper
returns, cache tags, and the warm and late timing controls.
The edge contrast is observational. Each quartet reports the
four absolute spans, both collision penalties, their signed
difference and the common actual opening bracket when present.

Arguments 3 and 4 select the guarded near-placement train, in forward
and reverse order. The quiet DPC response reference fixes the CPU/RCP
phase before the scanout plane is seeded. Each arm uses the same target
line in its own field, with the same byte-zero helper and measured
instruction addresses as Default. Seven programmed ages from 2512 to
2560 Count after the preceding line bracket the 16-pair crossing.
Seven- and eight-pair cuts use the 2536-Count opening. The late
16-pair reference stays within one line. All ten cuts run at all six
opening phases relative to the DPC reference.

The packet records both Count half-phases, the actual VI edge brackets,
and the RI reads before warming and after the ending edge. The ROM checks
the phase and helper state, the expected line for the long and warm
controls, and the exact warm spans. The settled seven-pair prefix and
late sixteen-pair control each have an exact CPU-clock prediction
selected by the DPC-relative opening phase.
The decoder reports the four raw spans in Count and CPU clocks and
their signed contrasts. It labels interpolation when the timed body
prevents a direct target-edge observation. The sign at the crossing
remains observational while the exact VI and refresh phases are unresolved.

Arguments 5 and 6 run the far single-pair isolation sweep in reciprocal
orders. It uses the old colliding arm's target lines at 2906, 2912, 2918,
2924, 2930, 2936 and late. Each arm gets its own field. The runner
keeps the same opening, pair and closing PCs, the byte-zero helpers and
the original closed-H, empty or passing V windows. Refresh stays enabled.

At the relocated far B address, the two helpers have distinct I-cache
indices. The runner warms both, then invalidates neither, A, B or both
before acquiring the VI anchor. The original far B address shares
A's index. Priming A there leaves one miss at B. Priming B causes A
to evict B during its refill, so the pair misses twice. Two additional
warm-A/cold-B controls, one at each B address, open 22 Count later to
approximate B's arrival after a cold A. This delay changes the
pre-opening Count gate.

The warmed runner loads a word through KSEG1 from each helper's own
RDRAM page before opening. These reads leave the prepared I-cache tags
intact. The initial tags and timing stamps stay in registers until
after the closing Count and beam observations. The trace packet
stays at its original address.

The ROM checks the initial and final tags, both returns, the beam
and device setup, and the Count half-stamps. It scores the resident
pair and settled one- and two-miss paths to the cycle. The phase
reference is a guarded DPC response sampled before seeding the
scanout plane. For a two-miss pair, the extra clocks at A advance
the CPU/RCP phase used to predict B. At the edge the scorer projects
the earliest VI transition from the neighboring brackets at
±500 ppm and allows a further 16 Count of VI lead. It checks the
quiet prediction exactly when the predicted finish leaves that
margin. Where a VI request could overlap the pair, the same
prediction is a minimum and the excess stays observational.

The packet keeps the actual
opening and closing brackets and both RI snapshots. BANK is sampled
outside the timed pair. The decoder only compares contrasts over
overlapping opening brackets and records whether their phase and
before-BANK witnesses agree. The delayed comparison uses an estimated
B aperture derived from the isolated A stall. It cannot observe the
individual bus requests.

Argument 7 measures both call slots in the final pair of matched
seven-, eight-, and nine-pair prefixes at the same scanline. A
late sixteen-pair train supplies a settled control. The tap visits
replace the JALR delay-slot NOPs with register-only Count reads.
An untapped visit keeps both NOPs, and neither visit publishes
samples until after the closing observations. The pre- and
post-window stamps resolve the opening and closing Count halves.
The ROM projects the A checkpoint onto the opening Count half for the
settled controls and the eight-pair cut. It also checks the tail from B
to the close. The variable interval containing the eighth B refill
retains its observed aperture.

Argument 8 repeats the far isolation with a VI line-compare anchor.
VI is the sole enabled MI source, and the warmed runner brackets
the last low and first high CP0 Cause reads before opening. The
packet keeps the raw bracket, the direct post-loop beam sample
and the existing RI endpoint snapshots. The separate anchor helps
compare B-only arrivals that otherwise fall within the same broad
VI_CURRENT bracket.

Arguments 9–11 use line 124 and keep the far B helper and the timed
instructions at the same PCs. Argument 9 compares a read-only RI
control, a write that leaves automatic refresh enabled, and a short
pause. The sampler reads RI back before the timed pair and immediately
after the closing beam sample. It keeps the opening RI words in
registers and restores refresh before writing the trace or returning to
any field-length wait. The VI compare stays armed in all three arms.

Argument 10 also varies the last uncached read before the pair. It
leaves the page alone, reads B at physical `0x220600`, or reads
`0x220e00` in the neighboring 2 KiB page. The primer leaves the
B I-cache tag invalid. After the primer the warmed runner uses only
registers until B's demand. Both explicit primers have exact
CPU/RCP-phase timing checks.

Argument 11 keeps refresh paused and prepares B's page or the
neighboring page first. A second uncached read can go to the other
1 MiB region at `0x320600` or to the other 2 MiB device interval
at `0x020600`. The arm without the second read retains the
same first primer. The sampled RI words and opening aperture
allow comparison of different last accesses at a common VI phase.

Argument 12 compares the same neighboring page after a read or a
same-value write and dependent reread. The write targets a guarded
scratch word at `0x220e00`. A separate visitor keeps the inherited
row. The warmed sampler reads RI BANK_STATUS before entering the
register-only launch path. On the qualification console bit
`0x400` witnesses dirty state in B's bank. The ROM scores the
explicit clean and dirty preparations by phase, including the
three-clock cost of changing away from the dirty row. This companion
profile exercises dirty replacement on an instruction refill. The
ordinary VI isolation controls the page identity and needs no
dirty-row treatment. The inherited arm retains the dirty bit and
refill timing as observations because predicting the cost also
requires the open row's identity.

Arguments 13 and 14 deliberately replay the earlier trace-writing
path as controls for the source of the dirty row.
They put the trace packet at physical `0x260000` in B's bank or
`0x1b0000` in A's bank, preserving the packet's cache indices.
They sample BANK_STATUS at test entry, runner entry, after warming
and before launch. The post-warm read precedes the two stores of the
initial I-cache tags. The next bank observation comes after those
stores and the register-only VI and Count gates. The packet retains
the raw bank words alongside the original refill aperture and return.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 icl1.z64 2414 0
python3 -B tools/check_icache_closed_line.py 2414.bin > decoded.json
python3 -B tools/scope_mailbox.py select accu64.z64 icl1-far.z64 2414 1
python3 -B tools/scope_mailbox.py select accu64.z64 icl1-far-reverse.z64 2414 2
python3 -B tools/scope_mailbox.py select accu64.z64 icl1-near.z64 2414 3
python3 -B tools/scope_mailbox.py select accu64.z64 icl1-near-reverse.z64 2414 4
python3 -B tools/scope_mailbox.py select accu64.z64 icl1-far-isolate.z64 2414 5
python3 -B tools/scope_mailbox.py select accu64.z64 icl1-far-isolate-reverse.z64 2414 6
```

[Qualification](qualification/cpu.md#demand-i-cache-refill-across-a-closed-vi-line)

### Far refill relative to VI Cause.IP2

Arguments 15 and 16 (hexadecimal `f` and `10`) sweep the cold-B opening across VI compare line 210
in both orders with H closed and normal refresh. Each programmed CPU
clock from −96 through +160 has an independent warm-A/cold-B visit.
The launch is delayed across the sweep and the original pair body
still runs at `0x801a8100` with A at `0x801a0400` and cold B at
`0x80220400`. No observer runs inside the measured pair. The hot
control uses the displaced B at `0x80220600` so both tags can be
resident. It visits every eighth opening. Each arm also runs at
±256 clocks from the projected line.

Raw Cause.IP2 and CURRENT run on separate, interleaved fields with
identical Count gating and the BSC1 beam poll. They use the same read
PC and sweep each programmed clock from −36 through +36. The packet
retains the preceding and following VI brackets, the guarded DPC
Count origin, the actual Count halves at opening and closing, RI BANK
before and after, and both tag samples. The two RI reads fall outside
the measured interval. BANK reports endpoint state.

The ROM grades the hot span, the phase-specific quiet refill flanks,
and sustained stalls whose fitted openings lie wholly 0–34 CPU clocks
after Cause in empty V or 0–52 in configured V. The decoder reports the
last short, first stalled, last stalled and first return to the quiet
span with their fitted uncertainty relative to the Cause read cutoff.
Each reported opening is the pair's Count stamp. The bus request occurs
later within the measured body. [VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164),
[§6.3.6](https://hack64.net/docs/VR43XX.pdf#page=171),
[§11.3.3](https://hack64.net/docs/VR43XX.pdf#page=282)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 ivc1.z64 2414 f
python3 -B tools/scope_mailbox.py select accu64.z64 ivc1-reverse.z64 2414 10
python3 -B tools/check_icache_vi_compare.py mailbox.bin --check --rows > decoded.json
```

[Compare-edge qualification](qualification/cpu.md#icl1-far-refill-relative-to-vi-causeip2)

### Data demand relative to VI Cause.IP2

Arguments 17 and 18 (hexadecimal `11` and `12`) run DVC1 in both orders
with the same line-210 compare, closed horizontal window, and normal
refresh as IVC1. The vertical window is empty or configured. Each visit
contains one cached hit, clean cached miss, uncached word, Cause read,
or CURRENT read. The data arms all use the same LW instruction and
dependent consumer. The cached and uncached aliases refer to physical
`0x1b2a00`. An uncached read of `0x1b2b00` primes the same 2 KiB page
288 Count ticks before the opening, after the early RI witness.

The runner warms its trace and stack before the anchor. It establishes
a clean line and invalidates it for the miss and uncached arms. It reads
the indexed tag before the demand and after the timing closes. The ROM
verifies the returned word, the prime word, allocation after a cached
miss, and the unchanged invalid entry after an uncached read. The four-word
line and critical-doubleword-first restart follow the VR4300 cache manual.
[VR4300 User's Manual §§11.2.2 and 11.3.2](https://hack64.net/docs/VR43XX.pdf#page=277)

The two memory arms visit every CPU-clock opening near onset and release,
with eight-clock steps elsewhere. At −256 and +768 clocks, both the prime
and the load fall on the same side of the compare. At +256 clocks,
the prime precedes the compare and the load follows it. Independent
Cause.IP2 reads bracket the interrupt through the same Count-half gate.
The copied image retains the prime interval, RI endpoints, beam brackets,
the guarded DPC origin, and raw Count stamps. The ROM grades hot hits,
phase-specific open-page flanks, and fully bracketed sustained holds.
At the +256-clock flank, it checks that any extra latency fits within
the settled closed-page cost. The decoder fits the initial delay,
release from the extended hold, and first open-page quiet sample
relative to raw Cause. RI BANK records endpoint state.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dvc1.z64 2414 11
python3 -B tools/scope_mailbox.py select accu64.z64 dvc1-reverse.z64 2414 12
python3 -B tools/check_icache_vi_compare.py mailbox.bin --check --rows > decoded.json
```

### Sequential I-cache refill after first VI enable

**#2414 parameters 0x13 and 0x14** measure the first activation after a
long stopped hold, in reciprocal orders. The quiet NTSC setup uses
V_TOTAL 525, H_TOTAL 3093, LEAP `0x0c150c15`, scales `0x200/0x400`,
RGBA16 width 320, H_START zero, and V_START ahead of the stopped beam.
The fixed final SW writes VI_CONTROL `0x311e` or zero. The preset arm
holds H_TOTAL at 3093. The fresh arm starts the stopped hold at 2047
and writes 3093 at the same nearby H_TOTAL instruction slot.

The copied worker warms its instruction lines, prepares and checks the
target tag, brackets a rising RI BANK edge, and reads a word in the
target's 2 KiB RDRAM page. A register-only gate uses the quiet DPC
origin at two CPU Count halves. Every visit uses the same CONTROL SW
and the same sequential target at `0x801a8600`. The worker selects
warmed padding for target approach ages 12–160 CPU clocks after the
SW slot and a late +204 control. Extra cuts surround the onset and
release and include +66. Both cache residency states run at each cut.

The two upstream Count stamps recover the scheduled last slot on the
resident line. The actual stamp in that slot can wait for the following
line's lookahead fetch. The packet retains it and the post-fetch
triplet, so the delay is included in the service interval. The
result is relative to the CPU's CONTROL offer. The peripheral
acceptance and RAM request are internal events.
[VR4300 instruction line replacement §11.3.3](https://hack64.net/docs/VR43XX.pdf#page=282)

Separate hit-only witnesses bracket the first CURRENT advances and
retain RI BANK through them. VI and RI reads in these visits leave
the independent refill sweep free of polling after the CONTROL write.
The ROM scores the cache-hit path, the stopped-refill bands, and
the early and late active flanks. In the settled H_TOTAL arm at the
later RI age, it checks the common completion plateau at +36 and
+68 CPU clocks. The remaining intermediate contention is observational.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 vfe1.z64 2414 13
python3 -B tools/check_icache_vi_enable.py --check mailbox.bin
```

[Console qualification](qualification/cpu.md#vfe1-first-vi-enable-and-sequential-i-cache-service)

### Far B return across the VI edge

Arguments 21 and 22 (hexadecimal `15` and `16`) sweep the ICL1
far B call across line 124 with refresh paused and enabled,
respectively. Each configuration sweeps 26 Count gates and six
one-clock launch delays in reciprocal order. A is resident and the
relocated B helper starts cold. Both helpers' DRAM pages are primed
after the pause or sham setup. The pause has a bounded duration
and is restored before the field-length polls.

Two adjacent Count reads at B's return recover its Count half
independently of CLOSE. The ROM scores exactly three CPU clocks
from return to close. It also checks the same-page refill cost
exactly on quiet flanks selected from the following IRQ bracket,
with margin for line-rate error and the observed edge stalls.
On the late flank, the projected IRQ upper bound must precede
OPEN by more than the settling margin for the selected workload.
With refresh paused the margin is 32 CPU clocks for empty V and
64 for passing V. With refresh enabled it is 96 and 128 clocks,
respectively. The passing window can hold the refill longer, and
automatic refresh lengthens the hold in both window modes.
Visits near the edge always check the same-page cost as a minimum.

Seven consecutive pre-OPEN Cause reads can directly capture the
target VI interrupt transition. With refresh paused and V empty,
the qualified B call follows the short HSYNC interlock and the
quiet prediction applies exactly. For the other configurations,
this aperture lies inside the sustained hold. The ROM scores
a two-value set for IRQ-to-return in CPU clocks.

| Vertical window | Automatic refresh | RCP clocks in the model | CPU clocks at IRQ residue 0 | CPU clocks at IRQ residue 1 |
| --- | --- | ---: | ---: | ---: |
| Empty | Enabled | 82 or 83 | 123 or 124 | 123 or 125 |
| Passing | Paused | 61 or 62 | 91 or 93 | 92 or 93 |
| Passing | Enabled | 111 or 112 | 166 or 168 | 167 or 168 |

The IRQ residue is the guarded opening phase plus the first
high Cause slot relative to OPEN, modulo three. The grade uses
the actual transition on each visit. If the Cause reads miss the
transition or the measured IRQ falls on an unqualified residue,
the tail and applicable quiet checks still run. The packet also
retains two later IRQ brackets for analysis of those visits.

#### Why a held refill has two deadlines

The VI clock runs independently of the CPU and RCP. The first high
Cause sample dates the interrupt as seen by the CPU. It leaves the
position of the VI edge within an RCP clock unresolved. Consider two
VI-related events a fixed, fractional number of RCP clocks apart.
As their phase shifts, the second can cross an RCP clock boundary
while the first stays in the same slot. Sampling both on that clock
then gives two adjacent integer separations.

This model fits the VI interrupt and the end of the RAM hold seen
by B. The split is already visible at B's first instruction and also
occurs with `CACHE Fill I`. The return-to-CLOSE interval stays at
three CPU clocks.

Two RCP clocks span three CPU clocks. For IRQ residue `r` and an
IRQ-to-return separation of `N` RCP clocks, the observed CPU interval
is `floor((3N + r) / 2)`. In empty V, 82 and 83 give 123 and 124
CPU clocks at residue 0, but 123 and 125 at residue 1. At residue 1
a return at 124 **fails**. In passing V, enabling refresh shifts both
deadlines by 50 RCP clocks, or 75 CPU clocks, preserving the split.

The [matched console probes](qualification/cpu.md#icl1-evidence-for-adjacent-rcp-slots)
support a phase-dependent delay in RAM service. The exact internal
grant edge remains unobserved. Later scanlines cannot reliably select
one slot across the supported CPU/VI clock variation, so the check
keeps both discrete deadlines for that visit's residue.

### First B instruction and explicit I-cache fill

Arguments 23 and 24 (hexadecimal `17` and `18`) run the same
same-page arrival experiment with automatic refresh paused and
enabled, respectively. The cold and resident B helpers read Count at
their first two instructions and retain both samples in registers
through CLOSE. Matched paths execute `CACHE Fill I` on the same
physical line with its tag invalid or resident. The no-fill control
keeps the same register-only work in the caller. The six launch
pads recover both Count halves at all three CPU/RCP residues.

On a quiet visit B's first instruction issues at 52 or 53 CPU clocks
from OPEN, selected by the opening phase. The explicit fill reaches
its post-operation stamp at 53 or 54 clocks. The resident demand
and no-fill controls each take nine clocks. The ROM separately
checks B's seven-clock entry-to-return interval and the three
clocks from return to CLOSE.

Within the directly witnessed hold, B entry occurs two clocks
earlier than the original return in the table above. The Fill I
stamp occurs one clock earlier. Apply those offsets to both
members of the applicable IRQ-residue set. Empty V with refresh
paused still uses the quiet prediction. ICL1 version 27 retains
the selected path and the optional B-entry Count pair.
[VR4300 manual, instruction refills and cache operations](https://hack64.net/docs/VR43XX.pdf#page=282)

### Far refill at the hold exit

Argument 25 (hexadecimal `19`) keeps automatic refresh enabled and
adds a register-only lead before B. The resident A loop adds 60, 63
or 66 CPU clocks in empty V and 102, 105 or 108 in passing V. Each
lead is a multiple of three, so it moves the offer relative to VI
while preserving its CPU/RCP residue. The resident demand and
no-fill controls check the lead at the same instruction slots.

For a directly observed IRQ, project the exact quiet time of the
measured B-entry or Fill I endpoint relative to that IRQ. For each
of the two held deadlines for the same endpoint, predict the
larger of the quiet time and the deadline. When the quiet time
reaches the later deadline, both predictions give one exact cycle.
The ROM checks that cycle, or the two discrete outcomes when they
differ. The ICL1 version 30 packet records the path and lead.

### Closed-H VI and the last open RAM row

**#2414 argument 26** (hexadecimal `1a`, VRW1) asks whether VI still
changes RAM service with the horizontal window closed. The cold B
investigation above found a repeating latency pattern on later lines.
This companion scope isolates those lines with uncached word reads.
It keeps automatic refresh enabled. It runs on NTSC in about five seconds.

The primer opens the row at physical `0x1a0400` (A). With empty V,
that row stays fast. With passing V, the fast row follows the VI
source, even at H_START zero. Let `W` be twice VI_WIDTH in bytes for
RGBA16, `n = (VI_CURRENT − 124) / 2`, and

    Y = VI_ORIGIN + (42 + n) × W

The predicted open 2 KiB row contains **Y + 24**. A source at offset
2016 stays in that row. At 2024 the following row becomes fast.
The transition is consistent with the last eight-byte beat of a
32-byte span. Timing identifies a row and an effective footprint.
It leaves the individual VI requests and their order unresolved.

Each layout runs with both vertical windows in reciprocal order.
The two neighbors at Y ± 2048 share Y's low address bits. Each
is compared with Y and A, both during the hold and 192 CPU clocks
later. The nine layouts cover widths 320, 316, 308 and 256, including
translations of 128 and 2048 bytes and sources 32, 24 or 8 bytes short
of a row boundary. Each of the 5,760 observations checks the beam,
the loaded word, a direct low-to-high IP2 transition and the timing.

#### Read deadlines

The late check measures CPU clocks from LW issue through its dependent
OR to the first closing Count. The guarded DPC reference determines
the phase at LW issue. A row hit saves five RCP clocks.

| CPU phase modulo three | Hit | Turn |
| --- | ---: | ---: |
| 0 | 35 | 42 |
| 1 | 35 | 43 |
| 2 | 34 | 42 |

For an early read, let N be the earlier of two adjacent RCP slots
from IP2 to one clock past that closing Count. Empty V starts at 80.
For passing V start at 99 and apply the following measured adjustments
with `z = Y mod 2048`.

| Condition | RCP clocks added |
| --- | ---: |
| Previous line ended in the preceding row, z + 24 < W | 5 |
| z + 2W + 24 reaches or exceeds 2048 | 10 |
| A 32-byte span starting at Y straddles a row | 12 |
| A span starting at Y + W or Y + 2W straddles a row | 7 per span |

In either window subtract five for a probe hitting the predicted open
row. The grade accepts only `floor((3s + r) / 2) − 1` CPU clocks from
the first high IP2 sample to the closing Count, for `s = N` or `N + 1`
and measured IRQ residue `r`. At N = 80, r = 1 the two values are
119 and 121. A result of 120 fails. The same [independent VI clock
phase](#why-a-held-refill-has-two-deadlines) that affects B leaves
both slots possible. This model covers the tested scan geometry,
filter settings and refresh regime.

#### Measurement path

The copied worker saves registers, warms itself and primes A three
lines before the target. It polls Cause for the preceding line,
rearms VI and waits on Count with no further RAM access until LW.
The next 21 consecutive Cause samples bracket the target directly.
A 2962-Count gate and seven NOPs position that window. At ±500 ppm
the relative displacement over one 5958-clock line is under three
CPU clocks. The [console controls](qualification/cpu.md#vrw1-closed-h-vi-row-probes)
move the samples four clocks each way. The elapsed time since boot
and the ratio measured on an earlier field do not enter the prediction.

Count reads three clocks apart recover the opening half. Consecutive
reads recover the closing half. LW issues 29 or 221 clocks from
the first Cause read. All stores follow the closing pair.
See the [VR4300 manual](https://hack64.net/docs/VR43XX.pdf)
§§4.6.5, 6.3.3, 6.3.6 and 11.3.3 for load interlocks, Count, Cause
and instruction fills. RAM service times above are empirical.

`RAW 2414` retains the device snapshots, address, four Count stamps,
word, IP2 mask and final beam for each visit. Decode a raw packet,
terminal transcript or cold mailbox with

```sh
python3 -B tools/check_icache_vi_rows.py --check vrw1.bin
```

#### Adjacent release slots and local line phase

`RUN 2414 0000001b` selects the focused VRW1 version 2 scope. Width stays
at 320 and the origin uses the unshifted surface. Three consecutive lines
keep the predicted VI page fixed. The two probe addresses stay at A and a
word in that VI page as the fixture changes the vertical window. Each
address has the original late read and an early read at the release.
The fixture runs the schedules in reciprocal order.

The copied worker records the preceding line with a six-clock Cause
poll. It retains that witness in registers through the measured read.
The target and following line each have 21 consecutive Cause samples.
The alternate target window opens four CPU clocks later and consumes
four clocks of padding after the samples, preserving the LW schedule.
There is no added bus access inside the measured window. The worker
rearms the following line after the dependent close.

The packet keeps both surrounding witnesses, the DPC origin, the
target Cause mask, the realized Count halves and the beam values after
the read and the following witness. The ROM checks the edge brackets,
the beam, the returned word and the original early and late deadlines.
The adjacent release slot stays available in both vertical windows.
The measured line phase and selection of a slot are diagnostics.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 vrw-phase.z64 2414 1b
python3 -B tools/check_icache_vi_rows.py --check vrw-phase.bin
```

#### Fractional release within one field

`RUN 2414 0000001c` selects VRW1 version 3. It uses the unshifted
320-wide surface, closed H, standard H_SYNC 3093 and normal refresh.
Each arm probes the same word at physical `0x1a0400` on 30 lines over a
span of 182 lines. Seven groups within that train place witnesses 5, 9
and 13 lines before a target. Empty and passing V each include early and
late arms in both visit orders. The probe hits the primed row in empty V
and turns to it from the VI row in passing V.

The copied argument-26 worker retains the DPC Count origin and samples
Cause through the same dependent read. The schedule, trace and packet
traffic stay outside that worker's measured interval. Each visit checks
the loaded word, a direct IP2 transition, the beam and the qualified
early or late deadline. The Count gap between scheduled lines also
checks that the arm stayed within one field.

On the host, unwrap Count and recover the first-high Cause timestamp
`C` in CPU clocks at DPC-relative residue `p`. The differences of
`(2*C + p)/3` give sampled ticks on the RCP grid. For a period `L` and
first phase `x[0]`, each observed line constrains
`x[i] = tick[i] - tick[0] - (n[i] - n[0])*L + x[0]` to `[0,1]`.
Intersect these constraints across the arm before looking at any read
deadline. Earlier release is consistent with `x[i]` above
`11 - 8*L/3094` in empty V or `3*L/3094 - 3` in passing V. The
analyzer also compares fixed 0.729 and 0.740 boundaries for empty V.
The fit assumes a constant period within the arm. Ambiguous intervals,
infeasible fits and contradictions are reported as diagnostics. Both
original early slots remain in the ROM verdict.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 vrw-train.z64 2414 1c
python3 -B tools/check_icache_vi_rows.py --check vrw-train.bin
python3 -B tools/analyze_icache_vi_release.py vrw-train.bin
```

#### Independent IRQ and read intervals within a field

`RUN 2414 00000020` selects VRW1 version 4. The fixture keeps H closed,
V empty, H_SYNC at 3093 and automatic refresh enabled. Each field
starts with n = 4, 13 or 19. It samples n, n + 81 and n + 162, plus
the lines three and seven later at each position. The preceding compares
and all nine targets stay clear of LEAP.

Three arms use this schedule with an early fixed-A LW, a register-only
control, or the original late LW. The arms run in both orders. The
register worker uses the same warmup, A primer, compare, Count gate and
Cause train. An OR occupies the early LW's instruction slot. The closing
Count pair follows the same dependent instruction in both workers.

Every row retains the four original Count words, the 21 complete Cause
words, the returned word and the final VI_CURRENT. The ROM checks the
direct IP2 transitions, same-field spacing, beam and worker deadlines.
The fixed-A early read retains its two qualified release slots. The
register-only close takes 31 CPU clocks from the first Cause sample.
The late read still checks the exact row-hit cost using the DPC origin.

The host analyzes first-high IP2 ticks in each of the three paths and
the dependent release ticks in the early path. It reports differences
between equal spans and cases where the shorter successor gap precedes
the later release. The seven-line successors also constrain the
constant-period fit. These observations do not affect the ROM verdict.

At zero witness slack, each pair of first-high IRQ timestamps with
separations Δt ticks and Δn lines requires
`(Δt − 1) / Δn < period < (Δt + 1) / Δn`. The analyzer intersects
these bounds as exact fractions. A boundary-only fit is reported
separately and counts as infeasible for a fixed edge quantizer.
Positive slack retains conservative closed phase bounds.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 vrw-intervals.z64 2414 20
python3 -B tools/check_icache_vi_rows.py --check vrw-intervals.bin
python3 -B tools/analyze_icache_vi_release.py vrw-intervals.bin
```

#### Consecutive four-line intervals

`RUN 2414 00000021` selects VRW1 version 5. It uses the same workers and
starts as version 4. Each field measures 43 consecutive targets four
lines apart, with two fields per start in each reciprocal visit.
All targets and preceding compares stay clear of LEAP. Each row keeps
the same Count, Cause and VI_CURRENT witnesses. The host reports each
four-line gap, the effective period across the field's 168-line span,
and the strict fit result. The ROM keeps the established per-sample
checks and does not score the distribution of gaps or the fit.

## I-cache victim identity and last RDRAM read

**#2420** runs IVP1 in NTSC Default. Each visit measures one cached
jump to physical `0x1a0400` at byte offset 0, 8 or 24. A single
instruction line contains the three entry points and their return
witnesses. The runner's warmed indices are disjoint from all target
and victim instructions. Index Invalidate I followed by an optional
explicit Fill I prepares an invalid index or the same index tagged for
the resident target, `0x1c4400` in its 1 MiB region, or `0x220400`
in a different region. Index Load Tag verifies both ends of the demand.

After preparation, all arms follow the same instructions to a late
opening on a fresh closed-H NTSC line with the normal vertical window.
The last deliberate RDRAM access before the jump is an uncached LW
at page offset `0x500`. The word is identical at both addresses,
`0x1a0500` in the target's 2 KiB page and `0x1a0d00` one page away.
The load's Count stamps include a dependent use. A separate Count
triplet opens the jump, and another closes on the first instruction
after its return. The six programmed prime phases run in both orders.
The packet retains the actual demand phase, edge bracket, and raw
beam and RI endpoint observations. The address choices make no
assumption about physical bank mapping.

The VR4300 manual specifies a complete sequential I-cache refill
from word zero for any entry in the line. An entry-dependent result
under a matched prime is therefore evidence about the measured
system or instruction path beyond the specified transfer order.
[VR4300 User's Manual, §4.6.3, §11.3.3 and §12.2.1](https://hack64.net/docs/VR43XX.pdf#page=282)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 ivp1.z64 2420
python3 -B tools/scope_mailbox.py extract mailbox.bin ivp1.bin --rom ivp1.z64
python3 -B tools/check_icache_victim_prime.py --json ivp1.bin
```

`RUN 2420` and `RAW 2420` expose the same packet. The decoder reports
signed contrasts for intersecting beam brackets at the same actual
opening phase, alongside the absolute times for every arm.
[Original-console calibration](qualification/cpu.md#ivp1-i-cache-victim-and-last-rdram-page)

### DPC-anchored IVP1 refill phase sweep

RUN #2420 parameter `1` selects IVG1. It keeps the IVP1 byte-zero
entry, final uncached prime addresses, late closed-H line window and
offer and return PCs. Each prime runs a resident target and an invalid
index at all six programmed prime phases. A warmed jump after the
prime's dependent return selects zero, one or two NOPs before the
original opening triplet. No further external read intervenes before
the target. Both traversal orders sample the same matrix.

Separate opening and closing sweeps measure one idle DPC_STATUS LW.
Both sweeps must identify the same 28-clock residue as phase zero.
The IVG1 raw packet preserves the DPC stamps, prime and demand stamps,
cache tags, target PC and actual RCP-relative openings. Parameter zero
retains the original IVP1 grade and packet.
[ERA1 witness](qualification/rdp-commands.md#era1-idle-end-and-ram-returns)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 ivg1.z64 2420 1
python3 -B tools/check_icache_guarded_phase.py mailbox.bin
```

### I-cache demand followed by a sequential line crossing

**#2452** (DSC1) keeps the [IVP1](#i-cache-victim-identity-and-last-rdram-read)
prime and late closed-H aperture. Five instructions execute at each entry in
the line at physical `0x1a0400`. Entry 0 fits within that line. Entries 24
and 28 reach `0x1a0420` by straight-line execution before the return. The
jump, Count stamps, and return sampler run from prefilled scratch code.

The first index holds the target, an invalid tag with a separate index
prefilled at `0x1c4440`, or a conflicting tag at `0x1c4400`. The follower
holds either the target or the conflicting next line at `0x1c4420`. A
dependent uncached LW from `0x1a0500` or `0x1a0d00` primes the target's 2 KiB
page or the adjacent page. NTSC VI stays programmed for 320 pixels with
H_START zero. Reciprocal passes cover an empty and a passing vertical window.

Both Count triples and the prime aperture, line-edge bracket, VI_CURRENT,
RI samples, endpoint tags, and the executed marker are retained. The
four-way contrast uses the warm-warm path as the baseline and compares
the two isolated misses with the two-miss total. The decoder requires a
shared actual Count phase and intersecting openings relative to the line
edge for all four arms. Each arm records the whole path from the same
caller stamp, with no probe between instructions on the two target lines.
The resulting marginal costs include the phase at which each follower
becomes eligible. They do not timestamp individual SysAD grants.

The VR4300 manual specifies a 32-byte sequential fill from word 0 and a
restart after the complete refill. Its miss table leaves external memory
service time open. Expect nine cycles for the complete resident interval
and a second line fill only on the late cold-follower paths.
[VR4300 User's Manual §§4.6.3, 11.3.3 and Table 11-2](https://hack64.net/docs/VR43XX.pdf#page=282)

Both profiles gate the actual demand opening after the uncached prime.
Default covers the three CPU/RCP residues in each reciprocal order
with complementary Count halves. `RUN 2452 00000001` covers all six
phases in each order. The gate leaves cache state and the last memory
request intact. Each arm scores the exact enclosing time. The
four-way contrast also scores how the first fill changes the
follower's request phase and opens the follower's page.
Use `RAW 2452` or the cold mailbox:

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 dsc1.z64 2452 1
python3 -B tools/scope_mailbox.py extract mailbox.bin dsc1.bin --rom dsc1.z64
python3 -B tools/check_icache_sequential_crossing.py --json dsc1.bin
```

[Original-console qualification](qualification/cpu.md#dsc1-demand-and-sequential-i-cache-refill)

#### Count at the I-cache refill execution boundary

Parameter 4 of #2452 runs IBW1. A fixed, hot predecessor falls through
to either a resident follower or one displaced at its I-cache index.
Each visit places a single MFC0 Count at predecessor +16, +20, +24 or
+28, or follower +0 or +4. Each probe replaces one NOP. There is also
an all-NOP control. The enclosing Count triplets use the same caller
and return PCs as the phase-gated DSC1 path. The interior stamp stays
in a register until after both triplets.

The alternate path jumps directly to +0/+4, +8/+12 or +16/+20 of a
resident or displaced line. Every entry uses the same number of
instructions, including a first-instruction Count probe or NOP, and
returns from inside the line. Its next line is resident. The load-use
control warms a D-cache line before the beam edge, loads it at
predecessor +24, and chooses an independent or dependent consumer at
+28. Both versions run with or without the follower +4 probe.

VR4300 §§4.6.3 and 11.3.3 describe a miss detected in RF and a
sequential refill from the first word, with the pipeline resuming
after the line is filled. The Count sample shows when delay becomes
visible to that instruction. Its half-rate resolution leaves one CPU
clock of uncertainty in a cold-minus-hot split. Matching the
all-NOP enclosing time controls for changes caused by instrumentation.
[VR4300 User’s Manual](https://hack64.net/docs/VR43XX.pdf#page=282)

Warm and cold visits share the actual CPU phase and overlapping
openings relative to their VI line edges. The fixture verifies both
RI configurations and retains the BANK bits for diagnosis. The
closed-H NTSC VI and the same-page and adjacent-page primes are
shared with DSC1. A successful DPC reference gives the RCP phase
label. When that reference is unavailable, a free-running Count
origin still matches CPU phases within the run, and the grade uses
the calibrated per-page fill bands across phases.

The full scope covers all six phases, both vertical windows, and
forward and reverse orders. The companion **#2675** runs all
instruction variants and both primes at one phase in the active
vertical window in Default. Both paths score the enclosing intervals
and probe split in the ROM. The raw capture is available through USB
and the optical trace viewer.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 ibw1.z64 2452 4
python3 -B tools/scope_mailbox.py extract mailbox.bin ibw1.bin --rom ibw1.z64
python3 -B tools/check_icache_refill_boundary.py ibw1.bin
```

[Original-console qualification](qualification/cpu.md#ibw1-count-at-the-i-cache-refill-boundary)

#### RSP signal visibility across a sequential I-cache refill

**#2687** (ISW1) combines the hot IBW1 predecessor and its selectable
follower with the PSO1 RSP status observer. The CPU always runs the
same entry, fallthrough and return. One slot contains SET_SIG0, an
inert SP_STATUS write, or a register-only instruction. A preset
control starts with SIG0 set and issues the same SET_SIG0 command.
I-cache tags verify the prepared predecessor and follower. A marker
from the follower verifies the executed path.

VI crosses a field with an empty vertical window before stopping.
After warming the worker, its phase gate and the one cached load
operand, the worker brackets a rising RI bank edge. It reads either
the follower's 2 KiB RDRAM page or the adjacent page through KSEG1.
The second phase gate precedes RSP release and a fixed resident
runway. The observer samples SP_STATUS to DMEM every three RSP
instructions. The CPU keeps the release and enclosing Count brackets
in registers through the measurement. It waits for the observer on
Count before reading the device or copying samples.

The full sweep puts the command at predecessor +12, +16, +20, +24
and +28, and follower +0. At +20 and +24, the dependency arms add
the same warm LW in both visits and make only its consumer dependent.
The store PC and instruction count stay fixed. The sweep runs all six
phase classes in both orders. Default uses +20 and +24 and both Count
halves. The calibration scope shifts the isolated hot store by 18
and 36 CPU clocks with resident NOPs before the first CPU stamp.

The raw packet retains the full 128-sample SIG0 bitmap, the opening
and closing Count triplets, the release and RI edge brackets, and
both tags. First visibility lies between the last clear and first
set RSP samples. The two enclosing CPU measurements describe how
much the complete path moved.

The original console advances the observer by three and six samples
for the two calibration delays, giving an effective six CPU clocks
per sample. In the sweep, first visibility at +12 through +20 stays
in the same sample when the follower is displaced. The inert and
active writes both add to the enclosing cold penalty in these slots.
From +24 onward, visibility moves with the closing CPU bracket
within one RSP sample. The +24 dependent arm also exercises a
different visibility sample at one of the three adjacent-page RCP phases.
The ROM scores these effects against same-phase register-only shams
and verifies that both posted commands have equal enclosing CPU
cost. The exact store issue clock and physical latch design remain
unresolved because the sample observes posted delivery.
[VR4300 User’s Manual §4.6.3](https://hack64.net/docs/VR43XX.pdf#page=108) ·
[§11.3.3](https://hack64.net/docs/VR43XX.pdf#page=282)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 isw1.z64 2687 1
python3 -B tools/scope_mailbox.py extract mailbox.bin isw1.bin --rom isw1.z64
python3 -B tools/check_icache_refill_signal.py isw1.bin --spacing-half-clocks 12
```

`RUN 2687 00000001` runs the sweep and `RUN 2687 00000002` selects
the observer calibration. `RAW 2687` retrieves the packet.

[Original-console qualification](qualification/cpu.md#isw1-rsp-signal-visibility-at-the-i-cache-refill-boundary)

#### Stopped-VI dirty store before the sequential follower

`RUN 2452 00000002` selects SDO1 on NTSC with an Expansion Pak.
Parameter 3 runs the same SDO1 matrix with its result packet at physical
`0x420000`, in another bank from the regular packet and the victim pages.
The preceding instruction line is resident and the sequential
follower stays at physical `0x1a0420` in every arm. The store
can occupy the last, second-last, or third-last word before the
boundary. The long arm adds 64 intervening cached instruction
slots. The NOP, D-hit, and dirty-replacement paths use the same
code body and the same D-cache index. Both dirty replacements
allocate physical `0x3ba980`. The old line starts at either
`0x1a2980` in a different row of the instruction bank, or
`0x222980` in another 1 MiB bank.

The worker crosses an empty vertical window before stopping VI
and leaves normal refresh enabled. It samples a rising RI BANK
edge, primes the remote victim and incoming data pages, and
then primes either the instruction or the same-bank victim page.
The two launch leads are +384 and +1,024 Count. Visits run in
reciprocal order. Interval stamps and live operands stay in
registers through the follower, the dependent read of the
incoming word, an uncached page witness, and a second allocation
of the victim. The witness reads either the instruction or the
same-bank victim page in separate visits, at `0x1a0500` and
`0x1a2900` respectively.

The ROM checks the I-cache and D-cache tags, the executed marker,
both payloads, and the backing guards. It grades the follower
window, downstream read and allocation, and phase-matched
differences across the two victim banks and witness pages. The
idle same-page and displaced-page controls calibrate the witness
as a row-state measurement. The witness bounds the row history
visible to the next request. The VR4300 specifies an incoming
D-line read before its outgoing dirty writeback, and a sequential
I fill from word zero. The mixed sequence does not expose
timestamps for the individual bus grants.
[VR4300 User's Manual §§11.3.2–11.3.3 and §12.5](https://hack64.net/docs/VR43XX.pdf#page=280)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sdo1.z64 2452 2
python3 -B tools/check_icache_stopped_dirty.py capture.bin --check
```

[Console qualification](qualification/cpu.md#sdo1-stopped-vi-dirty-store-and-sequential-refill)

##### Incoming line on a sibling bank or separate device

Parameter 5 keeps the follower at physical `0x1a0420` and the
victims at `0x1a2980` and `0x222980`. It moves the incoming
line and its same-row primer from bank 0 to bank 4 while
preserving their low 20 address bits and the 8 KiB D-cache index.
The incoming line is at `0x0de980` or `0x4de980`. Bank 0 is the
sibling of the instruction bank. Bank 4 is on a separate device
from both victim banks. The instruction row is primed last in
every visit.

The shared DPC sampler supplies a phase origin before the
fixture warms the code and data. The copied worker acquires
the rising RI BANK bracket after the tags are prepared and
uses the early +384 Count gate. It checks all six realized
phases for gaps of two and three instructions, with a resident
SW or dirty replacement and a warm or cold sequential follower.
Each visit order includes both instruction and local-victim row
witnesses. The matched arms share a launch aperture. The worker
checks that refresh keeps its configuration and BANK through
the timed path.

The packet retains the head and near Count stamps, the follower's
closing triplet, and the dependent read, row witness, and victim
allocation stamps. The ROM grades exact phase-indexed follower
clocks and Count checkpoints. The two incoming-device placements
share the same grade. With a cold follower, the local victim adds
18 CPU clocks over the remote victim, all after the near stamp.
The CPU manual specifies the incoming D-line read before outgoing
writeback, and the I-fill order. The timing and row witnesses
measure visible service intervals and leave the internal grants
unresolved.
[VR4300 User's Manual §§11.3.2–11.3.3](https://hack64.net/docs/VR43XX.pdf#page=280) ·
[NEC µPD488170L RDRAM data book](https://manuals.plus/m/e69c82bd3633eeea30546165471b27ff13caa83820abf8a215b38070d8b779a0)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sdo-phase.z64 2452 5
python3 -B tools/check_icache_stopped_dirty.py capture.bin --check
```

[Console qualification](qualification/cpu.md#sdo1-incoming-device-and-launch-phase)

### Uncached read after a posted store train

**#2512 (UTP1)** uses 0, 1 or 5 uncached word stores to row A at
physical `0x222100`. The following uncached primer reads at `0x222200`
in the same row, `0x222900` in another row of the same bank, or
`0x1a2900` in another bank. Each cell uses independent witness visits.
One takes its first witness from the guard at A+32 and the other from
B at the primer address. Reading both in one visit could change the
open row before the second witness.

The short arm issues its primer after four instruction slots, the
same spacing as SDO1's two address materializations. UTP1 uses one
slot for a Count read. The drained arm inserts 256 register-only
instructions and branches to the same primer. The fixture crosses an
empty VI field before stopping VI, leaves refresh enabled, and warms
the copied code at a fixed scratch address. After the fixture opens
known reset rows, it samples a rising RI BANK edge and waits in registers
until the launch. The primer and witness each have their own Count
bracket, including a dependent use of the load result. Packet writes
and the next RI read follow the witness. The ROM verifies the payloads,
all guard words, launch phase, both brackets, and the difference between
the two witnesses at matched launch ages.

The refresh reference seeds the witness row, waits until it has seen
two rising BANK edges and then samples that row. Its timing is a separate check.
A fast witness after this treatment is ambiguous about whether refresh
closed the row. The active row contrast comes from comparing the
independent witnesses and same-row and other-bank controls. The test
measures the row history visible to the next load. Individual write
grants remain unobserved. [VR4300 User's Manual §§4.9 and 12.5](https://hack64.net/docs/VR43XX.pdf)

Default and `RUN 2512` use +384 Count from the BANK sample.
`RUN 2512 00000001` also exercises +1,024 Count. Both profiles reverse
the entire visit order on the second pass. The cold mailbox retains
per-visit data, guard results and refresh-relative timing.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 utp1.z64 2512 1
python3 -B tools/check_uncached_train_primer.py mailbox.bin --check
```

[Original-console qualification](qualification/cpu.md#utp1-uncached-read-after-a-posted-store-train)

### I-cache tag after a branch or jump

**#2459 (BFT1)** tests BEQ and BNE in both directions, J, JAL, JR, and
unconditional BEQ to a label on the same or next line. The branch or jump
sits at byte 16, 20, 24 or 28 of the line at physical `0x1a0400`. Its
delay slot is NOP or an increment whose result must be one. The backward
BEQ uses `$zero,$zero` and returns from the earlier word via a warm JR.
JAL also checks the link address.

The branch line and the separate redirect at `0x1a0480` are resident.
The next index is seeded with either the follower at `0x1a0420` or a
marked function at `0x1a4420`, exactly 16 KiB away. Offset 28 requires
the delay slot from the follower. The untaken branches and next-line
target also use it. Those paths are positive controls for tag replacement.
Immediately after the closing Count triple, Index Load Tag samples the
next index without filling it. A second tag read precedes a separate
timed call to the alias function. The last tag and the function marker
confirm the alias call reached the intended code. All timing and tag
code runs at fixed addresses with warmed instructions and holds its
outputs in registers until the alias call returns.

The manual specifies the executed delay slot, the direct-mapped
16 KiB I-cache with 32-byte lines, and full-line restart after a miss.
BFT1 measures whether an unused sequential line replaces its alias
and how much time the later alias call takes.
[VR4300 User's Manual §§4.2, 11.2 and 11.3.3](https://hack64.net/docs/VR43XX.pdf)

Default and `RUN 2459` use two CPU/RCP opening phases, with both slots at offsets
20 and 24 and NOP at offsets 16 and 28. `RUN 2459 00000001` uses both
slots and six phases at every offset. Both profiles reverse the visit
order in their second pass. A cold follower adds 50 CPU clocks at
request residue zero relative to the slow idle DPC read and 51 at the
other residues. The compact profile covers a 50-clock and a 51-clock
opening for every branch that can reach the cold follower. The later
alias call opens 32 CPU clocks after the branch close. Its warm path
takes five clocks. A displaced alias uses the same 50/51-clock fill
rule with the request three clocks after that call's opening. An adjacent
Count read on either side of the call resolves both endpoint halves. The
ROM scores the setup and call in CPU clocks. VI uses a fixed 320-wide NTSC setup with
H_START closed. The packet retains both Count triples, the later call
bracket, beam edge timestamps, RI snapshots and raw tags. The decoder
compares signed times using intersecting edge-relative openings at the
same measured phase.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 bft1.z64 2459 1
python3 -B tools/scope_mailbox.py extract mailbox.bin bft1.bin --rom bft1.z64
python3 -B tools/check_icache_branch_fallthrough.py bft1.bin
```

[Original-console qualification](qualification/cpu.md#bft1-branch-fallthrough-tag)

#### Annulled branch-likely delay slots

**#2684 (BLA1)** compares BEQL and BNEL with BEQ and BNE at offsets
16, 20, 24 and 28 in the BFT1 predecessor. Each branch has a taken
visit to the warm redirect and an untaken visit into the follower.
The delay slot is either NOP or an increment whose result identifies
whether the slot executed. The branch-likely forms annul the slot on
the untaken path. An untaken likely branch at +28 resumes at follower
+4, which still needs that line. A taken branch at +28 executes the
follower +0 slot and continues at the separate warm redirect.
[VR4300 User's Manual, BEQL](https://hack64.net/docs/VR43XX.pdf#page=386) ·
[BNEL](https://hack64.net/docs/VR43XX.pdf#page=400)

The caller warms the same two resident lines, prepares either the
follower or its alias at the contested index and launches from the
same Count gate. Direct +4 entry also measures a cold or hot follower
through that caller. The CPU records the whole interval, the branch
destination marker and the delay-slot marker. It samples TagLo before
and after the branch, then times a separate alias call and records its
tag and marker. These observations identify replacement and pipeline
stalling visible to this fixture. They leave canceled requests that
produce neither effect unresolved.
[VR4300 User's Manual §4.6.3](https://hack64.net/docs/VR43XX.pdf#page=108) ·
[§11.3.3](https://hack64.net/docs/VR43XX.pdf#page=282)

A separate visit replaces the NOP at the first common successor with
two adjacent `MFC0 Count` reads. The second read resolves the first
read's Count half. It adds one clock after the checkpoint, with both
reads and the return in the same cache line. The first successor stamp
is four clocks before the closing stamp and must reflect the full refill
cost. The decoder also compares both arms' enclosing intervals.
On NTSC hardware, a taken branch before +28 preserves the alias and
adds zero clocks with the follower cold. A branch needing the follower
adds 50 clocks at request residue zero and 51 at the other two residues.
Untaken likely branches at +24 share the ordinary branch's refill
residue. At +28, an untaken likely branch moves the 50-clock case from
launch residue 1 to residue 0. Direct follower +4 entry places the
50-clock case at launch residue 2. The warm branch total is unchanged
by annulment. The successor CPU-clock check and the full-interval check
are independent grades. The later alias call uses BFT1's phase rule.

Default covers each RCP residue, uses NOP across all offsets, and adds
the increment and Count visits at +24 and +28. Both direct +4 controls
run in Default.
The full profiles cross all six CPU/RCP phases with both prepared
cache states and traverse the same matrix in opposite orders.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 bla1.z64 2684 1
python3 -B tools/scope_mailbox.py extract mailbox.bin bla1.bin --rom bla1.z64
python3 -B tools/decode_icache_branch_annul.py bla1.bin
```

#### Hot branch-likely annul and load-use timing

**#2863 (HAL1)** reproduces the instruction spacing of the parked
SCC1 Count/Cause bracket. The branch starts a warm I-cache line and
its delay slot is at +4. BNEL compares the primed address with itself
for annulment and with zero for a taken branch. The target and the
ordinary untaken BNE continuation both use the word after the delay
slot. The straight-line control substitutes a NOP for the branch.
Every LW targets the same warmed and tagged data line.

The delay slot contains a NOP, a scalar register write, or an LW.
The immediate XOR consumes the loaded register or writes an
independent register. A separate shape moves one NOP from the
trailing pad to the first continuation slot. Matched gapped NOP
and independent LW arms keep the added instruction out of the
dependency comparison. The ROM checks the producer value, consumer,
prime, backing word, guard words and cache tags.

An enclosing pair of Count triplets gates and checks all six
openings against the guarded DPC origin. The inner window uses the
SCC1 Count/Cause spacing and derives the two Count halves from the
three-clock witness on each side. One control replaces the two Cause
reads with NOPs. Another replaces every inner CP0 read with a NOP
and retains the enclosing timer at the same PCs. The fixture crosses
an empty VI field and stops scanout before the warmed visits. No DMA
engine is active in the measured interval.

On original NTSC hardware, the enclosing interval is 28 CPU clocks
with an annulled delay slot, across all slot types and timer
placements. The inner interval is four clocks, or five with the
filler moved into it. The straight-line control and both live
branch forms have the same baseline. A live LW followed by the
dependent XOR adds a clock to each interval. A one-slot separation
removes that excess relative to the matched gapped controls. The
untaken BNEL preserves the slot's clock and cancels the producer
interlock. The ROM grades the absolute times and paired differences.

[VR4300 User's Manual, BNEL](https://hack64.net/docs/VR43XX.pdf#page=400) ·
[§4.6.5, load interlock](https://hack64.net/docs/VR43XX.pdf#page=110) ·
[§6.3.3, Count](https://hack64.net/docs/VR43XX.pdf#page=164)

Default runs the full matrix. Parameters 1 and 2 select the forward
and reverse orders explicitly.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 hal1.z64 2863 1
python3 -B tools/check_hot_annul_load.py mailbox.bin --check --json phases.json
```

## Resident load before an uncached bridge load

**#4005 (RBI1)** reuses RHC1's `lw $a3,16($t6)` at
`0x802861d8`. The preceding slot holds an independent ALU instruction,
a resident LW with an independent destination, a resident LW supplying
the bridge base, or a resident LW targeting the bridge destination.
The same two slots can place a NOP between the producer and bridge load
without moving the bridge instruction or the timing bracket. The bridge
load is followed by RHC1's `srl $t7,$a3,16` or a matched independent ALU
instruction. RI_REFRESH, MI_VERSION and VI_CURRENT are word reads.
The open RDRAM row also admits the aligned LD/LW, LW/LD and LD/LD pairs.

The fixture crosses an empty VI field, stops scanout and uses a bounded
RI refresh-off window. RBI1 and its return-branch companions settle the
NTSC horizontal period after each fast recovery sweep and hold it across
the following probes. Each pause starts from a fresh BANK bracket.
The worker fills the sampler's I-cache lines and warms the operand's
D-cache line. A KSEG1 read in the payload row completes
before the phase gate. The timed path holds operands, snapshots and
inter-turn bookkeeping in registers. The first turn gates against
the guarded DPC Count origin. Three-clock Count pairs identify both
opening and closing halves around the instruction pair, consumer and
draining SYNC. The ring makes successive returns to the same PCs
without using another gate.

For the independent ALU and resident-LW predecessors, the original NTSC
console has the following absolute drained spans with SRL. Phases are
relative to the first Count read in each turn. The six phases repeat
with a period of three clocks.

| Bridge load | Phase 0 | 1 | 2 | 3 | 4 | 5 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| RI_REFRESH LW | 31 | 32 | 31 | 31 | 32 | 31 |
| MI_VERSION LW | 21 | 21 | 20 | 21 | 21 | 20 |
| VI_CURRENT LW | 31 | 32 | 31 | 31 | 32 | 31 |
| Open RDRAM LW | 42 | 42 | 41 | 42 | 42 | 41 |
| Open RDRAM LD | 43 | 44 | 43 | 43 | 44 | 43 |

An adjacent true base use or same-destination write adds one clock
before the bridge issue. The delayed issue uses the next column's
service time, so the total change can be zero, one or two clocks.
The spacer removes the interlock and the independent ALU consumer
reduces the span by one clock. Each ring transfer takes 30 clocks.
The ROM grades each turn, transfer, and total ring span and checks the
operands, cache tags, refresh endpoints and both Count halves.

Default covers the four word-read shapes at every phase with an adjacent
predecessor and the SRL consumer. Parameters 1 and 2 cover the complete
one-, two- and four-turn matrix in forward and reverse order. The decoder
retains the previous turn's measured phase and the nominal predecessor and
bridge slot phases within each turn.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rbi1.z64 4005 1
python3 -B tools/check_resident_bridge.py mailbox.bin --check --json phases.json
```

### Branch consumers of uncached register returns

The #4005 Default path adds 126 branch visits to the 96
resident-to-bridge visits. It runs the SRL, dependent branch,
independent branch and destination-zero controls on RI_REFRESH,
MI_VERSION, VI_CONTROL and open-page KSEG1 RDRAM. RI_REFRESH
also covers the other SRL controls, the spacer, and an untaken
BEQ with the loaded operand on the right and a target in the
following line.

Selectors 3 and 4 sweep all four ports in forward and reverse
order. Selectors 5 and 6 do the same for PI_STATUS, SI_STATUS,
SP_STATUS and DPC_STATUS. Each sweep covers all six DPC phases.
In this idle fixture, VI_CONTROL, PI_STATUS and SI_STATUS return
zero, SP_STATUS returns `1`, and DPC_STATUS returns `0x80`.

The return sampler fixes the LW PC at `0x802861c0`. It primes
the RDRAM row and uses the guarded DPC origin to place the third
opening Count tap. The opening taps are three and five clocks
apart. The third is immediately followed by the LW. The
closing taps are three clocks apart at the branch target or
the fall-through path. The ROM measures from the third opening
tap to the first closing tap, and checks both halves of Count.
RI refresh is paused for each visit. The port value and BANK
word are verified through the closing observation.
[VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

The LW feeds a real BEQ or BNE with a NOP delay slot. The
sampler rotates the loaded operand, condition, branch direction
and resident target line. Its controls use an independent
compare operand, a NOP spacer, or a load to `$zero`. The
branch input starts with the opposite compare outcome whenever
the load should supply it. The packet records the loaded word
and closing path. The original fixture's I-cache preload
covers both possible landing lines, with their tags checked
before and after the measurement.
[VR4300 User's Manual §4.6.5](https://hack64.net/docs/VR43XX.pdf#page=110) ·
[BEQ](https://hack64.net/docs/VR43XX.pdf#page=385) ·
[BNE](https://hack64.net/docs/VR43XX.pdf#page=399)

The ROM grades exact absolute costs by return port and phase.
An independent SRL takes one clock less than a dependent SRL.
Inserting a NOP or SYNC after the dependent SRL adds one
clock. An adjacent dependent branch takes one clock more
than its path-matched independent branch. Inserting a spacer
uses the interlock clock without increasing the total span.
The branch after a load to `$zero` matches the independent
control. The taken and untaken timings follow the same rule
for both preloaded target lines.

| Return port | Dependent SRL at LW phase 0 / 1 / 2 | Dependent branch at LW phase 0 / 1 / 2 |
| --- | --- | --- |
| RI_REFRESH, VI_CONTROL, PI_STATUS, SI_STATUS, SP_STATUS, DPC_STATUS | 25 / 26 / 25 | 26 / 27 / 26 |
| MI_VERSION | 15 / 15 / 14 | 16 / 16 / 15 |
| Open RDRAM | 36 / 36 / 35 | 37 / 37 / 36 |

The other Count half repeats these three residues. The independent
branch includes the same delay slot and target geometry as the
dependent variant. Comparing the SRL plus SYNC to the SRL plus
NOP isolates SYNC at the same instruction position.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rbi-branches.z64 4005 3
python3 -B tools/check_resident_bridge.py mailbox.bin --check --json branches.json
```

### RCP register read classes

RCR1 uses #4005 selectors `0x07` and `0x08` for reciprocal
six-phase sweeps and `0x09` for a two-phase compact crosscheck.
It reuses the branch sampler's warmed instruction lines,
guarded DPC origin, RDRAM primer, and opening and closing
Count triplets. The sampler holds the three measured opcode
slots and both Count brackets fixed. A three-NOP sham is
paired with an LW in either of the first two slots followed
by a NOP or by a dependent SRL. Advancing the LW by one slot
tests the next CPU issue phase with the same opening and
closing PCs.

The same code reads MI_VERSION, VI_CONTROL, VI_WIDTH,
VI_CURRENT, AI_LEN, AI_STATUS, SP_PC, SP_SEMAPHORE, and PI_STATUS.
Scanout is stopped after an empty field. AI is empty and its
control is parked, with neither a descriptor offer nor an IRQ
acknowledgement. The RSP remains halted. Separate semaphore
visits start with the latch clear or set. An untimed read
after the aperture witnesses the transition, and a clear/read
check is followed by another clear. Cleanup restores the
original semaphore and PC.

A bracketed rising RI BANK edge opens the shared bounded
refresh-off window after `H_SYNC=3093` has settled. Each row
retains the edge, the disabled
RI echoes, and the enclosing pause stamps. The two Count
triplets identify the opening and closing halves. All
timing comparisons use the observed DPC-relative phase.
The guest checks register values and side effects independently
of elapsed time. The exact timing grade checks each absolute
window, each LW minus its sham, and each dependent SRL minus
its independent follower. The timing evidence can compare the
two instruction slots at a common opening or at a common LW
slot phase.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rcr-forward.z64 4005 7
python3 -B tools/scope_mailbox.py select accu64.z64 rcr-reverse.z64 4005 8
python3 -B tools/check_rcp_read_class.py forward/mailbox.bin
```

[VR4300 User's Manual §4.3, load delay](https://hack64.net/docs/VR43XX.pdf#page=95) ·
[§6.3.3, Count](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[Console and pinned native qualification](qualification/cpu.md#rcr1-dpc-phased-rcp-register-read-classes)

## VI restart strobe phases

Selectors `09` and `0a` run H_TOTAL 2047 in reciprocal cold orders.
Selectors `0b` and `0c` use H_TOTAL 3093. Each keeps the VRE1 blank
type-2 aperture and the original fixed CONTROL and first-read PCs.
The neutral grid covers every CPU-clock age from +22 through +33,
all six DPC-relative phases, and seven absolute store offsets at a
seven-Count stride. The delay sled stays fixed for matched ages.
Additional neutral cuts cover every age through +55 and check a
second disable placement. Stopped and running controls bracket the
old horizontal edge.

The ROM retains the earlier disable, the old CURRENT value and
both Count halves at the enable and first read. The store bracket
measures CPU launch through its following Count stamp. The
load bracket covers launch through the dependent close, including
bus service. Between enable and first neutral read, the worker
only executes warmed register instructions. CONTROL sibling visits
read zero while disabled and check the first visible value of two
at the matched probe slot. RI_REFRESH siblings use the same slot
and retain an early BANK value, the timed reply and a later
confirmation. Their bracket describes a BANK observation, with the
CURRENT transition determined independently in the neutral visits.

The moving beam supplies four VI compare interrupt brackets before
the stop. Three train the video clock estimate and line 52 checks
its projection. The host decoder extrapolates to the old line-56
phase and retains the feasible divider phases at the CONTROL issue.
This projection describes the old clock. Its coverage and the
held-out comparisons remain in the report.

For VRS1, let `p` and `q` be the DPC-relative residues modulo three
of the CONTROL store and the timed read, respectively. Let `d` be
their CPU issue gap and `c = (0, 1, -1)`. The read uses the nearest
RCP edge and the store crosses one slot later at residue two. The
relative issue slot `s = (2*d + c[q] - c[p])/3 - (p == 2)` must be
integral before the store adjustment. The ROM requires one strobe
slot `j` in `{22, 23}` to account for the complete timed response.

| Issue slot `s - j` | Added CPU clocks above `25 + (q == 1)` |
| --- | ---: |
| −3 to −1 | 3 |
| 0 | `4 + (q == 0)` |
| 1 | 3 |
| 2 | `1 + (q == 0)` |
| All other slots | 0 |

The holds are the [ROS1 register return pattern](qualification/timing-state.md#ros1-exact-six-slot-return-and-independently-permuted-holdout).
For the same `j`, neutral CURRENT must retain line 56 exactly when
`s < j - 5`, and a timed RI_REFRESH read must flip BANK relative to
its early sample exactly when `s >= j`. Both outcomes are allowed
where different `j` give different valid responses. The ROM applies
these checks after collecting the visits. The old-clock compares do
not establish whether the independent video phase selects `j`.

The VRE1 late zero gate begins at +30. The final zero witness runs
in the warmed sampler at an absolute Count deadline, within its
first new line and beyond the independent stopped-only cutoff.

[VR4300 Count register, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 vi-restart-strobe.z64 1234 0b
python3 -B tools/check_vi_restart_strobe.py mailbox.bin --check --json strobe.json
```

[Original-console qualification](qualification/timing-state.md#vi-restart-strobe-phases)

## Indexed CACHE recovery and instruction supply

The **CIR1** family compares Index Store Tag with an ALU sham from fixed
DMEM `0xa4000200`, IMEM `0xa4001200`, uncached RDRAM `0xa01cd200`,
and cached RDRAM `0x801cd200`. In the cached body, the opcode at
offset `0x1c` ends its line. The opcode at `0x20` starts the next
line. The same runner warms all three body lines and independently
invalidates the middle one to test a cold successor or current line.
The raw code tags verify each initial state and final fill.

The fixture uses quiet NTSC video and the shared DPC phase reference.
The cached sampler brackets a fresh RI BANK transition, waits at
least 192 Count, and gates the opening to a DPC-relative CPU phase.
Two cached Count triplets resolve the whole call in CPU clocks. The
body keeps two raw Count reads around the opcode slots. Their
endpoints can each fall on either half of a Count tick. Refresh
stays enabled and the closing stamp must fit the first quiet
BANK interval. The timed code uses registers for all live inputs.

Four adjacent or one-instruction-spaced tag writes use the same
straight-line body and tag indices. Two mixed orders address one
I-cache and one D-cache index. Separate controls cross the KSEG0
and KSEG1 operands, invalidate a valid I tag or an already invalid
D tag, and insert an uncached RDRAM `SW` immediately before CACHE
or its sham in SP code. The guarded store and elapsed time establish
the effect of issuing the write. The state of the instruction
buffer during CACHE remains unobserved.

The ROM scores each absolute call at its measured phase, including
the sham for every pair. Four Default rows share the measurement and
decoder. Each has its own timing verdict.

| Row | Default treatment | Direct diagnostics |
| --- | --- | --- |
| #4074 | SP DMEM and IMEM fetch, with no preceding store | `01/02`, `04/05`, `06/07`, and `08/09` retain the original cross-issuer scopes and all six phases in reciprocal orders. |
| #4075 | Posted-store interaction, including the old real-SW cases and their controls | `01/02` run the full fixed-SW-PC matrix. `04/05` run the original SW placements and their no-store controls. Both use reciprocal order. |
| #4076 | Cached instruction supply, including cold current and successor lines | `01/02`, `04/05`, `06/07`, and `08/09` select the cached subset. |
| #4077 | Uncached RDRAM instruction fetch, including row placement | `01/02`, `04/05`, and `08/09` select the uncached RDRAM subset. |

Selector `03` reproduces each row's Default checks with raw capture.
Default uses two phases and the compact treatment groups. #2502 CST1 retains its
72-visit selector 0 and both 96-visit train profiles. Selector 0 also
scores the one- and 32-tag DMEM brackets against their control.

[VR4300 User's Manual §5.4.8 and chapter 16, CACHE and indexed tags](https://hack64.net/docs/VR43XX.pdf) ·
[§6.3.3, Count](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[Console and pinned native qualification](qualification/cpu.md#cir1-indexed-cache-recovery)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 cir-forward.z64 4074 1
python3 -B tools/scope_mailbox.py select accu64.z64 cir-reverse.z64 4074 2
python3 -B tools/check_cache_index_recovery.py forward/mailbox.bin reverse/mailbox.bin
```

### Fetch position and preceding store spacing

CIR1 selectors `4` and `5` run the grant-spacing matrix in reciprocal
order. The fixture keeps the same 96-byte instruction image and tests
one I or D tag update at offsets `0x1c`, `0x20`, `0x24` and `0x28`
in uncached RDRAM, DMEM and warm cached RDRAM. Adjacent and spaced
D pairs start at `0x1c` and update two independent tag indices.
Their register-only shams preserve the instruction addresses and
the index operand.

The uncached row controls read a guarded word in the entry row before
the DPC phase gate. One body stays in that row. The other starts at
`0xa01cdfe0`, with the operation at `0xa01cdffc` and its sequential
successor at `0xa01ce000`. The cached wrapper stays hot. In both SP
banks a second set fixes the CACHE PC at offset `0x2c` and moves a
guarded uncached `SW` zero, one, two or four intervening instructions
earlier. The sham keeps the same SW. A store-free pair replaces each
candidate store slot with its register-only instruction.

The ROM grades exact arm clocks by the checked DPC-relative phase
and rising RI BANK bracket. It also checks both tags in the pair,
the store word and its neighbors, and the row anchor. The four Default
rows retain the original compact grant-spacing and recovery treatments.
The body taps retain the coarser Count resolution.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 cir-spacing.z64 4074 4
python3 -B tools/check_cache_index_recovery.py mailbox.bin
```

[Console and pinned native qualification](qualification/cpu.md#cir1-fetch-position-and-store-spacing)

### Fixed store PC and tag issue spacing

**#4075** fixes the `SW` at offset `0x28` in the same 96-byte body,
then places the I or D tag operation and its ALU sham at offsets
`0x2c`, `0x30`, `0x34`, and `0x3c`. The post-operation Count
read at `0x40` and return at `0x44` stay fixed. Both SP banks and
warm cached RDRAM use this layout.

The same store slot targets `0xa01cd804` in uncached RDRAM,
`0xa430000c` (MI interrupt mask, zero command), or `0x801cd804`
after warming a separate D-cache index. A fourth arm uses an ALU
instruction in the store slot. The checks preserve the MI state,
tag sentinels and physical backing guards. The D-cache arm verifies
its resident tag before and after the call, unchanged backing at
return, and the updated word after explicit writeback. Index Load
Tag reports a valid D-cache line with either dirty state.

The decoder gives the signed store-minus-no-store contrast for the
ALU arms and the signed tag-minus-ALU contrast for every store
treatment. The ROM enforces both through exact absolute arm clocks
at the guarded DPC and RI phase. See VR4300 User's Manual Figure
5-18 for D-cache PState readback and §5.4.8 for the cache operations.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 cir-posted.z64 4075 01
python3 -B tools/check_cache_index_recovery.py forward/mailbox.bin reverse/mailbox.bin
```

### D-tag train length and splits

CIR1 selectors `6` and `7` use the same entry, return and 96-byte
body for every train. One through seven consecutive D Index Store
Tags end at offset `0x34`. The `DD.D`, `DD.DD` and `DDD.DDD` controls
put one independent ALU instruction between the indicated chains.
The `DDIDD` control replaces the slot between the two pairs with a
store to a separate I-cache index. Each arm has a register-only
sham at the same addresses. The matrix runs from halted SP DMEM
and from prefilled cached RDRAM.

The ROM verifies each D tag, its surrounding sentinels, and the
independent I tag in the mixed train. It checks the cached line
state, scratch data and the return marker. The paired cached Count
triplets grade the elapsed call at the verified DPC-relative phase
inside the rising RI BANK interval. The body Count taps retain the
individual opening and closing stamps around the whole train.
Default adds the representative consecutive, split and mixed trains.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 cir-train.z64 4074 6
python3 -B tools/check_cache_index_recovery.py mailbox.bin
```

[Console and pinned native qualification](qualification/cpu.md#cir1-d-tag-train-length-and-splits)

### D-tag placement and index sequence

CIR1 selectors `8` and `9` slide two, three and four consecutive D
Index Store Tags through four starting slots in the same seven-word
runway. The starts are `0x1c`, `0x20`, `0x24` and `0x28`. Each
register-only sham keeps the same entry, exit and instruction slots.
The matrix covers SP DMEM, SP IMEM, warm cached RDRAM and uncached
RDRAM. The uncached arm reads a guarded word in the page containing
the entire instruction image after warming the cached wrapper.

The split controls put one independent instruction between three D
stores and the final D store at two placements. The index controls
keep the late quartet's positions and direct its writes to four
distinct indexes, one repeated index, or two alternating indexes.
The ROM checks each targeted tag and its neighbors, the installed
instructions, the return marker and the scratch guards. Repeated
writes leave one final readback per index. The timing score uses the
exact cached release and return triplets at the verified DPC-relative
phase inside the rising RI BANK bracket.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 cir-port.z64 4074 8
python3 -B tools/check_cache_index_recovery.py mailbox.bin
```

[Console and pinned native qualification](qualification/cpu.md#cir1-d-tag-placement-and-index-sequence)
