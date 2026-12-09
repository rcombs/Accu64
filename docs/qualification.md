# Original-console qualification

Accu64's timing bounds and hardware observations are backed by runs on an
original Nintendo 64. The records below identify the tested ROM, hardware
and launch setup, and report the measured ranges and any exceptions.
Emulator comparisons identify the ROM they used.

## Full-suite landing checks

Before landing a change, compare the full default suite on current main
and on the rebased candidate. Use the same original console and setup
for both ROMs, and compare every verdict by test ID. Keep the ROM hashes,
complete USB transcripts, and comparison with the run record.
[Console run checks](development.md#check-a-console-run) ·
[Integrated ROM records](qualification/landing.md)

The README screenshots show the candidate from the single-ROM landing
run on an NTSC N64 with Expansion Pak, direct SummerCart64 launch, and
four neutral controller responders. The optical packets matched the USB
summary, results, and timing detail.
[Screenshot ROM and verification](qualification/landing.md#single-rom-landing-and-screenshots) ·
[Photo-mode verification](qualification/landing.md#data-matrix-photo-mode)

## Calibration evidence

| Area | Original-console records |
|---|---|
| Startup | [Boot, IPL3, and initial hardware state](qualification/boot.md) |
| CPU | [Instructions, exceptions, and refill timing](qualification/cpu.md) |
| Memory | [Access and cache timing](qualification/memory.md), [indexed writeback](qualification/cache-writeback.md), [address-space and register probes](qualification/memory-map.md) |
| Video and timing state | [VI scanout, refresh, and timing preparation](qualification/timing-state.md) |
| RSP | [DMA](qualification/rsp-dma.md), [execution and interrupts](qualification/rsp-execution.md) |
| RDP | [Command fetch and completion](qualification/rdp-commands.md), [raster and framebuffer](qualification/rdp-raster.md), [texture loads and TMEM](qualification/rdp-texture.md), [graphics scheduling](qualification/graphics-scheduling.md) |
| Audio and controllers | [AI](qualification/ai.md), [SI and Joybus](qualification/si.md) |
| Concurrent peripherals | [Memory contention](qualification/contention.md), [pre-integration measurements](memory-qualification.md) |

Use the [coverage table](coverage.md) to look up a test ID and find its
subsystem documentation. Record new calibration beside the related
evidence and link it from the test's documentation.
