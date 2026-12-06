# Emulator compatibility

These build settings reached the 844-row summary on Accu64 revision
`03436f8`. Each profile applies to the listed emulator build and plugins.
Use the full ROM to check whether an emulator update still needs the
profile.

Pass the listed IDs as the space-separated value of
[`ACCU64_SKIP_TESTS`](development.md#batch-configuration). Batch reports
retain each excluded row as `SKIPPED` with reason `0x00010000`. Selecting
that row or sending `RUN <id>` still executes it.

| Emulator configuration | `ACCU64_SKIP_TESTS` |
| --- | --- |
| ares v148 | `1243 1265 1266 1282 1283` |
| CEN64 `e0641c8` with the libdragon CIC patch | `699 796 797 798 799 1010 1011 1012 1013 1014 1015 1016 1017 1280` |
| Gopher64 1.2.4 | `7 8 9 14 305 309 854 855 856 857 1038 1039 1040 1043 1154 1156 1245 1246 1249 1252 1253 1263 1291 1293` |
| Orbit64 1.0.118 | Empty |
| Standalone Mupen64Plus (`daae68e`) with Rice and CXD4 (`2a4a300`) | `7 8 9 14 305 309 1132 1160 1265` |
| Mupen64Plus-Next 3.0-Vulkan (`8623e49`), cached interpreter, Angrylion, CXD4 | `7 8 9 14 305 309 412 413 414 415 1265` |
| ParaLLEl N64 1.0 (`ea21ee2`), cached interpreter, Angrylion, CXD4 | `7 8 9 14 305 309` |
| MAME 0.289 with `N64_ROM_ELFCOMPRESS=0` | `210 211 213 215 216 217 219 220 221 222 223 224 225 226 227 228 229 231 282 283 284 285 286 287 288 1108 1151` |
| Research ares (`a9119da` and `8549a4e`) | `1243 1265 1266 1282 1283` |
| Research Mupen64Plus (`83635e0`), pure interpreter, Angrylion, paraLLEl-RSP | `7 8 9 14 1265` |

ares v148 stops on the unmapped stores in tests 1243, 1282, and 1283.
The SI PIF access-width and posted-write probes, 1265 and 1266, can leave
SI busy when the summary initializes controller input. [Memory-map probes](memory-map.md)

On the research ares builds, allow the guest to finish writing the
detailed text report after it publishes the RAM results. The summary
appears after that output completes.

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

## Build for MAME 0.289

MAME 0.289 needs uncompressed ELF loading with the exclusions above. Test
1151 triggers a fatal Load TLUT error on this build. With compressed
loading, the ROM can stall before the batch starts. The uncompressed
build still runs test 600. MAME reported `0x80000000` where the console
reports zero. [PI readback diagnosis](boot.md#check-pi-readback-used-by-compressed-loading)

```sh
gmake -j N64_INST=/path/to/libdragon-sdk N64_ROM_ELFCOMPRESS=0 \
  ACCU64_SKIP_TESTS='210 211 213 215 216 217 219 220 221 222 223 224 225 226 227 228 229 231 282 283 284 285 286 287 288 1108 1151'
```

When changing only `N64_ROM_ELFCOMPRESS`, remove the generated `accu64.z64`
or run `gmake clean` before rebuilding so libdragon repacks the ROM.
