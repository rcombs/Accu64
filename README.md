# Accu64

Accu64 is a standalone Nintendo 64 test ROM for checking hardware behavior
and emulator accuracy. Its default suite starts after a five-second
countdown and reports exact results, timings measured against original
hardware, and raw observations.
It uses original C and assembly, runs with 4 MiB of RAM, and needs no
controller input, save file, or game assets.

**[Download the latest Accu64 ROM (ZIP)](https://nightly.link/rcombs/Accu64/workflows/build-rom/main/accu64-rom.zip)**

## Run Accu64

Extract `accu64.z64` and boot it from a flashcart or in an emulator. At the
splash screen, press Start to run the default suite immediately, B to
open the test menu, or C-left to enter EEPROM cartridge swap.
Video and audio go off during the suite. When it finishes, a summary appears, followed by a quick
multicolor pass through the results. The text list then auto-pages every
three seconds. Press B to pause auto-paging or repeat the multicolor pass.
Press C-left to open **Test sets**, choose Default, Fast, or EEPROM cartridge
swap with the D-pad, then press A. Fast omits tests measured at half a second
or longer on original hardware. Start repeats the last suite. In the test
list, C-down toggles whether the selected test is excluded from batches.
Press A on a test to run it individually.
[EEPROM cartridge-swap controls](docs/si.md#cartridge-swap-mode)

On the boot screen, press C-up and then A to start **Memtest64**.
It repeatedly checks all 4 MiB or 8 MiB of installed RDRAM, shows the
completed pass count, and keeps the first mismatch on screen. Power
cycle the console to exit. See the [Memtest64 guide](docs/memtest64.md).

Controller tests requiring neutral input or a special responder run on demand.
[Optional SI test details](docs/si-fixtures.md)

Some tests are disabled by default because they can stall the RDP or an
address-bus transaction.
[Manual RDP tests](docs/rdp.md#manual-rdp-tests) · [Manual memory-map probes](docs/memory-map.md#run-the-manual-probes)

## Sample screenshots

Captured from an original N64 over SummerCart64 USB and enlarged 2×
with nearest-neighbor scaling.
[Capture your own screenshots](docs/results.md#capture-the-framebuffer-over-usb) ·
[Source and qualification](docs/qualification/usb-text-captures.md#rebased-full-suite-and-usb-screenshots)

A test with behavior and timing checks contributes to both Exact and Timing.
A passing test that validates a synchronous exception also contributes to
Expected. Total counts each test once.

![Accu64 summary on an original N64](docs/screenshots/console-summary.png)

![Accu64 multicolor auto-pager on an original N64, pages 84–97](docs/screenshots/console-results.png)

## What it tests

[Find a test by ID or name](docs/test-index.md) · [Browse source by subsystem](src/README.md)

- **Startup and recovery** cover [boot and runtime state](docs/boot.md)
  and [CPU exception handling](docs/recovery.md).
- **CPU and memory** cover [VR4300 instructions, coprocessors, and caches](docs/cpu.md)
  and [RDRAM access, expansion memory, and bus timing](docs/memory.md), with
  [MMIO, open-bus, and DMA address probes](docs/memory-map.md).
- **Signal and graphics processors** cover [RSP execution, DMA, and interrupts](docs/rsp.md)
  and [RDP command processing and FullSync](docs/rdp.md), with a
  [checked source chart for physical VI filter comparisons](docs/vi-output.md).
- **Audio, controllers, and concurrent I/O** cover [audio queues and interrupts](docs/ai.md),
  [controller communication and serial DMA](docs/si.md), and
  [peripheral contention during video scanout](docs/contention.md).

## More documentation

- [Read, export, and decode results](docs/results.md)
- [Build Accu64 and add tests](docs/development.md)
- [Emulator compatibility and test exclusions](docs/emulators.md)
- [Test coverage and hardware references](docs/coverage.md)
- [Original-console qualification](docs/qualification.md)

Accu64 uses [Reality Development Kit (RDK)](https://github.com/n64brew/realitydevkit), was inspired
by [AccuracyCoin](https://github.com/100thCoin/AccuracyCoin), and is distributed
under the [MIT License](LICENSE).
