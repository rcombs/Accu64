# Console qualification

The ROM in this report was built with the [pinned libdragon SDK](../README.md)
and has SHA-256
`74a91d54dc7e373dc6e0248e54ad182819966c0164fd0a540237d64013e52d0c`.
A fresh build reproduced the compressed ROM byte for byte. The tested
source was based on `8a19441` and ran the full batch.

## N64

The ROM was uploaded over USB to the volatile memory of an EverDrive-64 X7
on an NTSC N64 with an Expansion Pak. The console was powered off for 5.023
seconds before boot, and the controller fixture supplied neutral input on
ports 1 through 4.

| Result | Count |
| --- | --- |
| Exact matches | 175 |
| Exact differences | 1 |
| Timing in range | 12 |
| Observations recorded | 75 |
| Observations missing | 0 |
| Expected faults | 1 |
| Other faults, skipped, or pending | 0 |

All 264 tests completed. The only mismatch was the known EverDrive boot
check (ID 139). The boot snapshot recorded `VI_CONTROL = 0x00013002`, which
leaves 16-bit scanout enabled. The CPU breakpoint produced its expected
exception and the recovery check matched. [Boot checks](boot.md)

The BSS was zero at ELF entry (ID 169). The SP DMA control read back its
tagged in-range source (ID 275), and the above-8-MiB read returned two
zero words (ID 276). Every PI cursor sample taken with DMA busy on both
sides had a zero upper byte (ID 600), and the transfer endpoints matched.
[SP DMA checks](rsp.md#dma-source-above-installed-ram) · [PI readback check](boot.md#check-pi-readback-used-by-compressed-loading)

The controller INFO batch detected all four ports, and the neutral READ
checks passed. All five DAC period rows passed the follow-up phase sampling,
and the adjacent-divider check (ID 417) matched. The 1519 through 1522
long-buffer periods were 1463.989838, 1465.418808, 1465.418808 and
1467.282303 Count per stereo frame. The replenished 1520 arm measured
1465.418716 Count per frame. [Controller checks](si.md) · [Audio checks](ai.md)

## Output

The initial USB report contained 17,948 bytes of text and took 0.085 seconds
from the first bytes to the end marker. USB reruns of the CPU timing test
(ID 24) and the controller batch timing observation (ID 524) each returned a
complete 264-test report with the same outcome counts. ID 24 measured 130
Count in its 129–130 range. ID 524 recorded all four controller ports.

The README shows the cold-boot summary and first results page, followed by
the timing detail after the USB rerun of ID 24. The captures were corrected to
640×480 square-pixel images using the optical grid. All three grids decoded
and agreed with the corresponding USB report. The summary and first page are
batch 1. The timing detail is batch 2.

In a separate console run, a build with `ACCU64_SKIP_TESTS=276` showed
74 observations recorded, one missing, and one skipped row. The USB report
gave ID 276 skip reason `0x00010000`. Sending `RUN 276` recorded the zero
result in the next report. The diagnostic ROM SHA-256 was
`92d435d10c4bd061302fab055fe3cf161ab2b6c6cc022bbea71de3861ef24e54`.

## Emulator comparison

ares v148 and Gopher64 v1.2.4 both completed the ROM with the SHA-256 above.
Both matched IDs 169, 275 and 600 and observed zero words for ID 276.
ares rejected the AI length samples in all five DAC period rows. Gopher64
reported all five periods and failed the 1520/1521 equal-pair check in
ID 417. [Audio checks](ai.md)
