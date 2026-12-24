# Functional CACHE operations and alignment

Implementation `91116ab0` adds Default rows 1665–1667 on base
`74a6054c937f61c530e6bc6efc9447e1ed038356`. The qualified unselected ROM
has SHA-256 `a7203447b2159b462eee0dca02e333bdeeec0b6c3234c70d4bca8c49de4f700a`.
It was built before the implementation commit and displays the base revision.
Frozen source inputs identify the measured code. Subsequent commits change
documentation and the displayed revision only.

Four independent boots used the original NTSC N64 with Expansion Pak,
SummerCart64 direct boot, neutral fixture, JF:V 1 / JY:V 1 receiver with
waits 900 on every port, and an isolated EEPROM seed. Each shared-runner
receipt authenticates boot flags and receiver state. Each separate console
lease completed power-off and controller restoration.

| ID | Cold arms | Exact checks per visit | Regular-ROM dispatch, two visits |
| --- | --- | --- | --- |
| 1665 | 16 | 1,084 | 28.203 / 24.668 ms |
| 1666 | 32 | 2,220 | 37.223 / 37.163 ms |
| 1667 | 304 | 17,568 | 84.348 / 91.148 ms |

Every check passed in all three cold scopes and both regular-boot visits.
The fourth boot ran 1665,1666,1667,1660,1663,1664,1667,1666,1665;
all nine rows matched. All new rows retain every raw arm on both visits.
Complete dispatch includes loading, setup, execution, scoring and cleanup,
excluding raw export. It establishes Default eligibility; the ROM verdict
uses exact functional checks, without a new timing band.

The CDE case separates visible tag state from hidden dirtiness. Its clean-hit
control changes RAM behind the line; CDE exposes PState=3 but does not make
that old cached data write back. A matched real-store control does write it
back. The dirty-conflict control publishes the displaced line and installs
the requested tag. Newly allocated line contents are never scored before
the entire line has been explicitly overwritten.

I Hit Writeback publishes all eight old cached words only on a valid tag hit.
Invalid, conflicting and mismatched-address controls preserve patched RAM.
A subsequent target execution distinguishes retained old code from a refill.
The alignment row covers all thirteen documented operations: 76 aligned
operands check tags/backing data; 228 misaligned operands check AdEL, exact
BadVAddr, EPC/BD, vector and the untouched destination marker. Offsets with
bit 1 set use a taken branch slot. Surrounding RAM guards and shared CPU/tag
restoration checks contribute to every row's verdict.

## Retained exploratory failure

An earlier ROM, SHA-256
`5db5a1086c2bba42f4796c5e8653c218c8146c5443e688b8a0abc097870fb5ff`,
incorrectly predicted that byte-misaligned CACHE operands would execute and
that CDE alone would make a clean matching line publish. Its CDE scope
reported 976 failed checks. The raw observations consistently show word
alignment faults and retained clean state; aligned dirty-hit/conflict controls
separate these effects. This original failure, source, ROM and raw packet
remain in the archive. The corrected fixture explicitly checks the fault
frames and hidden-state distinction, and was qualified afresh. No timing
bound was widened. The final decoder still reads the original packet.

The host suite passes 198 tests with ten optional skips. Every commit boundary
builds and the generated source index passes. Durable archive
`cache-functional-ops-a7203447b215` retains both ROM versions, selected ROMs,
sources, ELF, build/host logs, all transcripts/receipts/raw observations,
the repeat runner, committed source bundle and checksums. No binary code-shape
validation pass was added. Full-suite cold Default and warm ALL qualification
remain the merge queue worker's gate.

[Test construction and manual references](../instruction-semantics.md#cache-tag-operations)

## GPR zero load allocation

[#2872 ZLA1](../instruction-semantics.md#integer-loads-into-gpr-zero)
checks eleven integer load forms in scratch-register, GPR-zero, and
omitted-load arms. Each arm starts at the same invalid D-cache index.
The tag observation precedes the separate clean writeback witness.
All checks are functional and use no timing bounds.

Both NTSC Expansion Pak direct-SummerCart64 cold boots passed all 33
arms and 342 checks. Both #2872 warm dispatches passed in 29.224 and
27.599 ms. The neighboring #1665, #1666 and #1667 rows and #2843
parameter 4 also passed. The warm runner initially omitted
`MATCH_EXPECTED` from its pass kinds. #1667's guest transcript
reported that verdict, and the retained CFO1 packet showed zero
failures across 17,568 checks. The receipt verifier checks both.

The supplied DPM1 packets reproduced byte for byte on both pinned
Mupen64Plus interpreters. On the new scoped ROM, `mfresh`
(`ac9b328b5bfedc0eec31e455b16f192ed569efb2`) leaves the line invalid
for LB, LBU, LH, LHU, LW, LWU, LWL and LWR targeting GPR zero. The
scratch-register and NOP controls pass. LD, LDL and LDR targeting GPR
zero also pass. The corrected `mzload` build
(`217b6e7f78ab2e4b928cb9f522611344ab32e41c`) and pinned `aclrow`
ares both pass all 33 arms.

The selected ROM SHA-256 is
`2065478f73646cd362f03b14fb985fe7c2d4c04b60d4604039a661ecde5018e0`.
The exact handoff and qualification are archived at
`Accu64Validation/runs/gpr-zero-load-allocation-0d0843507e8f/`.
