#include "mode_config.inc"
#include "rdram_fixtures.h"

/* Reserve space before the COPY buffers for larger diagnostic exports. */
#define DIAGNOSTIC_ROWS (2 * ACCU64_AI_SETUP_DIAGNOSTIC + ACCU64_CPU_TRAVERSAL + ACCU64_RDP_FROZEN_QUEUE)
#define FULL_DIAGNOSTICS (ACCU64_AI_SETUP_DIAGNOSTIC && ACCU64_CPU_TRAVERSAL && ACCU64_RDP_FROZEN_QUEUE)
#if DIAGNOSTIC_ROWS >= 3
#define COPY_OFFSET 0x80
#elif DIAGNOSTIC_ROWS >= 2
#define COPY_OFFSET 0x40
#else
#define COPY_OFFSET 0
#endif

#define CONTENTION_PIXELS_ADDR 0x800d6480
#define CONTENTION_PIXELS_BYTES 0x80000
#define AI_PCM_ADDR 0x8010a000
#define RSP_PROGRESS_ADDR 0x8024f000
#define RSP_PROGRESS_BYTES 0x7eef0
#define PACED_SCANOUT_ADDR 0x802ced80
#define PACED_PIXELS_ADDR 0x802f4580
#define PACED_BUFFER_BYTES 0x25800

/* Cached RDRAM addresses from the qualified 776cd88 layout. Each slot
 * contains one buffer. A missing input, size change or alignment padding
 * fails the link. Moving backwards into an occupied slot also fails.
 */
#define FIXTURE_ERROR(text) #text
#define FIXTURE(name, address, bytes) \
    . = ABSOLUTE(address); \
    KEEP(*(.bss.accu64.fixed.name)) \
    ASSERT(ABSOLUTE(.) == (address) + (bytes), \
           FIXTURE_ERROR(Fixed RDRAM fixture name has unexpected size or alignment));

SECTIONS {
    /* CPU-only snapshots can use space before the fixed RDRAM buffers. */
#if !FULL_DIAGNOSTICS
    .accu64_setup_snapshots (NOLOAD) : ALIGN(16) {
#if DIAGNOSTIC_ROWS == 0
        *(.gnu.linkonce.b.accu64_imem_short_write)
#endif
        *(.gnu.linkonce.b.accu64_rsp_store_alias)
        /* Keep the output section present for the layout assertion. */
        . += 16;
    }
#endif
    /* Inside the SDK BSS bounds, in the same load segment as .sbss and .bss.
     * Use BSS inputs so the ELF loader zeroes this space at startup.
     * The ordinary inputs between slots can use the intervening space.
     */
    .accu64_fixtures 0x800ac160 : ALIGN(16) {
        build/boot.o(.bss.runtime .bss.empty_words)
        build/contention.o(.bss.saved_vi)
        FIXTURE(contention_pif,     0x800ac1f0, 0x40)
        build/contention.o(.bss.sp_backup)
        FIXTURE(contention_si,      0x800ad230, 0x40)
        FIXTURE(contention_pi,      0x800ad270, 0x8000)
        FIXTURE(contention_sp,      0x800b5270, 0x20000)
        *(.gnu.linkonce.b.accu64_gfx_startup)
        FIXTURE(contention_audio,   0x800d6000, 0x400)
        FIXTURE(contention_commands, 0x800d6400, 0x48)
        FIXTURE(contention_pixels,  CONTENTION_PIXELS_ADDR, CONTENTION_PIXELS_BYTES)
        FIXTURE(contention_scanout, 0x80156480, 0x25800)
        build/cop1.o(.bss.cache_readback)
        FIXTURE(cop1_cache_window,  0x8017c000, 0x2c00)
        build/cpu.o(.bss.cache_line)
        build/fault.o(.bss.checkpoint)
        FIXTURE(memory_source,      0x8017ecd8, 0x40)
        build/memory.o(.bss.saved_vi)
        FIXTURE(memory_commands,    0x8017ed50, 0x30)
        FIXTURE(memory_fill,        0x8017ed80, 0x20000)
        FIXTURE(memory_scanout,     0x8019ed80, 0x25800)
        /* This CPU-only save uses the alignment gap before memory DMA. */
        *(.gnu.linkonce.b.accu64_memory_dmem_backup)
        build/watch.o(.bss.*)
        build/badvaddr.o(.bss.*)
        build/sp_io_full.o(.bss.probe)
        build/cop1_convert.o(.bss.*)
        build/memory_map.o(.bss.*)
        build/memory_bus.o(.bss.*)
        /* libc's CPU-only state uses the remaining gap before memory DMA. */
        *libc.a:*(.bss)
        FIXTURE(memory_dma,         0x801c6000, 0x20000)
        FIXTURE(memory_pool,        0x801e6000, 0x40000)
        build/memory.o(.bss.cohorts)
        FIXTURE(pi_scratch,         0x80226940, 0x200)
        build/ram.o(.bss.block_bytes .bss.blocks)
        FIXTURE(rdp_wrap_pixel,     0x80226b80, 0x10)
        build/rdp.o(.bss.sp_data_backup .bss.sp_backup)
        FIXTURE(refill_code,        0x80226c00, 0x200)
        build/rsp.o(.bss.imem_cursor_vi)
        FIXTURE(rsp_beam_load,      0x80226e40, 0x1000)
        FIXTURE(rsp_beam_scanout,   0x80227e40, 0x25800)
        build/rsp.o(.bss.beam_saved_vi)
        FIXTURE(rsp_cpu_words,      0x8024d680, 0x20)
        FIXTURE(rsp_active_source,  0x8024d800, 0x1678)
        FIXTURE(rsp_progress_source, RSP_PROGRESS_ADDR, RSP_PROGRESS_BYTES)
        build/rsp.o(.bss.restore .bss.saved_witness)
        FIXTURE(rsp_dma_scratch,    0x802ce460, 0x80)
        build/si.o(.bss.visibility_traces)
        FIXTURE(si_visibility,      0x802ce800, 0x80)
        build/si.o(.bss.poll_windows)
        FIXTURE(si_scratch,         0x802ceba0, 0x180)
        build/vi_paced_rdp.o(.bss.paced_saved_vi)
        FIXTURE(paced_scanout,      PACED_SCANOUT_ADDR, PACED_BUFFER_BYTES)
        FIXTURE(paced_pixels,       PACED_PIXELS_ADDR, PACED_BUFFER_BYTES)
        FIXTURE(paced_commands,     0x80319d80, 0xe8)
        build/vi_paced_rdp.o(.bss.producers .bss.preempts .bss.yields .bss.frames)
        FIXTURE(retrace_commands,   0x8031c9d0, 0x848)
        build/vi_paced_rdp.o(.bss.queues)
        build/vr4300_reuse.o(.bss.traces)
        FIXTURE(reuse_ram,          0x8031e000, 0x12130)
        build/wire_device_overlap.o(
            .bss.dma_serial_geometry .bss.dma_pair_geometry .bss.imem_break_geometry
            .bss.imem_dpc .bss.saved_vi .bss.onset .bss.audio_samples
            .bss.audio_overlap .bss.overlap .bss.audio_order)
        FIXTURE(overlap_commands,   0x80331870, 0x30)
        FIXTURE(overlap_draw,       0x803318c0, 0x3000)
        build/wrapping_dma_bandwidth.o(.bss.saved_vi .bss.bw_traces)
        FIXTURE(bandwidth_reads,    0x80335840, 0x1000)
        build/rsp_imem_halt.o(.bss.initial)
        build/ai_setup.o(.bss.controls)
        build/vi_title_retrace.o(.bss.accu_retrace_title_queues)
        *libdragon.a:*(.bss.*)
        *libdragonsys.a:*(.bss.*)
        FIXTURE(contention_ring,    0x80337fe0 + 0x90 * ACCU64_AI_SETUP_DIAGNOSTIC, 0x400)
        *(.gnu.linkonce.b.accu64_contention_cohorts .gnu.linkonce.b.accu64_index_traces)
        /* Keep room for another export page before the fixed COPY buffers. */
        *(.gnu.linkonce.b.accu64_copy_runs)
        *(.gnu.linkonce.b.accu64_drained_trials)
        FIXTURE(dcache_scratch,     0x8033a000, 0x2000)
        *(.gnu.linkonce.b.accu64_export)
#if DIAGNOSTIC_ROWS != 0
        /* Keep diagnostic snapshots in the vacated result-row slot. */
        build/si.o(.bss.short_poll_windows .bss.si_fixture_crc_table)
#endif
#if ACCU64_RDP_FROZEN_QUEUE
        build/ai.o(.bss.continuity_trials)
        build/rdp_end_extensions.o(.bss.ip2_trials)
#endif
        *(.gnu.linkonce.b.accu64_late_map_traces)
        build/wrapping_dma_bandwidth.o(.bss.admit_runs)
        *(.gnu.linkonce.b.accu64_shade_blend)
#if DIAGNOSTIC_ROWS != 0
        *(.gnu.linkonce.b.accu64_imem_short_write)
        build/vi_paced_rdp.o(.bss.renderer_tail)
        build/si.o(.bss.burst_traces)
        build/rdp_end_extensions.o(.bss.dma512_env .bss.row_saved_vi)
#endif
        FIXTURE(copy_marks,         0x80343c80 + COPY_OFFSET, 0x10)
        FIXTURE(copy_texture,       0x80343cc0 + COPY_OFFSET, 0x20)
        FIXTURE(copy_depth,         0x80343d00 + COPY_OFFSET, 0x4000)
        FIXTURE(copy_color,         0x80347d00 + COPY_OFFSET, 0x8000)
        FIXTURE(copy_commands,      0x8034fd00 + COPY_OFFSET, 0x200)
        *(.gnu.linkonce.b.accu64_wrap_trace .gnu.linkonce.b.accu64_wrap_saved)
        *(.gnu.linkonce.b.accu64_refresh_traces)
        FIXTURE(refresh_commands,   0x80353ea0 + COPY_OFFSET, 0x30)
        *(.gnu.linkonce.b.accu64_refresh_backup .gnu.linkonce.b.accu64_order)
        *(.gnu.linkonce.b.accu64_live_wrap)
        FIXTURE(refresh_memory,     0x80356000, 0x10000)
    }

    /* Audio borrows the RDP target between contention tests. Keep the PCM
     * range within one MiB window, with the same low 17 address bits as
     * the former dedicated buffer.
     */
    accu_ai_pcm = AI_PCM_ADDR;
    ASSERT(accu_ai_pcm % ACCU_AI_PCM_ALIGN == 0 &&
           accu_ai_pcm >= CONTENTION_PIXELS_ADDR &&
           accu_ai_pcm + ACCU_AI_PCM_BYTES <= CONTENTION_PIXELS_ADDR + CONTENTION_PIXELS_BYTES,
           "Shared AI PCM buffer must be aligned inside the contention RDP target")

    /* Keep color and Z on fixed upper base-RDRAM pages. Even a
     * lower base-RDRAM placement changes the measured raster timings. */
    accu_opaque_workspace = ALIGN(RSP_PROGRESS_ADDR, 0x20000);
    ASSERT(accu_opaque_workspace % ACCU_OPAQUE_ALIGN == 0 &&
           accu_opaque_workspace >= RSP_PROGRESS_ADDR &&
           accu_opaque_workspace + ACCU_OPAQUE_BYTES <= RSP_PROGRESS_ADDR + RSP_PROGRESS_BYTES,
           "Opaque triangle workspace must fit in the RSP DMA source")

    /* The placement test also borrows the lower base-RDRAM RDP target. */
    accu_opaque_low_workspace = ALIGN(CONTENTION_PIXELS_ADDR, ACCU_OPAQUE_ALIGN);
    ASSERT(accu_opaque_low_workspace + ACCU_OPAQUE_BYTES <= AI_PCM_ADDR,
           "Lower opaque triangle workspace must stay below the AI buffer")

    /* The +2 MiB layout borrows only the inactive paced RDP surfaces.
       Snapshot those bytes using the unused tail of the SP progress source. */
    accu_opaque_shifted_workspace = accu_opaque_low_workspace + ACCU_OPAQUE_DEVICE_BYTES;
    accu_opaque_snapshot = accu_opaque_workspace + ACCU_OPAQUE_BYTES;
    ASSERT(accu_opaque_shifted_workspace >= PACED_SCANOUT_ADDR &&
           PACED_SCANOUT_ADDR + PACED_BUFFER_BYTES == PACED_PIXELS_ADDR &&
           accu_opaque_shifted_workspace + ACCU_OPAQUE_BYTES <= PACED_PIXELS_ADDR + PACED_BUFFER_BYTES,
           "Shifted opaque workspace must borrow only paced RDP surfaces")
    ASSERT(accu_opaque_snapshot + ACCU_OPAQUE_BYTES <= RSP_PROGRESS_ADDR + RSP_PROGRESS_BYTES,
           "Opaque workspace snapshot must fit after the upper layout")

#if FULL_DIAGNOSTICS
    ASSERT(ADDR(.accu64_fixtures) >= ADDR(.sbss) + SIZEOF(.sbss),
           "Code and small data exceed space before fixed RDRAM fixtures")
#else
    ASSERT(ADDR(.accu64_fixtures) >= ADDR(.accu64_setup_snapshots) + SIZEOF(.accu64_setup_snapshots),
           "Code, small data and setup snapshots exceed space before fixed RDRAM fixtures")
#endif
    ASSERT(__bss_start <= ADDR(.accu64_fixtures) &&
           ADDR(.accu64_fixtures) + SIZEOF(.accu64_fixtures) <= __bss_end,
           "Fixed RDRAM fixtures must be inside the boot BSS range")

    .accu64_unplaced (NOLOAD) : { KEEP(*(.bss.accu64.fixed.*)) }
    ASSERT(SIZEOF(.accu64_unplaced) == 0, "Fixed RDRAM fixture has no linker slot")
}
INSERT BEFORE .bss;
