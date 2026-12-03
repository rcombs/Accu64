# RDP command interface

The [RDP tests](../src/rdp.c) use empty ranges and synthetic commands to
check the Display Processor Command (DPC) registers and interrupt line.
Per-pixel coverage and command FIFO timing require other tests.

The low `DPC_STATUS` read bits are `XBUS_DMEM_DMA=0x01`, `FREEZE=0x02`
and `FLUSH=0x04`. The range tests also read `START_GCLK=0x08`,
`PIPE_BUSY=0x20`, `CMD_BUSY=0x40`, `CBUF_READY=0x80`,
`DMA_BUSY=0x100`, `END_VALID=0x200` and `START_VALID=0x400`.
MI.DP is bit `0x20` in `MI_INTR`. The CPU clears it through
`MI_MODE` with command `0x800`.

## START, END and FullSync

IDs 300–304 compare an empty range, a direct FullSync, an empty range
after FullSync, a second FullSync, and an eight-byte NOP range after
FullSync. The last three prime with their own FullSync. START alone
asserts `START_VALID`. END admits the range and CURRENT reaches that
END, including the empty case where START and END are equal. Empty
and NOP ranges settle at status `0x0a8` with the graphics clock
running and no MI.DP. FullSync settles at `0x080` and raises MI.DP.
The earlier `dpc-start-gclk-n64-01` cartridge measured all five cases.
Accu64 compares settled states and interrupt ordering so the check
allows for different CPU polling instruction placement.

| Failure bit | Meaning |
| --- | --- |
| 0 | START failed to latch |
| 1 | CURRENT failed to reach END with both valid latches cleared |
| 2 | FullSync did not raise MI.DP within the wait |
| 3 | Settled DPC_STATUS differed |
| 4 | Final MI.DP differed from the command's expected interrupt state |
| 5 | MI.DP stayed pending after acknowledgement |

The main operation uses bits 0–5. When the case primes with FullSync,
its prelude uses the same bitmap shifted left eight bits. An exact
match has a zero word.

## Paired status commands

IDs 310–343 issue CPU MMIO writes and IDs 344–377 issue RSP `MTC0`
writes, with the same 34 inputs each. The CPU or RSP starts with a
selected three-bit status pattern and writes each paired command.
For a status bit, the clear/set pair `01` clears it, `10` sets it,
and both `00` and `11` retain its previous value. The clear/set pairs
occupy command bits 1:0 for XBUS, 3:2 for FREEZE and 5:4 for FLUSH.
A write of `0x3f` holds all three. `0x5b` holds XBUS, sets FREEZE
and clears FLUSH. The matrix scores those three flags and confirms
CURRENT did not move. The physical `dpc-status-pairs-n64-01` packet
contains all 68 arms.

These results compare packed observed and expected words. To locate
a difference, compare the three-bit samples in the two words.

| Bits | Sample |
| --- | --- |
| 20:18 | RSP status before command, zero in CPU cases |
| 17:15 | RSP status after command, zero in CPU cases |
| 14:12 | CPU status after clearing all three flags |
| 11:9 | CPU status after setting the starting pattern |
| 8:6 | CPU status after the command |
| 5:3 | CPU status after an additional 128 CP0 Count |
| 0 | CURRENT changed during the command |

Each three-bit sample is the actual XBUS/FREEZE/FLUSH value. A
difference confined to bits 17:15 points to the RSP's immediate
readback. `0x80000000` indicates that the RSP helper did not complete
with the expected BREAK and PC.

Both families skip with reason 1 if the DPC is busy or has a pending
DP interrupt. An RSP writer also requires a halted, idle SP with no
pending SP interrupt. Cleanup restores the device masks and control
flags and acknowledges test-owned interrupts. The command range tests
leave the completed DPC cursor in place.

## VI scanout and paced FullSync

IDs 378 and 379 compare the latency from the final CPU write to
DPC_END to the first MI.DP assertion. The test builds an original
RDRAM list of eight 320×240 fill rectangles with PipeSync between
draws and a sole FullSync at the end. Four END writes expose two
draws at a time. The guest aims for offsets 0, 2,048, 4,096 and
6,144 Count from START and records the bracket of every write.

Each pair starts at the same VI halfline, 192 for ID 378 and 416
for ID 379. The VI control and 16-bit depth stay fixed, with
H_START either zero or set to the visible window. VI scans a
private buffer separate from the RDP render target. AI stays
disabled, the SP stays halted, and MI.DP delivery is masked so
the CPU can poll and acknowledge it directly. Each arm settles its
H_START setting for a full field, and each mode draws a warmup
list before four measured pairs alternate which arm runs first. The final framebuffer corners and drained
DPC cursors verify that the list finished.

For each arm, the latency bracket subtracts the latest possible
END write from the earliest possible DP assertion at its lower end
and uses the opposite endpoints at its upper end. The paired
contrast subtracts the blank interval from the visible interval.
The result is the median of four contrast midpoints, in quarter
Count units so half-tick midpoints survive the median. Positive
values mean scanout delayed FullSync. The raw samples retain the
register and Count brackets separately.
[Raw report format](results.md#text)

| ID | Launch halfline | Accepted visible minus blank median |
| --- | ---: | ---: |
| 378 | 192 | −12,800 to −10,800 Count |
| 379 | 416 | −9,350 to −7,350 Count |

The settled N64 calibration sets these ranges for the synthetic
fill list at cold startup. After Accu64 initializes its display,
reruns report the signed quarter-Count contrast as a two’s-complement
observation. Some console reruns after display initialization gave
near-zero contrasts despite matching VI register settings. The distinct parked graphics-list experiment measured
a positive contrast on N64, and the live game observer found
prior graphics still busy at the next audio launch. The live
ordering depends on the launch and bus history as well as the
renderer. [Console qualification](qualification.md#vi-scanout-and-paced-rdp-fullsync)
