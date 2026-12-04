# Emulator compatibility

These build settings let the listed emulator configurations reach the
summary of Accu64 revision `493bd24` (643 rows). Start with the full ROM
when checking an emulator update. The lists describe tested configurations
and can change with the emulator, its plugins, or the Accu64 revision.

Use the space-separated values below with
[`ACCU64_SKIP_TESTS`](development.md#batch-configuration). Batch reports
retain those rows as `SKIPPED` with reason `0x00010000`. Selecting one of
those rows or sending `RUN <id>` still executes it and can reproduce the
crash or stall.

| Emulator configuration | `ACCU64_SKIP_TESTS` |
| --- | --- |
| CEN64 `e0641c8` with the libdragon CIC patch | `1010 1011 1012 1013 1014 1015 1016 1017` |
| Gopher64 1.2.4 | `305 309 854 855 856 857` |
| MAME 0.289 with `N64_ROM_ELFCOMPRESS=0` | `210 211 213 215 216 217 219 220 221 222 223 224 225 226 227 228 229 231 282 283 284 285 286 287 288 1108` |
| Standalone Mupen64Plus (`daae68e`) with CXD4 (`2a4a300`) | `305 309` |
| Mupen64Plus-Next 3.0-Vulkan (`8623e49`), cached interpreter, Angrylion, CXD4 | `305 309 412 413 414 415` |
| ParaLLEl N64 1.0 (`ea21ee2`), cached interpreter, Angrylion, CXD4 | `305 309` |

The CEN64 build aborts on instruction-cache `Fill I` (`CACHE 0x14`), which
the eight D-cache reuse rows use to warm the timed program. Gopher64 stalls
in the scanout-timed CPU/RSP overlap group and uses the same wrapped RDP
exclusions as the listed Mupen-derived builds. The tested Mupen64Plus-Next
build also excludes four sustained audio DAC measurements.

## Build for MAME 0.289

MAME 0.289 needs uncompressed ELF loading as well as the RSP exclusions.
With compressed loading, the ROM can stall before the batch starts. The
uncompressed build still runs test 600. MAME reported `0x80000000` where
the console reports zero.
[PI readback diagnosis](boot.md#check-pi-readback-used-by-compressed-loading)

```sh
gmake -j N64_INST=/path/to/libdragon-sdk N64_ROM_ELFCOMPRESS=0 \
  ACCU64_SKIP_TESTS='210 211 213 215 216 217 219 220 221 222 223 224 225 226 227 228 229 231 282 283 284 285 286 287 288 1108'
```

When changing only `N64_ROM_ELFCOMPRESS`, remove the generated `accu64.z64`
or run `gmake clean` before rebuilding so libdragon repacks the ROM.
