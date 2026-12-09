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
