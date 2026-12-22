# IMEM cursor observer controls

[RSP execution qualification](qualification/rsp-execution.md)

Case 396 samples the RSP cursor immediately before a queued WR_LEN. Its old
C polling loop mixed device reads with cached checkpoint writes, heap
placement changed the source's physical offset, and blanking H_START alone
left the result dependent on VI history. Cold and displayed launches with
the same programmed VI registers differed by over 1 KiB of progress.

The replacement crosses a vertically empty field, stops VI before SP release,
warms its assembly, keeps the entire pre-handoff observation in registers,
fixes source placement within a 1 MiB boundary, and compares
RSP programs with identical PCs and only two intentional word differences.
SIG1 after WR_LEN proves capture preceded the CPU's first trace write.
A disassembly audit found no RAM load/store in the critical interval.
Native refresh is retained, with RI reads outside active DMA only.

Eight valid diagnostic ROMs supplied 540 cohorts (4,860 arm trials). Controls
varied the C/assembly observer, padded/unpadded RSP program, source offsets,
4 MiB/5 MiB source banks, MMIO polling period, launch delay, and CPU NOP
padding. The final phase sweep covered seven delays from 0 to 2,560 Count,
twelve instruction offsets and both source banks, rotating all three arms.
Display initialization partway through the sweep exercised inherited VI
history. Final numeric calibration uses 96 cohorts with quiet/stopped VI;
the earlier controls retain their original preparation contracts.

| Final constant-body arm | Observed payload bytes | Production band |
| --- | --- | --- |
| Early polling | 26,016–26,400 | 25,888–26,528 |
| Count-only waiting | 26,272–26,400 | 26,144–26,528 |
| Wait minus poll | −128–+256 | −384–+640 |

Each absolute arm has 128 bytes of padding; contrast bounds use independent
absolute endpoints. Their widths shrink from the previous shared 3,584-byte
band to 640 and 384 bytes. The contrast width shrinks from 2,304 to 1,024.
These values describe this controlled fixture, not a general SP bandwidth.

The matched VI control reproduced the history split with the old preparation
and removed it with the empty-field/stopped-VI preparation. This supersedes
the preliminary mode-31 ranges, which failed targeted and warm integration.

The controls also show that CPU observation changes the result. Changing its
cadence or conditional event branches changed cursor progress, even without
CPU RAM traffic. Fixing a CPU phase modulo three did not remove the polling
spread. In the final sweep, 13 of 84 groups matched by source bank, launch
delay and CPU/RCP phase still varied; the largest polling spread was 256
bytes. Remaining variation occurs in 128-byte steps across launch phases.
This is consistent with transfer/fetch arbitration and native refresh phase;
the measurements do not isolate one clock domain or prove refresh is the
sole cause. Picking a geometry with zero contrast would hide that sensitivity.

The phase studies also exposed a later collector problem: a link-layout
change moved completion from about 130,500 to 141,400 Count, after the cursor
was latched. Fixed-time row checkpoints then sampled too soon and failed
alongside the old completion band. Case 396 now follows actual source rows
with full data/device checks and a hard timeout; 393 retains its separate
completion timing contract. Failed cohorts were excluded from calibration.

A second excluded diagnostic intended to remove conditional event branches
but accidentally masked its flag. Independent receipt replay caught the
nonzero event brackets. Both failed studies remain in the local archive.
[Selected raw receipts and study hashes](../tests/fixtures/cursor-state.json)
include their exclusion reasons. Earlier C-observer integration receipts
retain their original bands rather than being reinterpreted under the new
fixture. The archive retains complete raw USB, ROMs, ELF/source snapshots,
phase analyses and the generation scripts by ROM SHA-256.

```sh
python3 tools/check_cursor_state.py study-console.txt --expected-visits 84
python3 tools/check_cursor_state.py console.txt --production
```

Production replay omits absolute CPU/RCP phase classification across gaps
between full runs: unseen Count wraps make that phase ambiguous. Continuous
diagnostic streams retain their unwrapped phase analysis.

`ACCU64_CURSOR_STUDY` enables diagnostic controls and omits numeric cursor
bands while retaining setup, data, device and observer witnesses. Normal
builds compile in the calibrated configuration and enforce both arm bands
and their contrast. The large source allocation can legitimately report
resource skip 2 on a 4 MiB machine; other tests still run.

The calibration is from the NTSC console. Fresh PAL and physical Jumper Pak
qualification remain outstanding.

## Wide IMEM read cursor publication

The two scoped parameters of #1046 run the compact test's original RSP
program. It issues 64 4,096-byte rows with a 4,088-byte source skip from
`0x20f000` to IMEM starting at `0x13f0`. Row numbers are zero-based.
The test compares two CPU read orders in the interior of row 4.
DRAM–MEM–DRAM detects a source cursor that has already passed the later
local reading. MEM–DRAM–MEM detects a source cursor that is still ahead
of the final local reading. Both orders use the same three load
instructions with the register addresses exchanged before the launch.
A control omits all three cursor reads and runs to the same terminal
checks.

The sampler crosses an empty vertical window and stops VI. It warms a
copied assembly image before polling for RI BANK to rise. SP release
is scheduled from the end of that bracket at +256 or +640 Count. Refresh
stays enabled. CP0 Cause brackets the resident program's BREAK with the
SP mask enabled and CPU interrupts disabled. There are no RI reads from
release through the fixed post-tap wait. All live timestamps and cursor
values stay in CPU registers until that wait ends.

Each order steps the requested first tap from +2064 through +2144 Count
relative to the start of the release bracket, in increments of two.
Parameter `1` visits these settings in ascending order. Parameter `2`
reverses the complete schedule. The ROM scores each enclosing pair and
requires each sweep to start below 1,824 bytes and finish at or above
1,952 bytes at the first tap. Each visit checks the resident and
replacement instructions, early BREAK, final cursors and length, the
entire final IMEM bank, and the source and DMEM guards. The compact
case is available as `RUN 1046` with no parameter.

Select either scope for cold capture with `tools/scope_mailbox.py select`.
Decode the raw packet or its ASMB envelope with
`python3 tools/check_imem_cursor_bracket.py raw.bin --json brackets.json`.
The JSON keeps the actual register values in request order and the
elapsed brackets in Count and CPU clocks. A Count tick represents two
CPU clocks. The CPU clock intervals include the unknown clock phase of
the Count reads. [VR4300 user manual, §6.3.3](https://datasheets.chipdb.org/NEC/Vr-Series/Vr43xx/U10504EJ7V0UMJ1.pdf#page=164)

Both schedules passed on the NTSC Expansion Pak console, covering 328
observed visits and four controls without cursor reads. The compact
preflight and the warm sequence with #387 and #2535 passed. The original
row 4 enclosure check continues to apply to the compact case.

At the +640 BANK setting, these forward visits distinguish the physical
and native behavior. Each tuple gives row 4 payload offsets in actual
read order.

| First-tap setting (Count) | Read order | Original console | Branch-fetch Mupen |
| ---: | --- | --- | --- |
| 2128 | MEM–DRAM–MEM | 2080 / 2208 / 2336 | 1952 / 2208 / 2080 |
| 2144 | DRAM–MEM–DRAM | 2208 / 2336 / 2464 | 2208 / 2080 / 2336 |

Both Mupen builds showed a 128-byte DRAM lead in the tested aperture.
The original console enclosed the middle reading in every visit. The
evidence is specific to these read apertures and leaves publication
timing within a single read bracket unresolved.
