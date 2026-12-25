# Emulator compatibility

These test exclusions reached the 844-row summary on Accu64 revision
`03436f8`. Each profile applies to the listed emulator build and plugins.
Use the full ROM to check whether an emulator update still needs the
profile.

Press B at the countdown to open the menu, then use C-down on each listed
test to exclude it. To build a ROM with the exclusions already set, pass
the space-separated IDs as `ACCU64_SKIP_TESTS` to `make`. With a cartridge
USB debug link, send [`CONFIG SKIP <ids>`](development.md#batch-configuration) with
the same list. Batch reports retain configured exclusions as `SKIPPED` with
reason `0x00010000` for build-time exclusions or `0x08000000` for runtime
exclusions. Press A on a test or send `RUN <id>` to execute it.

| Emulator configuration | Batch exclusions |
| --- | --- |
| ares v148 | `1243 1265 1266 1282 1283` |
| CEN64 `e0641c8` with the libdragon CIC patch | `699 796 797 798 799 1010 1011 1012 1013 1014 1015 1016 1017 1280` |
| Gopher64 1.2.4 | `7 8 9 14 305 309 854 855 856 857 1038 1039 1040 1043 1154 1156 1245 1246 1249 1252 1253 1263 1291 1293` |
| Orbit64 1.0.118 | Empty |
| Standalone Mupen64Plus (`daae68e`) with Rice and CXD4 (`2a4a300`) | `7 8 9 14 305 309 1132 1160 1265` |
| Mupen64Plus-Next 3.0-Vulkan (`8623e49`), cached interpreter, Angrylion, CXD4 | `7 8 9 14 305 309 412 413 414 415 1265` |
| ParaLLEl N64 1.0 (`ea21ee2`), cached interpreter, Angrylion, CXD4 | `7 8 9 14 305 309` |
| MAME 0.289 (also needs `N64_ROM_ELFCOMPRESS=0`) | `210 211 213 215 216 217 219 220 221 222 223 224 225 226 227 228 229 231 282 283 284 285 286 287 288 1108 1151` |
| Research ares (`a9119da` and `8549a4e`) | `1243 1265 1266 1282 1283` |
| Research Mupen64Plus (`83635e0`), pure interpreter, Angrylion, paraLLEl-RSP | `7 8 9 14 1265` |

ares v148 stops on the unmapped stores in tests 1243, 1282, and 1283.
The SI PIF access-width and posted-write probes, 1265 and 1266, can leave
SI busy when the summary initializes controller input. [Memory-map probes](memory-map.md)

CEN64 aborts on instruction-cache `Fill I` (`CACHE 0x14`) in the COP1,
page-refill, and D-cache reuse tests. It also aborts when test 1280 reads
the SP test register.

Gopher64 stalls in several RSP DMA probes and can abort when an RSP DMA
request encounters a full queue. It also aborts on reserved RDRAM
register offsets, an SP register mirror, and a write to PIF ROM.
The profile retains the scanout-timed overlap and wrapped RDP exclusions
from earlier runs. [RSP DMA probes](rsp.md#serial-512-byte-sp-dma-rounds) · [Memory-map probes](memory-map.md)

The standalone Rice plugin crashes in the RDP opaque-mode and
cross-placement tests, 1132 and 1160. All four Mupen-derived profiles
exclude four WatchLo probes. Standalone Mupen64Plus, Mupen64Plus-Next, and
ParaLLEl N64 also exclude two wrapped RDP cases. Mupen64Plus-Next also
excludes the sustained DAC timing probes. Test 1265 is the SI PIF
access-width probe.

On MAME 0.289, test 385 can leave DPC START_VALID set and block later tests
that need an idle RDP. MAME also substitutes CIC status for the PIF command
byte, which causes SI preflight checks to skip tests.
