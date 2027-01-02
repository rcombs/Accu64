# RSP and SP DMA

[Vector arithmetic, memory routing, divider and register-transfer matrices](instruction-semantics.md#rsp-vector-arithmetic-and-transfers)

[RSP DMA qualification](qualification/rsp-dma.md) · [RSP execution qualification](qualification/rsp-execution.md)

The [RSP tests](../src/rsp/rsp.c) run synthetic instruction streams and transfer
tagged scratch data. They sample the SP's working addresses, local memory,
status and interrupt line after each operation.

`SP_STATUS` readback uses `HALT=0x01`, `BROKE=0x02`, `DMA_BUSY=0x04`,
`DMA_FULL=0x08`, `SSTEP=0x20` and `INTR_BREAK=0x40`. The register accepts
write commands with different meanings. Command `0x80` clears
`INTR_BREAK`, `0x100` sets it and `0x08` acknowledges MI.SP, bit `0x01` in
`MI_INTR`. Terminal PC comparisons use the aligned local PC.

`SKIPPED 1` means the SP was running, broken, transferring DMA or had an
interrupt pending before the test. Cleanup restores status controls, PC,
the MI.SP mask and borrowed local words and scalar registers. A completed
DMA leaves its working cursor and residual length visible.

## Scalar store opcode aliases

ID 233 runs in Default and can be selected with `RUN 233`. It
compares NOP, SB, SH, SW and major opcodes `2A`, `2C`, `2D`, `2E`
and `2F` with the same source register, base register and
displacement. SW and `2F` also run at `253` and `FFF`, alongside
the aligned arms at `250`. Each visit starts with distinct
nonzero words around the target. The CPU snapshots both sides
of the target, including both ends of DMEM in the wrapping arms.
[Microcode programmer's guide](https://bukosek.si/hardware/collection/sgi-o2/n64-rsp-programmers-guide.pdf)

The ROM scores all 13 arms using the store widths common to the
archived four-word footprints at `3A0`–`3A3` and `FFF`. The
host checker reconstructs those widths and can independently replay
the USB evidence.
[Archived hardware rows](../tests/fixtures/rsp-scalar-store-n64.txt)

```sh
python3 tools/check_rsp_store_alias.py console.txt
```

A standard SW after the candidate writes a separate tag.
Each result bit identifies an arm with a wrong footprint, tag,
terminal PC, SP status, or raw MI.SP assertion or ACK. The
per-arm reports retain the actual DMEM words and interrupt state.
The legal aligned controls verify the sampling setup.

The fixture saves and restores borrowed SP state. It is available
in the standard build and when up to two optional diagnostic
groups are enabled. The combined three-group build uses the
fixed code region for those diagnostics.

[Raw report format](results.md#text) ·
[Console qualification](qualification/rsp-execution.md#rsp-scalar-store-aliases)

## Scalar LH and LW before an IMEM read

ID 1427 runs a signed LH and an
unaligned LW at DMEM `032` and an aligned LW at `030`. The eight input
bytes are `51 C2 83 B4 26 56 E8 19`. The RSP saves the scalar result
before using it to select one of sixteen tagged RDRAM pages. It programs
one `F80`-byte incoming row at local `1080`. A supplied-source control
executes the unaligned LW and uses the same page as the qualified
unaligned result through independently supplied address input.

Two reciprocal visits per arm compare a Count-only CPU observer, the
same read instructions against warmed cached dummy words, and reads of
SP registers and raw MI. All three use one common late sample. The RSP
runs an interrupt-on-BREAK-enabled loop without a BREAK. Only after the
last observation does the CPU signal the RSP to halt itself. A pending
MI.SP survives both snapshots even if the source of the interrupt is
unknown.

The checker scores the raw scalar, staged DMA geometry, final
architectural cursors, both SP memory banks and raw MI.SP separately.
The JSON includes Count-bracketed BUSY, both address and LEN cursors,
per-bank guard hashes, and signed observer contrasts. A last-BUSY to
first-drained bracket requires an observed live transfer. The late-only
arms supply an upper observation on completion. These apertures leave
the exact acceptance and retirement edges unresolved.

```sh
# USB commands on accu64.z64: RUN 1427, then RAW 1427
python3 tools/check_rsp_scalar_imem_dma.py report.bin --json decoded.json
```

[Console qualification](qualification/rsp-execution.md#scalar-rsp-loads-before-imem-dma)

## DMA source above installed RAM

IDs 275–276 exercise the read that RDK's IPL3 uses to seed its RDRAM
clear. The tests copy eight bytes into halted SP IMEM. They tag the low
RDRAM source and the IMEM destination with distinct patterns, then restore
the borrowed words. ID 275 reads the low source directly and requires both
words to match. ID 276 sets bit 23 on the same source address and reports
`0` for zeroes, `1` for the low-RAM pattern, `2` for unchanged IMEM, or
`3` for other data. The tested NTSC N64 with an Expansion Pak returned
zeroes in both words. A DMA timeout is a difference in either test.
[Console qualification](qualification/rsp-dma.md)

## CPU- and RSP-issued DMA stride

IDs 200–201 launch two 8-byte rows from the CPU. The SP aligns programmed
skip 15 down to 8. ID 200 reads RDRAM into DMEM and checks both length
aliases. ID 201 writes DMEM to RDRAM and checks `RD_LEN` readback. Tagged
words distinguish the rows and the guards catch a write to the wrong
area. The local cursor advances 16 bytes, the RDRAM cursor advances 24
and the drained length reads `0x00800ff8`.

IDs 240–249 read and 250–259 write through a length-register instruction
on the RSP. Their ten settings per direction cover single rows with a
large skip, discarded low skip bits, and two or three rows of 8 or 16
bytes. The final RDRAM advance is `rows × width + (rows − 1) × (skip & ~7)`.
The drained `RD_LEN` is `(aligned skip << 20) | 0xff8` in both directions.
The older `menu188-dma-skip-01` physical capture exercised all 20 RSP-issued
settings.

| Failure bit | 200–201, CPU launch | 240–259, RSP launch |
| --- | --- | --- |
| 0 | DMA failed to drain | Scalar register save failed |
| 1 | First destination row | RSP did not BREAK or DMA did not drain |
| 2 | Second destination row | Transferred SP words |
| 3 | RDRAM gap or trailing guards | Trailing SP guards |
| 4 | Final SP_MEM_ADDR | Tagged RDRAM rows or guards |
| 5 | Final SP_DRAM_ADDR | Final SP_MEM_ADDR |
| 6 | Drained RD_LEN | Final SP_DRAM_ADDR |
| 7 | Drained WR_LEN, ID 200 | Drained RD_LEN |
| 8 | | Terminal SP PC |
| 9 | | Unexpected MI.SP |
| 10 | | Scalar register restore failed |

## Staged addresses on a drained RD_LEN reload

ID 1425 runs a 16-byte read followed by
an 8-byte read. The first descriptor writes both address registers.
The second is issued after the first has fully drained, with neither,
just MEM_ADDR, just DRAM_ADDR, or both rewritten. Every rewrite mode
runs with CPU→CPU, CPU→RSP, RSP→CPU and RSP→RSP issue, in forward and
reverse order.

Before the first read, the future reload initiator stages a distinct
decoy pair without offering a length. The first read then programs
the real pair through its own initiator. This distinguishes the
shared staged addresses from an initiator-local copy. The address-only
stage also checks that the preceding transfer's drained cursors and
LEN readbacks remain visible.

The CPU records both completed address pairs, both LEN aliases,
HALT/BROKE, BUSY/FULL, raw MI.SP and the RSP's BREAK PC. The source
tags change between reads, so the DMEM snapshots distinguish a fresh
copy at the staged destination from one at the advanced address or
the decoy. The ROM result checks those snapshots, the cursors,
leading and trailing DMEM guards, untouched qwords, the source and
IMEM for all arms. IDs 200–201 and 240–259
cover stride. The FIFO address fixture covers writes while another
descriptor owns the transfer.

```sh
# USB commands on accu64.z64: RUN 1425, then RAW 1425
python3 tools/check_sp_rdlen_reuse.py report.bin --json measurements.json
```

[Console qualification](qualification/rsp-dma.md#staged-addresses-on-a-drained-rd_len-reload)

## CPU address staging during an active SP write

ID 2525 (SAR1) issues a 3,072-byte CPU WR_LEN from DMEM `0000`
to RDRAM `1e9000` with SP halted and VI stopped. A second CPU WR_LEN
copies 16 bytes from tagged DMEM `0f00` to RDRAM `1ea600`.
The offer sequence uses one of four schedules.

| Schedule | Address writes | Second WR_LEN |
| --- | --- | --- |
| Compact | Consecutive stores while BUSY is set and FULL is clear | Adjacent to both address stores |
| Spread | Separate slots while the primary cursor advances | While the primary is still busy |
| Late length | Same address slots as spread | After BUSY clears |
| Drained | Both after the primary completes | After both addresses are written |

The fixed cached CPU worker logs Count brackets and snapshots of SP_STATUS
and the public DRAM and MEM cursors. The compact bracket covers three
adjacent stores. The spread and late-length schedules preserve individual
Count brackets for each store. Terminal addresses, both LEN aliases
and raw MI.SP are checked separately. Word-specific DMEM tags and a full
guarded RDRAM span, including the primary payload and the gap to the
successor, establish which bytes actually moved. The ROM scores queue
state, cursor progression, payload placement, terminal registers and
the guards. Elapsed Count values document the offer apertures without
prescribing a specific issue cycle.

Default includes both forward and reverse visits. Parameter `1` puts
the reverse visit first. Decode the mailbox or raw packet with
`tools/check_sp_active_address.py`.
[SGI RSP Programmer's Guide, Table 4-6 and DMA Write](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=94)

## BREAK and interrupt-on-BREAK visibility

IDs 204–207 compare clearing an enabled `INTR_BREAK` and setting a
disabled one. A sequential, adjacent BREAK uses the old enable for its
interrupt decision. One intervening NOP lets BREAK use the new value.
Terminal `SP_STATUS` shows the new enable in both cases.

IDs 260–274 add eight NOPs, unchanged or already disabled state, an already
pending interrupt, clear or set without a step-control command, a taken
branch and its delay slot, and a following `MFC0 SP_STATUS`. A branch
redirect gives BREAK the new enable even when the status write occupies
the delay slot. Immediate `MFC0` also sees the new enable. The earlier
`break-clear-n64-01` and `break-visibility-n64-01` cartridges measured
19 distinct controls after accounting for overlap.

| Failure bit | Meaning |
| --- | --- |
| 0–1 | Scalar register save or test BREAK failed, respectively |
| 2–3 | Terminal SP_STATUS or next PC differed |
| 4 | MI.SP differed at BREAK |
| 5 | MI.SP stayed pending after acknowledgement |
| 6 | Scalar register restore failed |
| 7 | The status-read control missed the new enable or failed to store its sample |

## MEM_ADDR writes and a CPU read after HALT

IDs 210–228 program an ordinary destination, execute a candidate
`SP_MEM_ADDR` instruction and launch an 8-byte read from the RSP.
The literal `0x44b70443` and canonical `MTC0` controls both redirect a
real tag into DMEM or IMEM. The matrix also tests the COP0 and `rd=16`
forms, COP1 selectors 4, 5, 12 and 13, and selected low-bit variants.
NOP, ordinary `MFC0`, and COP1 selectors 6, 7, 14 and 15 preserve the
ordinary destination. These are the measured coordinates of
`stick-mem-addr-alias-n64-01`.

The exact 210–228 tests put four NOPs between writing the operand to
`r23` and executing the candidate. The first Accu64 hardware capture
used adjacent instructions. On that capture, nine COP1-positive arms
showed destination and cursor mismatches, while the canonical and
inert controls passed. The spacing controls test whether the unusual
encoding needs extra time for the preceding scalar result to reach it.

ID 229 has the RSP BREAK before issuing the read. The CPU supplies the
RDRAM address and uses the earlier staged local destination. IDs 231–232
write the new `r23` value immediately before the COP1 or canonical word
and give the earlier value a third, independently tagged destination.
An observation's low byte is `0` for ordinary, `1` for the requested
destination, `2` for an unrecognized tag/guard pattern or `3` for the
destination specified by the earlier operand. Bits 18:8 carry the
failure bitmap and bits 31:19 carry the raw final SP_MEM_ADDR. Early
setup and timeout failures can produce an exact failure. For a failed
exact arm, bits 28:16 carry the raw final SP_MEM_ADDR when available.

| Failure bit | Meaning |
| --- | --- |
| 0–1 | Scalar register save or test BREAK failed, respectively |
| 2–3 | Terminal PC or expected BREAK interrupt differed |
| 4 | ID 229 destination changed before the CPU triggered DMA |
| 5 | DMA failed to drain |
| 6 | Wrong destination or neither complete tag and guard pattern matched |
| 7–8 | Final SP_MEM_ADDR or SP_DRAM_ADDR differed |
| 9 | Either drained length readback differed from `0xff8` |
| 10 | Scalar register restore failed |

## Short DMA observation

ID 230 reads a tagged 48-byte row and counts RSP `DMA_BUSY` reads, including
the final idle sample. The earlier `sample-dma-addresses-n64-01` and `-02`
captures measured 4–17 iterations across several lengths, addresses and
CPU-polling conditions. Accu64 uses a different placement and bus history.
Standalone replays observed one iteration in Mupen v20 and two in ares
v14. An integrated N64 capture observed five. A range for the standalone
program still needs further hardware samples.

An exact failure sets bit 0 for a failed scalar-register save, 1 for a
failed halt or DMA drain, 2 for terminal PC, 3 for the local cursor, 4 for
the RDRAM cursor, 5 for a zero sample count, 6 for changed tag data or 7
for a failed scalar-register restore.

For bitmap results, the expected word is zero. Each set bit names a failed
check. Setup failures can end a test before later checks run.

## Progressive long reads

IDs 277 and 278 have the RSP trigger a single RDRAM read of 64 rows of
4,096 bytes with a 4,088-byte skip. Both use a source starting at offset
`0xe8` relative to a 2 KiB boundary. Each row wraps the local address
over the same 4 KiB bank. ID 277 targets DMEM. ID 278 targets IMEM, where
every source row includes the launcher to control for overwritten code.
The tagged final row verifies every destination word and distinguishes
a correct row skip from data fetched out of the gaps.

The CPU masks interrupts, pauses VI scanout and waits in a cached Count
loop after releasing the RSP. At nominal +1,024, +6,144, +14,336 and
+22,528 Count, it reads SP_STATUS and SP_DRAM_ADDR on both sides of a
single SP_MEM_ADDR read. The actual Count readings bracket all five
register reads. The result requires BUSY and progressive, nonterminal
DRAM cursors at all four brackets, a matching local cursor within each
bracket and at least one mid-row observation. Row-end and next-row-start
addresses both denote the same number of payload bytes. A fifth bracket
records the drain. The final address advances 519,688 RDRAM bytes and
wraps to zero within the original SP bank.

The CPU sampler's five MMIO reads per checkpoint are part of the
measurement. A pilot that added a CPU read of the SP payload waited
inside that read until DMA drained. In ID 277 the RSP instead loads the
word at DMEM `0xff8` near launch. Its scalar registers retain the word
and its surrounding SP_STATUS values for readback after the terminal
payload check. The terminal row supplies a unique tag at that offset.
The IMEM arm exercises cursors and final data while keeping its post-launch
instruction sequence short. [Raw report fields](results.md#text) · [Console qualification](qualification/rsp-dma.md#long-rsp-dma)

| Failure bit | Meaning |
| --- | --- |
| 0 | Scalar-register save failed |
| 1 | An active Count bracket arrived early or had reversed endpoints |
| 2 | A checkpoint lacked BUSY or reported a queued descriptor |
| 3 | DRAM cursor was invalid, non-increasing between brackets, or already terminal |
| 4 | Local cursor was outside its bracket or the original bank |
| 5 | Early RSP DMEM marker or its surrounding status differed, or readback failed |
| 6 | No checkpoint captured a mid-row cursor |
| 7 | DMA or RSP failed to drain or halt |
| 8 | Final local or RDRAM cursor differed |
| 9 | Drained RD_LEN, terminal PC or MI.SP differed |
| 10 | A final payload word differed |

The independent `sp-dmem-progress` and `r8-r21-first-id-dma-window`
fixtures established progressive visibility and wrapped local cursors.
In the separate pinned game comparison, the first SI sample on N64
was +142,361 Count with BUSY set at DMEM row 149, byte 128. The exact
COP1-cache Mupen build sampled +124,180 Count with BUSY clear and the
terminal source address of the later IMEM DMA. The synthetic guest
exercises the progressive visibility difference at its own measured
Count brackets and bus load.

### The next fetch during a maximal wrapping IMEM read

ID 387 runs an original RSP program that starts `SP_RD_LEN=0xfffffffe`.
The source is a private 2,091,016-byte allocation. The programmed
local address `0x13f5` and aligned allocation base plus 4 exercise
independent low address bits. The admitted geometry is 256 rows
of 4 KiB, each starting 8,184 bytes after the previous one, with
IMEM wrapping at the bank boundary.

The instruction immediately after the descriptor write supplies
a resident marker to a short store-and-BREAK sequence. Every DMA
row contains the same sequence with a different marker, so an
eager copy can complete safely and expose the changed next fetch.
The CPU polls MI.SP and both DMA cursors. It brackets the cursors
after the first quarter of rows 0, 4, 64, 192 and 255, with up to
two following rows available if a bracket crosses a boundary.
It checks that the local cursor fits between two source reads in
one row while BUSY is set.
The CPU holds off its interrupt handlers during sampling. Timing
brackets describe the guest's polling observations.

After drain the test checks the residual length, both terminal
cursors, every IMEM word against the last source row and a DMEM
guard. Starting directly at the replacement instruction then
checks that the final marker actually executes. This test isolates
instruction visibility and the DMA path. ID 385 exercises the
separate DPC admission stages.

### RSP operand visibility within a wrapping IMEM row

ID 388 launches 16 strided 4 KiB rows into IMEM. Every row contains
the same driver and two subroutines with distinct row tags.
The driver polls SP_DRAM_ADDR from the RSP. At the half-row threshold
of rows 1, 5, 9 and 13, it checks DMA_BUSY and calls the two fixed
addresses. One `LUI` runs at the first taken JAL target and another
runs in the second subroutine's JR delay slot. The RSP writes both
32-bit operands to DMEM and records SP_DRAM_ADDR and DMA_BUSY on
both sides. The CPU reads the saved operands once the DMA drains.

A qualifying bracket starts after the first slot has been copied
and ends before the DMA reaches the second slot in the same row.
The first operand must come from the active row and the second
from the preceding row. Resident and drained controls use the same
call sites and verify both tags with DMA idle. The guest checks
the terminal DMA cursors and every word of the final IMEM bank.
It issues no DPC commands. ID 385 covers admission separately.

### Successive BREAK notifications during IMEM DMA with prior and later DP

ID 389 compares a drained-prior arm and an outstanding-prior arm at
the same VI line with an ordinary SI transaction. The RSP runs a
short, fixed pre-DMA loop, then starts a wrapping 256-row IMEM read.
Every row carries the same private program so the driver can run
through the transfer. The outstanding arm observes prior FullSync
while the RSP is running. The CPU issues SI after the same Count
offset in each arm and records both DMA cursors at raw MI.SI.

After the SI acknowledgement the CPU requests the first BREAK
using SIG0. It observes MI.SP before acknowledging it, keeps BROKE
set through acknowledgement, and submits a second private list
before rearming the RSP. The two active arms require two separate
MI.SP assertions with INTR_BREAK set, SIG1/SIG2 clear and DMA still
busy. The RSP stores its own BUSY and DRAM/local cursor brackets
before each BREAK, and the CPU reads those witnesses after drain.
The second BREAK must precede the later FullSync. The late DP
snapshot must show DMA drained and CURRENT at the separate END.

The idle-DMA control uses the same instruction body. It sets SIG2
and observes the first BREAK interrupt, then clears INTR_BREAK and
observes the second BREAK halting without MI.SP. Both DP lists use
synthetic fill commands. The test scores device state and ACK
order and retains the guest's CP0 Count brackets. The schedule
contains software-controlled releases and represents a standalone
device fixture.

### Prior RDP completion at SP release

ID 1032 reuses the legal 128 × 48 RGBA16 fill and FullSync from
#1020, with a private framebuffer and a separate scalar RSP
program. The RSP executes 8,192 decrement/branch iterations,
writes a checksum and executes BREAK with interrupt-on-break
enabled and SIG2 clear. The program issues no DMA, SI or DPC
commands.

Both arms release the same program near VI half-line 192 with
the horizontal scanout window empty and AI_LEN zero. The drained
arm submits the fill at half-line 188 and acknowledges its DP
before release. The outstanding arm submits at half-line 192.
A cached 768-Count dwell ages the draw before the SP release
in each arm. The CPU brackets the END and SP release writes,
and snapshots DPC CURRENT and STATUS, SP_STATUS and raw MI
on both sides of SP release.

The outstanding arm requires an accepted list with CMD_BUSY
and raw MI.DP clear before release. The CPU then observes and
acknowledges old DP while the RSP is running, followed by the
separate SP BREAK assertion and ACK. The drained control observes
its old DP and ACK before launch. Both verify the paint, RSP
checksum and terminal PC. Raw IRQ brackets and CPU ACK brackets
are separate. The score uses the measured ordering and device
state. Release-relative timing stays in the trace.
[Console qualification](qualification/rsp-execution.md#prior-rdp-completion-at-sp-release)
[Raw result format](results.md#text)

### Serial DMA before a wrapping DMEM read

ID 391 uses the first descriptor from ID 390. Its RSP prologue
executes 256 serial reads of 128 bytes and polls BUSY after each
write to RD_LEN. The matched control substitutes a NOP for that
write at the same PC. Both arms execute the same register setup
and loop instructions. The RSP carries the last short-read operand
through the giant DMA in a scalar register and records it in
DMEM before BREAK. The control carries a sentinel. The test checks
the whole final DMEM bank and terminal cursors.

The CPU polls in one run to bracket the first observed giant
BUSY and its drain. Independent runs at the same VI line hold
off all CPU MMIO reads until one selected checkpoint. The CPU
records SP_STATUS and both DMA cursors, with a second DRAM read
and a final status read. The quiet checkpoints sample the prelude,
two interior portions of the giant transfer, and the drained state.
The score keeps release-to-admission, active duration and quiet
cursor progress separate. The onset windows are 2,400–3,100 Count
for the NOP arm and 8,700–10,000 for the serial arm. Active duration
is 119,000–128,000 Count. Between the 40,000 and 84,000 Count quiet
samples, both arms must progress by 8–9 payload bytes per Count.
These bounds apply to this guest and its sampling schedule.

### DMA-idle branch release phase

ID 1029 uses the original #1025 taken BNE program with the operand
produced by the immediately preceding ADDIU or read from an
independent register. Each arm executes 2,048 iterations from the
same IMEM address, with DMA idle and the horizontal scanout window
empty at VI line 192. The CPU checks BREAK, terminal PC, checksum,
raw MI.SP, Cause.IP2 and a single ACK.

The CPU warms its observer in I-cache before launch. It enters a
NOP sequence at eight offsets to delay the same HALT release
instruction by 0, 2, 4, 8, 16, 24, 32 or 48 Count. The raw Count
before the sequence and both release timestamps measure the actual
offset. Traversal reverses on the second pass.

One observer reads only CP0 Count and Cause between release and
IP2. Three other observers make their first SP_STATUS read at
independently scheduled Count targets near BREAK. These use
19,936, 19,984 and 20,000 and continue at approximately 96-Count
spacing when needed. Each first read, last clear read and first
observed completion has its own before/after bracket. The first-read
sample near BREAK may overlap the matched Cause bracket.

The score checks the absolute Cause bracket, the signed spread from
offset zero, and the HALT sample order around the independently
measured Cause bracket. The #1025 timing and contrast checks retain
their original bands. [Console qualification](qualification/rsp-execution.md#dma-idle-rsp-release-phase)
[Raw result format](results.md#text)

### DMA-idle BREAK and branch loop length

ID 1030 uses #1029's cached Cause.IP2 observer at VI line 192
with the horizontal window empty. It sweeps the same eight
independently varied release offsets in both traversal directions.
The RSP executes immediate BREAK, or the same taken BNE body
for 1,024 or 2,048 iterations. Each loop count uses the same
instruction addresses and verifies its own checksum. The immediate
arm verifies the neighboring DMEM word was untouched.

The CPU checks BREAK, the terminal PC, the raw MI.SP edge, and the
single ACK. It compares each edge with offset zero and emits signed
differences between consecutive loop lengths at each common offset.
These three workloads distinguish a common release-to-interrupt
component from the timing accumulated in this particular branch loop.
The acceptance ranges apply to the tested observer and workloads.
[Console qualification](qualification/rsp-execution.md#dma-idle-break-and-branch-loop-length)
[Raw result format](results.md#text)

### DMA-idle RSP loop and straight-line pacing

ID 1428 complements #1025 and
#1030 with a straight-line comparison. For 32, 128 or 256
iterations, it times three dynamically equal instruction bodies.
Each triplet decrements a counter, executes BNE or a register-only
instruction, and increments a second counter. The loop takes N−1
backward branches. The unrolled fallthrough uses always-false BNE
and the straight-line body uses ADDU in the same slot. The two
final counters, terminal PC and code/data guards witness execution.
Both branch forms exercise their delay slots.

SP DMA, scanout and other bus clients are idle. Only SP is
unmasked at MI and CPU exception delivery is disabled. The
CPU polls cached CP0 Count/Cause between release and IP2,
then records raw MI.SP, SIG0/SIG1, HALT/BROKE, and the ACK.
The decoder retains per-visit signed timing and length slopes
independently of the functional checks.

```sh
# USB commands on accu64.z64: RUN 1428, then RAW 1428
python3 -B tools/check_rsp_scalar_pacing.py report.bin \
    --reference cold-a.bin --reference cold-b.bin --check-timing
```

[Console qualification](qualification/rsp-execution.md#dma-idle-rsp-loop-and-straight-line-pacing)

### SP DMA_BUSY poll trains and single taps

#2410 SBT1 uses the RLD1/PCR1 worker with the original five-instruction
BUSY loop as an anchor. The RSP offers a 72-byte transfer from the primed
physical page at `0x522840` to DMEM `0x400`. A 64-byte transfer and a dry
RD_LEN NOP use the same installed code, source, and destination. The
CPU releases SP after a measured rising RI BANK edge, with H_START
closed, VI stopped after an empty vertical field, and DPC parked.
The only timed CPU data access is a warm cached read at `0x80422800`.
RI_LATENCY is read outside the window and left untouched.

The single-tap path jumps to a NOP runway immediately after the same
RD_LEN instruction at `0x5d8`. Its final sample at `0x784` reads either
SP_DMA_BUSY or the last DMEM word in separate visits. The NOP-only
predecessor runs at the same PCs as one BUSY read four, five, or six
slots earlier and two reads ten and five slots earlier. In the branch
comparison, a branch uses the preceding BUSY result or an always-ready
operand. Both branch paths execute the same subsequent PCs. At `0x788`,
the RSP asserts a sticky interrupt immediately after the final tap. The
CPU brackets this mark with Cause.IP2 and its interrupts disabled. The
guest retains the preceding and final values, then verifies the complete
settled payload, cursor, DMEM guards and IRQ acknowledgment after the
window. Both observers restore the worker's saved scalar registers and
return to the original BREAK at `0x63c`. Cleanup verifies the restored
SP PC, MI mask and VI settings.

The [RSP Programmer's Guide, pp. 88 and 96](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=88)
describes the read-only BUSY register and single-ported local memory.
[MRH2](rdp.md#paired-busy-and-tail-publication-for-72-byte-sp-reads)
and [RLD1](memory.md#rld1-ri_latency-and-one-sp-dma) give the independent
one-shot and loop references. The reported cut is the scheduled slot
after RD_LEN. The marker bounds the observation with its actual stalls,
while its exact instruction issue clock remains unresolved.

Default runs the complete reciprocal matrix. `RUN 2410` repeats it,
and `RAW 2410` exports the most recent packet. The decoder retains
paired signed marker differences and labels the release and CPU opening
overlaps.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sbt1.z64 2410 0
python3 -B tools/check_sp_busy_train.py --check mailbox.bin
```

[Original-console qualification](qualification/rsp-dma.md#sbt1-sp-dma_busy-poll-trains)

#### Last CPU prime and SP publication

#2411 SBQ1 runs the SBT1 worker with six final CPU prime treatments.
The CPU reads or stores the same value at physical `0x522840`, `0x522040`,
or `0x722840`. The first address is the DMA source. The second moves
one 2 KiB page within the same 1 MiB address region. The third moves to
another region with the same low 21 address bits. The test keeps the
actual device and bank mapping open.

The CPU sets the final prime at a fixed Count age from the rising RI
BANK witness and brackets both the CPU access and HALT release. It
warms the bank snapshot's cache line inside the installed sampler
before acquiring the edge. The CPU release and resident read PCs, the
RSP offer, tap and marker PCs, and the stopped-VI and parked-DPC setup
match SBT1. The final prime at `0x801ea290` and its dependent instruction
or SYNC occupy fixed slots. The CPU-side write bracket measures the
store instruction and SYNC. It leaves external write publication
open. RI_LATENCY remains untouched.

The dry, 64-byte and 72-byte loop anchors and the independent BUSY and
terminal-word taps share the same guarded transfer. Single 72-byte
taps cover slots 20–30. Five-slot predecessors cover both source-row
transitions and later cuts through slot 26. The raw packet keeps the
last prime address, operation and both Count stamps for every visit.
The ROM grades the sampled state, loop count, matched prime and
release apertures and marker timing.
[RSP Programmer's Guide, pp. 88 and 96](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=88)

Use `RUN 2411` and `RAW 2411` for the Default case.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sbq1.z64 2411
python3 -B tools/check_sp_busy_train.py --check mailbox.bin
```

[SBQ1 console qualification](qualification/rsp-dma.md#last-cpu-prime-and-sp-publication)

### Ordinary DMA prefix to BREAK

ID 1027 runs one program with 24 pairs of short RSP-issued descriptors.
Each descriptor has four 16-byte rows with a 16-byte RDRAM skip and
its own DMEM and RDRAM slot. The no-DMA control substitutes NOPs at the
two length writes. Read-only, write-only and mixed serial arms wait for
BUSY to clear before each offer. The mixed FIFO arm waits for FULL
before both offers, so each command can queue behind an active transfer.
All arms drain before the same terminal BREAK. The scratch word at
DMEM FC0 has the same synthetic guard value throughout.

Each arm starts at VI half-line 192 with scanout blanked. The CPU
warms the observer in I-cache, masks interrupt dispatch, and leaves
only SP unmasked at MI. Between HALT release and the first CP0 Cause
IP2 observation, the observer reads CP0 registers exclusively. It
then samples raw MI, HALT/BROKE, both DMA cursors and LENs, and confirms
the ACK. The RSP reports asserted BUSY or FULL samples before offers,
BUSY samples during final drain, and FULL observations after second offers.
The CPU verifies the descriptor walk, every DMEM and RDRAM payload
word and the guards, including the skipped RDRAM gaps. Each arm runs
four times. Completion and signed Count contrasts are reported
separately from the functional checks.
[Raw result format](results.md#text)

### Serial 512-byte SP DMA rounds

ID 1038 reuses #1154's original RSP program. Each of 1,024 rounds
issues two aligned 512-byte single-row descriptors and waits for
each to drain. The matched no-DMA arm replaces both length
writes with NOPs. Read/read and read/write arms each use two
within-page RDRAM placements and a split after 256 bytes of both
descriptors. All arms use the same local buffer and run with the
RDP, AI and scanout idle. The test matches the NTSC line period for a
repeatable RDRAM refresh cadence, using 3155 for H_SYNC and both LEAP
periods on PAL. It restores the incoming timing on exit.

A separate single-descriptor launch provides CPU brackets for
SP release, first BUSY and first clear. The CPU observer warms its fixed
scratch image before release and holds the observations in registers
through the poll. Once it sees BUSY, it continues polling for clear
even if BREAK has become pending. The long launch polls
cached CP0 Cause for IP2 after one joint SP progress and cursor
snapshot at the +2,048 Count target. Raw MI.SP, HALT, BROKE, the
terminal cursor and both LEN aliases are retained at completion
with the ACK result. The guest checks every source, destination
and DMEM word and the adjoining guards. The seven arms run in
both orders. The NTSC result also grades the signed split-minus-in-page
and read/write-minus-read/read BREAK brackets.

[Console qualification](qualification/rsp-dma.md#serial-512-byte-sp-dma-rounds)

### RSP-side 512-byte DMA visibility

ID 1039 uses one RSP-issued 512-byte descriptor at the
in-page B or 256+256-byte seam address from #1038.
Read and write arms have the same local buffer. A matched
NOP leaves the two address writes and all observation
instructions in place. Two visits reverse the order of the
arm and delay combinations.

The guest varies the delay loop after the LEN slot while
keeping both BUSY instructions at the same PCs. The five
delays use 1, 17, 21, 24 and 47 loop iterations. With a delay
of N iterations, the two fixed reads occur at subsequent
instruction slots 3N+1 and 3N+4. The ordinary three-slot
BUSY polling loop then counts asserted reads, with one final
clear read to terminate it. The offsets describe the authored
instruction schedule. The reads sample visibility as seen by
the RSP.

The CPU uses the cached Cause/IP2 watcher for the separate
release-to-BREAK bracket, with one raw MI.SP sample and ACK
after completion. The guest verifies the RSP and CPU terminal
cursors, both CPU LEN aliases, all transferred words and
guards. Signed comparisons pair the in-page arms with the
NOP at the same delay, and each seam arm with the in-page
arm in its direction. The score checks the early asserted
wait counts, the late clear anchor, and the one-way BUSY
transition separately from the CPU BREAK intervals. The
trace retains each intermediate pair and wait count.

[Console qualification](qualification/rsp-dma.md#rsp-side-512-byte-dma-visibility)

### CPU access during RSP local-memory traffic

Does an unrelated CPU address replace an RSP load, suppress a store
or redirect DMA, as suggested by the
[N64brew single-port warning](https://n64brew.dev/wiki/Reality_Signal_Processor/Interface#DMEM_and_IMEM)?
Rows 2920–2926 test uncached, aligned CPU LW and SW. On the original
console the disjoint tags stayed separate. Matching addresses expose
the order in which the operations take effect. The results cover these
streams and transfer sizes. They cannot distinguish internal stalls
from arbitration, or establish what happens for every access width.

The [CPU worker](../src/sp/sp_collision_worker.S) warms its copied
image, loads the arguments, issues the launch store, executes 72 NOPs
and then the selected loop delay. A dependent access follows the first
tap. The worker takes a second tap and an independent STATUS sample,
then polls STATUS for HALT with DMA idle. No stack, sample buffer,
RDRAM or RI references intervene. The fixture stops VI after an empty
field. It saves both memory banks and, for resident programs, all
nonzero scalar registers.

#### Resident programs

Each delay group has eight visits. In order, CPU LW/SW pairs target
another word in the active bank at `0x900`, the other bank at `0x900`,
the second word of the first doubleword at `0x904`, and the matching
address. STATUS must show the RSP running on both sides. The program
must reach BREAK with the expected continuation PC. A live SP_PC
sample can depend on prior DMA, as in [SPC1](#cpu-sp_pc-reads-while-running-and-at-break).

* **2920** issues 31 consecutive scalar loads of DMEM `0x200`, each
  into a separate register. Only then does the RSP store the replies.
  A disjoint LW must return `24211000` on the CPU and `24210080` on
  every RSP load. A matching CPU SW must split the replies into an
  old prefix and a new suffix of `24210800`, both nonempty. Delays
  of 0, 3, 6 and 9 loop iterations must move the split later each
  time. The exact slot is diagnostic.
* **2921** issues 192 consecutive stores of `5a37` starting at DMEM
  `0x400`. Each destination starts with a distinct value so that a
  later store cannot hide a dropped one. At slot 55, CPU reads see
  the initial word for delays 0 and 17, and the RSP value for delays
  34 and 51. A CPU write to that slot survives only in the latter pair.
* **2922** executes 192 consecutive ADDIU increments. CPU accesses
  to the unrelated IMEM word must leave the sum at 192. The matching
  SW replaces increment 55 with an addition of 2048. The early pair
  yields 2239, the late pair 192, and both leave the patch in IMEM.

#### Halted RSP with DMA active

| Bank | RDRAM to SP | SP to RDRAM |
|---|---|---|
| DMEM | 2923 | 2924 |
| IMEM | 2925 | 2926 |

Each transfer covers local bytes `0x200–0x5ff`. Each group visits
`0x900`, its opposite-bank counterpart and `0x580` in the DMA range
with LW then SW. The second group adds four delay iterations and
addresses the other word of each doubleword. DMA_BUSY must be set
before every access, including the opposite-bank controls.

After LW, DMA_BUSY is clear. The load from an incoming destination
returns the transferred word. After SW, DMA_BUSY remains set and
STATUS shows IO_FULL even after SYNC. The CPU word wins in local
memory, while the outgoing transfer copies the original word.
The guest checks both terminal cursors, both LEN aliases, settled
STATUS, the entire DMA bank, the probed word, the RDRAM payload and
eight RDRAM guard words on each side. An emulator that completes DMA
instantly can get the bytes right and still fail the first tap.

#### Inspecting a collision

Use [WCK1](sp-ibist.md) with the row's RAW capture, for example
`python3 tools/decode_word_checks.py capture.bin --id 2920 --arm 7`.
Fields 0–4 give the two taps, STATUS, CPU data and completion STATUS.
The taps read STATUS for a resident program and DMA_BUSY for DMA.
CPU store data is diagnostic. Local readback checks the actual write.
For resident programs fields 5–11 cover the final PC, tags, guards
and patch. Fields 12–13 record the split check and prefix length.
Outputs begin at field 32. For DMA, fields 5–10 cover the cursors,
CPU word, lengths and settled status. Local word zero starts at
field 32 and the first RDRAM payload word at field 1132.


### CPU DMEM read during queued RSP DMA

ID 1040 compares an RSP-issued 2,048-byte incoming DMEM
transfer on its own and with 256 queued 512-byte successors.
The RSP uses the pending slot whenever FULL clears. A no-DMA
arm and the two DMA arms all execute the same tail before BREAK.
The longer first row provides a stable early BUSY window.
The successors use the same local starting address and a
separately patterned RDRAM source.

The CPU launches fresh for each read. The shared local-port grant
sampler warms its fixed scratch image from inside the routine before
releasing the RSP. It combines the launch, Count wait and register
observations in that image. The early and late reads target the
+128 and +2,048 Count checkpoints with the sampler's measured
opening offset. A dependent integer instruction consumes the load
inside the aperture. The two Count reads, load and dependent
instruction occupy the first half of a 32-byte instruction-cache
line. The sampler keeps both STATUS brackets and the load result in
registers until all three reads finish. The post-load STATUS and
Cause.IP2 show whether DMA and RSP work continue. The guest counts
successor offers still to be issued and polls Cause for a separate
BREAK bracket before raw MI.SP acknowledgement.

The score separates the DMEM read duration, BUSY/FULL and
return-before-BREAK behavior from final payload, address and
interrupt checks. The no-DMA aperture allows 8–40 Count and
uses the same observer as the DMA arms. A cold direct boot
recorded 38 Count with the RSP running and DMA idle.
The paired visits reverse
both checkpoint and arm order. Scanout, AI and the DPC are idle.

[Raw report format](results.md#text) ·
[Console qualification](qualification/rsp-dma.md#cpu-dmem-read-during-queued-rsp-dma)

### CPU local-port grants during a continuous DMA train

`RUN 1040 00000001` and `RAW 1040` select DLG1. The ordinary
two-cut #1040 remains the Default holdout. DLG1 keeps the
2,048-byte primary and the 256 queued 512-byte successors
at local DMEM `0x400`. The original worker runs from IMEM
`0x520`. The primary RDRAM source is `0x279000` and the
successor source is `0x27a000`. The dry and isolated arms
retain the same release and sampling schedule.

The sampler is copied to cached `0x801a6000` and warms the
complete instruction image before releasing HALT. Every
visitor uses the Count/LW/dependent/Count body at the same
PC. The two STATUS brackets and Cause sample stay in registers
until the aperture closes. Independent visits read the
successor-offer counter at `0x318`, the untouched guard at
`0xc00`, the payload at `0x478` or `0x400`, or the source
cursor. The cursor uses a separate visit so its MMIO response
cannot shift the measured DMEM load. The initial parcel, first
handoff and steady cuts retain the realized Count openings
and returns. A tagged steady control alternates between
`0x27a000` and `0x27a400` with one additional RSP instruction
after each enqueue. It makes successive payload writes
distinguishable. Its matched cursor and timing observations
remain separate from the unmodified worker.

VI crosses an empty field and stops before measurement. The
guest checks quiet AI, PI, SI and DPC, masks CPU interrupt
delivery, and samples RI outside the active window. BREAK,
terminal SP cursor/LEN, every settled word, adjacent guards
and raw MI.SP/ACK are checked after each visit. The ROM grades
progress and untouched-word load duration in Count at the
qualified early, handoff and steady cuts. Payload taps retain
the observed word and its read bracket, which can include
time waiting for the local port.

Use [the DLG1 decoder](../tools/check_rsp_dmem_grant.py) for
the independent status, data and signed timing records.

### CPU DMEM read at DMA ownership rollover

ID 1043 uses a page-aligned 2 KiB incoming DMA from RDRAM to DMEM.
The RSP queues one 512-byte incoming successor at the same DMEM
start, from a distinct patterned source. It waits for BUSY to clear
and executes a common scalar tail before BREAK. The idle and
single-owner controls use the same code with unused RD_LEN writes
replaced by NOPs. Each run verifies all 2 KiB of terminal DMEM and
both outside guards.

Each visit first measures promotion without a CPU DMEM load. It
brackets the last primary source cursor seen with BUSY/FULL and the
first successor source cursor. The paired snapshots retain local
progress and LEN separately. Around that
reference, the guest visits closely spaced target Counts plus
early and settled controls. At each queued target one launch
executes a single uncached LW of the first overlapping word and
a dependent consume between Count reads. A separate launch takes
a cursor sample at the target. The CPU takes SP_STATUS readings
outside the timed LW, and the load arm samples the cursor only
after the LW returns. Raw MI.SP and the cached Cause.IP2 BREAK
bracket are checked independently. The next visit reverses target
order and which member of a pair runs first.

The score requires the primary word at the early anchor and the
successor word at the settled anchor. Each visit must include a
primary-word load that takes longer than the idle read, with
BUSY/FULL before the load and BUSY after it. Either exact
word is accepted at intermediate phases.

The two payloads identify the bytes returned to the CPU. The
signed intervals compare the load's issue and return brackets
with the separate promotion reference. They retain the effect
of the observer and boot-to-boot spread. A bracket from one
launch cannot identify the granting owner in another launch.
The sustained successor-chain probe remains ID 1040.

[Raw report format](results.md#text) ·
[Console qualification](qualification/rsp-dma.md#cpu-dmem-read-at-dma-ownership-rollover)

### Single-row DMA page splits

ID 1028 launches an RSP program that offers the same single-row read
once or 32 times. A matched control replaces the only RD_LEN write
with NOP. The destination is fixed and the RSP waits for BUSY to
clear after each offer before taking the common BREAK path.

Two private 2 KiB page pairs have independently tagged sources.
Per pair, the test samples 16 and 64 bytes within a page and four
320-byte starts. The two crossing starts split after 256 and 160
bytes. Each has a within-page control with the same low seven
address bits. All addresses are eight-byte aligned. The second pass
reverses the trial order. The CPU verifies the completed iteration
count, both LENs, terminal cursors, every DMEM word outside the two
RSP result slots, and the entire source page pair.

Each arm uses line 192 with the horizontal scanout window empty,
AI_LEN zero and DPC drained. The CPU uses the cached Count and Cause
observer from #1027 with only SP unmasked at MI. Timing starts at
the Count read before HALT release. Raw MI.SP and SP_STATUS are
checked at BREAK, then one ACK must clear MI.SP and Cause.IP2.

The test scores absolute timing, the within-page alignment comparison,
and both page-split contrasts at 32 repeats. It retains the signed
one-read differences, where the 256-byte split can overlap the
observer bracket. The timing bounds describe this schedule and tested
addresses. The fixture keeps other bus traffic idle.
[Console qualification](qualification/rsp-dma.md#single-row-rsp-dma-page-splits)
[Raw result format](results.md#text)
[Qualification](qualification/rsp-execution.md#ordinary-rsp-dma-prefix)

### Single-row DMA page seam

ID 1031 uses #1028's RSP loop without changing its instruction
sequence or DMEM destination. The three arms use NOP in the
RD_LEN slot, a 320-byte in-page read, and a 320-byte read whose
last 64 bytes cross a 2 KiB boundary. Both reads can use the same
128 + 128 + 64 byte parcels. The addresses have the same
sub-line alignment, with two private page pairs and reverse order
on the second pass.

A cached Cause.IP2 observer records the 32-iteration BREAK
interval without any active SP MMIO reads. Separate one-iteration
launches make a single SP snapshot at each of five offsets.
They read DRAM_ADDR, STATUS, MEM_ADDR, both LENs and DRAM_ADDR
again. The initial DRAM read, STATUS and end of snapshot are
bracketed in CPU Count. The two DRAM reads can straddle cursor
publication. The MEM_ADDR value has its own place in that ordered
sequence. A later cached Cause poll completes the interrupt bracket.

The quiet completion arms score the positive split cost against
the same in-page workload. The snapshots score intermediate
progress and cursor consistency across the serial reads. The
raw observations retain the sampled status and residuals, even
when the sample spans completion. All arms check the payload,
guards, BREAK and ACK. [Console qualification](qualification/rsp-dma.md#single-row-rsp-dma-page-seam)
[Raw result format](results.md#text)

### Scheduler timing with scratch data at DMEM FC0

ID 392 starts both arms at the same VI line with DMEM FC0 set to 2.
The same RSP program issues an eight-byte DMA, then stores either 2
or `01600160` to FC0 and executes 8,192 iterations of an independent
scalar loop. The program uses a separate input word to select the
value to store and never reads FC0. Each arm checks the final FC0
word, loop checksum, DMA payload and both terminal cursors.

The CPU sets a fixed blanked NTSC VI mode, brackets the release
write and polls raw MI.SP with CPU interrupt dispatch masked. The
sampler warms its fixed scratch code before aligning to VI_CURRENT
and keeps the release stamp and poll bounds in registers. It writes
the sample after the final MI.SP read so trace storage cannot delay
the next observation. The test verifies terminal BREAK and ACK and
reports the signed completion contrast for four pairs, with arm
order reversed on alternating pairs. This tests the effect of the
scratch word on the CPU-visible RSP completion under this schedule.
The absolute window is 30,650–30,850 Count in each arm. The paired
interval must fall within −96 to +96 Count.

### Queued write during a maximal IMEM read

ID 393 uses the 256 × 4,096-byte incoming IMEM geometry with an
aligned 4,088-byte gap between rows. Each row preserves the driver
and carries distinct filler. The RSP lets the CPU enter its polling
loop, starts the read, and queues a 2,048-byte write from upper IMEM
into a private RDRAM gap. The write must copy the corresponding
half of the final incoming row. The test checks all 4,096 final IMEM
bytes, the written payload and the destination guards.

The CPU brackets BUSY and both SP cursors before the queue and near
rows 4, 128 and 255, then captures FULL clearing with the successor
active and the terminal cursors after drain. The RSP independently
reports FULL after submitting the write. A DRAM sentinel remains
visible while the successor waits. DPC stays idle and CURRENT is
recorded at each checkpoint. CPU reads of SP DMEM are deferred until
DMA has drained.

The DMA and the later BREAK have separate witnesses. The RSP spins
after drain until the CPU requests BREAK through SIG0. The paired
trials change only INTR_BREAK. Raw MI.SP must stay clear through both
DMAs and the drained hold. BREAK raises MI.SP only in the enabled arm,
and CPU ACK clears it. The Count window for promotion through final
drain is 126,000–134,000. The promotion bracket, from the last
observed BUSY+FULL to the first busy successor sample, is at most
1,400 Count for this polling schedule.

### Eight-byte DMEM write behind a maximal IMEM read

ID 1044 uses the same 256 × 4,096-byte incoming IMEM geometry,
4,088-byte aligned skip and local address `13F0` as ID 393.
The RSP queues an outgoing transfer with local address zero,
`WR_LEN=0` and an aligned destination in the first private RDRAM
source gap. The incoming row code is identical in both arms.

After the offer, the RSP stores two values to DMEM addresses
zero and four. The control restores the original values and the
mutation arm replaces them. The RSP reads STATUS immediately
before and after the offer and again after both stores. CPU
samples while BUSY/FULL are set verify that the incoming source
and local cursors still describe the primary. The destination
reads share the same poll as the cursor and must retain both
sentinels while the write is pending. The mutation
arm requires the replacement words at service, with BUSY/FULL
observed after the RSP stores.

The CPU records the first changed word and first sample where
both words are changed. A separate successor-cursor bracket and
BUSY-clear bracket retain the MMIO and RDRAM sampling apertures.
A distinct active successor sample is recorded when the observer
catches it. The eight-byte response is short enough to complete
within a sample. The test verifies the final IMEM row, exact
outgoing words, surrounding guards, terminal addresses and LENs.

The RSP waits on SIG0. Raw MI.SP stays clear during the transfer,
publication and the drained hold. The CPU then requests BREAK,
samples raw MI.SP and terminal SP state, and acknowledges it.

The test shares the maximal-DMA family's contiguous 2 MiB arena.
A targeted run can report a setup skip if earlier retained traces
and display allocations leave too little contiguous memory.

[Raw report format](results.md#text) ·
[Console qualification](qualification/rsp-dma.md#eight-byte-dmem-write-behind-a-maximal-imem-read)

### Address writes while an outgoing DMA waits in the FIFO

The fixture runs a resident RSP program in upper IMEM.
It starts a 256-row incoming DMA with eight contiguous bytes per
row into lower IMEM. The RSP waits for FULL to clear, then sets
the source and destination. It confirms BUSY set and FULL clear
in its pre-offer snapshot and issues one eight-byte outgoing row
with `MTC0 SP_WR_LEN`.

After queue admission the RSP rewrites only `SP_MEM_ADDR`, only
`SP_DRAM_ADDR`, both, or neither. It leaves the length alone. Both
source directions run in every mode, starting at DMEM `0000` or
IMEM `1FF8` and offering the other bank on MEM rewrite. Four tagged
pairs identify the source independently of its published cursor.
Two guarded RDRAM windows identify which destination was used. The
physical result requires the original addresses from the length
offer to select both the source and destination.

RSP snapshots preserve STATUS, both addresses, and the two LEN reads
before the offer, after the offer, and after the rewrite. A separate
CPU aperture checks both RDRAM pairs if BUSY/FULL remains set
throughout. The RSP signals drain and waits at a gate so the CPU
can verify the exact IMEM payload, guard words, terminal cursors
and raw MI.SP before asking for BREAK. It then verifies BREAK and ACK.

```sh
# USB commands on accu64.z64: RUN 1426, then RAW 1426
python3 tools/check_sp_fifo_address.py report.bin --check --summary
```

Capture the USB packet through the shared console queue. Omit
`--summary` for every RSP and CPU snapshot, both output windows,
and separate mismatch fields for queue state, source, destination
and terminal cursors. Count brackets are telemetry.
[Console qualification](qualification/rsp-dma.md#queued-sp-dma-address-rewrites)

### Fixed-address timing across incoming IMEM row geometries

The fixture sends the same 2 KiB from RDRAM `022000`
to IMEM `1000` as 256×8, 32×64, 4×512, or one 2,048-byte row.
Skip is zero. The queued arm uses the address-rewrite cartridge's
eight-byte DMEM source at `0000` and destination at `021008`.
The read-only arm substitutes three NOPs at the outgoing
address and length writes. The RSP driver runs at `1800`, above
the incoming range. Four visits reverse geometry and queue
order and balance which CPU observer runs first.

Both arms wait for the incoming admission to leave FULL, save
the RSP status and cursor values before and after the offer
slots, and poll BUSY until drain. BREAK then provides a common
completion witness. The quiet CPU observer polls CP0 Cause
without SP MMIO during the wait. The other brackets each
SP_STATUS read and polls Cause. Only SP is unmasked in MI.
CPU interrupt delivery and VI scanout are disabled. The
observer records release, BUSY onset and clear when sampled,
first BUSY/FULL, and the IP2 bracket. It verifies raw MI.SP,
ACK, both LENs and cursors, all incoming words, and both
guarded destination windows.

```sh
# USB commands on accu64.z64: RUN 1440, then RAW 1440
python3 tools/check_sp_dma_rows.py report.bin --check --check-timing --summary
```

The ROM scores FIFO ownership, BREAK and ACK, terminal addresses
and LEN, incoming data, the queued write and guards. It also scores
the 256×8 completion interval and its matched contrast with the
single-row case. BUSY and IP2 are sampled separately. The independent
decoder can replay the checks and report every bracket and status word.
Version 2 samples Cause at the same 64-Count cadence in both observers.
The STATUS observer reads BUSY and FULL before the scheduled Cause
sample. The Cause-only arm supplies the matched control for that MMIO
traffic.
[Console qualification](qualification/rsp-dma.md#fixed-address-sp-dma-row-geometry)

### Incoming row restarts and RDRAM page turns

Test #2534 starts one RSP-issued read at a time. A resident RSP program
offers 33 or 97 rows of either 8 or 16 bytes, waits on its own BUSY
register and executes BREAK. The source starts at the same 2 KiB
boundary in expansion RDRAM. The destination has the same in-bank
offset in DMEM and IMEM, away from the RSP program and its data.
Rows are packed, spaced by 1,080 bytes, or spaced by 2,048 bytes.
Those layouts change pages 0, 16 or 32 times for 33 rows and 0, 50 or
96 times for 97 rows. Neither width crosses a page within a row.

The fixture crosses an empty NTSC field before stopping VI. It
completes the same eight-byte primer before every visit. The CPU
observes a rising RI BANK edge, waits the selected age, reads the
primer page once, and releases the RSP from cached scratch code.
Refresh stays enabled. A Cause-only visit measures the time to the
SP interrupt. A matched visit adds up to five bracketed reads of
`SP_DRAM_ADDR`. The interval ends before the next refresh
opportunity, and RI is sampled again after SP is idle. A control
replaces the RSP length write with NOP and verifies the primer
cursors remain published.

The ROM checks each visit's timing, BUSY and FULL, terminal Cause
and MI acknowledgment, both LEN aliases, final cursors, payload,
and guards. It compares the time for 64 additional rows, the
cost of spacing the rows across pages, and the effects of changing
local bank, width, or CPU observer. The reference for this fixture
is 9 Count ticks per packed row plus 15 master clocks per changed
page, with a separate launch-to-notification allowance. The RSP
poll count is recorded as a local observation. It can change with
the bank or width while the transfer completion time stays close.

Default measures both visit orders. Parameter `1` sweeps both
refresh ages and all six CPU launch phases.

```sh
# USB commands on accu64.z64: RUN 2534 1, then RAW 2534
python3 tools/check_sp_row_cadence.py raw.bin
python3 tools/check_sp_row_cadence.py mailbox.bin --check
```

[Console qualification](qualification/rsp-dma.md#src1-incoming-row-cadence)

### Source cursor and final-word publication

Test #2535 sends two 8- or 16-byte rows from expansion RDRAM into DMEM.
An RSP routine resident in IMEM writes the three DMA registers, polls
BUSY, and executes BREAK. The packed and page-turning variants share
the first-row address, local addresses and code. The page-turning
variant starts its second row exactly 2 KiB after the first. A fixed
eight-byte DMA primer supplies a known idle cursor. An uncached read
reopens that same source page before the timed RSP release.

An empty NTSC field precedes VI disable. The cached CPU sampler brackets
a rising BANK edge, then releases the RSP at a chosen age and launch
phase. Each visit takes one timed CPU read of `SP_DRAM_ADDR`, the final
DMEM word, or `SP_STATUS`. The read is bracketed through consumption.
It can wait for the local port, so the first final word returned by a
read gives an observation window for that access. Separate Cause-only
visits give the undisturbed completion interval. A no-offer control
keeps the primer cursor and leaves the destination guards visible.

The ROM checks the sampled cursor and status plateaus, matched local
read stalls, terminal Cause and acknowledgment, LEN aliases, and all
payload and guard words. The dense sweeps place a read at one-Count
intervals across all six launch phases. The refresh sweep adds a
before-edge control, a launch during the next refresh opportunity,
and an after-edge control with unchanged geometry. It scores the
well-separated cursor, BUSY, and local-read cuts. Boundary ages retain
the changing timing and cursor as observations. RI reads occur before
release and after the BREAK interrupt.

The RSP guide describes the DMA descriptor and the BUSY completion
witness. The sampled intervals characterize CPU-visible publication.
[RSP Programmer's Guide, pp. 83–88 and 96–97](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=83)
· [VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

```sh
# USB commands: RUN 2535 1 (cursor), RUN 2535 2 (final word and BUSY),
# or RUN 2535 3 (refresh). Read the packet with RAW 2535.
python3 tools/check_sp_row_cursor.py raw.bin
python3 tools/check_sp_row_cursor.py mailbox.bin --check
```

[Console qualification](qualification/rsp-dma.md#scu1-source-cursor-and-refresh)

### SP read observers during packed incoming rows

SOC1 (#2537) runs one resident RSP worker at PC `0x100`. It reads
97 packed eight-byte rows from physical `0x540000` into DMEM or
IMEM at bank offset `0x800`. The other axis inserts four scalar
NOPs between successive RSP BUSY polls by changing the loop-back
target. The length offer and the BUSY read PCs stay fixed.

After VI crosses an empty field and stops, a rising RI BANK edge
anchors the CPU launch. The CPU primes the source page and uses
the same warmed load slot for SP_STATUS, SP_DRAM_ADDR, or MI_INTR.
A register-only instruction occupies that slot in the Cause-only
arm. The programmed reads move by 0, 3, and 6 Count within the
64-Count cadence. CPU Cause uses the same schedule in each matched
group. The recorder retains every actual Count aperture, Cause
value, and read word in prewarmed cache lines. The closing RI
sample follows the first asserted Cause and precedes report copying.

The result row scores the RSP poll counts and signed observer
contrasts separately from the Count brackets. It also checks the
realized launch match, both local banks and guards, terminal SP
registers, BREAK, and MI.SP ACK. Default runs the full matrix in
reciprocal order at raw Count launch phases 2 and 4. `RUN 2537 1` runs that
matrix explicitly and `RUN 2537 2` starts in reverse order.
Use `python3 -B tools/check_sp_row_observer.py packet.bin --check`
to decode a raw export or cold mailbox.
[VR4300 Count and Cause registers, §§6.3.3 and 6.3.6](https://datasheets.chipdb.org/NEC/Vr-Series/Vr43xx/U10504EJ7V0UMJ1.pdf#page=164) ·
[Console qualification](qualification/rsp-dma.md#soc1-packed-sp-row-observer-cadence)

### CPU register replies during halted SP DMA

Test #2538 issues one 24×128-byte descriptor from the CPU while the
RSP stays halted. It compares RDRAM-to-DMEM and DMEM-to-RDRAM
transfers with a dry arm in which the length store is a NOP.
The source starts on a 2 KiB boundary in expansion RAM and the
DMEM range leaves space for guards. A fixed eight-byte primer
establishes the last published idle cursor for the dry arm.

After crossing an empty NTSC field, the fixture stops VI. A warmed
CPU sampler witnesses a rising RI BANK edge, waits a fixed age,
opens the first DRAM page and launches the descriptor. Separate
visits read SP_STATUS, SP_DRAM_ADDR or MI_INTR. A same-schedule
parked visit takes the Count stamps without issuing those device
reads. The fast train has nine slots 24 Count apart and the sparse
train has three slots 96 Count apart. Both cover the same span.
The packet records the actual bracket of every read, through load
consumption.

A common STATUS observer starts after the train and retains its
last BUSY and first idle brackets. Parameter `2` repeats the same
train across a sweep of the first terminal STATUS read, before any
terminal polling can influence the sampled BUSY state. The ROM
grades the read widths and matched parked comparisons as well as
the completion intervals. It independently checks final cursors,
both LEN aliases, HALT, BUSY, FULL, interrupt state, payload words
on both buses and the guards. RI is sampled before launch and
after idle.

Default uses two release phases. Parameter `1` sweeps all six
release phases and two train openings. The experiment measures the
register reply cost and the reciprocal change in the visible DMA
tail. The timing leaves the internal reply path
unresolved.

[RSP Programmer's Guide, pp. 83–85 and 94–97](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=83)
· [VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

```sh
# USB commands: RUN 2538 1 (train) or RUN 2538 2 (terminal sweep), then RAW 2538.
python3 tools/check_sp_register_reply.py raw.bin
python3 tools/check_sp_register_reply.py mailbox.bin --check
```

[Console qualification](qualification/rsp-dma.md#srr1-register-replies-during-halted-sp-dma)

### RSP instruction placement during packed DMA

IFL1 (#2539) reuses SOC1's Cause-only CPU sampler, source page
`0x540000`, quiet VI, and raw Count launch phases 2 and 4. A
resident worker issues 97 packed rows of eight or sixteen bytes to
bank offset `0x800` in DMEM or IMEM. The worker moves in its
entirety from PC `0x100` to `0x104`. Relative branch encoding,
the dynamic instructions, and the DMA destination are shared by
each placement pair. The payload is disjoint from the worker.

The first BUSY poll follows five scalar slots after the length
offer in every arm. Changing the loop-back target varies the later
padding from zero through five slots. A separate pair swaps two
independent counter updates to between the BUSY MFC0 and its
dependent branch. The two schedules balance the dynamic instructions
in the repeated loop and along the terminal path.

The ROM scores each poll count, the phase-matched IRQ bounds, the
CPU cadence, terminal registers, and both guarded local banks.
Default runs all eight-byte layouts and the sixteen-byte pad-zero
and pad-four controls. `RUN 2539 1` and `RUN 2539 2` run the full
matrix with opposite starting orders. Use
`python3 -B tools/check_sp_imem_fetch_alignment.py packet.bin --check`
to decode a raw export or cold mailbox.
[SGI RSP Programmer's Guide, Table 4-1](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=82) ·
[Console qualification](qualification/rsp-dma.md#ifl1-rsp-issue-during-packed-reads)

### Fixed-work RSP register reads during packed DMA

FWR1 (#2540) reuses the IFL1 source page, SOC1 release path, raw
Count phase 2, and quiet VI setup. The resident worker requests
97 packed rows of eight or sixteen bytes into either local bank.
The dry arm stages the same addresses and substitutes a NOP for
the length offer.

The RSP always executes 64 iterations before BREAK. At a common
instruction address it reads DMA_BUSY, reads SP_DRAM_ADDR, or
uses a scalar OR. The following dependent branch has the same
outcome in each arm. The two return cadences use two or three
scalar padding slots for the register reads. The scalar control
adds two ordinary slots to match their dry issue rate. Initial
padding varies independently of repeat padding, so the first
register sample moves across the row cadence while the read and
offer PCs stay fixed.

The CPU brackets its last negative and first positive Cause.IP2
samples with Count. The common final RSP BUSY read and a separate
CPU STATUS read after IP2 witness an active transfer at BREAK.
The test checks both guarded banks, both terminal LEN registers,
and IRQ ACK after drain. RI is sampled before launch and after
drain.

Default covers initial offsets 0 and 6 in both banks.
`RUN 2540 1` and `RUN 2540 2` cover offsets 0 through 11
with opposite starting orders. Use
`python3 -B tools/check_sp_fixed_work_register.py packet.bin --check`
to decode the raw packet and signed timing brackets.
[SGI RSP Programmer's Guide, issue rules and Table 4-1](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=43) ·
[VR4300 Count and Cause registers](https://datasheets.chipdb.org/NEC/Vr-Series/Vr43xx/U10504EJ7V0UMJ1.pdf#page=164) ·
[Console qualification](qualification/rsp-dma.md#fwr1-fixed-work-register-turn)

### CPU-owned IMEM primary with an incoming DMEM successor

ID 1429 starts the same 2 KiB aligned
IMEM transfer from the CPU in four row geometries. The released
RSP offers two 32-byte DMEM rows with a 16-byte source gap.
The gap gives the successor a distinct terminal LEN from the
primary. A matched arm replaces the SP address and LEN offers
with NOPs. One observer polls cached CPU Cause for BREAK. The
other first brackets a single uncached IMEM LW and its dependent
consume, then polls Cause. Both use the same RSP instruction
schedule, source layout and quiet device setup.

The RSP logs BUSY, FULL, both cursors and both LEN aliases on
either side of its offer. These reads are sequential. The
decoder grades pre-offer ownership and immediate admission
separately, and retains the later cursor sample as telemetry.
The CPU checks the terminal cursors and length aliases, both
payloads, guards, BREAK, raw MI.SP, Cause.IP2 and ACK. Signed
Count measurements and paired differences remain independent
of functional scoring.

```sh
# USB commands on accu64.z64: RUN 1429, then RAW 1429
python3 tools/check_sp_cpu_queue.py report.bin --check \
    --reference cold-a/report.bin --reference cold-b/report.bin
```

[Console qualification](qualification/rsp-dma.md#cpu-primary-imem-dma-with-an-incoming-dmem-successor)


### Incoming SP DMA addresses while FULL

ID 1430 uses the CPU-issued 256×8
IMEM primary and the two observers from the CPU-owned queue
fixture. The RSP queues one 64-byte incoming DMEM transfer,
then makes no writes, rewrites both addresses, or rewrites both
addresses and offers a third eight-byte read. The three arms
use the same instruction slots and run in reciprocal order
under each observer.

The packet retains RSP BUSY/FULL, cursors and both LEN aliases
before the offer and on each side of the rewrite slots. The
CPU checks both 64-byte windows and guards after drain. It
retags both sources, then writes `RD_LEN` alone. The first two
words must change in the original DMEM window and the rest
must retain their original tags. The third window must retain
its sentinel throughout. BREAK, raw MI.SP, Cause.IP2 and ACK
have independent checks. The release, read and reload Count
samples and signed contrasts are telemetry.

```sh
# USB commands on accu64.z64: RUN 1430, then RAW 1430
python3 tools/check_sp_incoming_full.py report.bin --check
```

[Console qualification](qualification/rsp-dma.md#incoming-sp-dma-address-staging-while-full) ·
[Outgoing address rewrites](#address-writes-while-an-outgoing-dma-waits-in-the-fifo)


### Wrapping IMEM DMA at paired refresh phases

ID 1045 shares #1044's maximal read and post-offer replacement
program, RDRAM arena, address geometry, and CPU polling body.
The same eight-byte successor is queued in every visit. The
case pairs two HALT release offsets, 256 and 1,536 Count after
a sampled `RI_REFRESH.BANK` transition. It repeats each BANK
polarity in both visit orders. VI stays stopped with its timing
registers intact. Refresh stays enabled at the inherited interval.

Both visits make the same last RI read before the cached
settling wait and retain its Count bracket. The observer then
samples the same row 4, 128, and 250 source/local cursor tuples
with BUSY and FULL set, and still reads both uncached destination
words at the same point in the polling loop. The observer uses
prepared source-address ranges for these three witnesses. Each
visit must return all three in one capture. The primary and
successor transfer, outgoing data and guards, and independent
BREAK use the same checks as #1044.

The row times bracket CPU samples inside each row. Count and
byte intervals between the samples give bounds on segment
throughput. The score checks the phase witness, VI state, DMA
and event witnesses. Signed phase contrasts are diagnostic.
#393 remains the separate queued 2 KiB IMEM-source write.

[Raw report format](results.md#text) ·
[Console qualification](qualification/rsp-dma.md#wrapping-imem-dma-at-paired-refresh-phases)

### RSP cursor at the queued write offer

ID 396 compares an equal-PC, NOP-padded RSP control with two cursor-sampling
arms. All three use the same 256-row wrapping IMEM read, taken loop and
queued 2 KiB write. The companion samples `SP_DRAM_ADDR` immediately before
`MTC0 SP_WR_LEN` and publishes that scalar to DMEM after both DMAs drain.
The CPU reads DMEM after the terminal cursor witness. The control replaces
only the cursor read and its publication with NOPs; an on-console comparison
checks every program word and both instruction positions.

Preparation crosses a vertically empty field to clear inherited fetch state.
A warmed assembly observer starts each arm at VI halfline 192, then stops VI
before releasing SP. It performs no RAM accesses from SP release through +12,000 Count.
The control and polling arm repeatedly read SP_STATUS, SP_DRAM_ADDR and
MI_INTR with a constant instruction body. The wait arm reads Count alone.
Every arm then checks BUSY/FULL and SIG1, which the RSP sets after issuing
WR_LEN. This confirms the cursor was latched before the CPU writes its trace.
Refresh remains enabled; RI is sampled only before launch and after drain.
The source is 16 bytes past a 1 MiB-aligned allocation.

Polling accepts 25,888–26,528 payload bytes; Count-only waiting accepts
26,144–26,528. These include 128 bytes of margin around measured envelopes
of 26,016–26,400 and 26,272–26,400 respectively. The signed contrast,
wait minus poll, accepts −384 to +640, covering independent arm endpoints.
The prior shared absolute band was 23,552–27,136, with contrast −256 to
+2,048 under the older C observer.
[Controls and retained receipts](imem-cursor.md)

After capture, the C collector follows actual source-row positions, checks
successor promotion, payload, guards, terminal state and IRQ ordering, and
retains a 20 ms timeout. Its cache placement can affect later DMA bandwidth;
396 does not reuse ID 393's fixed completion-time band. ID 393 retains its
original timing checks. Receipts preserve the actual drain time separately.

#### Counted loop and halted incoming IMEM progress

`RUN 396 00000004` selects IMT1. It uses the #396 worker's
2,048-iteration prelude, RD_LEN offer at `0x548`, and counted
loop at `0x550`. The incoming transfer uses source `0x400010`,
256 wrapping 4 KiB rows and a 4,088-byte skip. The loop runs
128 or 256 iterations with the same instructions and addresses.
The no-DMA arms replace RD_LEN and WR_LEN with NOPs.

The loop endpoint sets MI.SP at `0x55c` before the cursor latch
and the outgoing 2 KiB WR_LEN offer. The RSP keeps the cursor
and final scalar counter in registers until drain. One CPU
visit waits until the common handoff using Count alone. Another
brackets the endpoint using Cause.IP2, with CPU delivery
disabled and MI masked to SP, then waits to the same handoff.
The guest checks the outgoing words and guards, DMA_FULL,
successor promotion, terminal addresses, BREAK and ACK. The
marker is the CPU-visible interrupt, which includes its
publication delay.

Independent halted visits execute the same RSP-origin RD_LEN
and HALT at the loop setup slot. Each visit takes one
SP_DRAM_ADDR sample at a fixed Count age, with no earlier SP
polling. All arms align to halfline 192 after an empty field
and stop VI before release. RI is sampled before launch and
after drain. The original #396 poll/wait score and #398 work
profiles remain controls.
[Packet and decoder](results.md#imt1-incoming-imem-loop-and-halted-cursor)

#### Retirement under the ID 396 IMEM transfer

ID 398 is the retirement companion to ID 396. It crosses a field
with an empty VI vertical window, then aligns each trial to
half-line 192 and stops VI before releasing the RSP. All arms use
the same RSP entry and primary RD_LEN instruction at IMEM `520`
and `548`, a wrapping read of 256 × 4096 bytes from physical
`0x400000` with a 4088-byte source skip, and the same queued 2 KiB
write. The test restores the prior VI configuration after the batch.

Before scoring, the stopped-VI case runs the taken early-poll arm
once at the same addresses used by the first measured trial.
The warm-up must pass the functional transfer and IRQ checks.
`IMEMRETIREWARM` retains the release phase, payload cursor in
bytes, FULL and drain timestamps, ACK and error bitmap. The
six paired timing comparisons use the following measured visits.

The taken arm runs 256 `ADDIU/BNE/NOP` groups with 255 taken
redirects. The straight-line arm runs 256 unrolled
`ADDIU/SLTU/NOP` groups. Both decrement r10 from 256 to zero and
consume the updated r10 in the next instruction. SLTU tests the
same nonzero predicate and writes spare r12, which ends at zero.
The taken arm preserves r12's seed `4A3C`. Both arms execute the
same exit jump and delay slot to a common offer tail. The long
stream crosses the IMEM wrap once. Every incoming row contains
the same instruction words at each executable address.

The idle arm halts soon after enqueueing the read. The CPU samples
HALT, BUSY and the source cursor, then releases the RSP at a target
of +8,500 Count. It preserves r10 and r12. A common entry cursor,
the r10/r12 witnesses and the pre-WR_LEN cursor are exported after
drain. The offer read is the last instruction before WR_LEN.

Each workload is paired with early SP MMIO polling and with
a Count-only wait through +12,000. Both idle trials include the
scheduled status/cursor read and release. The test records CPU
FULL and primary promotion brackets, successor drain, and raw
SP interrupt acknowledgement separately. Two active cursor samples
at +32,768 and +65,536 support a separate payload-rate measurement.
The CPU derives these deadlines in registers to avoid a D-cache
index conflict with the live FULL sample.
Each matched taken-minus-straight pair has a qualified range of
+1,024 to +3,328 payload bytes. Workload retirement, external
bandwidth and the CPU observer each have their own trace fields.

#### Retirement with VI running

IDs 1048 and 1049 run the same RSP programs, DMA geometry and CPU
observers as 398. Both configure the same fixed 320-pixel RGBA16
framebuffer and cross an empty field before enabling their windows.
ID 1048 leaves the vertical window empty with VI running. ID 1049
opens the visible window and leaves scanout running throughout the
transfer. The three cohorts launch at half-lines 96, 192 and 320.
Each cohort runs all three RSP workloads with both CPU observers.
`IMEMRETIREBEAM` reports the target half-line and the measured beam
position after the transfer. The test checks that the beam advances
and the transfer ends within the matched aperture.

Each row reports the minimum signed taken-minus-straight cursor
difference in bytes. The raw `IMEMRETIREPAIR` records retain all six
contrasts, and `IMEMRETIREBW` records the cursor samples for comparing
bandwidth. The variants check queueing, payload, cursor coherence and
interrupt acknowledgement. Their numeric contrasts are observations.

#### Same-address branch during wrapping IMEM DMA

ID 399 uses the same blanked AA0 geometry and maximal wrapping
read as ID 398. It releases the RSP at VI half-line 192 and pairs
2048 iterations of a conditional BNE with its preloaded source
register set to zero or one. BNE encodes offset 1, so the two outcomes
fetch the same delay slot and resume at PC+8. The redirect arm
changes the branch offset to 3. Its target has the same opcode
schedule and rejoins at the same loop branch. Distinct tags in
the target blocks and the iteration count verify the executed
path.

Each placement runs all three arms with and without the read.
The second placement shifts the body one word so BNE occupies
the opposite lane of its eight-byte instruction parcel. The
launch prelude and DMA submission PC are common to both lanes.
All incoming rows preserve the program words, with tagged
payload elsewhere for the terminal IMEM comparison.

Just before the common BREAK, the RSP brackets its own DRAM
cursor read with two BUSY reads and exports the three operands.
The CPU waits in cached code through +12,000 Count, takes one
SP status and cursor sample, and checks raw MI.SP at 96-Count
intervals. After observing MI.SP it takes a second SP sample,
verifies the halt and drain, checks the entire final IMEM
payload, and acknowledges the interrupt.

For each lane and DMA mode, the report gives signed taken
minus untaken and redirect minus same-address taken contrasts.
It retains the full CP0 Count interval and the signed payload
difference. Timing intervals and in-flight cursor contrasts
have independent validity bits. An interrupt already present
at the first sample or an RSP cursor read after DMA drain
remains visible in the individual arm.

The qualified taken-minus-untaken payload window is +8,192 to
+18,432 bytes. The redirect-minus-taken window is −3,072 to
+3,072 bytes. The complete taken-minus-untaken Count bracket
must fit +1,152 to +1,920 with DMA idle or +896 to +2,240
with DMA active. The corresponding redirect brackets must fit
±256 or ±384 Count.

### Fetch position and DPC offer before a queued write

ID 394 uses the same maximal wrapping read and queued IMEM write
as ID 393. The RSP waits for the incoming source cursor to pass
offset `600` in row 0. Both arms then call a three-instruction
slot with identical return code. The early slot at IMEM `080`
has been copied and loads list A. The late slot at `F00` still
contains its resident instruction and loads list B. Both inputs
are synthetic pointers to separate NOP/FullSync lists in the
same RDRAM source gap.

The RSP records BUSY and the source cursor around the instruction
fetch. It stores the fetched operand and the DPC END readback
before submitting the successor and checks FIFO occupancy
on either side of that request. The CPU records DPC CURRENT,
SP cursors and raw MI at the queued and drained checkpoints.
The chosen list must have drained and raised MI.DP by the
drained checkpoint. The CPU then requests the sole BREAK.
The raw MI.SP assertion and acknowledgement are checked while
MI.DP remains independently pending. The successor must also
copy the expected final-row words and preserve its guards.

The first queued checkpoint reports the signed DPC CURRENT offset
from the selected START and the raw DP and SP pending bits
individually. This shows whether the offered list has already run
while the DMA successor is queued. The observation uses the
existing CPU sample, masks unrelated pending bits including MI.VI,
and leaves the aggregate checks unchanged.

### Adjacent scalar producers at one IMEM boundary

ID 397 uses the same call site and two adjacent IMEM instructions at
`7FC` and `800` in every arm. Each instruction shifts the same
synthetic input of 1. The resident instructions produce `10/40`;
the copied instructions produce `20/80` (hexadecimal).
The first-row source cursor gates the call while a maximal wrapping
read is active. RSP reads of SP_DRAM_ADDR and DMA_BUSY before and
after the call preserve the active cursor bracket and both operands.

Far-early and far-late controls require the resident and copied
pairs respectively. The interior arms preserve both independently
observed values with no fixed transition cutoff. The driver combines
the operands into an offset for a bounded private NOP/FullSync list,
writes START and END, checks the END readback, and queues a tagged
IMEM write. The CPU captures the queued checkpoint and raw DP and
SP separately. The test checks that the selected range retired, the
successor drained with intact data and guards, and SP ACK left DP
pending.

### Fixed-layout first-fetch phase sweep

The phase sweep keeps the release code, producer call site,
incoming image and transfer descriptor fixed. The RSP varies when it
enters the common call site by jumping into a shared NOP sled. It reads
the two tagged operands from either the adjacent `7FC/800` slots or the
same-qword `7E8/7EC` slots. Reciprocal passes combine seventeen active
delays with no-DMA resident and fully drained controls in both layouts.

Around the first call, the RSP saves the operands, local and source
cursors, BUSY and FULL. The CPU brackets release, BREAK and drain in
Count and retains beam and SP register samples on either side of the
run. Final IMEM content and cursor checks are separate from the operand
checks. The expected phase bands apply to this standalone binary.
ID 397's existing acceptance is unchanged.

Build and check a captured binary report with

```sh
# USB commands on accu64.z64: RUN 1460, then RAW 1460
python3 tools/check_imem_first_fetch.py report.bin --check
```

[Physical qualification and emulator controls](qualification/rsp-execution.md#fixed-layout-first-fetch-phase-sweep)

### Self-overwriting IMEM wait loop

The probe calls the same IMEM word repeatedly while a
wrapping incoming DMA replaces it. The resident instruction reads
`SP_DMA_BUSY`. Its replacement returns a fixed scalar tag. A common
caller records the visit number and register samples immediately before
and after the last resident execution and the first tagged execution.
The source starts eight bytes before a 2 KiB boundary. The word that
overwrites the slot comes from the next boundary.

Four reciprocal visits sweep fourteen launch delays with DPC idle or
fetching an independent mapped fill list. No-DMA and fully drained runs
anchor the two instruction signatures. The CPU separately brackets
release, BREAK, DMA drain and raw DP in Count, and records SP and DPC
registers around the RSP interval. The checker verifies the controls,
live DMA and the mapped-fetch overlap, terminal data, and IRQ/ACK. It
preserves the observed execution distribution at each delay.

Build and check a captured binary report with

```sh
# USB commands on accu64.z64: RUN 1461, then RAW 1461
python3 tools/check_imem_wait_overwrite.py report.bin --check
```

[Physical qualification and emulator controls](qualification/rsp-execution.md#self-overwriting-imem-wait-loop)

## CPU I/O and SP_STATUS.IO_FULL

ID 1034 samples the read-only SP_STATUS bit 4 with the RSP
halted and SP DMA idle. It checks CPU access to SP PC,
IMEM and DMEM independently of RSP DMA and WatchLo.
The fixture saves the initial PC, two words from each SP
memory bank, and the status controls. It restores them
after the test. [SGI RSP Programmer’s Guide, SP_STATUS](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=85)

The access body always has four issue slots, with NOPs in
unused positions. The last slot is followed by either the
first status read, one NOP or SYNC. Another 0, 2, 8, 32 or
96 NOPs separate that point from the first read. Each
sequence takes four SP_STATUS readings and saves them
only after the last read. Count is sampled before the
access body and after each status read. Those timestamps
include access and observation cost, and bound observed
transitions without assigning a hidden device timestamp.

| Arm | CPU accesses in issue order |
| --- | --- |
| 0 | Idle |
| 1–2 | SP_STATUS reset mask or SP_PC write |
| 3–4 | One or two IMEM stores |
| 5–6 | PC then two IMEM stores, or two IMEM stores then PC |
| 7 | SP_STATUS reset, PC, two IMEM stores |
| 8–10 | PC read, two IMEM reads, or PC then two IMEM reads |
| 11–12 | Two DMEM stores or two DMEM reads |

Payload and readback independently verify the selected
accesses. Raw words distinguish IO_FULL from the DMA
flags. Each trial starts after a 256-Count settling
interval. A second settled read checks the final state.
The guest requires at least one first-read assertion over
four repeats in each unpadded schedule ending with an IMEM
store. The three later reads must be clear. The first read
must also be clear in the idle, register-only, read-only,
DMEM and IMEM-then-PC controls. Delayed first reads
after IMEM writes retain their observed variation.
[Result format](results.md#text) · [Console qualification](qualification/rsp-execution.md#sp-status-io_full-from-cpu-imem-stores)

## CPU-to-RSP cache publication

IDs 279–281 prime two adjacent 16-byte D-cache lines with private data.
The CPU stores to the low halfword of the first word, changing
`0x719435b2` to `0x71946a1d`. It reads KSEG1, KSEG0, and KSEG1 in
that order, then has the RSP issue a 16-byte DMA into DMEM. It repeats
the read bracket and DMA after a Hit Writeback D. CPU interrupts are
masked. Each read and the DMA payload are checked against exact values.
The assembly sequence uses registers and uncached readback throughout
the sampling window to keep unrelated cached data from evicting the
test line.
[CPU sequence](../src/cpu/cpu_rsp_cache.S) · [Setup and controls](../src/rsp/rsp.c)

| ID and arm | Before writeback (KSEG1 / KSEG0 / KSEG1 / DMA) | After writeback (KSEG1 / KSEG0 / KSEG1 / DMA) | KSEG0 after invalidate |
| --- | --- | --- | --- |
| 279 cached store, writeback of target | Old / New / Old / Old | New / New / New / New | New |
| 280 uncached store, writeback of target | New / Old / New / New | New / Old / New / New | New |
| 281 cached store, writeback of neighbor | Old / New / Old / Old | Old / New / Old / Old | Old |

Each DMA starts with cleared DMEM and must drain fully. The test also
checks the other three words, the neighboring line, terminal PC, both
DMA cursors and residual RD_LEN. The USB report includes the actual
words in each phase. [Raw report format](results.md#text)

| Failure bit | Meaning |
| --- | --- |
| 0–1 | RSP register save or DMA/drain failed |
| 2 | An initial word or the neighboring control differed |
| 3–5 | Before-writeback cached, first backing or DMA word differed, respectively |
| 6–8 | After-writeback cached, first backing or DMA word differed, respectively |
| 9 | A guard word in the copied line differed |
| 10 | Terminal PC, cursor or residual length differed |
| 11 | The invalidate/reload returned a different word |
| 12–13 | The second backing read differed before or after writeback, respectively |

The stock-game diagnostic read the same word after
`read_controller_inputs` in KSEG1, KSEG0, KSEG1 order. The N64 returned
`400c400c / 400c0000 / 400c400c` with SP DMA busy. Sealed Mupen v22
returned `400c0000` on all three reads with the same ROM and movie.
This confirms the CPU cache held the new word while the N64's backing
RAM held the old one. The synthetic test measures the DMA payload
separately with its own transfer. [Console qualification](qualification/rsp-dma.md#cpu-to-rsp-cache-publication)

### Cached halfword publication across a conflict

ID 1495 pairs a same-index
cached load with an equal-content load at the neighboring
index. Both use a cached `SH` to change the low halfword of
the same word. The CPU brackets the store, verifies that the
cached word changed while the uncached backing is old, and
reads the line through RSP-issued DMA on both sides of the
controlled load. The assembly keeps unrelated cached data
accesses outside that sequence.

The RSP waits for the 16-byte DMA to drain and executes BREAK
with interrupt-on-BREAK enabled in both phases. The CPU records
raw MI.SP, the subsequent payload and cursor observations, then
acknowledges it. A real Joybus INFO transaction precedes the
store. Its WR64B and RD64B issue, raw MI.SI and ACK brackets
are independent of the SP chronology. The fixture can run
with or without a responding controller.

```sh
# USB commands on accu64.z64: RUN 1495, then RAW 1495
python3 -B tools/check_sp_cache_conflict.py report.bin --json decoded.json
```

[Console qualification](qualification/rsp-dma.md#cached-halfword-publication-across-a-conflict)

#### One 320-byte refill across staged cache evictions

ID 1496 uses one RSP-issued,
single-row 320-byte read into DMEM `0380`. The CPU prepares
20 dirty 16-byte lines with older words still in backing
RDRAM. Six unrolled cached LWs to addresses 8 KiB away
conflict with the first six lines. The other 14 stay dirty
through the measured refill. The no-conflict control loads
equal tags at different indices. The fully published
control evicts all 20 lines before launching the same RSP
program and runs the same different-index loads.

The program sweeps 16 RSP delay lengths in reciprocal order.
The CPU brackets SP release and each dependent LW with Count.
The timed burst has no intervening stores or SP register reads.
The RSP sets one signal after RD_LEN and another after it reads
BUSY clear, then records its BUSY poll count and final cursors
before BREAK. After the load burst the CPU polls those signals
and raw MI.SP. A signal already high on the first poll has a
bound starting at release. The signal bounds describe the
strobes and carry the observer's polling slack. IRQ
acknowledgement and terminal CPU cursor reads are independent.

The packet retains all 80 copied words and the backing words
before and after each arm. The decoder identifies old and new
words individually, including any change within a 16-byte
line. It reports signed signal-minus-load, release-to-IRQ and
paired control intervals. The sweep check grades early old
data, mixed staged lines and late publication without fixing
each interior delay to a single pattern.

```sh
# USB commands on accu64.z64: RUN 1496, then RAW 1496
python3 -B tools/check_sp_cache_refill.py report.bin --check-sweep --json decoded.json
```

[Console qualification](qualification/rsp-dma.md#one-320-byte-refill-across-staged-cache-evictions)

##### Single-read refill apertures

ID 1497 repeats phase
indices 7–11 (72, 80, 88, 96 and 112 RSP delay iterations).
It keeps the donor, cache indices, RSP program and uninstrumented
no-conflict, overlap and fully published payload controls. It
also runs separate repetitions with one SP_STATUS, SP_DRAM_ADDR
or SP_RD_LEN read, or a register-only instruction at the same
slot. Each read has a Count bracket and no surrounding SYNC.
It can fall before the first LW, after any of the six LWs, or
after the burst at +464 or +544 Count from release. Actual
Count stamps preserve lateness if a preceding load runs long.
Both the phase and repetition orders reverse in the second visit.

The decoder reports issue and drain windows from separate
STATUS runs at the same phase, visit and CPU arm. The issue
window uses BUSY or the RSP's post-RD_LEN signal as the positive
witness. The drain window uses a BUSY sample followed in the
sweep by an issued, BUSY-clear sample. SIG1 after the RSP's
first clear read has its own window. An interior DRAM cursor
gives direct evidence of progress. A terminal-valued DRAM
sample can also reflect the previous transfer before this
one starts. The windows preserve the actual samples and
can overlap or cross when separate runs vary.

The decoder pairs each load's full aperture, close stamp
and duration against the register sham and the uninstrumented
arm. A second contrast compares the same read and slot with
and without the CPU conflicts. The packet keeps the copied
words and backing checks for every repetition.

```sh
# USB commands on accu64.z64: RUN 1497, then RAW 1497
python3 -B tools/check_sp_cache_refill_aperture.py report.bin --json decoded.json
```

[Console qualification](qualification/rsp-dma.md#single-read-sp-refill-apertures)

##### Staged refill with clean and dirty victim placement

ID 1498 keeps the 320-byte descriptor,
physical donor `03E000`, DMEM destination `0380` and 88-iteration
RSP delay fixed. The CPU varies its start deadline relative to
SP release across 19 phases. It always executes the same six
cached loads from `040000` into the same six direct-mapped cache
indices, with identical tags and dependent Count brackets.

Each phase crosses clean and dirty victims at the donor or at
`042000`, a disjoint physical row at matching indices. Each
of those four states has a matching DMA-off arm. The DMA-off
RSP replaces the single RD_LEN write with a NOP, retains the
staged addresses, observes BUSY clear and reaches the same BREAK.
The CPU uses the same timed body for every arm. The two visits
reverse both phase and arm order with VI settled and stopped.

The CPU keeps all six load brackets in registers and waits until
+1,024 Count before any trace stores or SP register observations.
The first post-burst STATUS shows the RSP has signaled and halted.
The CPU records raw MI.SP and then checks ACK,
terminal cursors, both backing arrays and guards. The dirty cases
must publish exactly the six intended lines to the selected row.
Only the dirty donor case may supply new words to the DMA. Word
tags preserve mixed and non-prefix payloads. The post-burst signal
brackets retain their polling slack.

The decoder reports signed DMA-minus-sham and dirty-minus-clean
deltas at each load, their interaction, and the remaining
source-minus-other contrast. It keeps those timing observations
independent of the functional checks and the earlier single-read
apertures.

```sh
# USB commands on accu64.z64: RUN 1498, then RAW 1498
python3 -B tools/check_sp_cache_refill_victims.py report.bin --json decoded.json
```

[Console qualification](qualification/rsp-dma.md#staged-refill-with-clean-and-dirty-victim-placement)

##### SP donor publication across a BANK edge

**#2474 BVR1** uses #1498's 88-iteration RSP producer and the same
320-byte transfer into DMEM `0x0380`. The maintained fixture uses
physical `0x1ae000` as donor, `0x1b0000` for the six CPU demands
and `0x1b2000` as the disjoint dirty victim. The copied six-LW
routine keeps the original instruction sequence at I-cache indices
starting at `0x2a20`. Its private stack preserves the original
D-cache indices. Both visits reverse the launch and treatment order.

The four treatments are dirty donor with DMA, dirty donor with the
RD_LEN NOP sham, dirty disjoint victim with DMA, and SP-only. The
SP-only worker issues the same release and polls Cause.IP2 through
BREAK without a CPU data request. All other treatments keep the
original six Count brackets and defer trace stores until at least
1,024 Count after release. The guest checks the prepared and final
tags, backing words, DMA payload, guards, both sets of SP cursors
and raw MI.SP acknowledgement. Early and late old/new words can
coexist in the donor packet.

Pixels stay off after an empty field at NTSC H_SYNC 3093. The
read-only RI observer retains three BANK brackets before release and
two afterward. It schedules the CPU and SP releases from the same
nominal next edge, with both polarities. RI reads resume after the
quiet cut and a positive Cause poll. The decoder projects the
brackets as in #2467, retains the actual CPU openings and closes
relative to the projected edge, and reports signed comparisons only
where the release apertures intersect. The SP status witnesses are
collected after completion, so their brackets stay broad. The
SP-only Cause bracket supplies the independent completion timing.
[RFH1 BANK projection](refresh.md#cpu-demand-across-a-pre-field-bank-edge) ·
[VR4300 User's Manual §§4.9 and 11.3.2](https://hack64.net/docs/VR43XX.pdf#page=281) ·
[§12.5.2, load miss](https://n64dev.org/p/U10504EJ7V0UMJ1.pdf#page=304)

Default uses four offsets at the 168-Count CPU deadline. Parameters
1 and 2 each use sixteen offsets and both reciprocal visits, at 168
and 176 Count respectively. The ROM grades the separated baselines,
the early and late dry CPU penalties, the SP-only IRQ and BUSY
changes, and the donor's variable publication across the sweep.

```sh
# RUN 2474 00000001 or RUN 2474 00000002, followed by RAW 2474
python3 -B tools/scope_mailbox.py select accu64.z64 bvr1.z64 2474 1
python3 -B tools/check_sp_read_victims_refresh.py --json mailbox.bin
```

[Original-console qualification](qualification/rsp-dma.md#bvr1-sp-read-publication-across-a-bank-edge)

##### Single donor victim visibility

`RUN 1498 00000004` selects SRV1. It uses the maintained
#1498 RSP producer with its 88 delay iterations and one 320-byte
READ from physical `1AE000` into DMEM `0380`. The VI runs through
empty fields before it is stopped. The sampler performs one
cached LW at `801B8038` from physical `1B0000`. The evicted
16-byte line is either the first donor line or the same-index
line at `1B2000`, primed clean or dirty. All four arms use the
same loaded instruction and CPU address.

Two visits reverse the 21 release-relative deadlines and the
arm order. The dense part sweeps +224 through +280 CP0 Count in
four-Count steps. Each trial records the actual release and
dependent LW brackets, the four copied words, old and settled
backing at both placements, and index tags. Untimed guards
verify the other 304 bytes. Dirty donor visits must exhibit
both an all-old and an all-new line in each reciprocal sweep.
Intermediate word patterns and timing are retained individually.

A separate visit at the same gate substitutes one SP_DRAM_ADDR
read for the cached demand at the fixed sampler PC. An eight-byte
primer gives the public cursor a distinct prior value each
time. The CPU observes Cause.IP2 independently of the LW and
publishes its register trace after that observation. Separate
RSP drain, terminal DMA and raw MI.SP/ACK witnesses verify the
transfer. The cursor bracket describes public progress. The
copied line is the source-data visibility witness.

```sh
# USB commands on accu64.z64: RUN 1498 00000004, then RAW 1498
python3 -B tools/scope_mailbox.py select accu64.z64 single-victim.z64 1498 00000004
python3 -B tools/check_sp_single_victim.py capture.bin --reference other-boot.bin --json comparison.json
```

[Console qualification](qualification/rsp-dma.md#single-donor-victim-visibility)

### D-cache Hit Writeback tag

ID 289 repeats the cached-store arm and samples TagLo with Index Load
Tag D (`CACHE 0x05`) immediately after the initial fill and after each
DMA. The first backing word and DMA payload must both be old before
Hit Writeback D (`CACHE 0x19`) and new afterward. All three tags must
report the test line's physical page and state bits `0xc0`. Failure
bits 14, 15, and 16 identify a different tag before writeback, after
writeback, or after the initial fill, respectively.

IDs 290 and 291 score the writeback behavior on eviction. Both perform
an uncached store of `0x821b92f0`, verify that the cached line still
contains `0x71946a1d`, then load a different 16-byte line at the same
D-cache index, 8 KiB away. The loaded replacement word must be
`0x8fb65543`.

| ID | Sequence | DMA before the external store | Original backing after replacement |
| --- | --- | --- | --- |
| 290 | Cached store, then Hit Writeback D | `0x71946a1d` | External word `0x821b92f0` |
| 291 | Cached store without Hit Writeback D | `0x719435b2` | Evicted cached word `0x71946a1d` |

Bits 17–20 check the external backing word, cached word, replacement
word, and backing word after eviction, respectively. The trace reports
each of these values. [Raw report format](results.md#text)

The standalone N64 packet returned `0x000210c0` after the backing word
and DMA payload had both changed from `0x400c400c` to `0x400c0000`.
The provisional Mupen cache model returned `0x00021080` for the same
tag check. The standalone hardware packet SHA-256 was
`b2fced20235f249e81064cfcf0ed9329177b12af9910f4ec1f9a8de3c40ac96e`.
The standalone holdout repeated those results. Its fresh-fill and
post-writeback tags both read `0x000210c0`, and the same-index
replacement preserved the external store of `0x821b92f0`. Its ROM
SHA-256 was
`e45ac63156a06eb9e93329aa74cb55a14325d888e554946e44ddf1c78eeb1eda`
and its raw packet SHA-256 was
`f4e84cbff9c2972ae741e8e51bb487a090c21238b09541086030e50a7e07fa6c`.
[Console qualification](qualification/rsp-dma.md#d-cache-hit-writeback-tag-control)

## RSP-side MEM_ADDR during IMEM DMA

IDs 282–284 have the CPU prime a separate DMEM DMA to leave a distinct
completed cursor, then start the RSP in an untouched IMEM region. The
RSP programs the new source and destination and launches the measured
IMEM DMA with `MTC0 SP_RD_LEN` immediately before sampling. The IMEM
destination begins at `0x13f0` and wraps within the bank. The short
control copies 8 bytes. The long arms copy 3,712 bytes. The boundary
arm starts eight bytes before a 2 KiB RDRAM boundary. The CPU waits
in a Count loop with interrupts masked and scanout paused before
polling for completion.

The RSP records 48 brackets in this order: BUSY, SP_DRAM_ADDR,
SP_MEM_ADDR, SP_DRAM_ADDR, BUSY. A bracket qualifies when both BUSY
reads are set, both DRAM reads agree, and the address is strictly
inside the source interval. A qualifying local cursor must equal
the destination plus the measured DRAM advance, wrapped within IMEM.
The advance must be eight-byte aligned. The test checks all
qualifying brackets and reports a contradiction as an exact failure.
It reports an arm with zero qualifying brackets as unobserved.

The DRAM checks use both canonical MFC0 SP_DRAM_ADDR operands from
every BUSY bracket, including brackets that span a cursor change.
Before DMA is triggered, a read after staging the new address must
still return the primed DMEM cursor. During DMA, each arm must
observe the submitted base and both long arms must observe
interior progress. The boundary arm must observe the first stop
eight bytes later at the page boundary. The RSP reads must advance
monotonically along 128-byte parcels clipped at the 2 KiB page
boundary and at the descriptor end. The short arm also allows
the terminal cursor in a BUSY bracket, as observed on N64.

The successful result word packs busy, qualifying, and matching bracket
counts into bits 23:16, 15:8, and 7:0. The USB report prints the
classification and raw busy brackets. The CPU and RSP must agree on
both final cursors. Every incoming word, the IMEM guards, the running
program, drained RD_LEN, terminal PC and interrupt state are checked
in every arm. [Raw report format](results.md#text)

| Failure bit | Meaning |
| --- | --- |
| 0 | Scalar-register save failed |
| 1 | Prior DMEM DMA setup or readback failed |
| 2 | Test DMA or RSP failed to drain or reach completion |
| 3 | An active BUSY read returned a value outside 0 or 1, or the pre-launch or drained BUSY read was set |
| 4 | A qualifying bracket gave inconsistent source/local progress |
| 5 | A CPU or RSP final cursor differed |
| 6 | Drained RD_LEN, terminal PC or pending SP interrupt differed |
| 7 | Incoming payload differed |
| 8 | A surrounding IMEM guard differed |
| 9 | Running IMEM code differed |
| 10 | The RSP staging read differed from the previous completed DRAM cursor |
| 11 | No active bracket contained the submitted DRAM base |
| 12 | An active DRAM operand moved backward or fell outside the parcel schedule |
| 13 | A long arm showed no interior DRAM progress |
| 14 | The boundary arm missed the page-clipped endpoint |

The standalone fixture used the same RSP launch and bracket schedule. Its
N64 boundary arm twice recorded both DRAM reads at `0x33b900` and MEM at
`0x1cf8`, with BUSY set throughout. Its unaligned long arm first read
the submitted base `0x33ad88` and later bracketed a change from
`0x33bb80` to `0x33bc00` with BUSY set. The short and long arms had no
progressed equal-DRAM sample for the MEM_ADDR check. Mupen v22
recorded zero busy brackets. ares v15 recorded
23 in the boundary arm and zero qualifying brackets. Both matched
the final cursors. The standalone ROM SHA-256 was
`3b4b2d06c81897fbb85402ccd16b30182d4fa4d47ccbae865296caaa63bffe8a`,
and the N64 packet SHA-256 was
`d791cbd704ec09b142d4017036ae54fbb77db858e25f4402883874fd4df75bbd`.
Accu64 uses private source memory with the same offsets within the RDRAM
pages and records the resulting absolute addresses.
[Console qualification](qualification/rsp-dma.md#corrected-active-imem-dma-cursor-tests)

## Live RSP cursors during wrapping IMEM DMA

ID 1499 extends IDs 282–284 with a
256-row RSP-issued read and a one-row comparison. Both start at local
`1658` and use 4,096-byte rows and a 4,088-byte RDRAM skip. Each
private source row is rotated to put identical microcode at the
resident PC after any wrap. Row-dependent data fill the surrounding
words. Only the descriptor row count changes between the paired arms.

The loop runs 176 visits. It brackets `MFC0 SP_MEM_ADDR` with two
`MFC0 SP_DRAM_ADDR` reads and samples BUSY at both ends. The decoder
enumerates a row's 128-byte parcels, clipped at 2 KiB page edges and
the end of the row. It checks that both DRAM values lie on those
parcels and that an admissible parcel in the interval accounts for
the in-bank local value. Equal progressed cursors are valid. Their
frequency and indices remain observations.

After storing the samples, the RSP raises SP MI and continues through
drain. The CPU brackets release and records Count at entry to its
SP callback, with only the SP interrupt unmasked and a cached CPU
wait in between. The callback interval includes CPU interrupt
delivery. The RSP reads the final cursors and executes a silent
BREAK. The guest verifies both processors' final cursors, the entire
last-row IMEM image, untouched DMEM, RDRAM canaries and the interrupt
ACK. The report also retains the post-callback SP status and the
later BREAK's aperture when bounded.

```sh
# USB commands on accu64.z64: RUN 1499, then RAW 1499
python3 tools/check_rsp_wrapped_cursor.py candidate.bin \
    --reference cold-a/report.bin --reference cold-b/report.bin
```

Use captures from the same ROM. The decoder scores the terminal
witnesses, live cursor structure and signed timing separately.
The timing comparison covers each arm and the paired wrapped-minus-one
callback interval. `--report-only` retains a failing engine's full
packet analysis. [Console qualification](qualification/rsp-dma.md#live-rsp-cursors-during-wrapping-imem-dma)

## IMEM DMA address alignment

The RSP runs from a separate part of IMEM, writes both address registers
and starts a 16-byte read with `MTC0 SP_RD_LEN`. All four arms must copy
the same four distinct words from an eight-byte-aligned private RDRAM
address to `0x13f0–0x13ff` in IMEM and preserve eight guard bytes on
either side. The test checks every word in this window independently of
the two final cursors. It takes no in-flight samples.

| ID | Programmed SP_MEM_ADDR | Programmed SP_DRAM_ADDR |
| --- | --- | --- |
| 285 | `0x13f0` | Aligned source |
| 286 | `0x13f5` | Aligned source |
| 287 | `0x13f0` | Aligned source + 4 |
| 288 | `0x13f5` | Aligned source + 4 |

The combined arm preserves the low bits of the game transfer programmed
with IMEM `0x13f5` and RDRAM `0x336d9c`. The provisional cooperative
Mupen path reported aligned cursors but copied to the raw local
address, shifting an instruction by one word in the trace.

| Failure bit | Meaning |
| --- | --- |
| 0 | Scalar-register save failed |
| 1 | The RSP failed to break or the DMA failed to drain |
| 2–5 | Copied word differed, in order |
| 6–7 | Leading or trailing IMEM guard differed |
| 8 | Final cursor differed from its aligned start plus 16 bytes |
| 9 | Drained RD_LEN, terminal PC or pending SP interrupt differed |
| 10 | Scalar-register restore failed |

[Console qualification](qualification/rsp-dma.md#rsp-issued-imem-dma-alignment)

## SP interrupts during RSP DMA

IDs 292–294 use an RSP-issued 64-row read into DMEM. Each row transfers
1,024 bytes with a 4,088-byte skip. The RSP explicitly sets MI.SP and
SIG2 with a write to SP_STATUS. It then waits for SIG0 to clear. The CPU
polls SIG2, samples MI_INTR and SP_STATUS, acknowledges MI.SP, and
samples the registers again before clearing SIG0. After that release
the RSP writes SP_STATUS to set SIG1 and HALT, and asserts MI.SP again
in the two-assertion arms. Neither assertion uses BREAK.

| ID | Wait after the CPU first observes SIG2 | Second assertion |
| --- | ---: | --- |
| 292 | No added wait | Expected |
| 293 | At least 512 Count | Expected |
| 294 | At least 512 Count | Omitted from the RSP status command |

The CPU observes MI.SP independently before and after each ACK, with
SIG2 set and the RSP running at the first ACK, and SIG1/SIG2 set and
the RSP halted at the second. BROKE stays clear. DMA is still busy at
both pairs of samples. The test also checks completion, terminal
cursors and residual length, and the full surviving DMEM payload.
[Raw report format](results.md#text)

| Failure bit | Meaning |
| --- | --- |
| 0 | Scalar-register save failed |
| 1 | First SIG2 was not observed or the requested wait was too short |
| 2–3 | First MI.SP was absent before ACK or stayed set after ACK, respectively |
| 4–5 | Second MI.SP differed from the arm's expectation or stayed set after ACK, respectively |
| 6 | SIG1/SIG2 pattern differed |
| 7 | HALT or BROKE pattern differed |
| 8 | DMA BUSY/FULL pattern differed in an ACK sample |
| 9 | Final halt, drain or interrupt state differed |
| 10 | Final cursor or residual length differed |
| 11 | Surviving DMEM payload differed |

The stock-game N64 capture saw two normal SP events at +286,717 and
+291,060 Count, with post-ACK SP_STATUS `0x124c` and `0x13ed`. The
physical issuing words are unknown. Accu64 tests explicit RSP status
writes with its own DMA and ACK schedule. The game capture receipt
SHA-256 was
`bb01153efd86ac35db4d7cae4ae078b0e37eac7703288f1e9b537c80309aab3f`.
[Console qualification](qualification/rsp-dma.md#sp-interrupt-and-dma-qualification)

### DP FullSync with two SP interrupts

IDs 295–297 run the same two RSP assertions, DMA, and 512-Count first
ACK delay. They open two CPU RCP interrupt windows and record the
pinned RDK MI dispatcher's callbacks. The guest snapshots
MI_INTR and SP_STATUS before each window and again in each callback
after the SDK acknowledges its source.

| ID | CPU submission of a one-command RDRAM FullSync | Pending before the second window |
| --- | --- | --- |
| 295 | No DP command | SP only |
| 296 | Before DMA launch, with DP masked until after ACK 1 | DP first, then DP and SP together |
| 297 | After the RSP halts with SIG1/SIG2 and SP pending | SP first, then SP and DP together |

The two FullSync arms leave both sources pending before opening the
second window. RDK dispatches SP before DP in both arms. ACKing
SP leaves DP pending, then ACKing DP clears that bit. The early arm
also checks that DP stays pending across ACK 1 while masked.

Both SP assertions occur during DMA. In the early and no-DP arms,
the DMA remains busy through both dispatch windows. In the late arm,
the second SP assertion is sampled with DMA busy, then the RDRAM
FullSync becomes pending after DMA drains. The second window in
that arm samples the drained DMA status.
[Raw report format](results.md#text)

| Failure bit | Meaning |
| --- | --- |
| 12 | The FullSync failed to become pending or the staging sample differed |
| 13 | SP/DP pending bits differed at either dispatch window or after drain |
| 14 | Callback count or source order differed |
| 15 | SP/DP pending bits after a callback's ACK differed |
| 16 | SIG1/SIG2, HALT, BROKE, BUSY, or FULL differed in a callback |

The stock-game journal recorded two normal SP handlers and no DP
handler before the N64 fault. On the same game inputs, sealed Mupen
v22 dispatched neither event, sealed ares v15 dispatched two normal
SP events with the other audio buffer, and the provisional Mupen
worker dispatched an SP without SIG1/SIG2, a normal SP, and then a DP.
The physical game instructions that asserted SP or submitted DP
remain unobserved. This test uses an explicit FullSync and controlled
CPU masks. The N64 journal SHA-256 was
`7d77d85ad60ea720e97e46ac3baa4bae0dd99d9df088ce85e7ee7ad533f9aec1`.
[Console qualification](qualification/rsp-execution.md#dp-fullsync-and-sp-interrupt-delivery)

### Rolling-DMA replay follow-up

An experimental Mupen v23 worker reproduced the N64 journal's two
normal kernel SP deliveries and two game SP handlers, with zero BREAK
and DP deliveries in the recorded window. Both kernel deliveries
referenced the same active audio task. In both runs the first game
handler cleared that task and the second faulted at PC `0x80246820`
on a read of address `0x48`. Both interrupt vectors remained stock
and all four controller ports stopped at zero-based poll 3905.

The worker admitted the traced eight-byte incoming DMEM read behind
an active incoming IMEM transfer. The replay still differed in
progress and timing.

| Observation | Experimental minus N64 |
| --- | ---: |
| First SI callback | −11,441 Count |
| Initial DMEM row at first SI | −30 rows (115 vs 145) |
| First normal kernel SP delivery | +4,509 Count |
| Second normal kernel SP delivery | +2,473 Count |

Post-ACK SP_STATUS was `0x124c` then `0x13ed` on N64 and `0x164c`
then `0x164f` in the worker. The game replay supplies context for the
synthetic tests. IDs 292–297 exercise explicit assertions across CPU ACK
and dispatch. IDs 277–278 measure progression of a single descriptor.
The overlapping IMEM-to-DMEM FIFO admission remains a separate case.
The synthetic timings use their own console captures. Paired journal
comparison SHA-256
`cd1131feed4ecbcd0d49d75cc4d949b8f582b2cc4d19528919bfc68a64265dad`.

## Running SP interrupt and BREAK during queued DMA

The standalone SP queue IRQ cartridge uses a private RSP program and
a CPU-owned marker. The RSP starts an incoming wrapping IMEM read
of 256 × 4,096 bytes with a 4,088-byte skip, then offers a 64-byte
incoming DMEM successor. Every primary row carries the same private
instruction sequence over the resident code. Both arms set SIG1 and
SIG2 and explicitly raise MI.SP while still running.

The CPU observes raw MI.SP and Cause.IP2, ACKs the first IRQ and
keeps its owner marker active for at least 4,096 Count. It then
clears the marker before setting SIG5 to release the RSP. The BREAK
arm executes `0183018D` and raises a second IRQ. The matched NOP
arm reaches a silent HALT with BROKE clear. Both use the same RSP
layout, source addresses, and CPU schedule up to the terminal
observation.

The checker reports IRQ and ACK state, HALT/BROKE, CPU marker
ordering, DMA residency, and payload as separate failure groups.
It keeps both DRAM reads around each local cursor, both LEN aliases,
and separate Count brackets for the offers, observations, FULL clear,
and drain. It verifies the queued words, two DMEM guards and the
copied IMEM code after drain so the data reads do not stall the
active transfer. BREAK leaves PC at `0x7F8`. The quiet HALT can
stop before the first trailing NOP at `0x800`, or after either
trailing NOP at `0x804` or `0x808`.
The test requires PC to remain stable through DMA drain.

```sh
# USB commands on accu64.z64: RUN 1462, then RAW 1462
python3 tools/check_sp_queued_irq_break.py report.bin --check
```

Use ID 1463 for the deferred-owner control.
The recorded Count intervals include CPU polling and MMIO access.
[Console qualification](qualification/rsp-dma.md#running-sp-interrupt-and-break-during-queued-dma)

### Deferred consumer ordering

The companion `sp-queued-irq-deferred.z64` runs three arms with
the same producer, DMA data and SIG5 release gate. Each arm waits
at least 4,096 Count after the first ACK before releasing the RSP.
A two-entry FIFO records a message only after the CPU samples
and ACKs an asserted MI.SP. The first receive clears the live
CPU owner. Each message retains its own owner snapshot.

| Arm | CPU message order | Owners latched at the two posts |
| --- | --- | --- |
| Interleaved BREAK | Post 1, receive 1, post 2, receive 2 | 1, 0 |
| Deferred BREAK | Post 1, post 2, receive 1, receive 2 | 1, 1 |
| Deferred quiet HALT | Post 1, quiet HALT, receive 1 | 1 |

Each post or receive logs its Count bracket, message ID, stored
owner, live owner before and after, and FIFO depth. The checker
verifies the two pre-ACK MI.SP, IP2 and STATUS observations, the
ACKs and FIFO order independently of DMA residency and terminal
data. It also retains the signed interval from terminal ACK to
the owner's clear. The original ROM and packet remain supported
by the same decoder.
[Console qualification](qualification/rsp-dma.md#two-sp-messages-before-owner-clear)

## CPU timing with a resident RSP or SP DMA

IDs 298–299 run 1,024 iterations of a VR4300 loop with hot
I-cache lines. ID 298 uses integer arithmetic in registers. ID 299
loads and stores two hot D-cache lines. Each workload executes with
the same instructions and addresses in all four arms. Interrupts
are masked and VI scanout is paused.

| Arm | SP activity |
| --- | --- |
| 0 | Halted |
| 1 | Bounded scalar loop resident in IMEM |
| 2 | The resident loop, after the RSP launches a read from RDRAM to DMEM |
| 3 | The resident loop, after the RSP launches a write from DMEM to RDRAM |

The RSP DMA transfers 32 4 KiB rows with a 4,088-byte skip.
The CPU waits at least 256 Count after release, samples SP status,
cursors and PC, runs the hot workload, then samples again. Each DMA
arm requires BUSY at both samples and advancing RDRAM
cursors. The resident arm checks that the RSP stays running
without DMA. The test checks the CPU result, RSP completion, final
DMA addresses and length, copied words, and outbound gap sentinels.

Four repetitions rotate the arm order. The signed result subtracts
the idle Count of that repetition from each active Count. The
timing row checks every difference within one Count of idle. The
twice-median is a USB diagnostic only. The trace preserves the individual
signed differences and the SP samples. [Raw report format](results.md#text)

| Failure bit | Meaning |
| --- | --- |
| 0 | RSP register save failed |
| 1 | CPU register or cached results differed |
| 2–5 | The SP status bracket for the corresponding arm differed |
| 6 | A DMA arm did not show in-range progress |
| 7 | The idle or resident arm changed a cursor |
| 8 | RSP halt, DMA drain, terminal PC or interrupt state differed |
| 9 | A final DMA cursor or residual length differed |
| 10 | A DMA payload or gap sentinel differed |
| 11–13 | A resident RSP, read DMA or write DMA pair exceeded ±1 Count, respectively (reported in Timing) |

The source game profiler measured 70,701 Count between its sound
thread's pre-build and post-dispatch timestamps on N64 and 54,656
on sealed Mupen v23. Both started the same upper audio task geometry.
That interval includes game work and is context for the controlled
guest measurements. The paired profiler receipt SHA-256 was
`a45ae36b0c071e8f24e5eabc3afab63eb71b586b4972446a8b107706776c44ae`.
[Console qualification](qualification/rsp-execution.md#cpu-timing-during-rsp-execution-and-dma)



### Waiting CPU stores during wide SP reads

[#2674 SWT1](test-index.md) checks CPU store issue and ordered service
while SP reads 64 incoming 4,096-byte rows starting at physical
`0x3c0000` with a 4,088-byte skip. The RDP is idle and VI has a closed
horizontal window and an active vertical window. The resident sampler
aligns the SP release to the beam, observes the SP cursor before the
CPU stores, and samples it again after both ordered reads.

The first SW uses a resident cache line, allocates over a clean line,
allocates over a dirty line, or posts a KSEG1 word. The second SW stays
cached except in the paired arm, which allocates over a dirty line
and posts a second word to KSEG1 in the same SP transfer. The victim
and target map to the same D-cache index. The CPU lines are near
`0x3b6840` on the SP source device at the measurement point or near
`0x5b6840` on a separate device. Parked controls write SET_HALT at the
same SP_STATUS access with no active SP transfer.

The first Count bracket covers the SW and the following Count
instruction. After the second SW, a 32-Count gap precedes SYNC and two
uncached loads. Each load feeds a dependent instruction before its
closing stamp. The first reads the backing word for the dirty victim
or the posted store. The second reads the backing word for the
second SW and exposes whether that SW was cached or posted. These
observations distinguish a fast-issuing store from a fast ordered
readback. The published SP cursors resolve progress in the surrounding
interval. The capture leaves priority at individual ties unresolved.
The VR4300 manual describes the cached-store refill and writeback
sequence and the uncached store path in §§12.5.3–12.5.4.
[VR4300 User’s Manual](https://hack64.net/docs/VR43XX.pdf#page=304)

Default covers ten visits, including dirty-issue windows at +4,120
and +4,072 Count. At +4,120 on the SP source device, an opening cursor
of `0x84c0` places the store in the longer issue window. That visit
uses the same 34–45 Count bounds as the +4,072 control. The ordinary
+4,120 window retains its 27–35 Count bounds. Default uses halflines
192 and 320 inside the same VI window. Parameter 1 visits all five store paths at
both CPU placements, with SP running or parked, at nine ages from
+4,064 to +4,128 Count. It traverses the matrix in both orders at
halfline 192. The ROM scores each visit's issue and completion time,
selected ordered-read intervals and matched contrasts. It also
checks SP activity and terminal state, the received row, both CPU
writes and neighboring guards.

Use `RUN 2674 00000001` for the sweep and `RAW 2674` for its
SWT1 packet. The optical trace viewer exports the same capture.
[Decoder](../tools/check_sp_waiting_store_turn.py)
[Qualification](qualification/rsp-dma.md#swt1-waiting-cpu-stores-during-wide-sp-reads)

### Resident RSP deadlines under CPU foreground work

ID 1516 runs a fixed RSP program from IMEM `0x520` with
two 8,192-iteration scalar loops. It sets SIG0 between them and
executes a genuine interrupt-on-BREAK at the end. Each visit
uses one Count-bracketed tap of either SP_STATUS or raw MI.SP.
A separate post-aperture read records terminal SP state, the
checksum and unchanged DMA registers. The CPU then ACKs MI.SP
and records the acknowledgement. CPU interrupt delivery remains
disabled during the trials.

The CPU starts the same warmed assembly at `0x801A8000` in
all visits. The cached compute arm uses register adds. The hot
and refill arms execute the same two-load block. The former alternates
two hot indices 16 bytes apart. The latter alternates clean lines
8 KiB apart at the same index. Both use identical data, beginning at
`0x801B0000`. The sparse-MI arm runs the compute block with one raw
MI read every 32 completed blocks. The raw packet retains actual block
and poll counts and final data guards. The I-cache warm-up and register
save precede the timed release. The loop retains its counters in
registers and touches the stack only outside the timed interval.

Each visit starts in an empty VI window, brackets half-line 192
and stops VI before releasing HALT at one of two Count offsets.
The visits reverse the mode, phase and sample order. The swept
one-read apertures grab the last clear and first set observations on
separate launches. A few release-adjacent taps bound engines that
complete early. No SP DMA, AI DMA or RDP work is active.
The ROM verifies CPU and RSP work, timing on apertures wholly outside
the measured deadline bands, endpoint state and IRQ acknowledgement.

Send `RUN 1516` and then `RAW 1516`. The decoder exports absolute
Count stamps, the enclosing intervals and signed differences from
compute for intersecting release apertures. Matching actual tap
ages independently compares CPU progress.

```sh
python3 -B tools/check_rsp_foreground.py 1516.bin
```

[Console qualification](qualification/rsp-execution.md#resident-rsp-deadlines-under-cpu-foreground-work)


#### Resident vector issue and local dependencies

`RUN 1516 00000004` selects RVI1. The original `RUN 1516` still
selects the scalar foreground comparison. RVI1 uses its warmed cached
CPU compute sampler. At halfline 192 the sampler stops the already
empty VI and releases SP at either +256 or +384 Count. DPC is idle
and no SP, AI, PI or SI DMA runs during the measurements.

The resident RSP entry is IMEM `0520`. Each visit uses a 16-word
body at `0558`, executed 512 times on either side of the SIG0
instruction at `05AC`. The loop counter, branch and delay slot stay
at the same PCs. The terminal BREAK is at `05E8`. Only the body
changes between kernels.

- Scalar ADDIU and vector VXOR bodies establish throughput for each instruction class.
- The mixed controls put ADDIU before or after VXOR at the same aligned pair sites.
  The LW/VXOR and ADDIU/SQV controls also reverse order, using fixed DMEM addresses.
- Both multiply-accumulate bodies execute VMADN followed by VMADH.
  The first uses prepared inputs for both instructions. The second
  uses the VMADN result as the next VMADH operand. The accumulator
  stays live through both halves.
- The aligned LQV loads the same lanes into the same register, with
  its VXOR consumer either adjacent or one independent VXOR later.
  Both execute the same four instructions at the same aligned group sites.

One CPU read per launch brackets either SP_STATUS.SIG0 or raw MI.SP.
Each reciprocal visit retains two endpoints and eleven narrowing taps
per event. Each tap logs the actual launch and read apertures, the
CPU compute checksum, terminal PC/STATUS and raw acknowledgement.
The guest verifies all final vector lanes and accumulator slices,
scalar and local-memory outputs, STOP/ACK and unchanged SP DMA
registers. It verifies bounded transition brackets and compares the
central and terminal intervals for consistent elapsed work. Each edge
must also intersect its console-qualified timing band. The report
retains signed Count differences between kernels.

```sh
python3 -B tools/check_rsp_vector_issue.py 1516.bin --check
python3 -B tools/scope_mailbox.py select accu64.z64 rvi1.z64 1516 00000004
```

[Console qualification](qualification/rsp-execution.md#resident-vector-issue-and-local-dependencies)

## Uncached CPU loads at a fixed VI line during IMEM DMA

IDs 854–857 run the same VR4300 loop at visible halfline 142 and
blanking halfline 522. VI scans out a private 320×240 16-bit framebuffer
in both arms. The CPU primes SP_IMEM with a repeating scalar instruction
pair and starts an incoming DMA whose source contains the same program.
With an Expansion Pak the DMA uses the original 64 rows, and the CPU
buffer, scanout and DMA source are all 4 MiB above their original
addresses. On a Jumper Pak it uses 40 rows at the original addresses,
all within the shared arena. The same uncached 4 KiB CPU buffer and
cached instruction PCs serve both arms. The CPU counts loads and checks
their XOR in a 12,000-Count window.

Each arm samples Count, VI_CURRENT, SP_STATUS, SP_MEM_ADDR and
SP_DRAM_ADDR before and after the loop. The guest compares the two DRAM
cursors within the 4,096-byte rows, excluding the 4,088-byte gaps. It
records a byte count only when both snapshots show active DMA and the
cursor advances in the descriptor. The two cursor reads bracket the
CPU loop and include the sampling and call overhead. Afterward the guest
checks the drained cursors, the final IMEM payload and a DMEM word
written by the running RSP.

IDs 854 and 855 score CPU loads. IDs 856 and 857 score DMA progress.
Every one of the four samples must pass. The timing row reports
the individual value with the largest miss in twice-load or twice-byte units. USB
retains the individual trials and raw register values.
[Raw report format](results.md#text)

| Test | Measure | VI halfline | Accepted per visit |
| --- | --- | ---: | ---: |
| 854 | Completed loads | 142 | NTSC: 349–363; PAL: 345–353 |
| 855 | Completed loads | 522 | 387–395 |
| 856 | DMA bytes between cursor reads | 142 | 37,312–40,912 |
| 857 | DMA bytes between cursor reads | 522 | 48,216–51,816 |

The intervals pad the measured load envelope by four loads and use
1,800-byte DMA margins. NTSC visible-load medians span 353–359 across
link layouts and launch phases; the reference includes that envelope. The independent standalone holdout
used its own loop and sampling schedule.
[N64 calibration and qualification](qualification/rsp-dma.md#uncached-loads-at-fixed-vi-lines)

The test installs the same NTSC VI register geometry on both console regions.
This does not equalize the physical VI clocks: NTSC uses approximately
48.6818 MHz and PAL 49.6565 MHz.
[Clock derivation](https://github.com/meauxdal/N64-Refresh-Rate-Reference/blob/main/N64_Timing_Reference.md)
The four supplied PAL captures measured 350, 348.5, 348 and 348 completed
loads at ID 854; their blanking-load and both DMA rows remained in range.
The PAL reference centers on 349 loads with the existing four-load margin.
This is a separately measured bound, not a frequency-ratio scaling of the
NTSC result. The other three reference ranges are unchanged.
[Retained measurements](../tests/fixtures/pal-timing.json)

Reference selection uses the imported TV flag (boot row 161). The launcher
must supply the console's region; selecting NTSC on a PAL console does not
change its physical oscillator. The timing and functional controls still
run on PAL, including beam brackets, load checksum and DMA completion.

Further NTSC link layouts and launch phases produced 353–354 visible
loads at 854 with valid beam and data witnesses. The NTSC lower endpoint
includes that envelope with the existing four-load padding; the PAL bounds
retain their separately measured reference.

### Blank-beam DMA bank and CPU read spacing

Run #2840 on an NTSC Expansion Pak console for the BBS1 scope. It
uses #855's source, 64 incoming 4 KiB rows with a 4,088-byte skip,
uncached CPU ring and 12,000-Count window. The four arms compare
DMA off, halted DMEM, halted IMEM and running IMEM. Each arm uses
zero, one and two extra independent clocks on the CPU loop's back
edge. The cached load instruction and CPU data addresses stay fixed
through the sweep, which runs in both traversal orders.

The installed worker brackets the VI_CURRENT transition from 520 to
522, timestamps the SP offer and records the actual CPU opening.
The guarded DPC origin sets the reference for two opening residues
three CPU clocks apart. A Count triplet checks each realized opening.
Before and after the loop, two DRAM cursor reads bracket SP_MEM_ADDR
and the packet retains both RI words. The guest checks the phase,
window, checksum, cursor movement, drained descriptor and every local
memory word in both banks. The ROM compares DMA bytes per completed CPU
load using the outward-rounded cursor bounds. Within an opening phase,
every DMA sample must pair with its control at equal RI endpoints and
overlapping VI-relative opening brackets. One and two extra clocks
must each add 64–192 bytes per load over zero extra clocks. The change
from one to two extra clocks, the halted bank contrast and the running
versus halted IMEM contrast must each stay within ±16 bytes per load.
The timing verdict reports the largest miss independently of the guards.
[VR4300 independent operations, §4.6.5](https://hack64.net/docs/VR43XX.pdf#page=110) ·
[Count register, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 bbs1.z64 2840
python3 -B tools/check_rsp_beam_bank.py mailbox.bin --check --json bbs1.json
```

#### CPU read placement

`RUN 2840 00000001` uses the BBS1 loop and the same SP source at
physical `0x64f000`. It crosses zero, one and two extra CPU clocks
with three CPU ring addresses. `0x626e40` is the original bank,
`0x726e40` is the other bank on the same 2 MiB device, and `0x426e40`
is the same device-relative offset on another device. The 4 KiB ring
keeps its page and cache offsets in all three placements. This profile
uses halted DMEM and DMA-off control arms in both traversal orders,
with the same two guarded DPC phases and VI-relative opening brackets.

The version 2 BBS1 packet retains the CPU ring addresses and the
shared load PC. It reports both SP cursor brackets and the CPU load
counts, including the DMA-off samples. The ring guards include the
zero first word of the adjacent framebuffer at the original address.
The ROM grades absolute loads and bracketed SP bytes per 12,000 Count,
including the load count of each DMA-off sample and the outward-rounded
SP bytes per completed load of each DMA-active sample. The phase- and
RI-matched ratio checks score the large step at the original ring and
the smaller spacing contrasts at both alternate rings. They also score
the placement effect at each spacing and require the one-to-two-clock
plateau difference to stay within ±8 bytes per load. The timing row
uses relative deviation because the absolute and paired checks use
different units.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 bbs1-placement.z64 2840 00000001
python3 -B tools/check_rsp_beam_bank.py mailbox.bin --check --json placement.json
```

#### SP row spacing and fixed split

`RUN 2840 00000002` keeps the CPU ring at `0x626e40`, the halted
DMEM destination, the cached loop PC, and the 12,000-Count window.
The original source at `0x64f000` uses either the 4,088-byte skip or
packed 4 KiB rows with zero skip. A third arm starts the packed rows
at `0x64f040`, keeping their 64-byte offset from a 128-byte boundary
constant. All source bytes stay in the original device bank. The
4,088-byte skip walks the row start backwards by eight bytes modulo
128 and 2 KiB, while both packed arms preserve their alignment at
each row switch. [RSP Programmer’s Guide, DMA length encoding](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=84)

The three descriptors share one word-tagged source image and repeat
at zero, one and two extra CPU clocks in both traversal orders.
The version 3 packet retains the guarded DPC opening phases, actual
VI and SP offer brackets, both RI snapshots, and both cursor brackets.
The guest checks every final DMEM word against its physical source,
preserves the parked IMEM payload, and exports completed CPU loads
and DMA byte intervals separately. It scores the large one-clock step
within each transfer and the payload differences between phase-matched
transfers at each spacing. The packed aligned arm must transfer at least
128 more bytes than skip 4,088 and at least as many as packed +64, using
the conservative ends of the cursor brackets.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 bbs1-rows.z64 2840 00000002
python3 -B tools/check_rsp_beam_bank.py mailbox.bin --check --json rows.json
```

#### CPU service around an SP half packet

`RUN 2840 00000003` starts the same 64 packed 4 KiB SP rows
at `0x64f038`, `0x64f040` or `0x64f048`, paired against `+64`.
The seam and row-end fragments trade 72/56, 64/64 and 56/72
bytes with the same payload, page count and nominal packet count.
The version 4 capture uses the same ring at `0x626e40`, CPU load
at `0x801ea27c`, guarded DPC origin, VI blank edge and 12,000-Count
window as parameter 2. Both opening phases and both traversal
orders run at each extra CPU spacing from zero to two clocks.

The ROM applies the existing +64 absolute bands for CPU loads,
both payload endpoints and bytes per load to each offset. At each
spacing, equal RI endpoint words and overlapping VI-relative CPU
openings identify pairs. Each neighbor stays within three loads
and 1,024 payload bytes of +64, including cursor uncertainty. The
one-clock step and the one-to-two-clock plateau are checked per
offset. [Idle BUSY comparison](#idle-terminal-busy-around-a-half-packet)

#### Fixed CPU-load prefixes during packed SP reads

`RUN 2840 00000004` measures prefixes of 1–36 uncached ring loads with
zero, one and two CPU spacing clocks. It crosses DMA off, the aligned
packed descriptor at `0x64f000`, and the half-packet anchor at
`0x64f040`. The DMA arms use halted DMEM and the same bank and
`0x626e40` CPU ring as the long packed comparison. All three arms run in
both guarded DPC phases and both traversal orders.

The worker patches the terminating `SLTIU` to compare the completed-load
counter with N. The Count tap, dependent XOR, branch and load at
`0x801ea27c` stay in place. The phase gate follows the same blank-beam
edge, SP offer and pre-loop snapshot. The Count triplet checks the
realized opening. Elapsed Count measures through the Nth load's existing
tap. RI and SP cursor registers are read outside the prefix. Draining the
transfer preserves the complete DMEM payload and parked IMEM checks.
[VR4300 load interlock, §4.6.5](https://hack64.net/docs/VR43XX.pdf#page=110) ·
[Count register, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

The version 5 packet retains all 1,296 visits. In-ROM checks cover
the fixed load count, DMA-off timing, live elapsed-time bands and
the signed spacing and placement contrasts at 18 and 36 loads.
Contrast pairs share a DPC phase, equal RI endpoints and overlapping
opening and starting cursor brackets. The timing grade allows eight
additional Count when the cursor brackets overlap but differ. The
decoder also compares adjacent prefixes with identical recorded
starting cursor brackets and retains both RI words with each
difference. That stricter selection leaves gaps where the sampled
cursor changes.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 prefixes.z64 2840 4
python3 -B tools/check_rsp_beam_bank.py mailbox.bin --check --json prefixes.json
```

#### Visible scanout and the one-clock transition

BBS2 (#2840 parameters 5 and 6) reuses the BBS1 placement loop and
64-row clipped descriptor at `0x64f000`. The measured uncached LW
stays at `0x801ea27c`. Only the loop backedge, the two VI line
comparisons, and the live/parked DMA store are patched in the copied
worker. The CPU ring is `0x626e40` or `0x726e40`, and the load loop
runs for at least 12,000 Count.

Each capture compares the VI edge at halfline 522 against the #854
visible aperture at halfline 142 and a separate halfline-142 arm
with horizontal fetch closed. The closed arm settles after pixel
type is disabled and the vertical window is emptied. Each mode
crosses zero, one and two extra CPU clocks, parked and incoming DMA,
and guarded Count phases 0 and 3. Parameter 6 begins with the reverse
cohort. #2868 runs by default on NTSC with Expansion Pak and keeps 12
visits at phase 0, including the same-bank transition and an other-bank
zero-gap control in the visible and blank windows.

The ROM checks the measured opening at the VI edge, SP progress and
drain, both SP banks, the CPU ring and checksum, and the RCP state.
Count and RI snapshots bracket the loop. CPU loads, both cursor
endpoints and the outward-rounded bytes per load have individual
timing bands for each beam mode, bank and cadence. The decoder
retains the signed contrasts by visit and phase with their raw RI
snapshots. It matches offer and opening brackets and records changes
of RI BANK separately.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 bbs2.z64 2840 5
python3 -B tools/check_rsp_beam_scanout.py mailbox.bin --check
```

#### First VI fetch with live SP DMA

BBF1 (#2840 parameters `f` and `10`) replaces the elapsed loop
limit in BBS2 with independent cuts after 1–24 reads. It keeps the
same-bank ring at `0x626e40`, the clipped SP read from `0x64f000`,
and the fixed `0x801ea27c` load. Each cut starts a fresh field visit.
The test varies one or two NOP spacers, live or parked DMA, and
visible or H-closed scanout in the same line. The SP core stays halted
in both arms. The second parameter starts in reverse order.

The worker warms its installed instructions and live record before the
140→142 crossing and launches the same DMA descriptor as BBS2.
It checks the measured opening in phases 0 and 3 against the guarded
DPC Count origin. The last CPU stamp precedes the close triplet and
post-cut cursor reads. The two reads of DRAM_ADDR surround MEM_ADDR
at both ends. The raw packet retains the actual sampling brackets,
RI state, elapsed CPU clocks and drain checks. Row-skip bytes do not
count toward published payload progress.
[VR4300 Count, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164),
[RSP Programmer's Guide, DMA registers and transfer length](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=97)

The ROM requires matching opening and offer apertures and overlapping
initial SP row positions. The parked H-closed controls take 50 CPU
clocks through the first load and 45 per additional load, with one
extra clock on the first loop-back at spacing two. At prefix two,
visible fetch adds at least 18 clocks with DMA parked. Enabling DMA
reduces that visible-minus-closed contrast by at least 24 clocks.
For each spacing the live visible cut at 17 must finish its CPU work
late enough for its whole cursor sample to follow the live H-closed
sample at 14. Its upper bound on new payload bytes must still trail
the closed lower bound by at least 128 bytes. The decoder retains
the individual comparisons and any earlier time-ordered cursor lag.
A comparison at the same prefix can end at different times when
fetch contention changes CPU read latency.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 first-fetch.z64 2840 f
python3 -B tools/check_rsp_beam_first_fetch.py mailbox.bin --check --json
```

BBF1 parameters `11` and `12` move the first VI fetch around the first
three reads, with two spacers and separate parked and incoming-DMA
visits. Both horizontal endpoints shift by −24, −12, −6, 0, +6, +12 or +24
VI clocks. The width stays at 640 VI clocks and each endpoint fits the
NTSC line. A separate H-closed visit supplies each prefix control. Both
profiles include the two reciprocal visit directions. `12` starts in
reverse. [VI horizontal timing register](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)

Each measurement keeps the BBF1 line crossing, DMA offer, Count gate,
same-bank addresses and fixed load PC. The packet records the actual
horizontal register alongside each cut, and retains the VI edge,
Count, RI, initial and final SP cursor, and drain witnesses. The ROM
requires a shared opening bracket for the visible/closed, parked/live
quartet, and overlapping DMA offer and initial cursor brackets for
the live comparison.

For parked DMA, the delayed prefixes are 1–3 at −6, 2–3 at 0, and 3 at
+6. Delayed cuts accept 12–56 CPU clocks of excess, with the existing
18-clock minimum at the stock second read. The third read at −24 can
cross the fetch and accepts 0–56 clocks. The remaining parked cuts
match H-closed exactly. The live second read is graded against its
matched H-closed row through +12 VI clocks.

| H offset (VI clocks) | Live prefix-two excess (CPU clocks) |
| ---: | ---: |
| −24 | 12–64 |
| −12 | −36 to −3 |
| −6 | 8–40 |
| 0 | −36 to 12 |
| +6 | 12–64 |
| +12 | −24 to 24 |

At the stock setting, live DMA must also reduce the parked excess by
at least 24 CPU clocks. The bands cover the phase-dependent crossing
jitter observed in both console orders. At +24 the live second read
can open at different ages from the DMA offer and with different MEM_ADDR
readbacks inside a matched beam bracket. That cut and live timings at
prefixes one and three retain the observations alongside the scored checks.

One live visit per horizontal window and phase replaces the LW with a
register operation in the same warmed loop. Eight iterations take 108
CPU clocks and reach the second-read window with no CPU RDRAM access
inside the measured loop. The guest checks that duration, the same
opening and starting-cursor conditions, and the normal SP payload and
drain. The after-cursor brackets show SP progress during a common CPU
interval and preserve the uncertainty in sampling time and address.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 first-fetch-shift.z64 2840 11
python3 -B tools/check_rsp_beam_first_fetch.py mailbox.bin --check --json
```

#### Parked-SP CPU prefixes across the first visible fetches

BBR1 (#2840 parameters 7 and 8) keeps the BBS2 halfline-142 aperture,
320-pixel scanout at physical `0x627e40`, gap 1 and the uncached LW
at `0x801ea27c`. The SP stays halted, with no DMA. Each visit starts
the same loop and stops after its own prefix of 1–36 loads. The two
CPU rings remain at `0x626e40` and `0x726e40`. Both rings run with
settled horizontal fetch open and closed in Count phases 0 and 3.
Parameter 8 starts with the reverse visits.

The worker acquires the 140→142 VI edge before its Count-phase
opening gate. The first LW follows the last opening stamp by seven
CPU clocks in the warmed loop. A secondary set changes only the
programmed pre-loop wait by −16, +16, +32 or +48 Count and replays
the first three loads at each shift. It preserves the ring body and
reports the realized opening with the preceding RI and SP snapshot.

The last iteration's Count tap stays in place. After the loop
exits, a separate Count triplet recovers the closing half. The
closed control verifies the stable four-Count, eight-clock distance
from the last in-loop tap to that triplet across both opening halves.
The packet retains the original tap and the later triplet.
[VR4300 load interlock and Count, §§4.6.5 and 6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

The ROM checks matched beam apertures, refresh settings, parked SP
cursors, data guards, exact closed timings and selected visible
prefixes and signed bank contrasts. Boundary rows with moving
fetch edges remain observations. #2869 runs the same-bank first-load
pair and the full 24-load quartet by default on NTSC with Expansion
Pak. It also scores two first-load cuts across the vertical preload
boundary. The scoped parameters retain the full original schedule.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 bbr1.z64 2840 7
python3 -B tools/check_rsp_beam_release.py mailbox.bin --check
```

#### Compare-edge parked read train

Run #2840 with parameter `0x13` or `0x14` for reciprocal precise
launch sweeps. Both use the stock parked-SP worker, the two ring
addresses, and the nominal visible and H-closed windows. The one-NOP
series visits prefixes 1, 2, 6–7, 10–12, 27–29, and 36. The 0- and
3-NOP controls use prefixes 10–12 in both rings and windows.

The observer acknowledges VI while CURRENT is at halfline 140. It
enables VI alone on MI and brackets the fresh halfline-142 compare
through CP0 Cause. The saved DPC origin controls phases 0 and 3 at
the final opening stamp. The programmed stamp ages are 365, 379,
391, and 397 Count relative to the upper Cause bracket. The worker
still reaches the first LW seven CPU clocks after that stamp. The
packet retains both Cause reads, the surrounding CURRENT bracket,
the RI and SP snapshots, and the opening and closing triplets.
[VI compare and acknowledgement registers](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm)

The ROM checks the exact closed cadence and matched opening
apertures. It checks the quiet first read at the early and middle
cuts, the delayed first read at +397, and the visible second-prefix
excess at +379. At +379 it also grades the shift in the 11-load
same-bank minus other-bank excess between 0 and 3 NOPs. The mixed
first-read outcomes at +391 and the later prefix boundaries are
available in the raw measurements.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 bbr-precise.z64 2840 13
python3 -B tools/check_rsp_beam_release.py mailbox.bin --check
```

[Compare-edge qualification](qualification/rsp-dma.md#bbr1-precise-read-train)

#### First high IP2 in the parked read train

Run #2840 with parameter `0x15` or `0x16` to date the first
high IP2 sample in CPU clocks. The stock one-NOP read loop and
first LW address are shared with the compare-edge sweep. Both
rings run in visible and H-closed windows with SP parked.

The sampler captures the line-140 VI interrupt, then arms and
acknowledges line 142. It uses the previous edge to center 21
consecutive Cause reads on the fresh compare. The Count pair
identifies the first read's CPU half. The guest checks the
low-to-high sequence, continuity from line 140, and the
surrounding CURRENT reads. The worker uses the Count containing
the first high sample to schedule the same DPC-relative opening
gate. The packet retains the raw train and both opening and
closing Count triplets.

The 2-, 27-, 28- and 29-load prefixes use +359 through +371
Count at three-Count steps. The 1- and 2-load prefixes use +379
and +385 through +397 at three-Count steps. Both families use
phases 0 and 3, with all six phases at the respective +365 and
+391 centers. The reverse selector reverses the windows, launch
ages, phases, prefixes and rings. The decoder reports first LW
age from first sampled high in CPU clocks, and retains both
RI BANK endpoints and the matching H-closed timings.

The ROM checks every H-closed cadence and the quiet first read
at the +379 flank. It also scores the delayed first read at
+397. At phases 0 and 3 the closed first read takes 50 CPU
clocks, and at the other phases it takes 49. Each further
closed read adds 45 clocks. The observed transitions between
the scored flanks and the longer visible prefixes remain in
the packet.

Compact #2869 uses this observer at +368 Count for the two
H-closed preload origins. Each origin settles across an empty
field before arming vertical preload. The compact packet keeps
the first-high witnesses alongside the exact 50- and 42-clock
checks for offsets −32 and zero.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 bbr-first-high.z64 2840 15
python3 -B tools/check_rsp_beam_release.py mailbox.bin --check
```

[First-high qualification](qualification/rsp-dma.md#bbr1-first-high-cause-read-train)

#### Shared VI row prefixes

BBR1 parameters 9 and 10 use the same parked-SP prefix and reverse
the order of the two visits. They cover 1–3 and 19–23 loads at the
original halfline-142 opening in Count phases 0 and 3. The VI width,
scale, control and horizontal span and the warmed LW PC remain
fixed. The original-origin arms put the CPU probe in the page of the
VI center line, a different page of that bank, or the other bank.
The nominal three source lines start at
`0x62fdc0`, `0x630040` and `0x6302c0`. The CPU loads use
`0x630640`, `0x626e40` and `0x726e40` with identical in-page offsets.
The shared probes and their guards fit beyond all three scanlines.

A second pair holds the CPU probes at `0x6307a0`, `0x626fa0`
and `0x726fa0`. One layout uses the original scanout origin. The
other shifts the origin by `0x240`, bringing all three source lines
within the shared 2 KiB page. The CPU probes keep the same physical
addresses across that pair. The scanline placement follows the
programmed vertical window and unit Y scale. Beam and CPU records
bound the observation aperture.

Before each beam wait the harness reads a fixed other page in each
bank to control the row state left by the previous CPU probe.
The ROM requires intersecting beam brackets across the six visits
at each prefix and phase. The guarded DPC origin checks the actual
opening phase, and both RI states remain in the packet. The packet
retains each visible-minus-H-closed interval and the decoder
subtracts the shared-row interval from the different-row interval.
The H-closed control retains the vertical window. Its first shared
load takes 42 clocks in the one-page layout. An empty vertical
window during calibration brought this first load back to 50.

At prefix 21, sharing the row still leaves at least one closed-loop
iteration of visible-fetch delay. The ROM scores this residual and
the extra different-row cost in the split-page layouts. It matches
the one-page origin shift at the same phase and opening brackets
for the decoder's observational row-cost comparison. The remaining
visible cuts retain their signed observations.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 bbr-row.z64 2840 9
python3 -B tools/check_rsp_beam_row_reuse.py mailbox.bin --check
```

#### CPU read cadence during VI fetches

BBR1 parameters `b` and `c` cover both visit orders at the nominal
three-line geometry. They branch through zero to three cached NOPs
between loads. The first iteration, worker address, LW PC, CPU rings,
SP parking, and Count close tap are common to all four spacings.
The VI halfline 140→142 bracket, +256 Count pre-loop wait, and
guarded DPC origin select the same openings in CPU phases 0 and 3.

Each visit measures H visible and H closed, keeping the vertical
window programmed. It covers prefixes 1, 2, 6–7, 11–12, 16–17,
19–22 and 35–36 at the three nominal CPU addresses above. Version 4
records every arm's measured cycles, opening and closing stamps,
and raw RI snapshots at both ends.

Compare the visible interval to its own H-closed control before
subtracting another bank or row. The decoder indicates whether the
opening brackets intersect and the RI configuration agrees with
RI BANK masked. It also retains the RI BANK bit, which can differ
between visits at the same beam aperture.

The first load takes 50 CPU clocks. With H closed, the zero-NOP
loop alternates 43 and 44 more clocks per load. The stock loop takes
45. Two NOPs add one clock on the first back edge and then return to
45 clocks per load. Three NOPs alternate 46 and 47. The ROM scores
these exact controls, the early bank contrast between three and
zero NOPs at prefix 11, and the stock and two-NOP bank penalties at
prefix 21. It compares those two spacings to zero NOPs again at
prefix 36. The exact collision positions remain observations.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 bbr-cadence.z64 2840 b
python3 -B tools/check_rsp_beam_cadence.py mailbox.bin --check
```

#### Vertical preload page with H closed

BBR1 parameters `d` and `e` keep the fixed prefix-one worker and park SP.
The CPU load targets are `0x6307f0` and `0x62ff00`, in two consecutive
2 KiB pages of the same physical region. They and their guards are outside
the tested source lines. The fixture keeps 320-pixel RGBA16 AA0, pitch 640,
unit Y scale and H_START zero. It crosses active and empty vertical windows,
Count phases 0 and 3, and both visit orders. Parameter 14 starts in reverse.

At halfline 142 the VI origin is `0x628080` plus a signed offset of
−64, −32, 0, +32 or +64 bytes. At halfline 144 the base is `0x627e00`.
Subtracting one pitch keeps the calculated preceding source line at
`0x630000` plus the same offset. Only that line's start changes pages
between −32 and zero. The two preparatory reads stay at `0x627e40` and
`0x727e40`. The worker retains the guarded DPC origin, RI settings, VI
edge brackets, both Count triplets and settled data guards.

The ROM checks matched openings before scoring. Closed-H with empty V
takes 50 CPU clocks through the first tap at either CPU address.
With active V, the load in the selected page takes 42 clocks. The
compact Default packet retains two center-page taps, at −32 and zero,
alongside the original six control observations.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 bbr-preload.z64 2840 d
python3 -B tools/check_rsp_beam_preload.py mailbox.bin --check
```

## Reciprocal CPU and wrapping DMEM DMA bandwidth

IDs 1021–1023 use test 277’s 64-row, 4,096-byte incoming DMEM
descriptor with a 4,088-byte skip and the same source buffer.
Each row compares three 12,000-Count windows. The parked CPU runs
a cached Count loop during DMA. The reading CPU runs the same
uncached-load loop as IDs 854–857, first with DMA and then in a
matched SP-idle arm. Trial order rotates. The guest checks the
CPU checksum, active source and local cursor agreement, terminal
DMA registers, and every final DMEM word.

| ID | Bus condition |
| --- | --- |
| 1021 | Quiet, with the VI horizontal window zero |
| 1022 | Active 16-bit VI scanout |
| 1023 | An outstanding RDP fill list, with the VI horizontal window zero |
| 1047 | The #1023 bandwidth window with the CPU read buffer at the original address (`0x335840`), with Expansion Pak |

The three conditions share a fixed launch halfline. Both edges
record the actual beam. The RDP arm requires activity through the
window and verifies the later FullSync and framebuffer. Each SP
cursor estimate uses two source reads around the local cursor.
Subtracting the endpoint intervals gives a range for payload bytes
copied during the window, including the sampling overhead. The
paired bytes and CPU-read differences measure the effects in both
directions. Test 1020 separately samples SP progress at the first
ordinary SI completion.
[Raw report format](results.md#text)

| ID | Accepted loaded-minus-idle CPU reads | Accepted reading-minus-parked SP bytes |
| --- | ---: | ---: |
| 1021 | −230 to −208 | −28,500 to −22,000 |
| 1022 | −200 to −160 | −27,500 to −20,500 |
| 1023 | −130 to −100 | −29,000 to −21,500 |
| 1047 | −230 to −205 | −29,000 to −21,500 |

Each of four paired samples must meet the limits. For #1022
the SP byte contrast is an interval. Each pair subtracts the
parked arm's upper endpoint from the reading arm's lower endpoint
and the parked arm's lower endpoint from the reading arm's upper
endpoint. Every interval must intersect the listed band.
The other bus conditions use the SP byte midpoint. The guest
launch halfline is 192 and the measured
CPU budget is 12,000 Count. For #1022, a single scratch routine
warms the entire measurement path and output lines before the transition
from halfline 190 to 192. It releases SP on that transition and gates the
two cursor samples at +512 and +12,900 Count. The CPU window opens at
the +768 gate. Each gate must be reached within four Count.
Bit 25 in the result bitmap indicates
the CPU contrast is outside its range, and bit 26 indicates the
SP contrast is outside its range. Bits 0–23 contain the three
arms’ structural checks in eight-bit groups. Bit 24 records a VI
setup mismatch. [Console qualification](qualification/rsp-dma.md#reciprocal-cpu-and-wrapping-dmem-dma-bandwidth)

### DPC command admission during the bandwidth window

In ID 1023 both edges of each SP-active arm require raw MI.DP
clear. During fetch, aligned CURRENT lies between START and END
exclusive of END, and DPC DMA_BUSY is set. At terminal CURRENT,
DMA_BUSY and the pending range bits are clear, while command or
pipe busy still indicates rendering.
With the SP idle, the same list must reach END with DMA_BUSY
clear and raw MI.DP still clear at both edges. The existing
status, transfer arithmetic, FullSync and framebuffer checks
also apply. The two admission failures use bits 27 and 28
for the SP-active and SP-idle cases.

Four additional probes run after the scored bandwidth windows.
They use the same phase, list and DMA geometry, with two
reciprocal orders of SP-active and SP-idle. The CPU brackets the
DPC END offer and subsequent SP release or idle reference.
It then samples DPC END, CURRENT, STATUS and raw MI between
two SP_STATUS reads. The trace retains independent brackets
for SP BUSY rise and drain, first valid CURRENT beyond START,
CURRENT reaching END, raw MI.DP and resumed fetch from the
last cursor observed with SP BUSY and DPC DMA_BUSY both set.
It retains the first sample and a checkpoint at least 12,000
Count after release.

The signed CURRENT-advance differences are observation
intervals. They include MMIO polling and can overlap device
transitions within one sample. Bit 29 identifies a probe setup,
terminal DMA, drawing or ACK failure. The separate #1035
pre-release sampler retains its own lead-in and can observe a
list that was already fetched before the SP is released.
[Console qualification](qualification/rdp-commands.md#dpc-command-admission-during-the-bandwidth-window)

### Maximal DMEM DMA under concurrent CPU, DP and VI work

ID 1035 runs one RSP-issued `RD_LEN=FFFFFFFF` into DMEM on an
Expansion Pak console. The effective geometry is 256 rows of 4,096
bytes with a 4,088-byte source skip. Each row replaces the entire
DMEM bank. A resident IMEM program waits for BUSY to drop, then
executes BREAK with the SP interrupt-on-BREAK disabled.
The source starts at physical `0x400000` in the reserved workspace on
every run. ID 1036 covers maximal transfers across the 4 MiB boundary.

The trial crosses three independently controlled contenders, then
repeats the eight arms in reverse order:

- The CPU runs the same checksum and Count loop through cached or
  uncached aliases of the same private RDRAM words.
- The same eight-fill RDP list is already complete and acknowledged
  or is submitted just before SP release.
- VI runs the same 16-bit mode with a visible window or a zero
  horizontal window. The RSP release is aligned to halfline 192.

On PAL, #1035 programs H_SYNC and both LEAP periods to 3155 to
compensate for the faster physical VI clock. The fixed Count
checkpoints and halfline-224 comparison keep the same reference
as the NTSC fixture.

Nine sparse Count checkpoints retain both SP cursors, both LEN
aliases, BUSY/FULL, VI_CURRENT, DPC status and CURRENT, raw MI and
completed CPU loads. Two DRAM reads bracket SP_MEM_ADDR and the
other SP registers. The first four checkpoints must show coherent,
advancing active cursors. After drain, the test checks both
terminal cursors and LEN aliases, all 1,024 words from the final
row, the RDP framebuffer endpoints and DP acknowledgement.
At +49,152 Count, each reciprocal repeat pairs arms that differ
in one contender. The pair retains both release-relative Count
brackets, requires matched launch and checkpoint VI phases and
subtracts the cursor intervals as active minus control. The CPU
and VI cursor intervals have independent score bits. The CPU
bands distinguish the calibrated lower and upper source placements
and allow the observed spread. The original trial bitmap still checks
DP delivery, terminal state and payload.

At the fixed `0x400000` NTSC placement, the existing drained-DP
quartet also scores the two absolute cursor bounds and cumulative
CPU load count separately at +4,096 and +49,152 Count. The launch
halfline is 192, with checkpoint halflines 194 and 224. The later
cut also scores the CPU contrast under visible VI minus the same
contrast under blank VI. Each interval is calculated from the full
cursor brackets in one reciprocal traversal. The early differences
and outstanding-minus-drained DP remain available for analysis.

`RUN 1035 00000001` keeps DP drained throughout and crosses blank
and visible scanout with cached, uncached and paced uncached trains.
All three use the same installed LW PC and physical `0x295840`
CPU words. The paced arm adds 72 NOPs after each load. This places
the spacing between accesses while the load, address rotation and XOR
stay fixed. The loop retains load count and checksum in registers until
each Count deadline. The original and new profiles record RI_REFRESH
before launch setup and after SP drain. Those snapshots verify the
programmed refresh state and record bank parity.
[VR4300 User's Manual, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=171)

[Raw report format](results.md#text) ·
[Console qualification](qualification/rsp-dma.md#phase-matched-maximal-dmem-dma-and-rdram-placement)

#### CPU read spacing and SP restart

`RUN 1035 00000002` selects MDS1, a reciprocal uncached CPU
spacing sweep on the MDV1 placement. It holds the RSP read
at 256 rows of 4,096 bytes from physical `0x400000`, the CPU
ring at `0x295840`,
the drained RDP list, refresh configuration, beam anchor and
all four Count cut schedules. Each blank-VI spacing uses a live
SP arm and a parked arm. The visible-VI control repeats both
endpoints. The parked arm writes zero to SP_STATUS at the same
launch PC and checks that the cursors and DMEM guards hold.

At zero extra clocks the installed loop follows the #1035
Default worker's hot instruction sequence. The load at
`0x801a6058`, the independent increment and the dependent XOR
in the back-branch delay slot stay fixed. The branch target
selects 0–6 NOPs in the same warmed I-cache line before the
next iteration. This changes the slots after the consumer
without changing the steady instruction or address sequence
elsewhere in the loop. The cached MDV1 and 72-NOP arms belong
to parameter 1.
[VR4300 User’s Manual §4.6.5](https://hack64.net/docs/VR43XX.pdf#page=110) ·
[Count register §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

The scope records Count before and after each CPU train, the
cumulative loads and XOR, and the SP cursor brackets including
+4,096 and +49,152 Count. It retains the launch, DP, beam and
RI witnesses and checks the final SP state and payload.
Two CPU clocks correspond to one Count tick. The loop spans
retain Count quantization and exclude the MMIO observations
between trains.

At +49,152 Count in each reciprocal blank-VI visit, the ROM
checks that adding the first extra clock costs the CPU 15–32
loads and advances the SP cursor by 768–3,904 bytes. The
cursor check uses the entire signed difference of the two
read brackets. Gaps 1–6 each complete 1,138–1,158 loads
between the first and fourth cuts, excluding the initial
CPU train. At the fourth cut, each later gap stays within
eight loads and 1,536 cursor bytes of gap 1. These contrasts
require the same VI halfline and overlapping release-relative
Count brackets.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 mds1.z64 1035 2
python3 -B tools/check_max_dmem_vi.py --check mds1.bin
```

### SWS1 CPU word service at the first #1036 checkpoint

Parameters 1 and 2 of #1036 run the same active wrapping read
from physical `0x3f0000` in opposite visit orders. The
256 × 4,096-byte transfer uses skip 4,088 and wraps through
DMEM. The RSP owns the request. VI runs with H_START closed
and release is matched to halfline 192. The original DP list
is complete and acknowledged before release. RI refresh stays
enabled. RI witnesses are taken before launch and after SP is
idle. [RSP Programmer's Guide, DMA length encoding](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=84)

At each of five settings from 4,088 through 4,104 Count,
the CPU times one or four loads from `0x335840` or
`0x535840`. Separate visits use the KSEG0 or KSEG1 alias
for the same load sequence. The code is copied to fixed
scratch and warms its full instruction path and the CPU buffer
before the beam gate. The rotating uncached lead-in is shared
by all four matched visits. A fifth visit uses cached loads
for that lead-in and executes the same final cached word load.
[VR4300 User's Manual, §§3.2 and 6.3.3](https://hack64.net/docs/VR43XX.pdf)

The assembly keeps the first return, full interval and returned
words in registers until after the observations. A single
SP_DRAM_ADDR read brackets each side of the timed loads, and
another at a common Count age compares progress independently
of how long the loads took. The ROM scores CPU timings and the
progress difference between the two lead-ins at intersecting
release-relative cursor apertures. Every visit checks terminal
SP and DP state, the final DMEM row, and the CPU buffer guards.
The zero-parameter #1036 run retains the original placement
matrix and its existing checks.
[Scope qualification](qualification/rsp-dma.md#sws1-cpu-word-service-at-the-4-mib-crossing)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sws1.z64 1036 1
python3 -B tools/check_sp_word_service.py raw.bin --json service.json
```

### Sustained wrapping DMEM DMA under CPU and VI load

ID 1500 follows #1035's Count-based
CPU/VI matrix in a private fixed-address arena. The RSP issues
`RD_LEN=FFFFFFFE` from physical `1D40E8` to DMEM `0380`. There are
256 rows of 4 KiB and 4,088 source skip bytes. The CPU reads 64
words at `335840` through either alias of the same lower-memory
buffer, in a skip hole of the DMA source. The cache-warmed
observer uses the same Count and checksum loop. NTSC VI at
halfline 192 uses a tagged private surface at `3D8000` with
visible or zero H_START. Four visits reverse order.

A real FullSync primes the same mapped DPC range once. The CPU
ACKs it and verifies unchanged terminal CURRENT/END and raw
MI.DP clear at every cut. AI is idle. The common live window
uses +32,768 and +106,496 Count. The late window uses +155,648
and +243,712. Every cut records the Count aperture, raw beam,
two source cursors around the local cursor, both LEN aliases,
BUSY/FULL, DPC and CPU load progression. The decoder computes
a service rate only between two coherent live samples. Final
DMEM tags, canaries, BREAK, MI.SP and ACK have separate checks.

```sh
# USB commands on accu64.z64: RUN 1500, then RAW 1500
python3 -B tools/check_sp_dma_sustained.py report.bin \
    --reference cold-a/report.bin --reference cold-b/report.bin --check-timing
```

The optional timing score compares the combined arm's late
active rate and final-cut payload to the supplied cold packets.
The decoder preserves signed cursor and CPU-load effects for
the other arms and the signed native residuals. The Count
bounds for drain span the last observed active cut and the
first terminal observation.
[Console qualification](qualification/rsp-dma.md#sustained-wrapping-dmem-dma-under-cpu-and-vi-load)


### Sustained DMEM DMA CPU ring placement

ID 1501 keeps the source, RSP
program, NTSC mode and CPU loop from the sustained matrix.
It visits `335840` and `2B5840`, both equally aligned
source skip holes in the same 2 MiB region. Each placement
uses the same cached and uncached aliases, visible and zero
H_START arms, and per-arm Count deadlines. Four visits
alternate forward and reverse order.

The uncached cuts at +92/+96/+100k blank and +119/+123/+127k
visible target the original ring's source crossing of
`300000`. Additional cuts at +137/+141/+145k blank and
+174/+178/+182k visible bracket the smaller address's
crossing. The cached arms use earlier cuts. Every snapshot
keeps its actual Count and beam brackets, both DRAM reads,
the SP cursor and LEN aliases, CPU load counts and checksum,
and the DPC and MI guards. The decoder retains separate
crossing apertures, live rates and signed low-minus-high
payload and CPU load counts. Its optional timing check uses
paired relocation at +96k blank and +123k visible against
two independent cold captures.

```sh
# USB commands on accu64.z64: RUN 1501, then RAW 1501
python3 -B tools/check_sp_dma_sustained.py report.bin \
    --reference cold-a/report.bin --reference cold-b/report.bin --check-timing
```

[Console qualification](qualification/rsp-dma.md#sustained-dmem-dma-cpu-ring-placement)


### Clean D-cache refills during wrapping DMEM DMA

ID 1502 shares the sustained
fixture's RSP program, wrapped transfer, drained DPC check, and
visible or H_START-zero launch at NTSC halfline 192. At
+16,384 or +106,496 Count, the CPU primes the same 48 clean
16-byte lines at `335840`. Both arms execute 48 Hit Invalidate D
operations. The cold arm addresses the primed tags and the warm
arm addresses different tags at the same indices. The timed
load loop, addresses, checksum and opcode cadence are identical.
The CPU reads one word per line without stack or data stores in
the loop. Four visits reciprocate warm and cold order.

The guest saves Count and SP_DRAM_ADDR on either side of the
loop, plus full SP, DPC, MI and beam snapshots before and after.
The shared nominal cuts follow +16,384 and +32,768 Count after
the initial deadline. The decoder keeps each actual aperture and
subtracts the initial cold-minus-warm payload difference from the
later paired difference. A cut after drain has no active-rate or
paired payload estimate. Region labels describe which 1 MiB
address ranges the CPU and DMA touched in the observed aperture.

```sh
# USB commands on accu64.z64: RUN 1502, then RAW 1502
python3 -B tools/check_sp_dma_cache_refill.py report.bin \
    --reference cold-a/report.bin --reference cold-b/report.bin --check-timing
```

Functional checks cover payload, DRAM guards, live cursor
coherence when available, and SP BREAK, IRQ and ACK. The optional
comparison separately reports paired CPU Count, DMA residency
and the first common-cut payload against independent cold
captures. The two visit orders retain their own payload bands.

[Console qualification](qualification/rsp-dma.md#clean-d-cache-refills-during-wrapping-dmem-dma)


### Dirty D-cache victims during wrapping DMEM DMA

ID 1503 shares the sustained
wrapping read from `1D40E8` to DMEM `0380`. Each arm reads the
first word of 48 cached lines at `335840` with the same code.
The resident control primes the target lines. The two replacement
arms prime the same-index alias at `337840` as clean or dirty.
The setup checks original backing and 48 resident tags. The
dirty arm must publish exactly 48 backing updates by the final
check. Assembly keeps cached stores and stack traffic out of
the measured read loop.

The RSP launches at NTSC halfline 68. The baseline snapshot
targets +106,496 Count, and the CPU burst follows at +108,544
near halfline 140. The two visits reverse the resident/clean/dirty
and H_START-zero/visible order. Count brackets, beam, SP
status/LEN and both DRAM cursors surround the read loop and
the common cuts. DP is drained and acknowledged before the
matrix, RI refresh stays enabled and final data, SP IRQ/ACK
and guards are verified independently.

The signed payload subtracts the initial dirty-minus-clean
difference from the dirty-minus-clean difference at a common cut.
The optional comparison uses only the first common cut at
+114,688 and keeps the two visit orders separate. Active same-region
bursts and intersecting Count apertures are required. A drained
or unmatched pair remains unmeasured. Per-burst rates and CPU
Count are retained as observations.

```sh
# USB commands on accu64.z64: RUN 1503, then RAW 1503
python3 -B tools/check_sp_dma_cache_victim.py report.bin \
    --reference cold-a.bin --reference cold-b.bin --check-timing
```

[Console qualification](qualification/rsp-dma.md#dirty-d-cache-victims-during-wrapping-dmem-dma)

### Maximal DMEM DMA across the 4 MiB boundary

ID 1036 keeps VI at the zero horizontal window with the same
16-bit timing and launch halfline, drains and acknowledges the
same RDP list before every release, and runs uncached CPU reads
in every arm. It compares the fixed test buffer at physical
`335840` with `535840`, the same offset in the next 2 MiB device.
The upper CPU buffer occupies a skip hole in every SP source.

In one cold batch the same maximal descriptor starts at
`3C0000`, `3F0000` or `404000`. The first two checkpoints,
+4,096 and +12,288 Count, verify that the early window stays
below 4 MiB, crosses the boundary, or starts above it. Both CPU
placements run at each SP address in reciprocal order. The
test checks both terminal cursors, LEN aliases and the entire
last row. It reports signed CPU-bank effects at the first four
checkpoints. Those effects are measurements for these addresses.

The fixture requires an Expansion Pak. Accu64 keeps the DMA ranges
and the fixed CPU-read page outside the heap so the same physical
addresses are available on cold and targeted runs.

[Console qualification](qualification/rsp-dma.md#phase-matched-maximal-dmem-dma-and-rdram-placement)

### Matched DMEM descriptor length and source placement

ID 1037 crosses 64 and 256 incoming DMEM rows with SP starts
`24F0E8` and `3C0000`. Both descriptors use 4,096-byte rows and a
4,088-byte skip. The RSP uses the same instruction body and changes
the encoded row count or source address. Across all eight arms the
VR4300 runs one cached instruction loop reading 64 uncached words
at `335840` or `535840`. Each arm is repeated in reverse order.

VI uses a zero horizontal window and the same 16-bit timing, with
release at halfline 192. The prior RDP fill is drained and
acknowledged before release. The +4,096 and +12,288 Count samples
must show BUSY on both sides of a coherent cursor aperture, an
empty FIFO and both DRAM cursor reads still in the starting 2 MiB
device. Their raw records include both LEN aliases, VI_CURRENT,
DPC state, MI and cumulative CPU reads. Bytes and loads are
reported as upper CPU minus lower CPU, 256 rows minus 64 rows,
and `3C0000` minus `24F0E8` at matched beam phase.

After the prior DP drains, the matched matrix reads the idle register
train into the live trace slot at VI_CURRENT 190. At 192 it takes the
scored pre-release sample at the same address. This warms the sampler
and its stores before they can shift the RSP release phase.

At each checkpoint, the guest scores the CPU-placement contrast
for each length and SP source, and the length contrast for each
fixed CPU and SP address. The source-placement contrasts are
reported separately. The physical tolerance at `24F0E8` and for
the length contrast is ±4,000 payload bytes and ±32 CPU loads.
At `3C0000`, upper-minus-lower is bounded at +6,500 to +13,000
bytes and −33 to −14 loads at +4,096 Count, and +22,500 to +34,000
bytes and −88 to −44 loads at +12,288 Count.

The terminal checks verify SP status, cursors and LEN, the final
1,024-word row, and the drained RDP payload and ACK. The low SP
range traverses live RDRAM, so each final row is sampled
uncached before release and checked again after drain. The two CPU
buffers are initialized before DMA at addresses kept outside the heap
on Expansion Pak runs.

[Raw report format](results.md#text) ·
[Console qualification](qualification/rsp-dma.md#matched-wrapping-dmem-rows-and-source)

#### First-checkpoint register prefixes

`RUN 1037 00000001` runs the NTSC 64-row fixture on both SP sources
with the CPU words at `335840`. It uses the original +4,096 Count gate,
the same uncached loop at +4,192 Count, and the resident loop at +4,096
Count. H remains closed and the RDP list is drained before release at
halfline 192. Each combination runs in reciprocal order.

Separate visits stamp each register's issue and return cuts. The
return cut stamps after the load and before the sampled word's store,
so the store's cache miss cannot extend that bracket. A separate visit
runs the complete original train. Each cut installs a jump at its
named instruction boundary and stamps Count in the jump's delay slot.
The preceding loads and stores keep their original PCs and spacing.
The other checkpoints and the terminal read replay the displaced
instructions and complete the train. The live trace is cleared through
its uncached alias to preserve cold trace-slot state. The cut code is
outside the RDP buffers and the capture is outside both SP source ranges.

WRP1 retains the launch bracket, both early checkpoints, sampled
register values, CPU load counts and terminal witnesses. Its guest
grade includes the original phase and payload guards, live DMA cursor
checks, and two full-train controls. The shift must advance the first
sampled cursor by at least 128 bytes at the same halfline, and the
resident loop must complete at least twice as many CPU loads as either
uncached loop. The absolute return and full-train stamps are diagnostic.
They include trace-line allocation and the realized bus phase.
Comparing separately launched prefixes requires checking their opening
apertures and cursor placement.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 wrp1.z64 1037 1
python3 -B tools/check_sp_wrapping_prefix.py --check --json mailbox.bin
```

#### Hot SP register cadence

#1037 parameters 2 and 3 use the same 64-row RSP program, sources,
closed horizontal window, and drained DP list. The fixed sampler
warms its complete instruction image, brackets halfline 192 and
writes either CLEAR_HALT or zero at the same SP_STATUS issue PC
and at the same DPC-relative release phase. A Count gate opens
the train 4,096 or 4,097 Count after the release stamp, covering
both opening halves. Both parameters cover
reciprocal orders, with parameter 3 starting in reverse.

Separate visits read SP_DRAM_ADDR, SP_MEM_ADDR, SP_RD_LEN,
SP_WR_LEN or MI_INTR twelve times. Only the base address changes.
Each load has the same immediate register dependency. Count
stamps close after loads 1, 4, 8 and 12. All returned words stay
in CPU registers until the last stamp, after which the sampler
reads the closing beam and exports the data. The parked arm also
runs the complete DMA after measurement, so both arms check the
terminal registers and last row. The RSP guide describes the
address and length registers. The measured reply widths include
the CPU's dependent use and external service.
[RSP Programmer's Guide pp. 83–88](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=83)
· [VR4300 User's Manual §§4.7.9 and 6.3.3](https://hack64.net/docs/VR43XX.pdf#page=119)

The ROM scores the parked prefix widths and the added cost of
active DMA when the release-relative and beam-relative openings
overlap. MI is its own same-schedule control. The decoder reports
the SP-minus-MI change only for a common aperture covering all
four arms.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 wrh1.z64 1037 2
python3 -B tools/check_sp_register_cadence.py --check mailbox.bin
```

## Scalar ADDIU to branch issue timing

Test 1025 times a fixed 2,048-iteration RSP body with BEQ and BNE,
each taken and untaken. Adjacent and separated arms read the
destination of ADDIU. The separated arm swaps the producer with
the preceding NOP, keeping the tested branch PC fixed. The
independent arm keeps ADDIU adjacent and selects a preloaded
register with the same value. All three arms execute the same
instruction count. The outer loop uses a separate counter with an
intervening NOP before its backward branch.

The producer register is reset to zero for every iteration and then
set to one. A checksum assembled from the common delay slot and the
selected path verifies the branch outcomes. Each path has the same
executed length. The CPU bounds the SP HALT release and the first
HALT observation after BREAK at the same blanked VI halfline. It
checks the terminal PC, checksum, HALT/BROKE and idle SP DMA. The
guest uses no DMA during the body. Count brackets retain the CPU's
polling uncertainty. [Raw report format](results.md#text)

The CPU's opening Count read, SP release write and closing Count read share
one aligned I-cache line. The first fetch therefore completes before the
opening timestamp, and the bracket width is stored after the closing read.
This keeps a cold first launch from adding instruction-fetch time to the
measured release interval.

With tight polling, the accepted launch-to-HALT brackets are
18,312–18,568 Count for
untaken branches and 19,848–20,104 for taken branches. Both signed
dependency contrasts must fit within ±96 Count, including polling
uncertainty. These bounds apply to the tested operands and body.
For each case, the low bit of its two-bit section scores setup,
terminal state and the path checksum. The high bit scores absolute
and paired timing. Sections follow the case order in the raw report.
[Console qualification](qualification/rsp-execution.md#rsp-scalar-addiu-to-branch-issue-timing)

Before each arm, the CPU prepares the full launch, polling and return
instruction range. The build checks that its caller and alignment helpers
use disjoint I-cache indices. This keeps a cold instruction fetch before
the SP release store out of the first arm.
[Preparation and relocation check](qualification/warm-summary.md#branch-timing-preparation)

The CPU uses back-to-back status reads for repeats 0–1. For repeats
2–3 it waits at least 96 Count between read starts, using the same
RSP body and launch phase. The spaced cadence allows ±224 Count
around the same absolute centers and for the two dependency
contrasts. Each cadence requires every paired taken-minus-untaken
interval to fit +1,280–1,792 Count. This scores CPU-visible
completion separately from the effect of the preceding ADDIU.

### SIG2-clear BREAK with a graphics completion pending

ID 1101 follows the notification routing controls in IDs 295–297
and the active-IMEM-DMA sequence in ID 389. The CPU stages a prior
standalone FullSync with dispatch frozen. It launches a resident
audio control with SIG2 preset, unfreezes the RDP, and observes
and acknowledges the old DP before the first SP. A resident graphics producer reuses the ID 381
RSP submission path to offer the synthetic fill list, set SIG2,
and complete. The guest verifies and acknowledges that SP
notification independently. Both SIG2-set events use BREAK with
INTR_BREAK enabled.

The final audio launch reuses the same instruction body as the
first, with SIG1/SIG2 clear. The three arms place it before later
MI.DP, after later MI.DP and its ACK, or before later MI.DP with
INTR_BREAK disabled. In the last control, HALT/BROKE and the
post-BREAK PC witness retirement with MI.SP clear. In the IRQ
arms, the guest observes raw MI.SP, then checks that ACK clears it
and preserves HALT/BROKE. The subsequent FullSync and its ACK are
tracked separately. The guest does not run a game event queue.

Each run records END acceptance, terminal CURRENT, raw MI,
SP_STATUS and SP PC. In particular, the tuple at final audio
launch and at BREAK shows whether command fetch is still active.
The signed graphics-SP-to-DP Count bracket measures completion
latency independently of those command-bus observations.

### Halted long reads across RDRAM pages

LRP1 (#2536) issues SP_RD_LEN from a fixed warm CPU instruction image
while the RSP is halted. The destination is always DMEM offset `0x3f0`.
The source begins at physical `0x400000`, `0x400008`, or `0x400080`.
Each 2,048- or 4,096-byte row starts at the same offset within a 2 KiB
page. The two displaced sources visit the same number of pages. A
128-byte parcel model that restarts at each logical row and clips at
page boundaries adds a parcel per row at +8, with the same parcel
count at +128 as at the aligned opening.

The matrix uses eight and 64 rows. A 32-row 4,096-byte control holds
total transferred bytes equal to the 64-row 2,048-byte arm. The long
holdout uses #1108's original 256 rows, width 4,096, and skip 4,088.
It keeps the RSP halted and uses DMEM, so the original CPU and RSP
launch paths remain independently covered. The test checks the final
bank contents across both sides of the local wrap and retains the
settled address, RD_LEN, WR_LEN, STATUS, and raw MI.

The guest crosses an empty vertical field and stops VI, then brackets
a rising RI BANK edge before each offer. A parked Count wait precedes
fixed-cadence samples. One visit reads SP_DRAM_ADDR, one reads
SP_STATUS every 32 Count, and a third reads SP_STATUS every 96 Count.
The CPU keeps the last negative and first positive samples in
registers until the end of the aperture. Interval scores propagate
the brackets on the offer and both observations. Signed comparisons
use overlapping RI-relative offer apertures.

Default runs the primary BUSY matrix and the 64-row 4,096-byte cursor
arms in reciprocal order. `RUN 2536 1` and `RUN 2536 2` run the full
matrix and long holdout with opposite starting orders. Decode an
LRP1 capture with `python3 -B tools/check_sp_long_read.py packet.bin --check`.
[VR4300 Count register, §6.3.3](https://datasheets.chipdb.org/NEC/Vr-Series/Vr43xx/U10504EJ7V0UMJ1.pdf#page=164) ·
[Console qualification](qualification/rsp-dma.md#lrp1-long-sp-read-overlap)

#### Fixed-width skip matrix

`RUN 2536 3` and `RUN 2536 4` run the skip matrix in opposite
starting orders. Both compare 64 and 256 rows of 4,096 bytes at
source `0x400000` and the same DMEM offset `0x3f0`. The seven
skips are 0, 8, 128, 2,048, 3,968, 4,080 and 4,088 bytes. Every
geometry retains the regular and sparse BUSY observations, the
cursor bracket, length aliases and the final payload check.

Skip 2,048 keeps the same aligned row starts and page-change
count as the packed control while leaving a page between rows.
Skips 128 and 3,968 both preserve 128-byte alignment. Skips 8 and
4,088 walk the same alignments in opposite directions and differ
in their page-change counts. Skip 4,080 changes the short-fragment
distribution. The second 32-Count BUSY and cursor visits for
each 256-row arm start 16 Count later. The first visits retain
the original schedule, including the 4,088 holdout. The 64-row
4,080 cursor retains its half-period second visit, and the
sparse BUSY schedule is common to both visits.

For each 256-row geometry the ROM grades the regular BUSY and
cursor durations independently against original-console
references. It compares each measured bracket once and also
checks the signed geometry and observer contrasts. The compact
and legacy profiles use the half-period second cursor visit
for 64 wide rows at all three source offsets. The legacy 1 MiB
holdout retains its original schedule and uses the independently
calibrated cursor reference.

LRP1 version 3 retains each applied absolute band and signed
miss in Count. The decoder also reports the last active cursor's
distance from the final address and counts page clips under the
row-restart parcel hypothesis. The exact last active address
stays diagnostic, including for skip 4,080.
[RSP Programmer's Guide, pp. 83–85](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=84)
· [Skip sweep qualification](qualification/rsp-dma.md#lrp1-fixed-width-skip-matrix)
· [Independent timing qualification](qualification/rsp-dma.md#lrp1-independent-cursor-and-busy-timing)

#### Idle terminal BUSY around a half packet

`RUN 2536 00000005` uses the [three packed source offsets](#cpu-service-around-an-sp-half-packet)
with the CPU observer resident and the RSP halted. VI crosses an empty
field and stops before the test window. The fixed code image issues
SP_RD_LEN from the same PC after a bracketed rising RI BANK edge.
All arms use 32-Count SP_STATUS polls. The reciprocal visit offsets
the polling schedule by 24 Count. The guest retains the offer-to-clear
duration envelope from the offer and the last BUSY and first clear
reads, along with the final source, lengths, status and payload tags.

The absolute BUSY interval must overlap 30,288–30,360 Count.
The signed difference interval for each neighbor against +64 must
overlap −12 to +12 Count under the matched RI-relative offer apertures.
These checks test for a resolvable local extremum with the declared
polling resolution. [RSP Programmer’s Guide, DMA Wait](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=96)
· [VR4300 Count register, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

#### CPU-issued IMEM clear offers and drain

RSC1 uses #2536 parameters `10` and `11` for the forward and reverse
clear matrix. Parameter `12` samples the two four-offer short controls.
All parameters are hexadecimal.

The CPU issues SP_WR_LEN from a fixed, warm instruction image while
the RSP is halted and IMEM holds zeros. The offer order follows
[`rsp_bzero_async`, `boot/ipl3.c`](https://github.com/n64brew/realitydevkit/blob/db6698d2dcf744353053bdfde152761b6e0e3275/boot/ipl3.c).
It waits on DMA_FULL before each MEM_ADDR, DRAM_ADDR and WR_LEN
sequence, then waits on DMA_BUSY after the last offer. The register-only
control writes the same DRAM address in the final store slot to omit
the transfer. The tight poll has no programmed dwell. The spaced arm
adds a 48-iteration register delay only after a busy poll. The loader
fetches its polling instructions from cartridge ROM. The fixture
preserves the MMIO order with a bounded cached polling path. The
measurements cover the offer train and drain, with the boot's edge
stores, cartridge fetches and later stage-2 setup outside the interval.

The short train issues one, two, four or eight 192-byte one-row
descriptors. The first starts at `0x4d6108` or `0x4d67c8`, in
physical RDRAM. All eight descriptors fit in the initial 2 KiB
address interval at the first location. At the second the first
descriptor crosses the next 2 KiB boundary.

The long arms replay the independent descriptor groups from the
8 MiB boot clear with zero skip. The first group starts at
`0x400408` and issues three `0xfffff` words followed by
`0xdefff` and `0xbf7`. The second starts at `0x3e7008` with
four `0xfffff` words. It moves the two tail descriptors to
`0x3c7008` and `0x3d7008`, with length words `0xffff` and
`0xff7`. The address changes keep the writes in reserved RDRAM and
preserve the offsets within each 2 KiB interval. They change physical
placement. A length word of `0xfffff` requests 256 rows of 4,096
bytes, replaying all of zeroed IMEM for each row.

The sampler acquires a DPC phase reference with VI stopped and gates
each visit after a fresh rising RI BANK bracket with refresh enabled.
It records each CPU issue bracket, the last busy read and the first idle
read in registers. It retains raw DPC and MI before and after the
train, settled SP registers, a payload hash and the first unexpected
word outside the measurement. The guest checks every word in the
affected regions and both guards on each contiguous region. The
[VR4300 manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)
defines the free-running Count used for the brackets.

The realized DPC-relative opening residues are zero and five CPU clocks.
The first CPU offer opens 205–221 Count after the upper BANK sample.
For each valid visit, the guest checks interval overlap against its
assigned timing bands. The final offer to first idle read is 4–29 Count
for the register-only control, 48–71 for short tight polling, and
75–103 for short spaced polling. The two long groups independently
check first to final offer against 349,000–352,000 and 461,500–465,000
Count. They also check final offer to first idle read against
101,200–103,200 and 7,350–8,050 Count, respectively. Raw BUSY fall
and the signed matched contrasts are retained separately. A parked
address write can leave the previously settled public DMA cursor
visible. The active visits additionally check their own terminal
cursors and require a BUSY sample before idle.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rsc1-forward.z64 2536 10
python3 -B tools/scope_mailbox.py select accu64.z64 rsc1-reverse.z64 2536 11
```

### Outgoing SP write service

RSW1 uses #2536 parameters `13` and `14` for reciprocal sweeps.
Each visit starts from idle and writes from the same patterned, halted
IMEM bank into guarded Expansion Pak fixture storage. The destination
starts at offset `0x008` or `0x408` in the 2 KiB interval based at
`0x400000` or `0x3e7000`. This includes the earlier `0x400408` and
`0x3e7008` placements. Each descriptor uses zero SKIP. The 1 MiB arm
uses 256 rows of 4,096 bytes. The three 256 KiB arms use 4,096,
2,048, and 1,024 bytes per row.

Short single-descriptor controls use 512 bytes in one row, 1,024
bytes in one row, and 1,024 bytes in two rows. The 512-byte write fits
inside the first 2 KiB interval at either offset. The 1,024-byte write
crosses into the next interval at `0x408` and stays within it at
`0x008`. These controls vary the byte count, destination boundary,
and row count independently.

The cached sampler issues two identical descriptors back to back at
contiguous addresses. It times the third offer after the first clear
FULL read and brackets the next FULL fall and final BUSY fall
separately. The single-descriptor controls isolate the CPU observation
schedule. One polls FULL and BUSY continuously, one adds a 48-iteration
register delay after each busy observation, and one starts polling
near expected retirement. The two queue schedules apply the same
tight or spaced delay to the FULL and BUSY loops.

Before each offer train, the sampler waits for a rising RI BANK bracket
with refresh enabled, selects one of six Count phases relative to the
guarded DPC origin, and primes RDRAM with an uncached read eight bytes
before the first destination. The proof retains the launch and primer
brackets, its observed value, each length offer, the first poll, poll
counts, and the last set and first clear reads. RI reads are confined
to the launch bracket and endpoint snapshots. The guest checks the
complete payload, both guards, the source pattern and terminal SP
cursors with VI stopped.

The guest scores first service, the middle service between FULL falls,
and the final service between the second FULL fall and BUSY clear.
The admission grade keeps the third offer tied to the CPU's first clear
FULL read. The tight queue grade also checks the same-phase signed
`0x408` minus `0x008` contrast within each physical region. It propagates
the complete observation brackets through each difference. Each
single-descriptor control has its own first-service grade.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rsw1-forward.z64 2536 13
python3 -B tools/scope_mailbox.py select accu64.z64 rsw1-reverse.z64 2536 14
python3 -B tools/check_sp_write_service.py forward.bin reverse.bin --reciprocal --check
```

[Original-console qualification](qualification/rsp-dma.md#rsw1-outgoing-sp-write-service)

#### Outgoing SP write destination boundaries

RWB1 uses #2536 parameters `15` and `16`. Each descriptor
transfers 256 KiB to the region based at physical `0x400000`. The
same register-only delay precedes every single-descriptor first poll.
The tight control brackets both queue promotions and final BUSY
retirement. Each geometry gets its own DPC origin, and every offer
train has a fresh rising BANK bracket with refresh enabled. The
cached sampler reads a fixed uncached primer at `0x400000`.

| Row bytes | SKIP bytes | Source | First destination offsets |
| ---: | ---: | --- | --- |
| 2048 | 0 | IMEM | `000 008 078 080 088 3f8 400 408 478 7f8` |
| 1024 | 0 or 1024 | IMEM | `008 088 408 7f8` |
| 4096 | 0 | IMEM | `008 3f8 400 408` |
| 2048 | 0 | DMEM | `008 408` |

The [RSP Programmer’s Guide, pp. 83–84](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=83)
defines the width, row count, SKIP and local memory selection. Each
descriptor wraps the 4 KiB source 64 times. At 1024 bytes with SKIP
zero, the low 11 destination bits alternate between successive rows.
SKIP 1024 holds those bits fixed, with a 512 KiB stride between
descriptor starts. The settled DRAM cursor ends before the final
skip gap. The guest checks every copied word, each inter-row gap,
the final gap and both outside guards.

The guest scores the realized BANK and Count openings and the
retirement intervals. The signed grades compare individual timings
only at the same DPC phase and overlapping BANK-relative offer ages.
The decoder retains the three service stages and full signed
intervals. Read counts are diagnostic.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rwb1-forward.z64 2536 15
python3 -B tools/scope_mailbox.py select accu64.z64 rwb1-reverse.z64 2536 16
python3 -B tools/check_sp_write_boundary.py forward.bin reverse.bin --reciprocal --check
```

[Original-console qualification](qualification/rsp-dma.md#rwb1-outgoing-sp-write-destination-boundaries)

##### Outgoing SP tail rearm

RWB1 selectors `17` and `18` use the fixed primer and guarded
opening from `15` and `16`. The IMEM pattern, 128-row descriptors,
and 2 KiB destination-row stride are shared across the new
matrix. The 2048-byte rows have zero SKIP. Each of the offsets
`0, 8, 16, 24, 32, 48, 64, 72, 80, 88, 96, 112, 120` is paired
with the same offset plus 128 bytes. Offset `0x408` remains a
separate control. The 72-, 80-, and 88-byte pairs bracket the
recovery seen near the end of the offset contrast.

Three 1024-byte controls start at `0x000`, `0x008`, and `0x408`
with SKIP 1024. The first two stay inside one external page.
The last crosses by eight bytes. The contained 120-, 128-,
and 136-byte controls use SKIP to keep their destination-row
stride at 2048 bytes. Both width steps add one eight-byte beat.
Only the latter step adds a packet under the candidate packing
rule. The decoder exposes that packing as a hypothesis alongside
the measured offer and retirement spans.

The register-only late poll keeps a BUSY sample before retirement
in each geometry. The tight subset uses three queued descriptors
and reports the first and second FULL falls and the final BUSY
fall independently. The guest checks the phase, data, guards,
and qualified timing bounds per visit. Poll frequency is diagnostic.
Count advances every other CPU clock. At the normal 3:2 CPU-to-RCP
ratio, each Count is four common master ticks and an RCP clock is
three. The decoder carries signed interval uncertainty into the
per-row clock conversion.
[VR4300 User's Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[RSP Programmer’s Guide, p. 26](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=26)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rwb-tail-forward.z64 2536 17
python3 -B tools/scope_mailbox.py select accu64.z64 rwb-tail-reverse.z64 2536 18
python3 -B tools/check_sp_write_boundary.py forward.bin reverse.bin --reciprocal --check
```

[Original-console qualification](qualification/rsp-dma.md#rwb1-outgoing-sp-tail-rearm)

##### Contained SP row rearm by stride

RWB1 selectors `19` and `1a` run the same contained-row
matrix in opposite orders. A descriptor writes 128 rows at
a 2 KiB-aligned RDRAM destination from the same wrapping
IMEM pattern. Widths are 120, 128, 136, 152, 168, 192 and
200 bytes. SKIP sets the physical stride to 256, 1024 or
2048 bytes. Every row stays within a page. Of the 127
successors, 15, 63 or 127 begin on a new page, respectively.
The aligned 120-, 128- and 136-byte arms at the 2048-byte
stride reuse the earlier tail-rearm geometry and late
observer. The 128/136 pair also runs at each stride in the
three-descriptor tight queue.

The fixed cached sampler aligns each offer to one of six
openings from an independent DPC read and the fresh rising
RI BANK bracket. The single arm waits 1024 Count before
polling the first BUSY fall. The tight arm samples the two
FULL retirements and final BUSY fall independently. Both
retain the raw offer and retirement brackets. After the
measurement the ROM checks the payload, skipped words,
guards, source contents, and terminal SP addresses.

The signed width contrast subtracts the same-stride
128-byte control. The interaction subtracts two such
contrasts with a common CPU/RCP phase and an overlapping
BANK-relative opening across all four arms. The decoder
reports the interaction in Count and in RCP clocks per
additional page turn. These measurements bracket complete
descriptor service.
[VR4300 Count, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[RSP Programmer’s Guide](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=83)

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 rwb-stride-forward.z64 2536 19
python3 -B tools/scope_mailbox.py select accu64.z64 rwb-stride-reverse.z64 2536 1a
python3 -B tools/check_sp_write_boundary.py forward.bin reverse.bin --reciprocal --check
~~~

[Original-console qualification](qualification/rsp-dma.md#rwb1-contained-sp-row-rearm-by-stride)

#### Bounded SP register polls

RPF1 uses #2536 parameters `0x1b` and `0x1c`. Each outbound
descriptor transfers 128 rows of 2048 bytes with SKIP zero
from IMEM. It starts at one of four offsets from physical
`0x400000` (`0x000`, `0x008`, `0x088`, `0x408`).
The original RSW1 cache address, prepared `0x400000` primer,
blank VI state, DPC-relative opening and rising BANK bracket
set the launch context.

The natural arm gives the first FULL loop a budget of 1, 2, 4,
16 or 256 polls. Its original FULL branch must see the queue
occupied through the final read. The bounded path returns after
two offers. The fixed-trip FULL controls use budgets of 1 and
256 with zero, one or two real offers and the same instruction
positions. BUSY and equal-length NOP controls take 256 trips
at the two endpoint placements. The iteration counter controls
all forced visits.

The packet keeps both WR_LEN brackets and the first and final
poll brackets. Opening-to-opening and closing-to-closing intervals
separate the first reply from later cadence. The first load
bracket includes outstanding posted setup, the register request
and its reply. The corresponding NOP work and the suppressed
offer controls vary those contributions in matched layouts.
Payload, inactive destination, guard and terminal cursor checks
run after drain, outside the recorded interval.
[VR4300 User's Manual, write buffer](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[RSP Programmer's Guide, DMA registers](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=83)

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 rpf1-forward.z64 2536 0x1b
python3 -B tools/scope_mailbox.py select accu64.z64 rpf1-reverse.z64 2536 0x1c
python3 -B tools/check_sp_full_cadence.py forward.bin reverse.bin --reciprocal --check
~~~

[Original-console qualification](qualification/rsp-dma.md#rpf1-bounded-sp-register-polls)

#### SP setup writes and the first FULL reply

RPL1 uses #2536 parameters `0x1d` and `0x1e`. It runs one
fixed-trip FULL read from the RPF1 sampler at offset zero. A
matched NOP occupies each omitted SP setup instruction. The
six arms are no setup, first DMA only, first DMA plus the
second SP_MEM_ADDR write, first DMA plus both second address
writes, both launches, and both setups with just the first
SP_WR_LEN omitted.

The sampler keeps both SP_WR_LEN position brackets and the
first FULL bracket. It adds a register-only delay of 0 to
96 CPU clocks between the second bracket and the same FULL
instruction. The 131,072-clock control lets both transfers
drain before the read. Every arm uses the same warmed code,
fixed RDRAM primer, blanked and stopped VI, DPC-relative
opening and fresh RI BANK bracket. The contained 16- and
32-byte rows keep the 2048-byte stride, 128 rows and physical
starting addresses of the 2048-byte control.

The ROM verifies the data, the skipped bytes and guards,
the IMEM source, the final SP cursors, the FULL reply and
live DMA state. It scores the offer and opening intervals,
early and drained reply bands, and the signed zero-gap
setup increments across overlapping BANK-relative openings
at each DPC phase. For later active cuts it retains the
individual FULL reply brackets, which can include later DMA
beats. The decoder also reports the elapsed interval from
the first offer position through the close of the read.
[VR4300 User's Manual, write buffer](https://hack64.net/docs/VR43XX.pdf#page=120) ·
[RSP Programmer's Guide, DMA registers](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=83)

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 rpl1-forward.z64 2536 0x1d
python3 -B tools/scope_mailbox.py select accu64.z64 rpl1-reverse.z64 2536 0x1e
python3 -B tools/check_sp_launch_reply.py forward.bin reverse.bin --reciprocal --check
~~~

[Original-console qualification](qualification/rsp-dma.md#rpl1-sp-setup-writes-and-first-full-reply)

### Queued wrapping IMEM DMA across HALT

ID 1106 uses a completed RDP range. ID 1107 first acknowledges the
FullSync that precedes a steep COPY16 Z-off triangle and leaves the
triangle's DPC range blocked. Run 1107 on a fresh boot after any other
requested tests. The ordinary batch skips 1107.

The same scalar driver issues a 256-row IMEM read with 4 KiB rows and
a 4088-byte source skip, then queues a tagged 2 KiB IMEM-to-RDRAM
write to a private gap in the source allocation. The CPU releases
the RSP with INTR_BREAK enabled, waits 16,384 Count, and samples
BUSY, FULL, both cursors and raw MI before writing SET_HALT or
releasing the RSP from its SIG0 wait. The RSP stop is selected by a
single instruction in the resident program.

| Arm | Stop mechanism | BROKE | SIG2 | Raw MI.SP |
| --- | --- | --- | --- | --- |
| 0 | CPU writes SET_HALT | Clear | Clear | Clear |
| 1 | RSP writes SET_HALT | Clear | Clear | Clear |
| 2 | RSP executes BREAK | Set | Clear | Set |
| 3 | RSP writes SET_HALT, SET_INTR and SET_SIG2 | Clear | Set | Set |

The interrupt arms check raw MI before and after a CPU ACK. The
primary transfer has to remain active across the stop and the first
ordinary SI reply. The successor has to become active after the
primary transfer, then drain to its own terminal addresses while
the RSP stays halted. The guest checks the entire last IMEM row,
the successor payload and the RDRAM guards. A second SI reply
follows drain. Both transactions support the detected controller
configuration. Each stop, SI, promotion and drain checkpoint
retains the DPC tuple and its own raw MI bits.
The promotion checkpoint retains the BUSY/FULL state and first DRAM
cursor from the poll that finds the successor. Later reads in that
bracket can see the transfer reach its terminal address.

The early rows preserve an adjacent scalar instruction with a
resident immediate. Later rows copy a different immediate into the
same slot. The guest saves the stopped PC, records the register left
by the original execution, and then executes the copied instruction
from a controlled entry after payload verification. The controlled
entry also handles a CPU stop with a branch still pending. This
separates the stop boundary from the copied instruction's effect.
The guest retains the original stopped PC and requires it to stay
stable through drain. The Count brackets retain the CPU's sampling traffic and allow
comparison of the two DPC modes. [Raw report format](results.md#text)

#### Backing visibility and BUSY of the 2 KiB write

`RUN 1106 00000004` runs the IWA1 timing companion. It uses the
CPU-stop worker and the same complete RDRAM destination, IMEM source
and WR_LEN instruction as #1106. It runs with quiet SI, a drained
DPC range and VI stopped after an empty vertical field. RI remains
enabled and is sampled outside the observation window.

In the queued visits, cached CPU code polls for the final primary
row and anchors the delay to the closing stamp of the first qualifying
cursor read. It then takes one bracketed read of the first destination
word, last destination word, SP_STATUS or SP_DRAM_ADDR. Each read has
its own transfer visit. In the idle visits the RSP starts with the
same source bytes already in IMEM and issues the write at the same
instruction address without the preceding read DMA. The CPU anchors
these visits to release and halts the worker after drain. Compare
intervals within each anchor and transfer mode.

The sweep reverses visit order and retains the actual Count openings
and returns. It verifies the entire settled write, both destination
guards, terminal DMA state and instruction replay. Raw cursor samples
show progress independently of the changed words and falling BUSY.
Overlapping intervals leave order unresolved.
[Packet and decoder](results.md#iwa1-queued-imem-write-aperture)

### Mixed incoming IMEM and DMEM FIFO

ID 1108 pairs early and after-drain offers for two successor
destinations. In each arm the RSP writes RD_LEN `FFFFFFFE` for
`13F0`, a wrapping 256 × 4096-byte IMEM read with an effective
4088-byte skip. Every source row carries the same authored RSP
continuation and a different data pattern. Separate RDRAM supplies
the successor, with distinctive values in all 97 rows.

The RSP writes RD_LEN `43160000` for raw local address `0075` and
a source address with bit 2 set. The same-bank control keeps the
97 × 8-byte geometry and moves the destination to `1FFD` so the
aligned, wrapping IMEM destination leaves the driver intact.
Both addresses align to eight bytes. ID 393 is the independent
IMEM-to-RDRAM write-successor control.

The RSP samples STATUS and both LEN aliases around the offer and
executes BREAK without waiting for the successor. The early offer
queues behind the first descriptor. HALT and raw MI.SP arrive
while the primary still owns the DMA engine, then the successor
becomes active with FULL clear. In the after-drain arm the RSP
sees the successor active before BREAK. The CPU may first observe
that admission and BREAK in the same bracket.

The CPU takes no SP-local reads until drain. It then verifies every
word of the final IMEM image and DMEM destination, including both
DMEM guard qwords. The report retains the first active primary,
queued state, optional idle sample between descriptors, first
HALT, first raw MI.SP, successor activity, and drain separately.
ACK is checked after drain. The CPU observer uses cached code
with MMIO polling and VI output disabled.
[Raw report format](results.md#text)


#### Split BREAK and late successor observations

`RUN 1108 00000001` retains the long observer and repeats the two
late offers with short, single-register CPU bursts (MBB1). The RSP
program, primary placement and both descriptors match the Default
fixture. After the long control, the CPU crosses an empty NTSC field
and stops VI. It witnesses a rising RI BANK edge before releasing the
RSP. Each timed visit uses eight unrolled reads of SP_STATUS, MI_INTR
or SP_DRAM_ADDR. A Count read before the first access and after each
access brackets the returned words. Timing code and state stay hot.
The sampler retains its readings in CPU registers through the last
bracket. [RCP SP and MI register definitions](https://ultra64.ca/files/documentation/online-manuals/man/header/rcp.htm) ·
[VR4300 User’s Manual §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

A short SP_DRAM_ADDR poll anchors the burst to the first observed
cursor in the final 256 bytes of the primary. The CPU gates the
burst at three Count phase labels, with two offsets around the
late offer, three active-successor windows and two drain windows.
RI samples occur before release and after drain. The RSP’s
before/after status and length witnesses, every payload word and
guard, terminal cursors and raw interrupt ACK are checked after
each visit.

SP_STATUS can witness primary idle, BUSY without FULL after that
idle read, HALT/BROKE while BUSY and the final falling BUSY.
SP_DRAM_ADDR bounds the primary and successor progress separately.
The first programmed successor address can appear before data moves,
so progress requires an advance beyond that address. MI_INTR gives
an independent CPU observation of interrupt publication. The ROM
checks monotonic publication and the stable active and drained
windows. Admission snapshots retain FULL and both interrupt bits
so the reported order can account for partially overlapping
brackets. Overlapping brackets leave the internal order unresolved.

The timing grade bounds the first CPU observation in the primary
tail with `anchor[0] - release[1]` and `anchor[1] - release[0]`.
The CPU captures an address and its brackets, leaving the exact
primary DMA retirement time open. A separate check compares each
active successor read's aligned cursor with its own issue-to-return
interval measured from the closing anchor stamp. It expresses each
cursor as a source row and subtracts 11 Count per row from both
interval endpoints. This places the active cuts on a shared scale
without requiring each read index to see one exact address. The
early offer and drain transitions retain their functional checks
and raw observations.

Default #2542 reuses this sampler at +64 and +896 Count
for both destinations, with a separate terminal drain witness in
every visit. Profile 1 retains both visit orders. Default seeds the read-only
primary image once and stages the local worker and descriptor
mailbox for every visit. The long unparameterized #1108 row remains
an independent functional control.

Use `RAW 1108` after the scoped run or `RAW 2542` after selecting
the compact row. The decoder also accepts either cold scope mailbox.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 mixed-break.z64 1108 1
python3 -B tools/check_imem_mixed_brackets.py mailbox.bin --check
```

[Console and emulator comparison](qualification/rsp-dma.md#mbb1-late-incoming-dma-and-break-brackets)

### Incoming IMEM queue with the same destination start

ID 1112 uses the same 256 × 4,096-byte primary and 97 × 8-byte
successor shapes as the same-bank arm in #1108. Both descriptors
start at aligned IMEM `13F0`. The RSP runs from PC `180`,
executes a resident adjacent instruction after the first offer,
then queues its successor before BREAK. The successor overwrites
part of that same IMEM image after the RSP has stopped.

Before release, the CPU records PC, the resident adjacent word,
STATUS, raw MI, both cursors, both LENs and eight DMEM sentinel
words. After drain the guest verifies both RSP continuation
markers, the final cursor and the complete primary and successor
image. An emulator's untouched mailbox or stale cursor fails
independently of its reported halt. The older #1108 same-bank
arm starts the successor at `1FFD` before alignment.
[Qualification](qualification/rsp-dma.md#same-start-imem-queue)

### Incoming SP DMA response without cache work

ID 1508 measures incoming-DMA response. Each visit
starts with the same drained primer and offers one aligned RDRAM-to-DMEM
row at a fixed RSP PC. A single MFC0 of BUSY, MEM_ADDR, DRAM_ADDR or
RD_LEN replaces one NOP at the selected gap. Other visits use a
single DMEM read of the first destination word or keep the slot a NOP.
The no-DMA control replaces the offer with a NOP and still executes
the sampled instruction. The instruction runway and BREAK stay fixed.
Reciprocal visits cover 0–64 intervening instructions, with 16- and
48-byte controls beside the main 8-byte transfer.

The CPU stays out of SP MMIO until the RSP runway has completed.
An independent CPU-offer control leaves the RSP halted and puts
Count brackets around its one early or spaced read. A copied scratch worker
warms its whole image and finds a rising RI BANK edge before either offer.
It releases the RSP or submits the CPU DMA at a fixed age from that edge,
outside the refresh contention window. The RSP runway and CPU observer
gaps remain unchanged. The DMA source and primer use a fixed scratch view.
The RSP rows record a CPU release bracket and the actual instruction slot.
The separate observations retain the raw register values, sampled
word, terminal cursors, all twelve destination words, guards and
terminal MI.SP acknowledge. VI is parked after a field with an empty
vertical window and the other DMA engines are idle.

```sh
# On accu64.z64, send RUN 1508 followed by RAW 1508
python3 -B tools/check_sp_dma_response.py report.bin > decoded.json
```

The guest scores the Count apertures, BUSY residency, cursor and length
readback, local data publication and final data separately. Late RSP BUSY
samples retain their raw variation. Each early observer uses a fresh visit, so the
observations identify the tested slot without joining them into one
simultaneous snapshot. The existing `RUN 1468 rsp` profile measures
writeback visibility under concurrent CACHE work.

[Qualification](qualification/rsp-dma.md#incoming-sp-dma-response-without-cache-work)

#### Paired address-write spacing

`RUN 1508 00000001` compares an adjacent DRAM_ADDR/RD_LEN write with
269 intervening RSP instructions, the spacing of #1468 at delay 88.
Both programs execute the same NOP runway. The guest moves just the
DRAM_ADDR write between IMEM PCs `0x014` and `0x448`. The 8-byte
RD_LEN offer stays at `0x44C` and the gap-zero observer stays at
`0x450`. Every visit drains and authenticates the distinct CPU primer.
Single RSP reads of BUSY, DRAM_ADDR and RD_LEN cover gaps 0–4. Separate
DMEM reads at gaps 12, 16 and 24 and a gap-12 NOP visit retain the
local-data and observer controls.

The profile reverses visit order across the two passes. It compares
disabled VI after an empty field with live NTSC VI, H_START zero,
at the observed half-line 192 transition. The CPU brackets release
against the appropriate anchor and stays in warmed register-only code
through the RSP interval. The packet retains Count, beam, each sampled
word, terminal cursors, payload, guards and the separate MI.SP ACK.
`RAW 1508` returns the selected profile. The same decoder handles both
profiles and reports each spacing pair's signed release bracket. The
RSP tap is indexed by executed instructions after RD_LEN.

[Qualification](qualification/rsp-dma.md#paired-address-write-spacing)

`RUN 1508 00000002` adds 1, 2 and 4 NOP gaps between DRAM_ADDR and
RD_LEN alongside the adjacent and 269-slot endpoints. The RSP
executes the same resident IMEM runway in all five arms. Only the
DRAM_ADDR write's position and the single observer slot change.
RD_LEN stays at `0x44C`. The first two BUSY, DRAM_ADDR and RD_LEN taps
are at `0x450` and `0x454`, on separate visits with the same drained
primer. The raw packet gives the CPU release bracket and beam anchor
for every RSP tap. The tap's executed slot is independent of that
CPU bracket.

Separate DMEM visits cover slots 12, 14–18 and 24 in both VI modes.
Slot 12 also has a NOP observer control. The ROM scores the first two
register taps, untouched data at the early cut, the slot-16 VI
contrast, and the final DMA data and guards. Disabled-VI slots 17
and 18 retain both observed words as transition samples. These are
independent launches, so the results are individual publication
samples. The original `RUN 1508` and `RUN 1508 00000001` scopes keep
their existing graders and packet layouts.

[Intermediate spacing qualification](qualification/rsp-dma.md#intermediate-address-write-spacing)

#### Local word and BUSY retirement

`RUN 1508 00000006` selects SBR1. The same eight-byte descriptor and
drained primer use the adjacent DRAM_ADDR/RD_LEN sequence, with the
offer at `44C`. The CPU uses the address-spacing release harness.
The two VI conditions are format disabled after an empty field and
enabled with H_START zero at half-line 192.

The RSP brackets the first DMEM load with consecutive instruction
slots reading DMA_BUSY or SP_STATUS. The word-first order, local
word-only and DRAM_ADDR-only controls each use separate launches.
The reciprocal visits cover gaps 12–27 at one instruction per step,
plus early gap 8, a gap-60 observation and a separate settled gap 192.
Gap zero is the first instruction
following RD_LEN. The sample PC at each gap is common across observers.
The RSP keeps the samples in registers until its epilogue. The guest
checks the two transferred words, untouched destination words,
terminal cursor and length, BREAK/IRQ and ACK. The packet retains the
raw transition even when the observation windows overlap.

```sh
python3 tools/scope_mailbox.py select accu64.z64 sp-local-retirement.z64 1508 00000006
python3 tools/check_sp_retirement.py report.bin --check --json decoded.json
```

[Cold qualification](qualification/contention.md#short-sp-dma-word-and-busy-retirement)

#### Address-write spacing and the local STATUS interlock

`RUN 1508 00000007` selects ISR1. It uses the SBR1 address, length,
drained primer, and local observer slots with VI format disabled.
SP_DRAM_ADDR is adjacent to RD_LEN or separated by one NOP or
SET_SIG0. A second control puts SET_SIG3 or a NOP three instruction
slots before the word. Both controls keep the offer PC and, at
each gap, the observer PC fixed. Record the before/after register
values, the word-first control, and the one-read DMEM and DRAM_ADDR
visits in each variant.

Separate marker visits at gaps 16 and 19 have the RSP assert SP's
interrupt four slots after the load. A warmed CPU leaf observes
Cause.IP2 with only SP enabled in the MI mask and CPU delivery
disabled. It retains the last clear and first asserted read brackets
along with the HALT-release bracket. The CPU uses a register-only
wait in the local observation visits. Terminal BREAK, DMA cursor
and length, tag integrity, raw MI.SP and ACK are checked in both.
Gaps 60 and 192 retain the long observation and settled control.

```sh
python3 tools/scope_mailbox.py select accu64.z64 sp-interlock-sbr.z64 1508 00000007
python3 tools/check_sp_status_interlock.py report.bin --check --json decoded.json
```

[Cold qualification](qualification/contention.md#short-sp-dma-control-register-interlock)

#### First CPU STATUS after a short-DMA BREAK

Default row #1526 runs 180 visits on NTSC. Both reciprocal sweeps
keep all six launch labels, both DMA programs and the dry BREAK.
They take STATUS samples at 16, 32 and 48 NOPs and bracket the first
HALT+BROKE and raw MI.SP in separate visits. The overlap and settled
checks are the same as in the larger scope. Use `RUN 1526` and
`RAW 1526` for its SDB3 packet.

`RUN 1508 00000003` measures the first CPU observation of an 8-byte
RSP-issued RDRAM-to-DMEM read at BREAK. The RSP offers RD_LEN at
`0x018`. One program breaks at `0x01C`. The second executes one
independent DMEM store and breaks at `0x020`. A dry control replaces
the offer with a NOP and breaks at `0x01C`. All visits use the same
drained primer and enable interrupt-on-BREAK. VI is parked after an
empty field, with other DMA engines idle.

A warmed CPU leaf stamps HALT release and performs one read at a
fixed PC. It uses an independent visit for each SP_STATUS, SP_DMA_BUSY,
raw MI, SP_PC and first DMEM word sample across 0, 4, 8, 12, 16, 24,
32, 48, 64 and 96 executed NOP slots. Two separate visits poll for
the first HALT+BROKE or raw MI.SP and retain the last negative and
first positive Count brackets. The profile reverses visit order and
samples six launch labels spanning both Count halves. The labels
steer CPU timing without writing Count. The packet retains the
actual brackets and half-Count witnesses.

The ROM grades overlap between halted BREAK and DMA_BUSY in both
DMA programs, an independent dry BREAK and the settled PC, status,
cursors, two destination words, marker, guards, raw MI.SP and ACK.
The early STATUS and raw BUSY taps preserve their separate values.
A DMEM load can wait for DMA and its bracket describes CPU
visibility. The IRQ, register and DMEM samples come from separate
launches.

```sh
# After RUN 1508 00000003, send RAW 1508.
python3 -B tools/check_sp_dma_break.py break.bin --reference cold-b.bin --json compared.json
```

[Console and native qualification](qualification/rsp-dma.md#first-cpu-status-after-short-dma-break)

#### Short-DMA BREAK boundary at VI widths zero and 320

`RUN 1508 00000004` reuses the same 8-byte DMA, the immediate
BREAK and one-store-before-BREAK programs, and the original CPU
sampler. The two reciprocal visits program widths 0 and 320 in
opposite order, with scanout stopped and an empty vertical window.
The SDB2 packet preserves the programmed VI registers before and
after each group. Only VI width changes during the comparison.

Independent STATUS and raw MI reads use six CPU launch labels
at every cut. The sampler steps one NOP at a time from 8 through
25 NOPs after the release path and retains 0, 32, 40, 48 and 96 NOP
controls. Separate first-HALT+BROKE and first-MI.SP polls retain
the last negative and first positive Count brackets. The packet
keeps the opening and closing Count values and the settled DMA,
PC, data, guard and interrupt acknowledgement checks for every visit.
The launch labels do not establish an independent RCP clock phase.

The 96-NOP observation preserves DMA_BUSY as sampled. The
later settled checkpoint supplies the idle verdict.

```sh
# After RUN 1508 00000004, send RAW 1508.
python3 -B tools/check_sp_dma_break.py width.bin --reference cold-b/width.bin --json compared.json
```

The decoder preserves both widths and pairs 320-minus-zero intervals
by measured CPU launch label. The SDB1 format remains readable.

[Console and ares qualification](qualification/rsp-dma.md#short-dma-break-boundary-across-vi-widths)

#### CPU SP_PC reads while running and at BREAK

`RUN 1508 00000005` selects SPC1. It reuses SDB1's one-shot
cached CPU load and Count sampler. The RSP executes the same prefix
at IMEM `0x180` and `0x760`. Each copy can stop at its first
BREAK or continue in a resident four-slot loop. Both paths run with
and without the same RSP-issued eight-byte DMEM read. Both use
SDB1's completed CPU-issued primer before the release. The finite
arms use the immediate BREAK path. The loop completes 128 turns
and executes a separate BREAK beyond the observation window.

SP_PC, SP_STATUS and raw MI.SP each get one read per release, in
separate trials. Six launch labels and reciprocal visits cover the
early, BREAK and settled cuts. The closed-video setup uses width
320, an empty vertical window and control zero. The packet retains
the programmed PC, full returned word, absolute Count around
release and sampling, half-Count stamps, and VI and RI snapshots.
The late BREAK arms check the continuation PC. The settled checks
include the loop PC or continuation PC, DMA cursors, payload and
canaries, and MI.SP before and after ACK.

```sh
# After RUN 1508 00000005, send RAW 1508.
python3 -B tools/check_sp_pc.py pc.bin --check --reference cold-b.bin --json compared.json
```

STATUS and MI.SP transitions use independent launches. The decoder
preserves overlapping brackets and signed Count differences. The
read apertures bound each observer independently.

[Hardware qualification](qualification/rsp-dma.md#cpu-sp_pc-readback-while-running-and-at-break)

#### Resident vector issue with mapped DMA

The RVD1 selectors of #1516 keep the RVI1 independent VMADN/VMADH
and adjacent LQV-use bodies, using the same local operands, SIG0
and BREAK. `RUN 1516 00000008` measures their deadlines. The two
progress selectors `0000000C` and `00000010` use the MAC and LQV
bodies respectively. Each uses a fixed-address, warmed CPU sampler
and exports a separate cold mailbox.

The CPU stops the already-empty VI on halfline 192, then releases
SP. The sampler keeps all clocks in registers until well after
the worker's terminal window. It offers a 320-byte CPU-origin
SP DMEM read and a 320-byte mapped DPC list of NOPs and FullSync.
Both slots are present in every visit. A NOP replaces the absent
client's write. The reciprocal visits use both offer orders and
both close and separated openings. The DPC list at `1D0040` and
SP source at `1D0200` share a 2 KiB address page. The alternate
`1D0A00` source has identical bytes on another page. The
320-byte DMEM destination at `0500` is disjoint from the worker
and all of its local operand and result slots. A completed
eight-byte primer establishes the initial public SP cursors
before every visit. The DPC accepts an empty range before the
timed offers.

One-shot STATUS and raw MI observers find last-clear and first-set
brackets for SIG0 and MI.SP. The progress visits instead read one
STATUS, DRAM_ADDR, first or last DMEM word, or DPC CURRENT.
The register-only visitor uses the same clock scaffold. The raw
packet retains both actual offer brackets, the one-shot opening
and close, RI before and after the aperture, and settled device
state. The ROM checks each worker result, SP payload and local
guards, DPC cursor and FullSync IRQ, and both acknowledgements.
Use the progress cuts as bounded observations of public
publication. A long DMEM read can span the edge it measures.

```sh
python3 tools/scope_mailbox.py select accu64.z64 vector-dma.z64 1516 00000008
python3 tools/check_rsp_vector_dma.py report.bin --check --json vector-dma.json
```

### Resident SP completion at a live VI compare

`RUN 1516 00000014` selects RVC1. The VI beam stays live with an
empty vertical window and closed H_START. The compare is programmed
at halfline 192. A cached CPU launcher brackets entry to halfline
160, then sweeps its HALT release so the resident task finishes on
both sides of the compare. Each worker's quiet calibration fixes
the launch ages for both its quiet and DMA visits. The short incoming
320-byte DMEM transfer uses the RVD1 source, pattern and destination
and is offered after release +56 Count.

The independent MAC and adjacent-LQV bodies use the RVD1 operands,
entry, body, result-store and BREAK PCs. A common scalar backedge
tests SIG0 after each 16 iterations. A worker that consumes the
request marks it in DMEM and exits through the common result stores.
The packet distinguishes partial yield, SIG0 consumed on the final
poll, a SIG0 write after the last poll and ordinary completion.
The guest checks the actual iteration result, DMA payload, guards,
early and late controls, and interrupt acknowledgement.

Three reciprocal visits share the launch schedule. The raw VI
and dry BREAK visits mask CPU delivery and sample only MI_INTR,
using separated polls near the selected edge. The IRQ visit has
no foreground MMIO sample before exception entry. Its cached
handler records raw MI and brackets SP_STATUS, offers SIG0 from
one fixed PC only when the sampled status is running, and retains
the first positive SIG0 readback. It acknowledges VI separately.
After return the foreground brackets raw MI.SP, including a yield's
BREAK. RI observations stay outside the timed aperture.

The decoder retains signed release-to-compare, compare-to-BREAK
and compare-to-SIG0 intervals. It compares independent visits at
intersecting actual release apertures and flags unresolved ties.
An IRQ sample with both raw bits set leaves their arrival order open.

```sh
python3 tools/scope_mailbox.py select accu64.z64 sp-vi-compare.z64 1516 00000014
python3 tools/check_rsp_vi_compare.py raw.bin --check
```

### SP yield across CPU exception return

Select **cpu.sp-yield-eret-crossover** or send `RUN 1554` followed
by `RAW 1554`. SYE1 uses YTK1's bounded resident scalar worker
at its original IMEM address. At the real VI compare at halfline
514, a fixed cached handler acknowledges VI and writes SIG0 to the
running worker. The handler can issue one 320-byte RDRAM-to-DMEM
read before SIG0 or execute a same-slot SP_STATUS zero-write sham.
An eight-byte primer fixes the architectural cursor before each visit.
H_START stays closed and the vertical window stays empty.

The same handler runs the last 0, 16, 48, 128 or 192 NOP slots
before a fixed ERET. The continuation samples Count and executes
eight instructions that set distinct register bits. The SP vector
records Count, EPC, Cause.BD, raw MI, the retired marker bits and its
ACK bracket. Separate raw MI.SP and HALT visits issue the same yield
with SP delivery masked at MI. Each retains the last clear and first
set Count cuts. A VI-only interrupt control runs the worker with no
yield request or SP interrupt. The decoder compares raw edges to
the live ERET stamp when the actual launch and SIG0 brackets
intersect and the worker's result and checksum agree.

Three additional visits use the same cached MTC0 Status and
straight-line marker sequence. IE and EXL start clear. One visit
waits for sticky MI.SP before MTC0, one restores IE before SP
completion, and one keeps MI.SP clear. The interrupted EPC
identifies the marker instruction where the interrupt was taken.
The marker mask records instructions that already retired.

The ROM checks payload, worker result, cursor, device state, ACKs,
and delivery witnesses. Timing is scored in signed Count for the
shortest and longest ERET tails using SP entry minus the first
executed return stamp. The intermediate tails and exact unmask
position remain visible in the packet.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sye1.z64 1554
python3 -B tools/check_sp_yield_eret.py cold-a/mailbox.bin --check --rows
```

[Console qualification](qualification/rsp-execution.md#sye1-sp-yield-across-eret-and-status-unmask)

### MI and SP register access around the resident handler

`RUN 1516 00000018` selects RVA1. The original RVC1 handler is an
independent control. RVA1 copies a bracketed counterpart to fixed cached
addresses. Its Count cuts follow the MI_INTR load and dependent bit
test, SP_STATUS load and dependent bit test, SET_SIG0 write, SYNC, and
SP_STATUS readback and dependent bit test. Each of the five
operations has a one-instruction sham at the same PC. An all-register
visit retains the same timestamp and dependent-use instructions.
A bracket includes the instructions that implement its observation.

Both CPU contexts enter the same warmed body with interrupt delivery
masked. The EXL arm deliberately sets the bit in kernel mode to isolate
its effect from exception entry and return. The fixture holds the SP
parked or runs a harmless resident loop, verified by a DMEM marker.
It offers SET_SIG0 in both SP states when the selected slot is active.
The running SP_PC is retained as a diagnostic. The guest verifies
SP_STATUS, the consumed bit tests, the settled SIG0 latch, and cleanup
of SIG0 and pending MI.

The beam brackets entry to halfline 192. A programmed VI compare at
190 or 240 creates the pending or clear condition at the measurement.
The stopped and live H_START-closed arms run with both width zero
and width 320. A visible 320-wide RGBA16 arm uses a fixed scratch
framebuffer. The stopped arm disables pixel output after alignment
with an empty vertical window. Raw beam and RI samples sit outside the
timed body. The decoder joins reciprocal visits at overlapping
measured apertures and retains signed differences, including comparisons
that could not be phase matched.

```sh
python3 tools/scope_mailbox.py select accu64.z64 rsp-access.z64 1516 00000018
python3 tools/check_rsp_access.py raw.bin --check
```

### SP_STATUS return and dependent issue

`RUN 1516 0000001C` selects RSD1. It copies the RVA1 launcher into
the same scratch slot and substitutes only its measured block.
SP_STATUS is loaded at `801A8130`, the same PC as RVA1's first
SP_STATUS load. The release, prefill, beam poll, CP0 context switch
and sample export retain the original instructions.

The four instruction schedules following the load are an adjacent
dependent ANDI, an adjacent independent ANDI, a dependent ANDI after
one independent ANDI and a dependent ANDI after an MFC0 Count.
The last schedule takes a return cut before the dependent use and
then closes the dependent-use interval. The adjacent schedules close
directly after their first ANDI. A common later Count stamp has the
same PC across all schedules. Each schedule also substitutes a
register move for the load at the load's original PC. The independent
operand contains complementary status bits so the guest can verify
which value the ANDI consumed.

A separate set of visits issues SET_SIG0 and SYNC immediately before
the same load. The bus-free readback sham retains that offer and
replaces the timed LW with the register move. Each visit retains
the offer, the SP_STATUS value, the dependent result and settled
signal checks. Timing comparisons use the individual measurement
apertures. The return cut describes when the CPU reads Count
after the LW.

Both reciprocal orders use valid NTSC timing with H_START closed
and a latched VI compare at halfline 190. Sampling starts after
the beam reaches halfline 192. The suite crosses VI widths 0 and
320, parked and running SP, and explicitly set or cleared EXL
with CPU interrupt delivery masked. The raw record includes beam
and RI observations outside the measured block. RVA1 and RVC1
retain their own entry points and qualification.

```sh
python3 tools/scope_mailbox.py select accu64.z64 rsp-status-issue.z64 1516 0000001c
python3 tools/check_rsp_status_issue.py raw.bin --check
```

### SP_STATUS command-to-read spacing

`RUN 1516 00000020` selects RSB1. It uses the RSD1 beam anchor
and warm launcher, with live NTSC timing, width 320, H_START
closed and DMA idle. SP_STATUS is written at `801A8128` and
read at `801A8134`. The Count stamp at `801A8138` precedes
the first use of the read value.

The straight-line route issues the write, executes the selected
SYNC or NOP, then takes the read opening stamp and loads SP_STATUS.
The spaced routes put the same write in a branch delay slot, enter
a prefilled NOP sled, and return to the fixed SYNC slot. The
zero-NOP detour measures the route overhead. Parked SP with
SYNC visits the direct route and detours with 0, 1, 2, 4, 8, 16
and 32 NOPs. The shorter routes through eight NOPs are also run
without SYNC and with SP running. The running worker verifies
execution with a local DMEM marker.

Each route visits SET_SIG0 from clear and already set, CLR_SIG0
from set, and a zero command from both starting states. Every
combination uses real and register-only store and load slots
as a quartet. A changing signal may be sampled before or after
publication. The ROM checks the raw status, preserved mask and
marker, the settled signal, and IRQ and device cleanup.

The decoder preserves store-to-read Count brackets for all four
legs and reports the readback-minus-isolated latency with the
load shams subtracted. It retains actual aperture intersections,
exact Count-spacing matches and RI snapshots. The store bracket
starts before the route instruction, so programmed NOPs and
measured store-to-read Count are reported separately. RSD1 retains
its original immediate sequence and timing.

```sh
python3 tools/scope_mailbox.py select accu64.z64 sp-status-spacing.z64 1516 00000020
python3 tools/check_rsp_status_spacing.py raw.bin --check
```

#### Fixed resident SIG0 and release apertures

`RUN 1516 00000024` selects RVP1. It uses the RVD1 independent
MAC and adjacent-LQV workers with their existing operands and
512 iterations per pass. The quiet visit and the close SP-first
visit share the different-page source placement, empty mapped
range primer, and stopped scanout after halfline 192. The latter
offers the same 320-byte SP read and mapped NOP/FullSync range.
The original RVD1 deadline and progress profiles retain their
own selectors.

The warmed sampler varies the release phase by executing 0, 2,
4 or 6 CPU NOPs after the common Count gate. Independent visits
sample SP_STATUS before or soon after HALT release. Later
visits use fixed SIG0, raw MI.SP, local marker and mapped
CURRENT apertures. They all execute the same cached load PC.
The packet records release, both DMA offers, the selected tap
and the terminal payload and ACK guards. Phase matching uses
the realized release and sample clocks.

The original worker runs without a midpoint split. Two additional
forms use the same vector body, input data, SIG0 and BREAK PCs.
Their split occurs after iteration 256 of the first pass. One
writes a guarded DMEM marker and the other uses a NOP in that
store slot. Both resume the same loop and finish the original
iteration count. The split-sham and marker forms give a signed
comparison for the local store near the fixed signal deadline.
The original worker preserves an independent unsplit deadline.

```sh
python3 tools/scope_mailbox.py select accu64.z64 resident-phase.z64 1516 00000024
python3 tools/check_rsp_vector_phase.py raw.bin --check
```

#### First resident retirement and two loop lengths

`RUN 1516 00000028` selects RFR1. The initial scalar program
preloads the marker word and clears a counter before the measured
HALT release. The preloader writes independent DMEM witnesses of
those values. In separate visits the first instruction stores
the marker, the marker follows six scalar increments, or both
store slots contain NOPs. All three run the same increments and
BREAK at the same addresses. The terminal counter, marker and
neighbor canaries verify the resident program independently of
the timed observation.

The CPU uses the RVP1 cached load at `801A8284`. Before release,
independent visits read SP_STATUS or the marker sentinel. The
quick path starts the tap immediately after the post-release
Count stamp. Further taps use fixed programmed ages and preserve
the realized Count brackets. Other visits read raw MI.SP and
acknowledge it after the aperture. The quiet phase sweep uses no
pending SP transfer. The RVP1 joint DMA arms remain the separate
contention control.

The second length repeats the independent MAC and adjacent LQV
workers at 256 and 512 iterations per pass. The two lengths
change the initial and second-pass counter values and retain the
same body, operands, SIG0 and BREAK instructions. Separate fixed
SIG0 and raw MI.SP visits keep the two timing endpoints and their
actual release apertures visible. RVP1 and RVI1 retain their
selectors and timing expectations.

```sh
python3 tools/scope_mailbox.py select accu64.z64 first-retirement.z64 1516 00000028
python3 tools/check_rsp_first_retirement.py raw.bin --check
```

### Resident RSP effect publication

Use `RUN 1516 0000002C` and `RAW 1516` for the RPE1 packet.
The cold mailbox selects the same profile with
`tools/scope_mailbox.py select accu64.z64 scope.z64 1516 0000002C`.
The scope reuses the quiet RFR1 preload and the warmed CPU load at
`0x801a8284`. The worker stores a marker after zero, three or six scalar
instructions, leaves the sentinel in the sham, or stores immediately and
delays BREAK by sixteen RSP NOPs. The scalar increment count and the
marker address are common to all forms.

The earliest taps use a straight CPU NOP delay after the release
Count stamp. Later taps use the existing Count gate. Each run samples
one DMEM, SP_STATUS or raw MI.SP value. STATUS and MI visits run with
interrupt-on-BREAK both enabled and disabled, with CPU interrupt delivery
masked. Pre-release HALT and DMEM cuts, RI snapshots outside the timed
window, final PC and payload guards, and post-ACK MI remain in the packet.
Scanout is stopped during each timed visit. All DMA devices are quiet.

Decode with `tools/check_rsp_effect_publication.py raw.bin --check`.
The decoder retains the actual Count stamps, separates HALT and BROKE
from the same raw STATUS sample, and reports signed contrasts from
intersecting release apertures. Each transition bracket uses the
latest clear opening and earliest set response. Read latency and
an already-set first positive tap limit the resolution, so these are
CPU-visible bounds. RFR1, RVP1 and RVI1 retain their original profiles.

### CPU-forced HALT and branch restart

Use `RUN 1516 00000030` followed by `RAW 1516` for HFP1.
Four warmed launch phases and two reciprocal visit orders sweep zero
through fifteen CPU NOPs before the fixed set-HALT store. The cached
CPU clear-HALT, set-HALT and observer PCs are `0x801a8150`, `0x801a82e4`
and `0x801a8284`. A subset delays the observer by eight more CPU NOPs.
Release is aligned to the VI beam, then scanout is stopped. DMA is
quiet throughout the measured window and RI is sampled outside it.

The resident scalar worker starts at a taken branch or its delay-slot
address. The branch-free control uses the same two instruction slots
per pair. A natural BREAK visit substitutes a NOP for the CPU set-HALT
store and checks fresh raw MI.SP and its acknowledgement. STATUS and PC
are sampled on separate one-shot visits. Only the independent
retirement visits enable the DMEM stores. Their guarded bitmap records
completed stores, and a separate restart after an explicit PC rewrite
records whether the pending branch target or the new linear path runs.

The packet has actual Count stamps for launch, HALT and the observation
aperture. The first observed HALT only bounds CPU-visible state. The
packet retains stopped PCs and marker counts without grading their
distribution. The settle checks cover DMA cursors, neighboring marker
guards and the restart markers and IRQ acknowledgement.

```sh
python3 tools/scope_mailbox.py select accu64.z64 halt-phase.z64 1516 00000030
python3 tools/check_rsp_halt_phase.py raw.bin --check
```

### RCI1 resident COP2 issue and taken redirects

Use `RUN 1516 00000034` and `RAW 1516`. RCI1 fixes the CPU sampler
and its SP release bracket to the RVD1 layout. The resident worker
executes 512 iterations and publishes SIG0 at the end of the timed
loop, then exports its scalar and vector witnesses and executes BREAK.

Dependent and independent MFC2 and CFC2 consumers use 0 through 3
scalar filler slots. MTC2 and CTC2 use the same spacing with a
vector consumer at the same PC in each pair. The adjacent MTC2
pair shares a vector destination, giving both arms the same
pairing restriction. The CTC2 control writes VCO and the dependent
case writes the VCC consumed by VMRG.

Each of the four COP2 moves also has independent DMEM LW-before
and SW-after visits at instruction distances 1, 2 and 3. The
match replaces the memory operation with register-only work at the
same PC. The branch arms compare taken BNE, BGTZ, J and JR at the
same PC with the same aligned target and delay-slot instruction. They
cross an inert offer with RVD1's disjoint 320-byte read and take a
separate early SP_STATUS sample.

Every kernel has isolated Count-bracketed SIG0 visits in reciprocal
order. The packet keeps the installed body, raw release, DMA offer
and observer stamps, terminal PC and MI.SP acknowledgement, and
settled registers and DMA guards. The signed timing ranges remain
diagnostic. Filler slots are instruction positions in the body.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rci1.z64 1516 00000034
python3 -B tools/check_rsp_cop2_issue.py --check 1516.bin > decoded.json
```

### SEM1 CPU and RSP semaphore

Use `RUN 1516 00000038` and `RAW 1516`. SEM1 starts each visit
with a CPU write of zero to SP_SEMAPHORE. It reads twice from the
CPU, twice from the RSP, then once from each in both orders. The
two discarded-result arms execute RSP `MFC0 $0,$7` before either
an adjacent RSP read or a CPU read after BREAK.

The write matrix crosses CPU MMIO and RSP MTC0 writers with both
readers. It uses zero and one from clear and held starting states.
A held visit saves the CPU acquisition return before the write, and
the observing agent then reads twice. The zero-write and read-and-set
rows enforce their exact sequences. For a nonzero write, the first
read records the resulting latch value and the second checks that
it was set by the first.

The CPU observes each RSP phase after a bounded wait for BREAK.
No phase issues SP DMA, and the packet records the SP DMA register
snapshots, halted PC, STATUS and raw MI. The final CPU read verifies
the clear, and another zero write leaves the semaphore clear.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sem1.z64 1516 00000038
python3 -B tools/check_rsp_semaphore.py --check sem1.bin > decoded.json
```

### SVW1 posted stores and SP semaphore visibility

#1516 selectors `0x39` and `0x3a` traverse reciprocal orders.
Every visit clears the SP semaphore, stages a fresh guarded marker,
and launches the RSP through the existing RVP1 Count-bracketed
release at the empty VI window. The two release sleds differ by
two programmed CPU clocks. The copied and warmed CPU worker uses
fixed store slots and a fixed dependent SP_SEMAPHORE read. Its
arms offer zero, one, two or four adjacent DMEM words, or four
words separated by 32 instruction slots. The last offered word
is the marker at DMEM `0xa18`. The spaced arm also leaves
39 instruction slots from the last store to the semaphore read.

The RSP enters a variable-length NOP sled before two fixed
observation slots. One slot can read the marker with a local LW,
and the other can read and set SP_SEMAPHORE with MFC0. Both orders
and matched single-slot observations use independent destinations.
The first consumer follows four filler instructions. Additional
controls omit the CPU semaphore read and run either local LW or
MFC0 alone. There is no live device polling. Both observations are
exported after the slots and the worker executes BREAK. The guest
checks one-reader acquisitions and the final latch, marker and
neighbor data, terminal SP and unchanged DMA registers. It keeps
the crossover outcomes and raw launch and return stamps.
[RSP Programmer’s Guide, p. 88](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=88)

The displacement is a programmed RSP instruction count. The CPU
stamps bound its release command and dependent read completion.
The marker and semaphore returns constrain external visibility
order. The R4300 flush-buffer guarantee applies at uncached read
completion. The internal issue and admission edges remain unresolved.
[R4300 specification §§5.7 and 7.6.1](https://ultra64.ca/files/documentation/silicon-graphics/SGI_R4300_RISC_Processor_Specification_REV2.2.pdf#page=35)

On the original console, the adjacent 0, 1, 2 and 4-write arms
span 35–36, 40–41, 50–51 and 69–70 CPU clocks, respectively,
from the adjacent opening stamp through the dependent CPU return.
Spacing the four writes restores 35–36. With adjacent posted stores,
the marker-first LW advances the CPU-win boundary by two RSP
slots relative to the same semaphore slot alone. A CPU win with
the old marker occurs only when the marker LW runs first.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 svw1.z64 1516 00000039
python3 -B tools/check_sysad_sp_visibility.py forward/mailbox.bin --check --reciprocal reverse/mailbox.bin
```

## SRG1 incoming SP DMA read-pair granularity

Select **sp.read-pair-granularity** on demand or send `RUN 1539`.
`RAW 1539` and the optical trace viewer export the same SRG1 packet.
`tools/scope_mailbox.py select` can select it at cold boot. Decode the
packet with `python3 tools/check_sp_read_pair.py raw.bin`. Add `--rows`
for the raw stamps, CPU Count contrasts and observed state of each byte.

Each visit issues a 16-byte incoming primer followed by a single measured
56–88, 120–168, 200 or 208-byte row. The primer and measured source occupy
the same 2 KiB page at physical `0x460020` and `0x460040`. The measured
DMEM destination is `0x800`. The fixture crosses an empty vertical window
before stopping VI. RDP is parked and RI refresh runs throughout. It
records RI before release and after the DMA window, with no RI or CPU SP
accesses during the timed interval. The stackless CPU sampler is installed
at `0x801ea000` and warms its four I-cache lines before clear-HALT.

The two worker placements issue RD_LEN at IMEM `0x614` and `0x618`.
Each placement keeps its address-write spacing and offer PC fixed across
widths. The reciprocal visits run the matrix forward and backward. A
one-shot `MFC0 t1,SP_DMA_BUSY` or `LW t1,offset(zero)` occupies the
selected scalar slot. Its successor consumes the register and the fixed
late epilogue saves it after the DMA window. The scalar, disjoint DMEM LW
and two repeated BUSY polling cadences provide separate controls.

The raw packet carries two independent offer-marker visits ending with
BREAK at the offer slot or its successor. Their release-relative Count
brackets locate the offer to the resolution of the CPU Cause sampler.
They include marker publication and sampling latency. Nominal RSP slots
do not capture all stalls during repeated polling. The fixed scalar
BREAK measures worker progress and the early sign-dependent BREAK visits
separately bracket when sampled data can drive a branch. Neither BREAK
reports an internal DMA retirement timestamp. After a separate settling
interval the CPU saves raw MI.SP and its ACK, the SP cursor and RD_LEN,
the full destination hash and the surrounding guard hash.

The warmed sampler waits 192 Count after a rising RI BANK edge
before releasing SP. Both first-low and last-high-plus-one BUSY
observations must pass in each phase and order for every width.
Bounds use RSP scalar slots.
The packet retains the individual bounds, including open or nonmonotone
observations. See the [qualification measurements](qualification/rsp-dma.md#srg1-incoming-sp-read-pairs)
for the measured status and data edges.

## BRV1 one-shot visibility of an in-page SP read

**#2481 sp.inpage-read-visibility** applies the one-shot observations
from SRG1 to the 320-byte SP-only read from
[BVR1](#sp-donor-publication-across-a-bank-edge). It uses the same
aligned RDRAM source, DMEM destination at `0x380`, 88-iteration RSP
launch delay and RD_LEN at IMEM `0x34`. The CPU runner is copied to
`0x801b8000`. It warms the hardware path before alignment and retains
the launch and IRQ timestamps in registers through the fixed RSP
BREAK. It reads RI before the alignment deadline and after the
1,024-Count quiet cut. VI crosses an empty vertical window before
color output stops. RI refresh stays enabled.

Each launch patches a single scalar slot after RD_LEN with a data LW,
a DMA_BUSY MFC0, or a disjoint LW with the same dependent consumer as
the data tap. The RSP publishes the sample at the end of the fixed
worker. Each word starts as the complement of its distinct source tag.
The test checks the terminal cursor, acknowledged interrupt, settled
payload on both sides of the transfer, and surrounding guards.
The one-shot result describes what an RSP instruction can observe at
its nominal scalar slot. The SGI guide documents single-ported DMEM
and identifies DMA_BUSY clear as transfer completion. Access-related
stalls can affect scalar timing within the aperture.
[SGI RSP Programmer’s Guide, DMA](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=96)

`RUN 2481` runs the compact test. `RUN 2481 1` and `RUN 2481 2`
sample broader slot apertures in opposite orders. The ROM grades the
last old or BUSY sample and the first new or clear sample against
per-polarity bounds. The compact profile also checks byte 128 at the
same slot on both sides of its refresh interruption and checks the
delayed opening of byte 0 at a separate release offset. The BRV1 raw packet
retains the actual instruction and its target and slot, CPU release
and IRQ brackets, projected BANK evidence on either side, and the
unmodified sample for each independent launch. Use
`python3 tools/check_sp_inpage_read_visibility.py raw.bin` for the
per-polarity apertures, or add `--json` for every sample and bracket.
[Console qualification](qualification/rsp-dma.md#brv1-one-shot-data-and-busy-on-the-320-byte-read)

## CPU posted writes before RSP SIG0

PSO1 (#2487) measures a CPU `SET_SIG0` write while a DMA-free RSP
program is already executing. The CPU launches the resident program
after acquiring one of six Count half-cycle phases. It executes a
warmed instruction runway and then one fixed eight-slot prefix
before the final SP_STATUS store. The prefix holds NOPs, same-value
VI_WIDTH stores, or stores to distinct uncached RDRAM words. The
matrix uses 2, 4 and 8 stores and reverses the four-VI/four-RDRAM
mix. Every prefix is right-aligned. The all-NOP visit is the
same-address control for all three lengths. The no-signal and
already-set visits establish both ends of the observation range.

The RSP stores 128 raw STATUS reads to successively addressed DMEM
words using an unrolled scalar program. The CPU keeps its Count
stamps in registers until the observation window closes. Within that
window, the CPU's only device accesses are the release and the
scheduled writes. The release, prefix and post-store stamps retain
CPU issue time separately from the first RSP sample with SIG0 set.
The sample sequence bounds the visible transition to two successive
reads. The exact latch clock within that interval remains unresolved.

VI crosses a field with an empty vertical window before stopping.
The test keeps CPU interrupts masked, preserves the SP local banks
and video state, and checks for quiescent DMA and unchanged interrupt
state during sampling. After warming the image, the worker brackets
an RI BANK edge and settles before the Count phase gate. The packet
retains the edge bracket and checks that the observation completes
inside that refresh interval. This controls the additional VI8
return cost observed when the write train approaches the next edge.
The fixed CPU image and RSP observer reside in their test overlay and
run from known scratch addresses.

RSP COP0 STATUS and the SIG0 write masks are defined in the RSP
programming guide. The processor manual describes the CPU write buffer
and the half-rate Count clock. The cross-processor signal timing is
measured on the console. [RSP Programmer's Guide, Tables 4-1 through 4-3](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=82)
· [VR4300 User's Manual, write buffer](https://hack64.net/docs/VR43XX.pdf#page=120)
· [VR4300 User's Manual, §6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)

The ROM checks the warm launch and NOP spans, the observed SIG0
transition, and same-phase contrasts for CPU issue and RSP visibility.
RAM routes with variable service delays use lower bounds. The summary
result combines the two units as signed parts per million of the
applicable bound. The decoder preserves CPU clocks and RSP sample
indices as separate quantities.

[Original-console qualification](qualification/rsp-execution.md#pso1-cpu-posted-writes-before-rsp-sig0)

```sh
# USB: RUN 2487, then RAW 2487.
python3 -B tools/scope_mailbox.py select accu64.z64 pso1.z64 2487 0
python3 -B tools/check_rsp_posted_signal.py cold-a/raw.bin cold-b/raw.bin
```

## MI reads across a posted SP_STATUS write

MIS1 (#2682) reuses PSO1's resident RSP observer and the same CPU
scratch PCs for `CLEAR_HALT`, the eight-slot prefix, and `SET_SIG0`.
The prefix is either empty or ends with two same-value `VI_WIDTH`
writes. A single CPU `LW` follows the signal at one scheduled cut.
Its matched sham keeps the posted write and annuls the load. Other
controls read with the signal store removed, write zero to
`SP_STATUS`, or place the read after a long opening delay. The RSP
samples its own STATUS and SIG0 stays independent of MI.SP.
[RSP Programmer's Guide, Tables 4-1 through 4-3](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=82)

The CPU keeps timestamps in registers through the load and uses a
dependent instruction before closing the bracket. At the adjacent
cut the open stamp comes from the matching sham. At subsequent cuts
the sampler stamps before the load. The raw packet retains the
SIG0 bit from every RSP sample, the first invalid STATUS value if
present, and the last-clear and first-set sample indices. VI is
stopped after an empty field and DMA is idle during the visits. After
warming the CPU image, the worker brackets an RI BANK edge and settles
into the ensuing refresh gap before reaching the Count gate. The packet
retains the edge brackets and the ROM verifies that every visit stays
inside the gap. A separate crossing sweep found that refresh can extend
both isolated and posted-write `VI_WIDTH` reads at the same opening
age without changing the RSP signal sample.
[VR4300 User's Manual, §§4.9 and 6.3.3](https://hack64.net/docs/VR43XX.pdf#page=120)

Both clocks use the CPU Count stamp immediately before `CLEAR_HALT`
as their launch reference. Separate calibration visits leave the RSP
observer in place and read one of its DMEM sample words at a known
CPU age. They retain the last empty and earliest populated read
brackets. A DMEM observation includes the RSP's local store and CPU
read service. This leaves an aperture between the STATUS sample and
the CPU witness. When at least two anchors admit a common six-clock
sample cadence, the decoder estimates the signal bracket using
that mapping and a 12-CPU-clock allowance before DMEM publication.
The CPU-to-RSP clock ratio is 3:2.
[RSP Programmer's Guide, clock relationship](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=26)

The full scope crosses all six launch phases with the `MI_VERSION`
sweep and selected `MI_INTR` and `VI_WIDTH` cuts. Parameters `1` and
`2` select opposite traversal orders. Default runs a representative
selection with the same physical controls.

On original hardware the adjacent `MI_VERSION` read closed 8–9 CPU
clocks later than its isolated control, or 27–29 clocks later with
the two VI writes. The closing penalty tapered with the opening cut.
At a 30-clock cut it had disappeared in both histories. The inert
SP_STATUS write gave the same CPU timing and left SIG0 clear. Adding
the read did not change the matched first-signal sample. The early
return stamps overlap the calibrated signal brackets. A read waiting
for the earlier command to complete is consistent with those
intervals.

The ROM grades the isolated read and post-store timing, the decay of
the read's closing penalty, and both the prefix and read contrasts in
the RSP observation. Its result uses normalized ppm to retain CPU
clocks and RSP sample indices as separate measurements. The decoder
also preserves the raw DMEM calibration bins and compares the CPU
close against the common-launch estimate.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 mis1.z64 2682 2
# Retrieve RAW 2682 after the scoped run.
python3 -B tools/decode_mi_across_sp_store.py capture.bin
```

#### MIS2 absolute SIG0 and DMEM sample timing

Parameters 3 and 4 of **#2682** run the same matrix in opposite
orders. The cached CPU loop moves the signal slot in one-clock steps
around the original release age at all six launch phases. Both the
empty prefix and two same-value `VI_WIDTH` writes share the original
release and signal PCs. A quiet visit for each prefix omits the signal
store and checks that all 128 RSP samples stay clear.

Signal visits retain the status train and the CPU envelope around the
posted write. The first-set index comes directly from the resident
`MFC0/NOP/SW` observer. Separate visits omit the signal store and make
one CPU load of the DMEM word for sample 25 or 26. Two adjacent
`MFC0 Count` stamps locate load issue to one CPU clock. A dependent
instruction before the closing stamp records how long the CPU waited
for that word. Each tap retains the actual word, the settled word and
the common release and RI brackets. The time at which the CPU can
use the word includes its own load service and bounds the local
publication separately from the STATUS observation.

Use the MIS1 profiles for the MI and VI read-after-write controls.
The instructions and clock-rate relationships come from the
[VR4300 User’s Manual, §§4.9 and 6.3.3](https://hack64.net/docs/VR43XX.pdf#page=164)
and the [RSP Programmer’s Guide, §2 and Tables 4-1 through 4-3](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=82).

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 mis2.z64 2682 3
python3 -B tools/decode_rsp_signal_sample_phase.py --check mailbox.bin
```

#### RSL1 reciprocal CPU and RSP latch timing

**#2690** uses MIS2's fixed CPU release and access addresses and six-phase
launch gate, anchored to the controlled RCP origin. Each RSP visit places
one active instruction at slot 78 or 142, counting from the first IMEM
instruction. A NOP runway spaces the sample from all other accesses and
delays the DMEM export until the timed window has ended. VI is stopped
and the interval is free of SP DMA and DPC traffic. RI is sampled outside
the interval.

The incoming pair moves a CPU `SET_SIG0` store or a posted store to
independent DMEM in one-clock steps. The corresponding RSP slot is a
scalar `MFC0 SP_STATUS` or `LW`. Quiet controls leave both latches in
their old state, and separate visits preload the new value. The outgoing
pair issues `SET_SIG0` or `SET_INTR` at the same RSP slot. Separate CPU
visits read SP_STATUS or Cause.IP2 at the access address. Only SP is
enabled in the MI mask. Quiet visits omit the command, and crossed visits
issue the other command to check that the observation stays clear.

The original-console boundaries below are CPU issue ages from
`CLEAR_HALT`, in CPU clocks. Incoming ages bracket the last visible and
first invisible store. Outgoing ages bracket the last old and first new
CPU sample. Slot 142 adds 96 CPU clocks to every boundary.

| Launch phase | CPU to STATUS | CPU to DMEM | RSP to STATUS | RSP to Cause |
| --- | --- | --- | --- | --- |
| 0 | 121–122 | 118–119 | 122–123 | 141–142 |
| 1 | 122–123 | 119–120 | 122–123 | 142–143 |
| 2 | 121–122 | 118–119 | 121–122 | 141–142 |
| 3 | 121–122 | 118–119 | 122–123 | 141–142 |
| 4 | 122–123 | 119–120 | 122–123 | 142–143 |
| 5 | 121–122 | 118–119 | 121–122 | 141–142 |

The incoming cutoff for DMEM is three CPU clocks earlier than for the
signal. For the outgoing pair, SP_STATUS reaches its closing Count stamp
25–26 clocks after CPU read issue, and Cause takes four clocks. Each path
has its own propagation and CPU observation interval. The decoder reports
the bounds for each path and retains the half-Count stamps from every
visit. The RSP clock ratio and scalar instruction timing are described
in the [RSP Programmer’s Guide, §2 and Tables 4-1 through 4-3](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=82).

Default scores both sides of each boundary and both controls at every
phase and slot. Parameters 1 and 2 run the full sweep in opposite orders.
The ROM scores the observed values, settled state, guards, launch and
access placement, sample closure, and individual old/new verdicts.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 rsl1.z64 2690 1
python3 -B tools/decode_rsp_reciprocal_latches.py raw.bin
```

## SBE1 SP DMA across an RI BANK edge

ID 2489 uses the eight-byte worker from [#1508's address sweep](#incoming-sp-dma-response-without-cache-work)
with four NOPs between the RSP's DRAM_ADDR and RD_LEN writes. The
physical source is `0x1e0000` and the DMEM destination is `0x380`.
The test crosses a field with empty horizontal and vertical windows
and then stops VI. It leaves automatic RI refresh running and claims
idle SP and DP.

The CPU warms a complete scratch-resident sampler, polls RI to record
four alternating BANK edges, and schedules SP release from the last
edge. After saving the pre-edge witnesses, the CPU waits in cached
code and writes SP_STATUS to release the worker. It spends the next
512 Count reading only CP0 Count and Cause. The sampler verifies SP
halt and DMA idle before reading RI again. Four preceding and three
following poll brackets project the target edge with a nominal
2,979 Count period and a tolerance of two Count per projected period.
The later series can begin one period late when BANK holds through
one opportunity. The packet retains the first RI read after the
quiet interval and all subsequent edge brackets.

Separate launches place SP interrupts in the slots immediately
preceding and following RD_LEN. Each establishes when that marker
became visible to the CPU. The actual RDRAM request and grant are
internal to SP and the memory controller. Other launches sample
DMEM at slots 8, 14, 18, 24 and 60, sample DMA_BUSY at slot 18, or
signal after the first RSP DMA_BUSY poll that sees clear. Shams use
the identical observation code with a NOP in the RD_LEN slot. All
visits check the final cursor state, complete DMEM payload and both
guards. See the [RSP Programmer's Guide DMA section](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=96)
and the [VR4300 manual on Count](https://hack64.net/docs/VR43XX.pdf#page=164).

Default checks releases programmed at −160, −8, +8, +48 and +144
Count, for both BANK directions. The −8 arm exercises the long
retirement delay and the +8 arm exercises a shorter delay with a
trailing interrupt observed after the projected edge. The far arms
exercise the ordinary DMA path. The ROM scores payload, phase
witnesses, BUSY and timing. Timing uses the difference between the
first positive Cause poll for active and sham retirement, each
measured from its own release. The listed offsets are release
settings that compensate for the RSP runway. Use the decoded marker
brackets to report measured age.

`RUN 2489 00000001` adds −40, −24, −16, 0, +16, +24 and +32 Count.
Send `RAW 2489` to collect the SBE1 capture after either scope, or
select the cold scope and extract its mailbox.

```sh
python3 tools/scope_mailbox.py select accu64.z64 sp-bank-sweep.z64 2489 00000001
python3 tools/check_sp_bank_eligibility.py raw.bin --json bank-visits.json
```

See [original-console and emulator results](qualification/timing-state.md#sbe1-sp-dma-retirement-across-bank).

## SCG1 short-DMA Cause sampling grid

ID 2490 reuses [SBE1's prepared eight-byte worker](#sbe1-sp-dma-across-an-ri-bank-edge)
at the −160 Count release setting. The active, leading, trailing and
dry visits share SBE1's CPU release store, RSP address and RD_LEN PCs,
primer, VI-off setup and pre/post BANK observations. The Cause loop
keeps its original instruction addresses. The phase-zero visit runs
the original path up to and including the first positive Cause read.
The other phases branch through a warmed runway after the release
and SYNC stamps. Delays of 0, 9, 10, 3, 4, 5, 6 and 7 CPU clocks
visit the eight phases of the same poll loop. Phases 1 and 2 wrap
through a full eight-clock interval.

Each IRQ visit retains the last negative Count opening and the first
positive Count opening and close. The two Count reads around Cause
issue two CPU clocks apart, so the decoder derives the negative
close one Count after its stored opening. The ROM checks the positive
read width and the interval between the openings. Count and Cause.IP2
are defined in the CPU manual. The RSP guide describes SP_STATUS
interrupt writes and the DMA_BUSY register. [VR4300 User's Manual, §§6.3.3 and 6.3.6](https://hack64.net/docs/VR43XX.pdf#page=164)
· [RSP Programmer's Guide, chapter 4](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=82)

A dry visit moves SET_INTR one scalar slot at a time from slot −1
through +4 relative to RD_LEN. The dry trailing visit supplies +1.
The inert control replaces the dry BUSY loop's MFC0 with a NOP and
its branch with a never-taken branch at the same addresses. Separate active visits
sample DMA_BUSY or a DMEM word at slots 19 through 26, numbered from
the first instruction after RD_LEN. Half the tap visitors execute a
BUSY read three slots earlier with the loop's branch and delay-slot
spacing. The intervening branch stays not taken to keep the tested
slot fixed.

Default runs 66 visits with phases 0 and 4, a phase-zero marker slide,
and tap slots 19, 22, 23 and 26. Parameter 1 runs 228 visits across all
eight phases and tap slots. Both profiles visit both BANK directions,
score the fixed data, guard and ACK checks and compare complete Cause
brackets with the calibrated visibility windows. The decoder retains
each observation and the comparison uses observable IRQ endpoints.

[Original-console qualification](qualification/timing-state.md#scg1-short-dma-cause-sampling-grid)

```sh
# USB: RUN 2490 00000001, then RAW 2490.
python3 -B tools/scope_mailbox.py select accu64.z64 scg1.z64 2490 1
python3 -B tools/check_sp_word_cause_grid.py raw.bin --json grid.json
```

## SWB1 adjacent eight-byte SP DMA across a BANK edge

ID 2494 runs #1508's fixed IMEM runway and the adjacent DRAM_ADDR
and RD_LEN writes at `0x448` and `0x44c`. The incoming transfer is
eight bytes to DMEM `0x380`, preceded by the distinct drained
primer at `0x440`. Both sources carry identical tagged data. Physical
`0x3e0000` differs from the original `0x1e0000` by 2 MiB and keeps the
same low 20 bits. The scope requires an NTSC console with an
Expansion Pak and uses the reserved RAM workspace for the second
source. The addresses describe what changed without imposing a
DRAM bank-selection model.

The cached CPU runner is shared with SBE1. It warms before
bracketing RI_REFRESH.BANK, then schedules SP release at different
ages relative to the next reconstructed edge. Normal NTSC H_SYNC
and automatic refresh remain programmed. VI has already crossed an
empty field and its format is disabled. The CPU reads only CP0 Count
and Cause inside the quiet interval and resumes RI sampling after SP
has halted and DMA is idle. The packet retains the release stamps,
both BANK polarities, and all before/after RI and VI witnesses.
[VR4300 User's Manual, §§6.3.3 and 6.3.6](https://hack64.net/docs/VR43XX.pdf#page=164)

Independent worker visits read RD_LEN, the first destination
word or DMA_BUSY at slots 4, 16, 24 and 60 of the post-offer
runway, counting its first instruction as slot zero. Each visit
keeps the sample in a register until after the runway. The separate trailing marker
sets SP interrupt in slot zero. A second marker signals after
the first clear RSP BUSY read. The dry companion replaces RD_LEN
with a NOP and keeps that same loop. The CPU retains the Cause
brackets, verifies the settled transfer, guards and raw interrupt,
then acknowledges it. These are timed public observations of
SP service and local visibility.
[RSP Programmer's Guide, table 4-1 and DMA examples](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=82)

Default visits both sources and both BANK directions at the
separated, −8 and +8 Count release settings. The ROM checks the
stable RD_LEN, word and BUSY cuts at those settings. It scores
retirement minus dry using first positive Cause close stamps
only when their measured release apertures relative to BANK
intersect. Its CPU worker aligns the Cause poll grid to the release
timestamp so the active and dry visitors sample the same Count phase.
The full sweep keeps the boundary transitions
observational where the legal phase range crosses the frontier.

`RUN 2494 00000001` selects the full phase sweep. Parameter 2
reverses all visits. `RAW 2494` exports the actual release and BANK
brackets, terminal registers, sampler slots and backing witnesses.

[Original-console qualification](qualification/timing-state.md#swb1-adjacent-sp-dma-service-across-bank)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 swb1.z64 2494 1
python3 -B tools/check_sp_word_bank_service.py raw.bin --json service.json
```

## SWR1 length retirement before local SP DMA publication

ID 2844 uses SWB1's drained primer, source addresses, DMEM destination,
cached CPU release gate and adjacent IMEM writes at `0x448` and
`0x44c`. It uses the separated, +8 and +12 Count settings with both
RI_REFRESH.BANK polarities. VI is stopped after an empty field. The
release and RI brackets identify the opening within each cohort. Delay
between SP observations is expressed in RSP instruction slots.
[VR4300 User's Manual, §§6.3.3 and 6.3.6](https://hack64.net/docs/VR43XX.pdf#page=164)

The stopped fixture keeps V_SYNC at 525 and parks V_INTR at 1023.
It acknowledges the VI latch before recording idle MI_INTR, which
must have both SP and VI clear. Each visit checks that raw MI_INTR
adds only SP at the marker and returns to the same idle word after
the SP acknowledgement. Any other pending bits must stay as they
were at entry. SWR1 version 3 appends the idle MI word after the
last captured visit.

Split visits sample RD_LEN twice near its transition, then sample BUSY
or the first destination word twice around its own transition in the
same transfer. Reciprocal visits move the taps to the other slot parity.
The adjacent-pair visits interleave one length read with one BUSY or
destination read and exchange their order. Single-tap visits preserve
SWB1's read encoding and slot numbering. Untapped and no-offer visits
provide controls for the fixed slot-64 SP interrupt marker. The CPU
uses Count and Cause to bracket that marker with interrupts masked.
All taps stay in distinct RSP registers until after the marker.
[RSP Programmer's Guide, table 4-1](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=82)

The full profiles run the finer paired and single-read sweeps. Default
keeps the split visits, representative adjacent pairs, both marker
controls and the three independent slot-24 taps. The ROM requires each
split visit to see RD_LEN retire while its peer still has the old value,
then to see the peer change. It checks the stable slot-24 witnesses and
allows one four-Count Cause poll step against the phase-matched untapped
marker. Each visit retains its
actual release, projected RI edge, sampled slot PCs, settled registers,
payload, guards and ACK. The decoder reports a transition as
`(last old, first new]`, with a clipped endpoint where a visitor only
covers one side. The slot intervals identify readback order under each
sampler. Marker shifts and disagreements at matching isolated slots
show where observer load changes that aperture.

Version 5 adds isolated late word visits to Default and both full
profiles at the +8 setting. After collecting the original sweep, the
CPU worker approaches the deadline, samples the two halves of Count
with a three-clock pair, and selects the length of a warmed NOP
lead-in to the original release stamp and store. The new visits open
the recorded release two or three Count after the gate. Each block
checks that its requested opening occurred,
starts the RSP at PC zero, and uses the same offer instructions.
The chosen tap remains in a register until after the slot-64 marker.

The late check uses both BANK polarities at each source address. The
untapped marker for each selected opening, the dry control, the
isolated slot-24 length read, and the two word taps must have
overlapping measured release and marker-referred offer brackets.
The marker is 65 RSP clocks after the length write. The offer
projection includes the common interrupt propagation delay.

| Source | Release opening from gate, Count | Old destination word, slot | New destination word, slot |
| --- | ---: | ---: | ---: |
| `0x1e0000` | +2 and +3 | 40 | 56 |
| `0x3e0000` | +2 and +3 | 40 | 48 |

The two old/new reads in each row use separate transfers. Slots 48 and
52 for `0x1e0000` and slot 44 for `0x3e0000` varied within a matched
aperture and remain observational. The ROM checks the settled payload
and surrounding guards on each visit.
BUSY stays an independent observation. The decoder reports these
phase-controlled taps separately from the original sweeps.
[Original-console qualification](qualification/timing-state.md#swr1-phase-controlled-late-local-data)

```sh
# USB: RUN 2844 00000001 (forward) or RUN 2844 00000002 (reverse), then RAW 2844.
python3 -B tools/scope_mailbox.py select accu64.z64 swr1.z64 2844 1
python3 -B tools/check_sp_word_relative_retirement.py raw.bin --json retirement.json
```

## SOP1 SP length retirement across release and offer phase

**#2856** keeps the warmed SWR1 CPU release and Count/Cause observer,
the stopped-VI BANK brackets, and the drained eight-byte SP primer.
The source is physical `0x1e0000` and the destination is DMEM `0x380`.
The test crosses the +8, +10 and +12 Count gate settings with both
BANK polarities. These settings move the CPU release relative to the
projected BANK edge while retaining the worker's 220-Count lead.

The SP begins at PC zero or at a selected NOP before its 12-bit PC
wrap. Each extra scalar instruction delays the offer by one RCP
clock. The address and length writes stay at IMEM `0x448` and
`0x44c`. Each isolated observation reads one RD_LEN, BUSY, or DMEM
word at a fixed slot after the offer and holds the value in a register
until after the marker. The marker moves earlier by the inserted
NOP count so its nominal distance from release stays fixed. Dry
and untapped transfers keep that marker, and the CPU resumes
reading RI only after the SP has halted and DMA has settled.
[RSP Programmer's Guide, clock speed and Table 4-7](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=26) ·
[VR4300 User's Manual, §§6.3.3 and 6.3.6](https://hack64.net/docs/VR43XX.pdf#page=164)

Parameters 1 and 2 run the original coarse sweep in forward and
reverse order, with every delay from zero to eighteen RCP clocks.
The ROM checks settled cursors, payload and guards, and independently
checks raw MI and acknowledgement. It grades stable old and new tap
values and the change from each pad's untapped marker, in quarter
Count units. Fine cutoffs within the transition remain observational.

The decoder retains each actual release and RI bracket. It reports
the last-old and first-new slots at a fixed offer delay, and the
last-old and first-new offer delays at a fixed tap slot. A nominal
cross-release match must also have overlapping marker-referred
probe apertures from BANK. These apertures retain Cause poll
quantization and the common interrupt propagation offset. The
absolute RAM admission time remains unresolved.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sop1.z64 2856 1
python3 -B tools/check_sp_word_offer_phase.py raw.bin --check --json offer-phase.json
```

### SOP1 fixed-PC phase sweep and Default

Default and parameters `0x1a` through `0x1c` keep the SOP1
`0x802160d0` release store, adjacent Count/SYNC/Count instructions,
SP primer, and the RSP offer and probe PCs. A gate selects all
six CPU issue phases from the guarded DPC origin on each BANK
polarity. Count reads bracket the last new-BANK read's close
and the release store. The original four-Count Cause grid
keeps its polling cadence. A trailing timestamp after the
first positive identifies the half-cycle of that sample,
leaving an eight-CPU-clock aperture for the transition.

`0x1a` and `0x1b` reverse the full matrix, including two
CPU observers after the same release. The second uses the
SOP2 register-only Cause train, with a two-CPU-clock aperture.
Each visit taps one RSP register in its runway. Dry and
untapped visits retain the compensated marker. The `+5`
and `+11` gates move the deadline six CPU clocks earlier and
later than `+8`, within a complete CPU/RCP phase cycle.
The recorded last-BANK-to-release interval identifies the
actual shift. Refresh stays enabled. BANK observations
resume after the RSP halts and DMA settles.

Each scored comparison uses a same-phase, same-polarity
untapped marker and overlapping BANK-relative release
brackets. The dense absolute marker grades depend on phase.
The coarse marker aperture must intersect the corresponding
absolute band. The ROM checks old RD_LEN through slot 23
at the `+5` gate, old at slot 12 for each gate, and new at
slot 32. At `+8`, slot 25 must be new. At `+10` with one
runway instruction and `+11` with none, slots 22 and later
must be new. The setup, settled cursors, payload, guards,
and MI acknowledgement also carry through to the verdict.
Slot 24 at `+8` retains both qualified length words in the raw
packet. The markers and BANK read apertures leave its exact
retirement edge unresolved.

Default uses the original Cause grid at `+5`, `+8` and
`+10`. It keeps the same phase, BANK and marker controls,
the old and new flanks, and a `+8` slot-24 tap. `0x1c`
reverses these Default visits. Both orders export the
version 4 SOP1 packet.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sop1-fixed.z64 2856 1a
python3 -B tools/check_sp_word_offer_phase.py raw.bin --check --json fixed-phase.json
```

### SOP2 exact CPU release phase

Parameters 3 and 4 cover the +8 gate with runway pads 0–3 and the
+10 gate with pads 0 and 1, in reciprocal order. Each cell covers
all six CPU issue phases relative to the shared DPC origin. Both
BANK directions use the original four pre-release and three
post-halt brackets. An extra Count read seven CPU clocks after a
new-BANK read close identifies that closing Count half. The release
selects its DPC residue within the next six CPU clocks of the
unshifted launch target. The opening and closing Count triplets
check the realized release half and issue phase.

The RSP keeps the offer and tap runway at the SOP1 addresses. The
new scopes take individual RD_LEN samples at slots 12, 16, 20, 22, 23,
24, 25 and 28, with BUSY at slot 24. Dry and active marker controls
retain the same compensated RSP marker slot. Twelve CPU Cause
samples two clocks apart stay in registers until the quiet tail.
The first high and preceding low bound marker delivery in two
CPU clocks. The BANK brackets retain their independent uncertainty.
The ROM checks overlap of the release-to-BANK and marker apertures
for each tap and its same-phase active control. It checks old
RD_LEN at slot 12, new RD_LEN at slots 25 and 28, and BUSY still
asserted at slot 24. The later +10 gate with one runway instruction
also checks new RD_LEN at slot 24. The earlier slot-24 samples and
the other inner length taps retain their crossover observations.

The active controls also grade the absolute release-to-marker
aperture in quarter Count. Phases 0, 1, 3 and 4 require
1,064–1,068 and phases 2 and 5 require 1,068–1,072. The
matched relative checks still apply to the other visitors.

### SMP1 isolated SP interrupt marker

#2856 parameters 5 and 6 run a DMA-idle companion in reciprocal
order. The CPU releases the preloaded RSP at the SOP2 store PC
`0x80216794` after the guarded DPC origin and BANK alignment.
The RSP moves a single `MTC0` to SP_STATUS from IMEM `0x550`
through `0x564` in instruction steps. Its BREAK stays fixed and
interrupt-on-BREAK is disabled. The dry controls omit the marker.
CPU interrupts stay masked while Cause.IP2 records delivery.
[RSP Programmer’s Guide, table 4-3](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=86)
[VR4300 User’s Manual, §§6.3.3 and 6.3.6](https://hack64.net/docs/VR43XX.pdf#page=164)

For each release phase, marker position and BANK direction, two
visits shift the CPU Cause train by one CPU clock after the
same release store. The intersection of the two first-positive
brackets spans one CPU clock. Six separate visits place a single
MI_INTR load at successive offsets around the same marker.
The packet retains the open and return brackets of each load,
the raw MI word, the BANK and release timing, and the terminal
interrupt, DMA cursors, length words and memory guards. The ROM
checks the exact Cause apertures, the old and new MI flanks and
the dry controls. The inner MI sample and the wider MI visibility
bracket remain observations.
[Original-console qualification](qualification/rsp-dma.md#smp1-isolated-sp-interrupt-marker)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 smp1.z64 2856 5
python3 -B tools/check_sp_release_marker_phase.py forward.bin reverse.bin --json marker.json
```

### SMF1 fine MI read aperture

#2856 parameters `0x07` and `0x08` set the SP interrupt from the RSP and
traverse the grid in opposite orders. Parameters `0x09` and `0x0a` start
with the SP interrupt pending and clear it from the same RSP
instruction. Only the command operand changes between polarities.
The SMP1 CPU release store and the warmed MI_INTR reader stay
at the same addresses. SP is DMA-idle. The MI SP mask is enabled
while CPU interrupt dispatch stays disabled.
[RSP Programmer’s Guide, table 4-3](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=86)

Each of the six DPC-referenced release phases uses both RI BANK
directions and marker slots at IMEM `0x550` through `0x55c`.
The two pairs of slots two words apart check the same pad
parities three CPU clocks apart. Each cell has nine independent
MI reads stepped by one CPU clock after the shared release, and
two separate Cause trains offset by one CPU clock. The single
MI read keeps both Count triplets and the raw MI word in
registers through its dependent return. The settled Cause word
is recorded after the quiet tail.
[VR4300 User’s Manual, §§6.3.3 and 6.3.6](https://hack64.net/docs/VR43XX.pdf#page=164)

The ROM grades the exact Cause intersection, the complete
old-to-new MI pattern and the dependent return for each
controlled issue phase. The decoder reports both issue
endpoints of the change and the wider issue-to-return bracket.
[Original-console qualification](qualification/rsp-dma.md#smf1-fine-mi-read-aperture)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 smf1-rise.z64 2856 7
python3 -B tools/scope_mailbox.py select accu64.z64 smf1-fall-reverse.z64 2856 a
python3 -B tools/check_sp_release_marker_phase.py rise.bin fall.bin --json fine-mi.json
```

### SRI1 SP word return at a projected BANK edge

The explicit #2856 parameters `0x0b` and `0x0c` run the same 744 visits in
opposite orders. They retain SOP2's fixed `CLEAR_HALT` PC
(`0x80216794`), 8-byte transfer, and compensated RSP interrupt
marker. The shared guarded DPC origin establishes the CPU issue
phase. The sweep uses phases 1, 2 and 4, both BANK directions,
release settings +6, +8, +10 and +14 Count, and zero or one extra
RSP runway slot before the offer at IMEM `0x44c`. Each RD_LEN, BUSY,
and DMEM tap is a separate visit.

The fixture crosses an empty vertical window, stops VI and leaves
refresh enabled. In 120 independent visits before and after the
SP sweep, it substitutes one timed RI_REFRESH load for the release,
with SP halted. On SP visits it waits for terminal HALT and DMA idle
before the first post-release RI read. One oscillator period and
epoch must explain both the training and the withheld BANK samples
throughout the capture. Actual Count brackets identify neighboring
flip ordinals, including when polling suppresses a target flip.

The packet retains the conservative projection from raw BANK
observations, with the possible offer and tap ages bounded by
release, minimum straight-line execution time and Cause visibility.
A separate fit uses the [RI own-return strobe model](refresh.md#return-timing-of-one-register-load-at-a-bank-opportunity)
to position the visible cutoff on the same oscillator. Known
RSP slot distances then put the offer and tap on a marker-relative
scale. One master tick is a quarter of CP0 Count or a third of an
RCP cycle. The raw projection retains unknown propagation delays.
The narrower marker-relative bounds describe visibility on that
scale. The internal refresh grant is unobserved.

The ROM grades old RD_LEN only when the full marker-relative tap
interval ends at or before tick 160, and new only when it starts at
or after tick 186. Both BANK directions must exercise both checks.
Intervals between the flanks remain descriptive. The active and
dry Cause markers, BUSY, DMEM, terminal payload, and acknowledgments
are checked separately in the ROM. See the
[original-console results](qualification/rsp-dma.md#sri1-projected-bank-edge).

### SRL1 same-launch length bracket at +8 Count

#2856 selectors `0x0f` and `0x10` run the same SRI1 experiment in
opposite orders. Each uses the guarded DPC origin and fixed CPU release
PC, with independent RI-only strobes and withheld BANK observations.
The 8-byte RSP-origin offer stays at IMEM `0x44c`, with RDRAM source
`0x1e0000` or `0x3e0000` and DMEM destination `0x380`. The CPU issue
phases are 1, 2 and 4 in each BANK direction. One additional entry NOP
delays the offer. The padded programs move each tap one IMEM slot earlier
and compensate the marker by the same amount to preserve their nominal
timing from release.

Each source, phase, BANK direction and padding case has an active NOP
marker, a dry NOP marker, isolated taps at release-relative slots 12,
20–25 and 40, and three same-launch read trains. The dense train samples
each of slots 20–25. The even and odd trains sample alternate slots.
Each train has independent early and late taps at 12 and 40. The MFC0
results stay in distinct GPRs until after the fixed SP interrupt marker.
The CPU touches RI again only after terminal HALT and DMA idle.
[RSP Programmer's Guide, tables 4-1 and 4-7](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=82)

The ROM checks the tap values, old and new guard reads, monotonicity,
untapped and isolated marker timing, the established SRI1 flanks on its
original source, and the payload, cursors, guards and interrupt
acknowledgment. The packet preserves the last old and first new tap in
each train, the realized release phase and BANK direction, and the
measured marker displacement. The decoder also reports a causal issue
interval and a marker-relative projection for each tap. The latter
projects the observed marker backward by the nominal slot distance.
The trains delay the observed marker, so the projection cannot locate
each individual stall or timestamp the undisturbed RD_LEN transition.
Interior tap differences remain observations.
[Original-console qualification](qualification/rsp-dma.md#srl1-same-launch-length-bracket)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 srl-forward.z64 2856 f
python3 -B tools/scope_mailbox.py select accu64.z64 srl-reverse.z64 2856 10
python3 -B tools/check_sp_return_refresh.py mailbox.bin --check --json srl.json
```

### SRP1 length-observation prefix cost

#2856 selectors `0x11` and `0x12` reuse the SRL1 guarded CPU
release, RSP DMA offer and fixed interrupt marker. Both visit each
of the two sources, both BANK directions, both pad settings and
DPC issue phases 1, 2 and 4. They traverse the 624 visits in
opposite orders. Independent RI strobes bracket the release
against the RI own-return cutoff. The worker leaves RI untouched
between `CLEAR_HALT` and terminal HALT with DMA idle.

Target pairs retain RD_LEN reads at slots 12 and 40. At slot 22
the target follows zero, one or two preceding RD_LEN reads, or
two SP_STATUS reads at the same slots. The one-read prefix uses
slot 20. The two-read prefixes use slots 20 and 21. Each pair
replaces just its target NOP with MFC0. Flank pairs at slots 21
and 23 use zero or two immediately preceding RD_LEN reads. The
no-DMA slot-22 control runs the two-read pair with the offer replaced
by NOP. Each result stays in a distinct GPR through the interrupt
marker and is then spilled to its own DMEM word.
[RSP Programmer's Guide, Table 4-1](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=82)

The guest grades paired marker shifts in master ticks. Each Cause
poll spans four ticks. The table gives the marker shift when the
target is inserted, grouped by the guarded CPU issue phase.
Prefixes without a target close in the same Cause poll as their
NOP control.

| Target treatment | Phase 1 | Phase 2 | Phase 4 |
| --- | --- | --- | --- |
| Isolated RD_LEN | 0 | 0 | 0 |
| Slot 22 after one RD_LEN | 4 | 0–4 | 4 |
| Any target after two RD_LEN reads | 8–12 | 4–8 | 8–12 |
| Slot 22 after two SP_STATUS reads | 8–12 | 4–8 | 8–12 |
| Slot 22 after two RD_LEN reads, no DMA | 8 | 4 | 8 |

The ROM checks old and new RD_LEN at the guard slots, monotonic
length readback, stable SP_STATUS bits, the terminal payload and
cursors, and interrupt acknowledgment. Interior RD_LEN values and
their causal and marker-relative intervals are retained. The DPC
origin identifies the CPU issue residue, while overlapping RI
release brackets can contain different opening times. The marker
shift constrains the whole train through publication to Cause.
[Original-console qualification](qualification/rsp-dma.md#srp1-sp-length-observation-prefix)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 srp-forward.z64 2856 11
python3 -B tools/check_sp_return_refresh.py mailbox.bin --check --json srp.json
```

### SRA1 isolated SP length and data visibility

SRA1 (#4123) uses SRP1's fixed `CLEAR_HALT`, RSP offer at IMEM
`0x44c`, Cause marker and post-marker spills. It reads one octbyte
from `0x1e0000` into DMEM `0x0380`. The length target at slots 18–26
follows zero, one or two RD_LEN reads, with a target NOP control
for each prefix. Separate visits read SP_DRAM_ADDR, DMA_BUSY or
one DMEM word without an earlier probe. The dry visits annul the
offer and retain the same source write, probe and marker.

The DPC-referenced CPU phases 1, 2 and 4 and both BANK directions
are covered. The test projects BANK and the measured RI read cutoff
independently. In the quiet aperture, RD_LEN and the DRAM cursor
can already show the new state while BUSY and the DMEM sentinel
still hold their earlier values. Moving the offer across refresh
moves these visibility edges. The test checks the separated
readbacks. At the crossing it also checks the held state when the
whole fitted release interval falls within the measured old bracket.
The remaining edge values stay in the capture, subject to their
possible values and same-visit length order.
The Cause marker bounds the entire train. The readback and marker
witnesses leave the internal RI grant time unresolved.

Default keeps all 120 BANK calibration visits. At each CPU phase
it reads length, cursor, BUSY and DMEM separately at slot 21, then
checks BUSY and DMEM at slot 24 and the dry two-read marker.
The quiet apertures distinguish length and cursor advancement
from completion and payload publication.
Selectors `0x31`–`0x38` cover release offsets −120, −24, −12 and
+16 Count, with each successive pair visiting the same coordinates
in opposite orders. These settings are launch requests. Use the
recorded offer brackets to classify the realized refresh separation.
[Original-console qualification](qualification/rsp-dma.md#sra1-isolated-sp-length-and-data-visibility)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sra-forward.z64 4123 31
python3 -B tools/check_sp_return_refresh.py mailbox.bin --check --json sra.json
```

### SPS1 SP local word and BUSY clearance

#2856 parameters 13 and 14 extend the SRI1 clock to SP DMA
retirement at the SWB1 release settings of −8 and +8 Count.
The same drained primer precedes each eight-byte offer, and the
payload and DMEM destination `0x380` stay fixed. The only source
choices are the original SWB1 addresses `0x1e0000` and `0x3e0000`.
Both ordered scopes use CPU issue phases 1 and 2 from the shared
DPC origin and alternate BANK direction within each tap pair.
The scratch worker keeps the fixed `CLEAR_HALT` PC and takes no
RI reads between release and terminal HALT with DMA idle.

The fixed marker is at RSP slot 96, measured from the first
slot after the offer. An isolated `RD_LEN` at slot 60 must
already show the new length. The first DMEM word and DMA_BUSY
are sampled independently, one instruction per launch. Their
main sweep advances one RSP slot at a time and includes
separated taps on either side. Active and dry fixed markers
check the scalar timing path. A separate active/dry pair uses
the SWB1 BUSY loop and measures the resulting Cause contrast
on the same CPU release phase. The dry members replace the
length offer with a NOP. Terminal checks include the payload,
guards, DMA cursors and interrupt acknowledgement.

The ROM uses the same RI-only fit, withheld BANK observations,
and strobe cutoff as SRI1. The untapped marker anchors the
graded tap coordinate. Each tap interval includes the marker's
four-master-tick Cause aperture and allows one additional
four-tick step for the tap's effect on marker visibility.
The ROM scores a definite early or late tap only when its
complete interval clears the applicable source-specific
threshold. Every source, setting, phase, BANK direction and
tap type must exercise both flanks. The raw packet also
retains the local read at each uncertain point. Physical BANK
and retirement Cause bounds are reported independently of
the tap verdicts.

The DMEM read observes local word visibility, and the COP0
read observes the DMA_BUSY bit. Neither gives a timestamp
for RDRAM eligibility or the first data beat on the bus.
The retirement Cause arm separately captures the work after
the RSP sees BUSY clear, including marker publication and CPU
polling. See the [original-console results](qualification/rsp-dma.md#sps1-sp-local-word-and-busy-clearance).
[VR4300 User's Manual, §§6.3.3 and 6.3.6](https://hack64.net/docs/VR43XX.pdf#page=164) ·
[RSP Programmer's Guide, table 4-1 and DMA examples](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=82)

### SMI1 common SP signal and interrupt marker

#2856 selectors 0x21–0x24 run SET and CLEAR in reciprocal
orders. Selectors 0x25–0x28 repeat both polarities and both
orders with MI.SP masked. One RSP `MTC0 SP_STATUS` changes
SIG0 together with the raw SP interrupt. A fixed scalar tail
keeps HALT clear until after all taps. The inert worker writes
zero at that same MTC0 slot and retains the old signal level.
[RSP Programmer's Guide, table 4-3](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=86)

The warm CPU sampler uses the SMF1 release PC, guarded DPC
origin and both RI BANK directions. MI_INTR and SP_STATUS are
read in separate replays at the same LW PC, each with an
immediate consumer and opening and closing Count triplets.
The inert visits repeat the same register addresses at
matched issue phases. The one-clock CPU sweep and the
one-word RSP marker shift interleave observations on the
master-clock scale. Independent Cause trains retain both
CPU read parities. With MI.SP masked, Cause.IP2 stays low
while the raw MI and SIG0 values can still change.
[VR4300 User's Manual, §§6.3.3 and 6.3.6](https://hack64.net/docs/VR43XX.pdf#page=164)

The ROM grades the first-new and last-old classification of
each MMIO tap and the dependent response duration separately.
The decoder retains the actual issue and return stamps, raw
register values, the BANK and Count phases and the late Cause
word. These are readback apertures. Their relation to the
internal MTC0 retirement point depends on the sampling phase
of each register response.
[Original-console qualification](qualification/rsp-dma.md#smi1-common-sp-signal-and-interrupt-marker)

~~~sh
python3 -B tools/scope_mailbox.py select accu64.z64 smi1.z64 2856 21
python3 -B tools/check_sp_signal_mi_common.py raw.bin --json marker.json
~~~

## SPD1 in-page SP visibility across refresh

ID 2541 compares an aligned 256-byte read with its 128-byte prefix
on an NTSC console with an Expansion Pak. Both transfers use RDRAM
`0x400100`, DMEM `0x380`, and the same drained eight-byte
primer from `0x400080`. The SBE1 CPU image warms before sampling
RI BANK and launching at a projected offset. The far controls use
the SOP1 gate at the same clear-HALT PC. It checks the opening's
CPU/RCP phase with Count stamps against a quiet DPC origin. Every
tap at the same far offset and BANK uses the same verified phase.
The refresh crossing uses the original Count release gate. VI crosses
an empty field before it stops. Automatic refresh remains enabled.
After release the CPU polls only Count and Cause until the quiet tail.
RI sampling resumes after SP halts and DMA is idle.
[VR4300 User's Manual, §§6.3.3 and 6.3.6](https://hack64.net/docs/VR43XX.pdf#page=164)

The RSP offer stays at `0x44c`. Separate visits substitute a
single load of byte 120, 128 or 248, or a read of DMA_BUSY,
into the following NOP runway. The prefix visits sample byte 120
and DMA_BUSY. The first post-offer instruction is slot zero. Every
visit publishes its one sample at the same final store and BREAK.
The CPU reads back the old destination word before release. The ROM
scores the fixed arrival cuts separately from the full terminal
destination, untouched bytes after the prefix, both outer guards,
terminal addresses and interrupt.
The packet keeps the first terminal payload of each length and the
first differing word from any failing visit.
[RSP Programmer's Guide, table 4-1 and DMA length encoding](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=82)

Default uses far-before and far-after controls in both BANK
directions. The byte-120 taps for both lengths check old data at
slot 29 and new data at slot 30. Wide byte 120 also has early cuts
at slots 23 and 24. Wide bytes 128 and 248 check old and new
separately at 34/35 and 48/49. At slot 42 separate visits require
byte 128 to be new and byte 248 to be old. Two refresh settings
place the observed delay between the byte-120 and byte-128 taps
or before both taps.
Parameters 1 and 2 traverse the fine two-Count release sweep in
opposite orders. In each far control they add adjacent cuts at
15/16 for byte 0 and 23/24 for byte 64 in both lengths, plus
42/43 for wide byte 192. These cuts check delivery of the first,
middle and final beats of each packet. In the crossing sweep the
extra visits bisect the visible transition using independent
fixed-slot launches. The bisection brackets are diagnostic.
The decoder reports byte 128 minus byte 120 for
visits with intersecting projected phases and subtracts the gap
in each far control. BANK read uncertainty can cover multiple
two-Count settings. The visible transition measures publication
to DMEM and leaves the exact RDRAM grant and refresh start unresolved.
[Original-console qualification](qualification/rsp-dma.md#spd1-in-page-sp-visibility-across-refresh)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 spd1.z64 2541 1
python3 -B tools/check_sp_refresh_packet_drain.py raw.bin --json visibility.json
```

## SBP1 #1508 address staging and BANK publication

ID 2495 uses #1508's original eight-byte address worker with
source `0x1e0000` and DMEM destination `0x380`. DRAM_ADDR is at
`0x448` or `0x014`, corresponding to adjacent or 269 intervening
slots. RD_LEN stays at `0x44c`. Each visit starts with the same
drained `0x1e0080` to DMEM `0x440` primer. The historical #1508
profiles retain their original commands and packets.
[RSP Programmer's Guide, table 4-1 and DMA setup](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=82)

The installed CPU runner uses SBE1's warmed alignment and
before/after BANK brackets, with #1508's SP_STATUS release
word `0x12d` and Count gate, store, SYNC and Count-close sequence.
Ordinary visits run the original 2,048-Count wait. The CPU samples
Cause after that wait and resumes RI observations after SP halt and
DMA drain. The RSP reads one of RD_LEN, the destination word or
DMA_BUSY at slot 16, 18, 24 or 60, counting the RD_LEN successor as
slot zero. A separate visitor sets SP interrupt in slot zero and
dates its public appearance through Cause. Its bracket bounds
that marker relative to BANK and leaves the internal request
timestamp unresolved.
[VR4300 User's Manual, §§6.3.3 and 6.3.6](https://hack64.net/docs/VR43XX.pdf#page=164)

The same-source and displaced controls issue an independent CPU LW
at the same PC before release, from physical `0x1e0000` or
`0x1e0800`. Both receive the same tag. They retain the actual
load opening and close. Each current SBP1 visit establishes
the displaced page with an earlier uncached load at a −128 Count
release deadline. This includes the control with no further
prime. The CPU retains that load's bracket in registers until
after DMA, and scores the returned tag and its order relative
to the optional prime. VI crosses an empty field before
stopping with normal H_SYNC. Automatic refresh remains enabled.
The packet keeps both BANK directions, all RI brackets, the
separate sample slots and address staging, and the final payload,
cursor, guards and ACK.

Default runs 152 visits. It crosses slots 16, 24 and 60 at the
far, −8 and +8 Count settings with both staging schedules and BANK
directions. It includes both matched prime loads for the far slot-16 cuts.
The full profiles add edge offsets and complete prime sweeps.
The ROM scores the stable register and word cuts and the release
to marker response. The additional boundary samples stay visible
in the export.

`RUN 2495 00000001` selects the full sweep and parameter 2
reverses it. Send `RAW 2495` for the packet.

[Original-console qualification](qualification/timing-state.md#sbp1-1508-address-staging-and-bank-publication)

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 sbp1.z64 2495 1
python3 -B tools/check_sp_1508_bank_publication.py raw.bin --json publication.json
```

## SMC1 SP address spacing and CPU Cause phase

ID 2496 compares DRAM_ADDR writes at IMEM `0x448`, `0x444`,
`0x438` and `0x014`. They leave 0, 1, 4 and 269 intervening
slots before RD_LEN at `0x44c`. An otherwise identical visitor
replaces that RD_LEN write with a NOP. The marker writes
SP_STATUS.SET_INTR at `0x450`. The second marker family moves
that write one slot later to `0x454`. The Count gate, CPU
release store, Cause read, drained eight-byte primer, DMA source
and destination stay fixed across spacing and DMA choices.
[RSP Programmer's Guide, table 4-1 and DMA setup](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=82)

The CPU uses SBP1's release word and SCG1's eight-clock Cause
poll. Delays of 0, 9, 10, 3, 4, 5, 6 and 7 CPU clocks shift
the opening at a fixed poll PC. Both Count reads around Cause
are two CPU clocks apart. The packet retains the last negative
opening, the first positive opening and close, the raw positive
Cause, and the release and BANK brackets. The negative read
has IP2 clear by construction. The launch stays far before
the next BANK edge with VI off and automatic refresh enabled.
The ROM checks the poll interval and Count residue, scores the
visibility bracket, and verifies the final DMA cursor, payload,
guards and interrupt acknowledgement for active and NOP visits.
[VR4300 User's Manual, §§6.3.3 and 6.3.6](https://hack64.net/docs/VR43XX.pdf#page=164)

Default runs 160 visits. It covers all eight poll phases at
`0x450` and phases 1 and 5 at `0x454`, with both BANK directions.
Parameter 1 uses all phases at both markers and parameter 2
reverses the 256 visits. The decoder reports intersections of
the full visibility brackets by BANK, spacing, marker and DMA.
It keeps signed pair differences and marks the pairs whose
actual Count residues and BANK release apertures match.

[Original-console qualification](qualification/timing-state.md#smc1-sp-address-spacing-and-cpu-cause-phase)

```sh
# USB: RUN 2496 00000001, then RAW 2496.
python3 -B tools/scope_mailbox.py select accu64.z64 smc1.z64 2496 1
python3 -B tools/check_sp_address_marker_cause_phase.py raw.bin --json marker.json
```

## SP local-port ordering and XBUS command data

SLP1 (#4033) compares fixed CPU and RSP slots around a 128-byte
parcel seam. The primary SP descriptor is 512 bytes and one optional
256-byte successor reuses the same local address. Guarded tags
distinguish the initial word, the incoming primary and successor,
and the reciprocal CPU and RSP stores. For outgoing DMA the tagged
RDRAM destinations retain which word each descriptor consumed.
Independent visits sample the DMA cursor and status. The same local
indices also have dry, disjoint DMEM and opposite IMEM controls.

A short, guarded fill list consumes a tag in its SetFillColor word.
The XBUS route reads the DMEM list while the mapped route reads its
identical RDRAM copy. The first END excludes FullSync. The guest
records command fetch and raw MI before extending END to include
FullSync and checking the guarded framebuffer. The resulting pixel
gives a command-data witness independent of DPC_CURRENT. CPU and
RSP producer visits use separate tags, and the early RSP control
has a fixed lead before END.

The instruction arm changes only a benign immediate in a target
routine at IMEM `0x200`. The RSP worker at `0x700` calls the
target and records the returned tag before its own BREAK. Direct
IMEM readback is a separate CPU visitor. The opposite-bank DMA
writes the same low address in DMEM. The active IMEM worker and
return code lie outside both DMA ranges.

The copied CPU worker uses the guarded DPC Count origin, an explicit
Count-half gate, and a read-only rising RI BANK bracket. Count is
half-rate. The RSP sled uses fixed instructions and puts its result
and BREAK marker after the observed slot. The CPU waits for BREAK
through Cause.IP2. It reads RI and the terminal DMA state after the
active timing interval. See the [VR4300 Count and Cause reference
(§§6.3.3 and 6.3.6)](https://hack64.net/docs/VR43XX.pdf#page=164).
The RSP slot estimate uses consecutive scalar instructions, with the
RSP BREAK bracket bounding their completion. [RSP Programmer's Guide,
RSP Architecture and SU/VU interaction](https://ultra64.ca/files/documentation/silicon-graphics/SGI_Nintendo_64_RSP_Programmers_Guide.pdf#page=39)

Selectors 1 and 2 export the two reciprocal schedules. Selector 3
exports the compact Default schedule. The decoder presents CPU
bridge brackets, independent RSP slot bounds, raw MI, cursor, local
word, and command color. For outgoing DMA, the final sink tag
places a source read before or after the local producer. The CPU
bridge reply alone does not identify when its write became visible
on the local port.
[Signed packet decoder](../tools/check_sp_local_port.py)

## Fixed-phase SP local-word ordering

SLR1 (#4050) runs the SLP1 CPU and resident RSP workers with a
separate address and phase selection. The DMEM words are
`0x47c` and `0x484`, on either side of the first 128-byte
parcel boundary. Both words run at DPC-relative phases 0 and 2.
The same-offset IMEM controls use `0x147c` and `0x1484`.
The disjoint DMEM word is `0x650`. Both agents keep their own
tag when the address changes.

The copied CPU image warms its instructions, brackets a rising
RI BANK edge and opens from the guarded DPC Count origin. Its
triplet identifies the attained phase. The RSP executes a sled
into a fixed scalar slot. A writer-first or reader-first test
moves the writer relative to that slot without moving either
instruction. The local tag and the dependent CPU reply use
separate checks. The +24 Count bridge controls read the selected
word, disjoint DMEM, opposite-bank IMEM and SP_STATUS in
independent visits. Incoming and outgoing transfers use the same
parcel seam. Separate CPU and RSP COP0 visits record DMA progress.

For XBUS the mutable SetFillColor word is at the same DMEM
location. A resident RSP store can leave its tag in that word
before or after the command fetch. A mapped RDRAM copy provides
the otherwise identical command stream. The observed color
records the selected command word. A separate cursor visit
records fetch progress. Each list reaches its initial END
before a later FullSync is offered and checked independently.
The instruction control calls an unused, guarded IMEM pair and
checks which tag that call returned and whether BREAK reached
its execution marker.

Selectors 1 and 2 traverse reciprocal orders. Selector 3 emits
the compact Default visits. The clock and tag samples stay
independent in the packet and in the console verdict.

```sh
python3 -B tools/scope_mailbox.py select accu64.z64 slr1.z64 4050 1
python3 -B tools/check_sp_local_race.py mailbox.bin --check
```

[Original-console qualification](qualification/rsp-dma.md#slr1-crossed-local-port-and-xbus)
