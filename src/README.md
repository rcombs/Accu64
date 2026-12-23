# Find a hardware test

Open the [test source index](../docs/test-index.md) and search for the ID or
any part of the name printed by the ROM. The index is checked in, so you can
also search a fresh checkout without building it.

```sh
git grep -i 'dc-hit-use' -- docs/test-index.md
git grep '^310 |' -- docs/test-index.md
```

For example, **310** exercises a CPU write to DPC_STATUS. Its first link
opens the [case arguments](rdp/rdp_pairs.inc) that choose the starting
flags and command. Follow the arrow to `status_pair` in [rdp.c](rdp/rdp.c)
to see the write, the immediate and delayed reads, and the expected bits.
The registration link shows how the table selects that callback. For a
callback in another file, such as **1140**, the run link goes straight to
the definition.

Two other patterns are worth knowing.

- **1** sets up an expected BREAK in [cpu.c](cpu/cpu.c). The exception
  leaves the callback before its last line. Follow the registered cleanup
  functions to see why catching the right exception alone cannot pass it.
- **2474** registers in [sp_cache_refill_victims.c](sp/sp_cache_refill_victims.c).
  The actual body is in [sp_read_victims_refresh.inc](sp/sp_read_victims_refresh.inc).
  Start at `bvr_test`, follow one `bvr_visit` through the
  [assembly runner](sp/sp_read_victims_refresh_program.inc), then read
  `bvr_score` for the comparisons across visits. A result of `DIFFERENT 8`
  means `BVR_BAD_TAG`. The problem occurred before the timing grade.

## Directory guide

Directory | What to look for
---|---
[boot](boot/) | Entry snapshots, loader state and early initialization
[cpu](cpu/) | VR4300 instructions, Count, CP0, TLB, exceptions and watchpoints
[cop1](cop1/) | Floating-point arithmetic, transfers and issue timing
[icache](icache/) | Instruction fetch, redirection, invalidation and refills
[dcache](dcache/) | Cached loads and stores, dirty victims, index operations and writeback
[memory](memory/) | Memory map, bus access, uncached loads and refill comparisons
[rdram](rdram/) | RDRAM banks, RI, refresh and device contention during refresh
[rsp](rsp/) | Scalar and vector execution, IMEM, DMEM, status and core DMA cases
[sp](sp/) | SP DMA queues, transfer timing, memory pressure and CPU interaction
[rdp](rdp/) | DPC command streams, rasterization, textures and synchronization
[vi](vi/) | Scanout, retrace, interrupts and display-driven workloads
[ai](ai/) | Audio DMA, FIFO promotion, rates and interrupt timing
[pi](pi/) | Cartridge bus, ROM addresses and PI DMA
[si](si/) | PIF transfers, Joybus, controllers and EEPROM
[contention](contention/) | Concurrent device workloads, MI interrupts and MMIO ordering
[memtest64](memtest64/) | Separately linked memory diagnostic

The top level holds the runner, shared headers, reporting and system
services, including RAM and flashcart detection. Within a group, look for
the matching `_layout.h` for addresses and offsets, `.S` for the instruction
sequence, and `.inc` for shared code or case lists. Some fixtures include
guest code from [tests](../tests/). The index follows those includes.

## Read a result

The [descriptor](accu64.h) supplies the ID, display name and `run`
callback. Follow `run` to the operation and its checks. An `accu_exact`
call often compares a failure mask with zero. For timing, look for the
unit, control and inclusive limits. An `accu_observe` call records a
value without applying an expected range. The `emit` callback formats
diagnostics after the measurement.

See [Add a test](../docs/development.md#add-a-test) for registration,
fixture comments and index regeneration.

The [VI output fixture](../docs/vi-output.md) owns its source-chart, coverage
witness, filter-profile and capture-window behavior in `vi/vi_output_fixture.c`.

The [LoadTLUT fixture](../docs/rdp-tlut-load.md) in `rdp/rdp_tlut_load.c`
owns complete TMEM readback and numeric packing references.

The [palette reinterpretation fixture](../docs/rdp-palette-reinterpretation.md)
in `rdp/rdp_palette_reinterpretation.c` owns upload-layout and palette-lane
filtering checks, with numeric inputs generated independently.

The [CI8 COPY fixture](../docs/rdp-ci8-copy.md) in `rdp/rdp_ci8_copy.c`
owns the eight-bit destination packing and alpha-mask footprints.

The [alpha/depth fixture](../docs/rdp-alpha-depth.md) in
`rdp/rdp_alpha_depth.c` owns RGBA16 foreground admission, hidden-coverage
readback and farther-draw occlusion checks.
