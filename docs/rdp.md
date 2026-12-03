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
