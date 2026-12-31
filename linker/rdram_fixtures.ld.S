/* Append resident cold-run and diagnostic commands after initialized data. The measured
 * routines and their original cache indices precede it. */
SECTIONS {
    /* Pack the project small-data subsections by alignment. They stay
     * within the SDK global-pointer window and startup load segment. */
    .accu64_packed_sdata : {
        *(SORT_BY_ALIGNMENT(.sdata.*))
    } :main
    .accu64_cold_scope : {
        *(.accu64_cold_scope.text)
        *(.accu64_guarded_call.text)
        *(.accu64_failure_export.text)
        *(.accu64_replay.text)
        *(.accu64_scope_score.text)
    } :main
}
INSERT AFTER .sdata;

SECTIONS {
    /* Keep the packed small BSS after the SDK's __bss_start symbol so
     * the normal startup clear still initializes every variable. */
    .accu64_packed_sbss (NOLOAD) : {
        *(SORT_BY_ALIGNMENT(.sbss.*))
    } :main
}
INSERT AFTER .sbss;

#include "icache/icache_index_timing_layout.h"
#include "rdram_fixtures.h"
#include "test_overlay.h"
#include "../tests/dcache_zero_phase/layout.h"

SECTIONS {
    /* The fixed arena keeps its physical address. Retained traces follow
     * it in boot-zeroed RAM, before the SDK heap at __bss_end. */
    .accu64_original_opaque ACCU_ORIGINAL_OPAQUE_BASE (NOLOAD) : {
        accu_original_opaque = .;
        . += ACCU_ORIGINAL_OPAQUE_BYTES;
    } :main
    /* Use the alignment gap before resident BSS for the overlay catalog.
     * Its size grows with the catalog and otherwise competes with the
     * retained boot packet at the bottom of the guarded test stack. */
    .accu64_overlay_directory (ACCU_ORIGINAL_OPAQUE_BASE + ACCU_ORIGINAL_OPAQUE_BYTES) (NOLOAD) : {
        *(.accu64_overlay_directory)
    } :main
    ASSERT(ADDR(.accu64_overlay_directory) + SIZEOF(.accu64_overlay_directory) <= ACCU_RESIDENT_BASE,
           "Accu64 overlay directory exceeds the pre-resident alignment gap")
    .accu64_resident ACCU_RESIDENT_BASE (NOLOAD) : {
        *(.bss .bss.* .gnu.linkonce.b.* COMMON)
    } :main
    .accu64_boot_probe ALIGN(64) (NOLOAD) : {
        *(.accu64_boot_probe)
    } :main
    .accu64_test_stack 0x80198000 (NOLOAD) : {
        . += 0x8000;
        /* The o64 callee can spill argument registers into the caller's
         * four eight-byte home slots above its entry SP. */
        accu_test_stack_top = . - 32;
    } :main
    ASSERT(ADDR(.accu64_boot_probe) + SIZEOF(.accu64_boot_probe) <= ADDR(.accu64_test_stack),
           "Accu64 boot probe packet overlaps the guarded test stack")
    ASSERT((accu_test_stack_top & 15) == 0 && ADDR(.accu64_test_stack) + SIZEOF(.accu64_test_stack) <= ACCU_SCRATCH_BASE,
           "Accu64 guarded test stack must be ABI-aligned and below scratch")
    /* Probe workspaces alias the scratch arena and must not consume RAM
     * from another load segment. */
#define PROBE_WORKSPACE(name) \
    .accu64_probe_##name ACCU_SCRATCH_BASE (INFO) : { \
        accu_probe_##name##_start = .; \
        *(.accu64_probe_##name) \
        accu_probe_##name##_end = .; \
    } :NONE \
    ASSERT(SIZEOF(.accu64_probe_##name) <= ACCU_PROBE_PACKET_OFFSET, "probe buffers overlap the RAW packet")
#include "probe_workspaces.def"
#undef PROBE_WORKSPACE
    /* Keep the original D-cache indices without allocating this layout. */
    .accu64_trace_layout (ACCU_SCRATCH_BASE + ACCU_SCRATCH_BYTES) (INFO) : {
        *(.accu64_trace_layout)
    } :NONE
    .accu64_scratch ACCU_SCRATCH_BASE (NOLOAD) : {
        accu_scratch = .;
        . += ACCU_SCRATCH_BYTES;
    } :main
    .accu64_traces ALIGN(64) (NOLOAD) : {
        *(.accu64_trace_state)
        /* Keep per-test reports after shared trace state and before the
         * fixed SP save area. */
        *(.accu64_trace_state.*)
        . = 0x1d80;
        *(.accu64_trace_saved_sp)
        accu_trace_archive_start = .;
        . = 0x93168;
        accu_trace_archive_end = .;
    } :main
    PROVIDE(accu_writeback_rodata_start = ADDR(.rodata));
    PROVIDE(accu_writeback_rodata_end = ADDR(.rodata) + SIZEOF(.rodata));
    PROVIDE(accu_writeback_boot_start = ADDR(.accu64_boot_probe));
    PROVIDE(accu_writeback_boot_end = ADDR(.accu64_boot_probe) + SIZEOF(.accu64_boot_probe));
    ASSERT(accu_test_registry_count <= accu_test_capacity,
           "Accu64 result table cannot hold the compiled test registry")
    ASSERT(ADDR(.sbss) + SIZEOF(.sbss) <= ACCU_OVERLAY_BASE &&
           ADDR(.accu64_packed_sbss) + SIZEOF(.accu64_packed_sbss) <= ACCU_OVERLAY_BASE,
           "Accu64 startup image overlaps the test overlay window")
    /* The SP continuation preloads its own worker before the interrupt. */
    ASSERT(SIZEOF(.accu64_overlay_sp_resume_probes) <= 0x4000,
           "SP continuation overlay must fit in distinct I-cache indices")
    ASSERT(cst_train_body - ADDR(.accu64_overlay_cache_index_tag) <= 0x1200,
           "CST1 overlay and cached issuer must occupy distinct I-cache indices")
    /* The response preloader, anchor and release must coexist in I-cache. */
    ASSERT(accu_sp_response_legacy_end - ADDR(.accu64_overlay_sp_dma_response_probes) <= 0x4000,
           "Existing SP DMA response code must fit in distinct I-cache indices")
    ASSERT(accu_sp_response_retirement_end - accu_sp_response_retirement_start <= accu_sp_response_warm_release
           - ADDR(.accu64_overlay_sp_dma_response_probes),
           "SP retirement caller must preserve the warmed response release indices")
    ASSERT(accu_sp_response_interlock_end
           - accu_sp_response_interlock_start <= 0x4000,
           "SP interlock observer and caller must fit in separate I-cache indices")
    ASSERT(ADDR(.accu64_overlay_sp_dma_response_probes) + SIZEOF(.accu64_overlay_sp_dma_response_probes)
           - accu_sp_response_pc_start <= accu_sp_dma_break_sample - ADDR(.accu64_overlay_sp_dma_response_probes),
           "SP PC scope tail aliases the BREAK sampler")
    ASSERT(icache_index_program_end - icache_index_program <= IC_INDEX_CODE_BYTES,
           "Indexed I-cache timing image exceeds its scratch view")
    accu_refill_stream_armed = ACCU_SCRATCH_BASE + ACCU_REFILL_ARMED_OFFSET;
    accu_cache_spacing_destination = ACCU_SCRATCH_BASE + ACCU_CACHE_SPACING_CODE_OFFSET;
    ASSERT(accu_cache_sustain_spacing_work_end - accu_cache_sustain_spacing_work <= ACCU_CACHE_SPACING_CODE_BYTES,
           "Dirty-prefix timing body exceeds its fixed scratch code view")
    /* WPP2 and WPC1 keep their post-staging observer below the copied gap
     * sampler's indices, including the paths between the two gaps. */
    ASSERT((accu_wrapping_observer_start & 0x3fff) == 0 &&
           accu_wrapping_observer_end - accu_wrapping_observer_start <= (ACCU_CACHE_SPACING_CODE_OFFSET & 0x3fff) &&
           (ACCU_CACHE_SPACING_CODE_OFFSET & 0x3fff) + ACCU_CACHE_SPACING_CODE_BYTES <= 0x4000 &&
           wpp_spacing_end - wpp_spacing_image <= ACCU_CACHE_SPACING_CODE_BYTES,
           "Wrapping DMA observer and copied gap must fit on disjoint I-cache indices")
    accu_cache_beam_copy_destination = ACCU_SCRATCH_BASE + ACCU_BEAM_COPY_CODE_OFFSET;
    ASSERT(accu_cache_beam_copy_work_end - accu_cache_beam_copy_work <= ACCU_BEAM_COPY_CODE_BYTES,
           "Beam snapshot timing body exceeds its fixed scratch code view")
    ASSERT(accu_cache_beam_first_work_end - accu_cache_beam_first_work <= ACCU_BEAM_COPY_CODE_BYTES,
           "Beam first-access timing body exceeds its fixed scratch code view")
    ASSERT(ACCU_OVERLAY_BASE + ACCU_OVERLAY_BYTES <= accu_original_opaque,
           "Accu64 test overlay window overlaps the original opaque fixture")
    /* ZERO_ORIGIN keeps its fixed victim address above its own overlay. */
    ASSERT(ADDR(.accu64_overlay_cache_zero_probes) + SIZEOF(.accu64_overlay_cache_zero_probes)
           <= OHC_ORIGIN_LOW + OHC_ORIGIN_VICTIM,
           "Cache-zero overlay overlaps its fixed victim")
    ASSERT(ADDR(.accu64_resident) + SIZEOF(.accu64_resident) <= ADDR(.accu64_scratch),
           "Accu64 resident state overlaps the shared scratch arena")
    ASSERT(__bss_start <= accu_scratch && __bss_end <= 0x80000000 + ACCU_EXPANSION_CPU_PAGE,
           "Accu64 BSS must end below the fixed CPU read fixture")
}
INSERT BEFORE .bss;
