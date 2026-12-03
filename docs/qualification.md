# Console qualification

The ROM in this report was built with the [pinned libdragon SDK](../README.md)
and has SHA-256
`f8e34449bccfabe467213d5bd6a44f2b5623a1d4283f9be38ea4af869c42a72e`.

## N64

The ROM was uploaded over USB to the volatile memory of an EverDrive-64 X7
on an NTSC N64 with an Expansion Pak. The console was powered off for 5.024
seconds before boot, and the controller fixture supplied neutral input on
ports 1 through 4.

| Result | Count |
| --- | --- |
| Exact matches | 172 |
| Exact differences | 1 |
| Timing in range | 12 |
| Observations recorded | 74 |
| Observations missing | 0 |
| Expected faults | 1 |

All 260 tests completed. The only mismatch was the known EverDrive boot
check (ID 139). The boot snapshot recorded `VI_CONTROL = 0x00013002`, which
leaves 16-bit scanout enabled. The CPU breakpoint produced its expected
exception and the recovery check matched. [Boot checks](boot.md)

The controller INFO batch detected all four ports, and the neutral READ
checks passed. The silent DAC divider check also passed. The adjacent
1520 and 1521 long-buffer measurements were 1465.417786 and 1465.417923 Count
per stereo frame. [Controller checks](si.md) · [Audio checks](ai.md)

## Output

The initial USB report contained 17,669 bytes of text and took 0.082 seconds
from the first bytes to the end marker. USB reruns of the CPU timing test
(ID 24) and the controller batch timing observation (ID 524) each returned a
complete 260-test report with the same outcome counts.

The README shows the cold-boot summary and first results page, followed by
the timing detail after the USB rerun of ID 24. The captures were corrected to
square pixels using the optical grid. All three grids decoded and agreed with
the corresponding USB report.

## Emulator comparison

Mupen64Plus completed the same ROM with 158 exact matches, 15 exact
differences, 12 timing checks in range, 74 observations recorded, and one
expected exception.
