# Initial console qualification

The ROM in this report has SHA-256
`60c634a0f21867070e9e71c1c7a91a65a298412e0b4b123a84d6fb7f517d310a`.
It was built from this source with the [pinned libdragon SDK](../README.md).
Rebuilding from the repository reproduced the cartridge byte for byte.

## N64

All 260 results completed from power-on on an NTSC N64 with an Expansion Pak
and EverDrive-64 X7. The launch used volatile USB uploads and at least five
seconds of power-off time.

| Launch | Responding controller ports | Result |
|---|---|---|
| Ordinary X7 | None | Only ID 139 differed |
| Ordinary X7 | P1 and P2 | Only ID 139 differed |
| Ordinary X7 | P1 through P4 | Only ID 139 differed |
| Volatile VI-off handoff | P1 through P4 | All exact and qualified timing checks matched |

The ordinary X7 left VI_CONTROL at `00013002` at ELF entry. The same ROM with
the VI-off handoff read zero, so the format check passed. This check concerns
output format. Beam phase and RAM initialization need separate measurements.
The full result contains 173 exact checks, 12 timing results, 74 observations,
and the expected CPU breakpoint. [Boot checks](boot.md)

Each controller configuration passed separate INFO and READ checks and the
four-port batch. Connected controllers returned neutral data. Absent ports
returned the no-response flag and left the response bytes intact. On a
four-port repeat with board logging, the cold run, the USB `ALL` rerun and 32
targeted P2 reruns all matched. The receiver counted two recovered P2 replies.
An earlier runtime run recorded one P2 mismatch. The test still reports a
changed receive header or any nonzero neutral data. [Controller checks](si.md)

The silent DACRATE test passed. On the four-port VI-off boot, the 1520 and
1521 long-buffer measurements were both 1465.417923 Count per stereo frame.
The 1519 and 1522 controls measured 1463.704178 and 1467.281265, respectively.
The replenished 1520 arm measured 1465.561646. [Audio checks](ai.md)

## Output

On the no-controller boot, a non-genlocked capture recovered all 26 detail pages
in order after the summary, with at least two checksum-valid frames per page.
The capture sampled once every 1.24 seconds. The complete USB report had
approximately 17.7 KB of text and took about 0.09 seconds from its first bytes
to its end marker. USB selected-test and full-batch reruns were checked on the
four-controller preset. The screenshots in the README are captures of this
ROM with the horizontal scale calibrated from its square grid cells.

## Emulator comparison

The physical N64 is the reference for these results. The selected ares v14
machine objects completed the same ROM and matched the exact and timing
expectations. The headless frontend's capture deadline was extended to 2,400
fields, and the published RAM packet arrived at field 1,432. This change was
limited to the host capture loop.

The selected Mupen64Plus v20 CPU, paraLLEl-RSP and Angrylion combination
completed the same ROM with 15 DPC discrepancies. ID 300 differed on the
initial empty-range clock state. The others were CPU writers of simultaneous
clear/set pairs in IDs 312, 318, 324, 328–334, 336, 338, 340 and 342. The
corresponding RSP writer rows matched. [DPC checks](rdp.md)
