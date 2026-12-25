# Original-console qualification

Accu64's timing bounds and hardware observations are backed by runs on an
original Nintendo 64. The records below identify the tested ROM, hardware
and launch setup, and report the measured ranges and any exceptions.
Emulator comparisons identify the ROM they used.

## Full-suite landing checks

Before landing a change, run the full default suite on original hardware
with the rebased candidate. You can skip rerunning the current `main` ROM
if the candidate has no failures or unexpected skips. Otherwise, run the
full default suite on current `main` using the same console and setup, and
compare every verdict by test ID. Keep the ROM hashes and complete USB
transcripts with the run record, along with any baseline comparison.
[Console run checks](development.md#check-a-console-run) ·
[Integrated ROM records](qualification/landing.md)

The README screenshots were captured from the framebuffer over
SummerCart64 USB on an original NTSC N64. The summary, results, and
timing detail packets matched the corresponding USB reports.
[Screenshot ROM and verification](qualification/graphics-wrap-image.md#screenshots-and-evidence) ·
[Photo-mode verification](qualification/landing.md#data-matrix-photo-mode)

## Calibration evidence

| Area | Original-console records |
|---|---|
| Instruction and short DMA semantics | [CPU, cache/TLB, COP1, RSP and PI matrices](qualification/instruction-semantics.md) |
| Extended CPU semantics | [Merge memory, Random/Wired, coprocessor usability, reverse endian and FP corpus](qualification/cpu-coverage-depth.md) |
| Remaining nemu64 coverage | [Decoder, control flow, code publication, CP0, scalar RSP, COP1 modes and stress sweeps](qualification/nemu-completion.md) |
| Expected-fault accounting | [Internally handled exceptions and normal controls](qualification/expected-fault-summary.md) |
| Nested exceptions | [ERET delay slots and nested jump SYSCALL/BREAK frames](qualification/nested-exceptions.md) |
| Functional CACHE operations | [CDE, I-cache writeback and byte alignment](qualification/cache-functional-ops.md) |
| CACHE operation costs | [Serialized issue and separate TagLo-use measurements](qualification/cache-operation-costs.md) |
| Hardware integer references | [Thar0 numeric corpus with full-width results](qualification/hardware-integer-corpus.md) |
| Full-width MULT | [Distributed Default windows and complete seeded sweep](qualification/mult-stress.md) |
| COP1 conversions | [Seeded integer/single corpus with exact oracle](qualification/cop1-conversion-corpus.md) |
| COP1 early multiplier | [Exact model, revision 2.2 controls and pending revision 1.0 qualification](qualification/cop1-multiply.md) |
| COP1 semantic boundaries | [Conversion limits, exception state and numeric extrema](qualification/cop1-corners.md) |
| Integer operand matrices | [Immediate ALU and every fixed shift amount](qualification/integer-operand-matrices.md) |
| RDP texture formats | [Native formats, palettes, alpha and YUV references](qualification/rdp-texture-formats.md) |
| RDP coordinates and filtering | [Shifts, clamp/mask/mirror, three-point and midpoint sampling](qualification/rdp-texture-coordinates.md) |
| RDP texture cycles | [Raw mux, pipeline pixels, mip levels, detail/sharpen and LOD fractions](qualification/rdp-texture-cycles.md) |
| RDP combiner precision | [Rounding, nine-bit expansion and RGB/alpha intermediates](qualification/rdp-combiner-precision.md) |
| RDP programmable inputs | [Primitive fractions, conversion/key constants and exact native key alpha](qualification/rdp-combiner-inputs.md) |
| PI code publication | [Warm-cache DMA and suite-list storage controls](qualification/pi-instruction-publication.md) |
| Measurement containment | [Self-contained graphics wrap image and original timing limits](qualification/graphics-wrap-image.md) |
| USB screenshots | [Warm-summary fix and branch launch preparation](qualification/warm-summary.md), [original command timing controls](qualification/usb-screenshot-timing.md) |
| Startup | [Boot, IPL3, and initial hardware state](qualification/boot.md) |
| CPU | [Instructions, exceptions, and refill timing](qualification/cpu.md) |
| Memory | [Access and cache timing](qualification/memory.md), [indexed writeback](qualification/cache-writeback.md), [address-space and register probes](qualification/memory-map.md) |
| VI output | [Source charts](qualification/vi-output.md) and [line-buffer fetches and retention](qualification/vi-replicate.md) |
| Video and timing state | [VI scanout, refresh, and timing preparation](qualification/timing-state.md) |
| RSP | [DMA](qualification/rsp-dma.md), [execution and interrupts](qualification/rsp-execution.md) |
| RDP | [Command fetch and completion](qualification/rdp-commands.md), [raster and framebuffer](qualification/rdp-raster.md), [texture loads and TMEM](qualification/rdp-texture.md), [graphics scheduling](qualification/graphics-scheduling.md) |
| Audio and controllers | [AI](qualification/ai.md), [SI and Joybus](qualification/si.md) |
| Concurrent peripherals | [Memory contention](qualification/contention.md), [pre-integration measurements](memory-qualification.md) |

Use the [coverage table](coverage.md) to look up a test ID and find its
subsystem documentation. Record new calibration beside the related
evidence and link it from the test's documentation.
