#ifndef ACCU64_RDRAM_FIXTURES_H
#define ACCU64_RDRAM_FIXTURES_H

#define ACCU_SCRATCH_BASE 0x801a0000
#define ACCU_SCRATCH_BYTES 0x100000
#define ACCU_ORIGINAL_OPAQUE_BASE 0x800d6800
#define ACCU_ORIGINAL_OPAQUE_BYTES 0x2e000
#define ACCU_RESIDENT_BASE ((ACCU_ORIGINAL_OPAQUE_BASE + ACCU_ORIGINAL_OPAQUE_BYTES + 0x1fff) & ~0x1fff)
#define ACCU_EXPANSION_CPU_PAGE 0x335000
#define ACCU_EXPANSION_FIXTURE_BASE 0x3b6000
#define ACCU_PROBE_PACKET_OFFSET 0xc0000
#define ACCU_SI_STREAM_CODE_OFFSET 0x6f000
#define ACCU_PENDING_WRAP_CODE_OFFSET (ACCU_PROBE_PACKET_OFFSET + 0x5800)
#define ACCU_PENDING_WRAP_WORD_CODE_OFFSET (ACCU_PROBE_PACKET_OFFSET + 0x5600)
#define ACCU_PENDING_WRAP_SOURCE_OFFSET (ACCU_PROBE_PACKET_OFFSET + 0x90d0)
#define ACCU_REFILL_ARMED_OFFSET 0x067f8
#define ACCU_CONTENTION_LAUNCHED_OFFSET 0x0f75c
#define ACCU_INDEX_SPACING_RUNNER_OFFSET 0x1c000
#define ACCU_CACHE_SPACING_CODE_OFFSET 0x39000
#define ACCU_CACHE_SPACING_CODE_BYTES 0x400
#define ACCU_BEAM_COPY_CODE_OFFSET 0x3a000
#define ACCU_BEAM_COPY_CODE_BYTES 0x400
#define ACCU_MATCHED_FETCH_CODE_BYTES 0x200
#define ACCU_MATCHED_FETCH_OFFER_CODE_BYTES 0x300
#define ACCU_RASTER_FOOTPRINT_CODE_OFFSET 0x8000
#define ACCU_RASTER_FOOTPRINT_CODE_BYTES 0x280
#define ACCU_INTEGER_BACKEDGE_CODE_BYTES 0x440
#define ACCU_TRIPLE_REPLACEMENT_CODE_BYTES 0x4c0

#ifndef __ASSEMBLER__
#include "dcache/dcache_tlb_alias_layout.h"
#include "icache/icache_index_timing_layout.h"
#include "cpu/ksu_load_layout.h"
#include "cpu/nested_ip2_layout.h"
#include "cpu/jr_sc_ip2_layout.h"
#include "icache/icache_fill_layout.h"
#include "rdp/rdp_current_response.h"
#include "rdp/rdp_medium_row_layout.h"
#include "rdp/rdp_matched_placement_layout.h"
#include "rdp/rdp_successor_primer_layout.h"
#include "icache/icache_redirect_collision_layout.h"
#include "icache/icache_demand_repeat_layout.h"
#include "icache/icache_demand_locality_layout.h"
#include "ai/ai_graphics_layout.h"
#include "ai/ai_idle_refill_layout.h"
#include "ai/ai_first_divider_layout.h"
#include "ai/ai_admission_layout.h"
#include "pi/pi_grant_layout.h"
#include "sp/sp_store_burst_layout.h"
#include "rdp/rdp_compare_scanout_layout.h"
#include "rdp/rdp_cache_pressure_layout.h"
#include "rdp/rdp_isolated_fill_layout.h"
#include "rdp/rdp_terminal_burst_layout.h"
#include "rdp/rdp_dense_fill_layout.h"
#include "memory/kseg1_dwell.h"

#include <stddef.h>
#include <stdint.h>

extern _Alignas(0x2000) uint8_t accu_scratch[ACCU_SCRATCH_BYTES];
extern _Alignas(0x800) uint8_t accu_original_opaque[ACCU_ORIGINAL_OPAQUE_BYTES];

/* A layout declaration supplies an index to accu_trace_work. Its address
 * is a linker token. Access the returned live workspace instead. */
#define ACCU_TRACE_LAYOUT __attribute__((section(".accu64_trace_layout"), aligned(64)))
/* Working state shared by more than one scored row in the same batch. */
#define ACCU_TRACE_STATE __attribute__((section(".accu64_trace_state"), aligned(64)))
void *accu_trace_work(const void *layout, size_t bytes);

/* These views expire after each guarded test and its hardware cleanup.
 * Retained results, saved device state and heap allocations live outside it. */
#define ACCU_SCRATCH(slot) (accu_scratch + ACCU_##slot##_OFFSET)
#define ACCU_SCRATCH_ARRAY(slot, type) \
    (*(type (*)[ACCU_##slot##_BYTES / sizeof(type)])(accu_scratch + ACCU_##slot##_OFFSET))
#define ACCU_SCRATCH_CHECK(slot, bytes, align) \
    _Static_assert((size_t)(bytes) == ACCU_##slot##_BYTES && \
                   ACCU_##slot##_OFFSET + ACCU_##slot##_BYTES <= ACCU_SCRATCH_BYTES && \
                   (ACCU_SCRATCH_BASE + ACCU_##slot##_OFFSET) % (align) == 0, \
                   #slot " scratch layout")
#define ACCU_SCRATCH_BEFORE(first, second) \
    _Static_assert(ACCU_##first##_OFFSET + ACCU_##first##_BYTES <= ACCU_##second##_OFFSET, \
                   #first " overlaps " #second)

enum {
    ACCU_count_target_runner_OFFSET = 0x06000, ACCU_count_target_runner_BYTES = 0x480,
    ACCU_count_target_body_OFFSET = 0x043c0, ACCU_count_target_body_BYTES = 0x80,
    ACCU_count_target_alias_OFFSET = 0x08400, ACCU_count_target_alias_BYTES = 32,
    ACCU_count_target_sham_OFFSET = 0x09400, ACCU_count_target_sham_BYTES = 32,
    ACCU_count_target_live_OFFSET = 0x11c00, ACCU_count_target_live_BYTES = 112,
    ACCU_count_target_guard_OFFSET = 0x11d00, ACCU_count_target_guard_BYTES = 16,
    ACCU_refresh_field_code_OFFSET = ACCU_count_target_runner_OFFSET, ACCU_refresh_field_code_BYTES = 0x600,
};

enum {
    ACCU_cop1_zero_code_OFFSET = 0x06000, ACCU_cop1_zero_code_BYTES = 0x500,
    ACCU_cop1_zero_live_OFFSET = 0x11c00, ACCU_cop1_zero_live_BYTES = 240,
    ACCU_mult_div_code_OFFSET = 0x06800, ACCU_mult_div_code_BYTES = 0x280,
    ACCU_mult_div_live_OFFSET = 0x11e00, ACCU_mult_div_live_BYTES = 192,
};

enum {
    ACCU_ifetch_edge_code_OFFSET = PRESS_CODE_OFFSET, ACCU_ifetch_edge_code_BYTES = 0x400,
    ACCU_ifetch_edge_live_OFFSET = PRESS_LIVE_OFFSET, ACCU_ifetch_edge_live_BYTES = 144,
    ACCU_cache_pressure_code_OFFSET = PRESS_CODE_OFFSET, ACCU_cache_pressure_code_BYTES = PRESS_CODE_BYTES,
    ACCU_cache_pressure_live_OFFSET = PRESS_LIVE_OFFSET, ACCU_cache_pressure_live_BYTES = PRESS_LIVE_BYTES,
    ACCU_isolated_fill_live_OFFSET = IF_LIVE_OFFSET, ACCU_isolated_fill_live_BYTES = IF_LIVE_BYTES,
    ACCU_mixed_refill_color_OFFSET = 0x07fe0, ACCU_mixed_refill_color_BYTES = 0x25840,
    ACCU_terminal_burst_live_OFFSET = TB_TRACE_OFFSET, ACCU_terminal_burst_live_BYTES = TB_TRACE_BYTES,
    ACCU_dense_fill_live_OFFSET = DF_LIVE_OFFSET, ACCU_dense_fill_live_BYTES = DF_LIVE_BYTES,
    ACCU_cache_pressure_sink_OFFSET = PRESS_SINK_OFFSET, ACCU_cache_pressure_sink_BYTES = 16,
    ACCU_semantic_code_OFFSET = 0, ACCU_semantic_code_BYTES = 0x400,
    ACCU_semantic_trap_OFFSET = 0x3000, ACCU_semantic_trap_BYTES = 0x80,
    ACCU_semantic_rsp_code_OFFSET = 0x2000, ACCU_semantic_rsp_code_BYTES = 0x400,
    ACCU_semantic_data_OFFSET = 0x6000, ACCU_semantic_data_BYTES = 0x2000,
    ACCU_semantic_count_code_OFFSET = 0x4000, ACCU_semantic_count_code_BYTES = 0x100,
    ACCU_semantic_count_sample_OFFSET = 0x4400, ACCU_semantic_count_sample_BYTES = 0x1c,
    ACCU_semantic_phase_code_OFFSET = 0x4000, ACCU_semantic_phase_code_BYTES = 0x200,
    ACCU_semantic_flow_pages_OFFSET = 0x10000, ACCU_semantic_flow_pages_BYTES = 0x3000,
    ACCU_ksu_code_OFFSET = 0x4000, ACCU_ksu_code_BYTES = KSU_IMAGE_BYTES,
    ACCU_nested_ip2_code_OFFSET = NBI_CODE_OFFSET, ACCU_nested_ip2_code_BYTES = NBI_CODE_BYTES,
    ACCU_nested_ip2_live_OFFSET = NBI_LIVE_OFFSET, ACCU_nested_ip2_live_BYTES = NBI_LIVE_BYTES,
    ACCU_jr_sc_ip2_code_OFFSET = JSI_CODE_OFFSET, ACCU_jr_sc_ip2_code_BYTES = JSI_CODE_BYTES,
    ACCU_jr_sc_ip2_live_OFFSET = JSI_LIVE_OFFSET, ACCU_jr_sc_ip2_live_BYTES = JSI_LIVE_BYTES,
    ACCU_ksu_words_OFFSET = 0x5000, ACCU_ksu_words_BYTES = 16,
    ACCU_tlb_alias_line_OFFSET = 0x8b40, ACCU_tlb_alias_line_BYTES = ALIAS_LINE_BYTES,
    ACCU_tlb_alias_guard_OFFSET = 0x9b40, ACCU_tlb_alias_guard_BYTES = ALIAS_LINE_BYTES,
    ACCU_tlb_alias_code_OFFSET = 0xc000, ACCU_tlb_alias_code_BYTES = ALIAS_CODE_BYTES,
    ACCU_tlb_alias_stage_OFFSET = 0xc800, ACCU_tlb_alias_stage_BYTES = ALIAS_STAGE_BYTES,
    ACCU_texture_rows_code_OFFSET = 0x4000, ACCU_texture_rows_code_BYTES = 0x400,
    ACCU_texture_rows_live_OFFSET = 0x5000, ACCU_texture_rows_live_BYTES = 0x80,
    ACCU_rdp_short_tmem_code_OFFSET = 0x6000, ACCU_rdp_short_tmem_code_BYTES = 0x400,
    ACCU_rdp_short_tmem_plan_OFFSET = 0x6400, ACCU_rdp_short_tmem_plan_BYTES = 0x60,
    ACCU_rdp_short_freeze_plan_OFFSET = ACCU_rdp_short_tmem_plan_OFFSET, ACCU_rdp_short_freeze_plan_BYTES = 0x70,
    ACCU_rdp_fullsync_live_OFFSET = 0x6480, ACCU_rdp_fullsync_live_BYTES = 0x108,
    ACCU_rdp_restart_offer_live_OFFSET = ACCU_rdp_fullsync_live_OFFSET, ACCU_rdp_restart_offer_live_BYTES = 0x120,
    ACCU_rsp_halt_live_OFFSET = 0x9400, ACCU_rsp_halt_live_BYTES = 192,
    ACCU_dcr_commands_OFFSET = 0x1a000, ACCU_dcr_commands_BYTES = 0x400,
    ACCU_rdp_entry_list_OFFSET = 0x1a400, ACCU_rdp_entry_list_BYTES = 16,
    ACCU_dcr_source_OFFSET = 0x1b330, ACCU_dcr_source_BYTES = DCR_SP_BYTES + 4,
    ACCU_dcr_code_OFFSET = 0x3b000, ACCU_dcr_code_BYTES = DCR_CODE_BYTES,
    ACCU_dcr_work_OFFSET = 0x3c000, ACCU_dcr_work_BYTES = 0xa0,
    ACCU_sp_absent_mix_code_OFFSET = 0xa000, ACCU_sp_absent_mix_code_BYTES = 0x100,
    ACCU_sp_absent_mix_saved_OFFSET = 0xa100, ACCU_sp_absent_mix_saved_BYTES = 0x180,
    ACCU_dmem_grant_code_OFFSET = 0x6000, ACCU_dmem_grant_code_BYTES = 0x200,
    ACCU_imem_turn_code_OFFSET = 0x6000, ACCU_imem_turn_code_BYTES = 0x200,
    ACCU_imem_turn_clock_OFFSET = 0x6400, ACCU_imem_turn_clock_BYTES = 48,
    ACCU_imem_write_aperture_code_OFFSET = 0x6000, ACCU_imem_write_aperture_code_BYTES = 0x140,
    ACCU_imem_write_aperture_live_OFFSET = 0x6400, ACCU_imem_write_aperture_live_BYTES = 56,
    ACCU_imem_write_aperture_prime_OFFSET = 0x6440, ACCU_imem_write_aperture_prime_BYTES = 16,
    ACCU_dmem_grant_live_OFFSET = 0x6400, ACCU_dmem_grant_live_BYTES = 48,
    ACCU_dmem_grant_primary_OFFSET = 0xd8ffc, ACCU_dmem_grant_primary_BYTES = 0x808,
    ACCU_dmem_grant_next_OFFSET = 0xd9ffc, ACCU_dmem_grant_next_BYTES = 0x208,
    ACCU_dmem_grant_alternate_OFFSET = 0xda3fc, ACCU_dmem_grant_alternate_BYTES = 0x208,
    ACCU_probe_packet_OFFSET = ACCU_PROBE_PACKET_OFFSET, ACCU_probe_packet_BYTES = 0x40000,
    /* Live records for test paths that do not use this scratch interval. */
    ACCU_trace_work_BYTES = 0x18000,
    ACCU_trace_work_OFFSET = 0x80000,
    ACCU_cache_triples_live_OFFSET = ACCU_PROBE_PACKET_OFFSET + 0x9000, ACCU_cache_triples_live_BYTES = 0x390,
    ACCU_wide_arbiter_code_OFFSET = ACCU_PROBE_PACKET_OFFSET + 0x12000,
    ACCU_wide_arbiter_code_BYTES = 0x1000,
    ACCU_wide_arbiter_sample_OFFSET = ACCU_PROBE_PACKET_OFFSET + 0x13800,
    ACCU_wide_arbiter_sample_BYTES = 80,
    ACCU_sp_row_sample_OFFSET = ACCU_wide_arbiter_sample_OFFSET,
    ACCU_sp_row_sample_BYTES = 80,
    ACCU_raster_footprint_code_OFFSET = ACCU_RASTER_FOOTPRINT_CODE_OFFSET,
    ACCU_raster_footprint_code_BYTES = ACCU_RASTER_FOOTPRINT_CODE_BYTES,
    ACCU_narrow_offer_code_OFFSET = ACCU_raster_footprint_code_OFFSET,
    ACCU_narrow_offer_code_BYTES = 0x400,
    ACCU_depth_texture_live_OFFSET = ACCU_PROBE_PACKET_OFFSET + 0x5400, ACCU_depth_texture_live_BYTES = 0x190,
    ACCU_depth_placement_raw_OFFSET = ACCU_PROBE_PACKET_OFFSET + 0x6000, ACCU_depth_placement_raw_BYTES = 0x8000,
    ACCU_rdp_suffix_code_OFFSET = ACCU_PROBE_PACKET_OFFSET + 0x8000, ACCU_rdp_suffix_code_BYTES = 0x400,
    ACCU_rdp_suffix_plan_OFFSET = ACCU_PROBE_PACKET_OFFSET + 0x8400, ACCU_rdp_suffix_plan_BYTES = 0x400,
    ACCU_rdp_suffix_donor_OFFSET = ACCU_PROBE_PACKET_OFFSET + 0x8800, ACCU_rdp_suffix_donor_BYTES = 320,
    ACCU_rdp_suffix_sham_OFFSET = ACCU_rdp_suffix_donor_OFFSET + 0x180, ACCU_rdp_suffix_sham_BYTES = 16,
    ACCU_rdp_suffix_vi_report_OFFSET = ACCU_PROBE_PACKET_OFFSET + 0x9000, ACCU_rdp_suffix_vi_report_BYTES = 0xa000,
    ACCU_rdp_suffix_retained_report_OFFSET = ACCU_PROBE_PACKET_OFFSET + 0x9000,
    ACCU_rdp_suffix_retained_report_BYTES = 0x10000,
    ACCU_rdp_suffix_scan_OFFSET = 0x40000, ACCU_rdp_suffix_scan_BYTES = 0x25800,
    ACCU_medium_rows_OFFSET = 0x19000, ACCU_medium_rows_BYTES = 0x1000,
    ACCU_medium_commands_OFFSET = 0x1a000, ACCU_medium_commands_BYTES = 0x800,
    ACCU_medium_code_OFFSET = 0x3b000, ACCU_medium_code_BYTES = MEDIUM_PHASE_CODE_BYTES,
    ACCU_medium_clock_OFFSET = 0x3c000, ACCU_medium_clock_BYTES = MEDIUM_PHASE_WORK_BYTES,
    ACCU_refresh_progress_work_OFFSET = ACCU_PROBE_PACKET_OFFSET + 0x10000,
    ACCU_refresh_progress_work_BYTES = 0x1820,
    ACCU_refresh_progress_code_OFFSET = ACCU_PROBE_PACKET_OFFSET + 0x14000,
    ACCU_refresh_progress_code_BYTES = 0x200,
    ACCU_pending_wrap_trial_OFFSET = ACCU_PROBE_PACKET_OFFSET + 0x4800, ACCU_pending_wrap_trial_BYTES = 0x350,
    ACCU_pending_wrap_poll_OFFSET = ACCU_PROBE_PACKET_OFFSET + 0x52a0, ACCU_pending_wrap_poll_BYTES = 0xc0,
    ACCU_pending_wrap_word_code_OFFSET = ACCU_PENDING_WRAP_WORD_CODE_OFFSET,
    ACCU_pending_wrap_word_code_BYTES = 0x80,
    ACCU_pending_wrap_words_OFFSET = ACCU_PROBE_PACKET_OFFSET + 0x6000, ACCU_pending_wrap_words_BYTES = 0x5a0,
    ACCU_pending_wrap_code_OFFSET = ACCU_PENDING_WRAP_CODE_OFFSET, ACCU_pending_wrap_code_BYTES = 0x800,
    ACCU_pending_wrap_cadence_OFFSET = ACCU_PROBE_PACKET_OFFSET + 0x6000, ACCU_pending_wrap_cadence_BYTES = 0x1f8,
    ACCU_pending_wrap_source_OFFSET = ACCU_PENDING_WRAP_SOURCE_OFFSET, ACCU_pending_wrap_source_BYTES = 16,
    ACCU_pending_wrap_snapshot_OFFSET = ACCU_PROBE_PACKET_OFFSET + 0x70d0, ACCU_pending_wrap_snapshot_BYTES = 32,
    ACCU_sp_store_burst_code_OFFSET = 0x200, ACCU_sp_store_burst_code_BYTES = ACCU_SP_STORE_BURST_CODE_BYTES,
    ACCU_redirect_body_OFFSET = 0x200, ACCU_redirect_body_BYTES = 0x4a0,
    ACCU_redirect_helper_OFFSET = 0x4240, ACCU_redirect_helper_BYTES = 0x1a0,
    ACCU_redirect_relocated_OFFSET = 0x5240, ACCU_redirect_relocated_BYTES = 0x1a0,
    ACCU_redirect_runner_OFFSET = 0x8800, ACCU_redirect_runner_BYTES = COLLISION_RUNNER_BYTES,
    ACCU_idr_a_OFFSET = 0x400, ACCU_idr_a_BYTES = IDR_HELPER_BYTES,
    ACCU_idr_near_OFFSET = ACCU_idr_a_OFFSET + 0x24000, ACCU_idr_near_BYTES = IDR_HELPER_BYTES,
    ACCU_idr_near_warm_OFFSET = ACCU_idr_near_OFFSET + 0x200, ACCU_idr_near_warm_BYTES = IDR_HELPER_BYTES,
    ACCU_idr_far_OFFSET = ACCU_idr_a_OFFSET + 0x80000, ACCU_idr_far_BYTES = IDR_HELPER_BYTES,
    ACCU_idr_far_warm_OFFSET = ACCU_idr_far_OFFSET + 0x200, ACCU_idr_far_warm_BYTES = IDR_HELPER_BYTES,
    ACCU_idr_runner_OFFSET = 0x8000, ACCU_idr_runner_BYTES = IDR_RUNNER_BYTES,
    ACCU_idl_short_OFFSET = ACCU_idr_a_OFFSET + IDL_SHORT_DISTANCE, ACCU_idl_short_BYTES = IDR_HELPER_BYTES,
    ACCU_idl_short_warm_OFFSET = ACCU_idl_short_OFFSET + 0x200, ACCU_idl_short_warm_BYTES = IDR_HELPER_BYTES,
    ACCU_idl_cross_a_OFFSET = 0x58400, ACCU_idl_cross_a_BYTES = IDR_HELPER_BYTES,
    ACCU_idl_cross_b_OFFSET = ACCU_idl_cross_a_OFFSET + IDL_SHORT_DISTANCE, ACCU_idl_cross_b_BYTES = IDR_HELPER_BYTES,
    ACCU_idl_cross_warm_OFFSET = ACCU_idl_cross_b_OFFSET + 0x200, ACCU_idl_cross_warm_BYTES = IDR_HELPER_BYTES,
    ACCU_idl_prime_a_OFFSET = ACCU_idr_a_OFFSET + IDL_PRIME_OFFSET, ACCU_idl_prime_a_BYTES = 16,
    ACCU_idl_prime_near_OFFSET = ACCU_idr_near_OFFSET + IDL_PRIME_OFFSET, ACCU_idl_prime_near_BYTES = 16,
    ACCU_idl_prime_far_OFFSET = ACCU_idr_far_OFFSET + IDL_PRIME_OFFSET, ACCU_idl_prime_far_BYTES = 16,
    ACCU_idl_prime_remote_OFFSET = 0x6500, ACCU_idl_prime_remote_BYTES = 16,
    ACCU_pi_grant_code_OFFSET = 0x28800, ACCU_pi_grant_code_BYTES = PIG_CODE_BYTES,
    ACCU_pi_grant_live_OFFSET = 0x29400, ACCU_pi_grant_live_BYTES = PIG_LIVE_BYTES,
    ACCU_pi_grant_stack_OFFSET = 0x2af00, ACCU_pi_grant_stack_BYTES = PIG_STACK_BYTES,
    ACCU_pi_phase_code_OFFSET = 0x2bf00, ACCU_pi_phase_code_BYTES = PIG_PHASE_BYTES,
    ACCU_pi_audio_phase_code_OFFSET = ACCU_pi_phase_code_OFFSET,
    ACCU_pi_audio_phase_code_BYTES = PIG_AUDIO_PHASE_BYTES,
    ACCU_ai_divider_code_OFFSET = 0x8000, ACCU_ai_divider_code_BYTES = 0x200,
    ACCU_ai_first_code_OFFSET = ACCU_ai_divider_code_OFFSET, ACCU_ai_first_code_BYTES = AFD_CODE_BYTES,
    ACCU_ai_write_order_code_OFFSET = ACCU_ai_first_code_OFFSET, ACCU_ai_write_order_code_BYTES = AWO_CODE_BYTES,
    ACCU_ai_admission_code_OFFSET = 0x8800, ACCU_ai_admission_code_BYTES = AIE_CODE_BYTES,
    ACCU_ai_admission_live_OFFSET = 0xa400, ACCU_ai_admission_live_BYTES = AIP_WORK_BYTES,
    ACCU_ai_admission_context_OFFSET = 0xa480, ACCU_ai_admission_context_BYTES = 32,
    ACCU_ai_admission_ack_OFFSET = 0xa500, ACCU_ai_admission_ack_BYTES = AIP_ACK_BYTES,
    ACCU_rdp_0e_code_OFFSET = 0x8000, ACCU_rdp_0e_code_BYTES = 0x400,
    ACCU_rdp_0e_plan_OFFSET = 0x8400, ACCU_rdp_0e_plan_BYTES = 0x80,
    ACCU_kseg1_dwell_code_OFFSET = 0x8000, ACCU_kseg1_dwell_code_BYTES = DWELL_CODE_BYTES,
    ACCU_kseg1_dwell_sample_OFFSET = 0x8400, ACCU_kseg1_dwell_sample_BYTES = DWELL_SAMPLE_BYTES,
    ACCU_rdp_stagger_plan_OFFSET = 0x8500, ACCU_rdp_stagger_plan_BYTES = 0x450,
    ACCU_rdp_vi_transition_code_OFFSET = 0x8000, ACCU_rdp_vi_transition_code_BYTES = 0x800,
    ACCU_rdp_vi_transition_plan_OFFSET = 0x8800, ACCU_rdp_vi_transition_plan_BYTES = 0x100,
    ACCU_zero_bank_alias_OFFSET = 0, ACCU_zero_bank_alias_BYTES = 0x400,
    ACCU_zero_bank_target_OFFSET = 0x1ff0, ACCU_zero_bank_target_BYTES = 0x420,
    ACCU_h_start_edge_code_OFFSET = 0x2c00, ACCU_h_start_edge_code_BYTES = 0x400,
    ACCU_h_start_edge_plan_OFFSET = 0x3000, ACCU_h_start_edge_plan_BYTES = 0x100,
    ACCU_h_start_clear_plan_OFFSET = 0x3100, ACCU_h_start_clear_plan_BYTES = 0x100,
    ACCU_h_start_fields_code_OFFSET = 0x3200, ACCU_h_start_fields_code_BYTES = 0x200,
    ACCU_h_start_cadence_code_OFFSET = 0x3600, ACCU_h_start_cadence_code_BYTES = 0x400,
    ACCU_h_start_clear_code_OFFSET = 0x3400, ACCU_h_start_clear_code_BYTES = 0x200,
    ACCU_h_start_dpc_code_OFFSET = 0x3a00, ACCU_h_start_dpc_code_BYTES = 0x200,
    ACCU_h_start_dpc_commands_OFFSET = 0x3c00, ACCU_h_start_dpc_commands_BYTES = 0x220,
    ACCU_vi_service_code_OFFSET = 0x2800, ACCU_vi_service_code_BYTES = 0x800,
    ACCU_vi_service_sample_OFFSET = 0x3000, ACCU_vi_service_sample_BYTES = 0x80,
    ACCU_zero_bank_scan_OFFSET = 0x4400, ACCU_zero_bank_scan_BYTES = 0x25800,
    ACCU_cache_probe_scan_OFFSET = 0x06800, ACCU_cache_probe_scan_BYTES = 0x25800,
    ACCU_cache_probe_pcm_OFFSET = 0x2c000, ACCU_cache_probe_pcm_BYTES = 640,
    ACCU_cache_probe_arena_OFFSET = 0x30000, ACCU_cache_probe_arena_BYTES = 0x8000,
    ACCU_cache_probe_code_OFFSET = 0x38000, ACCU_cache_probe_code_BYTES = 0x400,
    ACCU_cache_spacing_code_OFFSET = ACCU_CACHE_SPACING_CODE_OFFSET,
    ACCU_cache_spacing_code_BYTES = ACCU_CACHE_SPACING_CODE_BYTES,
    ACCU_beam_copy_code_OFFSET = ACCU_BEAM_COPY_CODE_OFFSET,
    ACCU_beam_copy_code_BYTES = ACCU_BEAM_COPY_CODE_BYTES,
    ACCU_beam_copy_source_OFFSET = 0x3a500, ACCU_beam_copy_source_BYTES = 32,
    ACCU_beam_first_same_OFFSET = 0x3a600, ACCU_beam_first_same_BYTES = 16,
    ACCU_beam_first_other_OFFSET = 0x3b600, ACCU_beam_first_other_BYTES = 16,
    ACCU_beam_copy_dest_OFFSET = 0x3a700, ACCU_beam_copy_dest_BYTES = 32,
    ACCU_beam_store_trial_OFFSET = 0x3a800, ACCU_beam_store_trial_BYTES = 0x100,
    ACCU_beam_gates_guard_OFFSET = 0x3a900, ACCU_beam_gates_guard_BYTES = 16,
    ACCU_row_age_trial_OFFSET = 0x3aa00, ACCU_row_age_trial_BYTES = 0x100,
    ACCU_row_age_stack_OFFSET = 0x3ac00, ACCU_row_age_stack_BYTES = 0x80,
    ACCU_ic_index_code_OFFSET = IC_INDEX_CODE_OFFSET, ACCU_ic_index_code_BYTES = IC_INDEX_CODE_BYTES,
    ACCU_ic_index_target_OFFSET = IC_INDEX_TARGET_OFFSET, ACCU_ic_index_target_BYTES = IC_INDEX_LINE * IC_INDEX_LINES,
    ACCU_ic_fill_code_OFFSET = ICF_CODE_OFFSET, ACCU_ic_fill_code_BYTES = ICF_CODE_BYTES,
    ACCU_ic_fill_target_OFFSET = ICF_TARGET_OFFSET, ACCU_ic_fill_target_BYTES = ICF_LINES * ICF_LINE_BYTES,
    ACCU_ic_fill_alias_OFFSET = ICF_ALIAS_OFFSET, ACCU_ic_fill_alias_BYTES = ICF_LINES * ICF_LINE_BYTES,
    ACCU_fill4_OFFSET = 0, ACCU_fill4_BYTES = 0x9b000,
    ACCU_depth_history_fill_OFFSET = 0x5000, ACCU_depth_history_fill_BYTES = 0x6040,
    ACCU_yield_dpc_list_OFFSET = 0x72000, ACCU_yield_dpc_list_BYTES = 0x4000,
    ACCU_grant_order_code_OFFSET = 0x76000, ACCU_grant_order_code_BYTES = 0x400,
    ACCU_grant_inc_code_OFFSET = ACCU_grant_order_code_OFFSET, ACCU_grant_inc_code_BYTES = 0x800,
    ACCU_grant_release_code_OFFSET = ACCU_grant_inc_code_OFFSET, ACCU_grant_release_code_BYTES = 0xc00,
};
ACCU_SCRATCH_CHECK(redirect_body, (COLLISION_BODY_BYTES + 31) & ~31, 32);
ACCU_SCRATCH_CHECK(redirect_helper, COLLISION_HELPER_BYTES + 32, 32);
ACCU_SCRATCH_CHECK(redirect_relocated, COLLISION_HELPER_BYTES + 32, 32);
ACCU_SCRATCH_CHECK(redirect_runner, COLLISION_RUNNER_BYTES, 32);
ACCU_SCRATCH_BEFORE(redirect_body, redirect_helper);
ACCU_SCRATCH_BEFORE(redirect_helper, redirect_relocated);
ACCU_SCRATCH_BEFORE(redirect_relocated, redirect_runner);
ACCU_SCRATCH_BEFORE(redirect_runner, probe_packet);
ACCU_SCRATCH_CHECK(zero_bank_alias, 0x400, 8192);
ACCU_SCRATCH_CHECK(zero_bank_target, 0x420, 16);
ACCU_SCRATCH_CHECK(zero_bank_scan, 0x25800, 64);
ACCU_SCRATCH_BEFORE(zero_bank_alias, zero_bank_target);
ACCU_SCRATCH_CHECK(vi_service_code, 0x800, 32);
ACCU_SCRATCH_CHECK(vi_service_sample, 0x80, 16);
ACCU_SCRATCH_BEFORE(zero_bank_target, vi_service_code);
ACCU_SCRATCH_BEFORE(vi_service_code, vi_service_sample);
ACCU_SCRATCH_BEFORE(vi_service_sample, zero_bank_scan);
ACCU_SCRATCH_CHECK(h_start_edge_code, 0x400, 32);
ACCU_SCRATCH_CHECK(h_start_edge_plan, 0x100, 16);
ACCU_SCRATCH_BEFORE(zero_bank_target, h_start_edge_code);
ACCU_SCRATCH_BEFORE(h_start_edge_code, h_start_edge_plan);
ACCU_SCRATCH_CHECK(h_start_fields_code, 0x200, 32);
ACCU_SCRATCH_CHECK(h_start_clear_plan, 0x100, 16);
ACCU_SCRATCH_CHECK(h_start_clear_code, 0x200, 32);
ACCU_SCRATCH_BEFORE(h_start_edge_plan, h_start_clear_plan);
ACCU_SCRATCH_BEFORE(h_start_clear_plan, h_start_fields_code);
ACCU_SCRATCH_BEFORE(h_start_fields_code, h_start_clear_code);
ACCU_SCRATCH_BEFORE(h_start_clear_code, h_start_cadence_code);
ACCU_SCRATCH_CHECK(h_start_cadence_code, 0x400, 32);
ACCU_SCRATCH_CHECK(h_start_dpc_code, 0x200, 32);
ACCU_SCRATCH_CHECK(h_start_dpc_commands, 0x220, 32);
ACCU_SCRATCH_BEFORE(h_start_cadence_code, h_start_dpc_code);
ACCU_SCRATCH_BEFORE(h_start_dpc_code, h_start_dpc_commands);
ACCU_SCRATCH_BEFORE(h_start_dpc_commands, zero_bank_scan);
ACCU_SCRATCH_BEFORE(zero_bank_scan, probe_packet);
ACCU_SCRATCH_CHECK(cache_probe_scan, 320 * 240 * sizeof(uint16_t), 64);
ACCU_SCRATCH_CHECK(cache_probe_pcm, 640, 0x2000);
ACCU_SCRATCH_CHECK(cache_probe_arena, 0x8000, 0x4000);
ACCU_SCRATCH_CHECK(cache_probe_code, 0x400, 32);
ACCU_SCRATCH_CHECK(cache_spacing_code, 0x400, 32);
ACCU_SCRATCH_CHECK(beam_copy_code, 0x400, 32);
ACCU_SCRATCH_CHECK(beam_copy_source, 32, 32);
ACCU_SCRATCH_CHECK(beam_copy_dest, 32, 32);
ACCU_SCRATCH_CHECK(beam_first_same, 16, 16);
ACCU_SCRATCH_CHECK(beam_first_other, 16, 16);
ACCU_SCRATCH_CHECK(beam_store_trial, 0x100, 32);
ACCU_SCRATCH_CHECK(beam_gates_guard, 16, 16);
ACCU_SCRATCH_CHECK(ksu_code, KSU_IMAGE_BYTES, 0x4000);
ACCU_SCRATCH_CHECK(ksu_words, 16, 16);
ACCU_SCRATCH_BEFORE(ksu_code, ksu_words);
ACCU_SCRATCH_BEFORE(ksu_words, probe_packet);
ACCU_SCRATCH_CHECK(tlb_alias_line, ALIAS_LINE_BYTES, 16);
ACCU_SCRATCH_CHECK(tlb_alias_guard, ALIAS_LINE_BYTES, 16);
ACCU_SCRATCH_CHECK(tlb_alias_code, ALIAS_CODE_BYTES, 0x4000);
ACCU_SCRATCH_CHECK(tlb_alias_stage, ALIAS_STAGE_BYTES, 16);
ACCU_SCRATCH_BEFORE(tlb_alias_line, tlb_alias_guard);
ACCU_SCRATCH_BEFORE(tlb_alias_guard, tlb_alias_code);
ACCU_SCRATCH_BEFORE(tlb_alias_code, tlb_alias_stage);
ACCU_SCRATCH_BEFORE(tlb_alias_stage, probe_packet);
ACCU_SCRATCH_CHECK(dcr_commands, 0x400, 0x800);
ACCU_SCRATCH_CHECK(rdp_entry_list, 16, 16);
ACCU_SCRATCH_CHECK(dcr_source, DCR_SP_BYTES + 4, 8);
ACCU_SCRATCH_CHECK(dcr_code, DCR_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(dcr_work, 0xa0, 16);
ACCU_SCRATCH_BEFORE(dcr_commands, rdp_entry_list);
ACCU_SCRATCH_BEFORE(rdp_entry_list, dcr_source);
ACCU_SCRATCH_BEFORE(dcr_source, dcr_code);
ACCU_SCRATCH_BEFORE(dcr_code, dcr_work);
ACCU_SCRATCH_BEFORE(dcr_work, probe_packet);
ACCU_SCRATCH_CHECK(sp_absent_mix_code, 0x100, 32);
ACCU_SCRATCH_BEFORE(sp_absent_mix_code, sp_absent_mix_saved);
ACCU_SCRATCH_BEFORE(sp_absent_mix_saved, probe_packet);
ACCU_SCRATCH_CHECK(row_age_trial, 0x100, 32);
ACCU_SCRATCH_CHECK(row_age_stack, 0x80, 32);
ACCU_SCRATCH_CHECK(probe_packet, 0x40000, 16);
ACCU_SCRATCH_CHECK(raster_footprint_code, ACCU_RASTER_FOOTPRINT_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(texture_rows_code, 0x400, 32);
ACCU_SCRATCH_CHECK(texture_rows_live, 0x80, 16);
ACCU_SCRATCH_BEFORE(texture_rows_code, texture_rows_live);
ACCU_SCRATCH_CHECK(depth_texture_live, 0x190, 16);
ACCU_SCRATCH_CHECK(medium_rows, 0x1000, 0x800);
ACCU_SCRATCH_CHECK(medium_commands, 0x800, 0x800);
ACCU_SCRATCH_CHECK(medium_code, MEDIUM_PHASE_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(medium_clock, MEDIUM_PHASE_WORK_BYTES, 16);
ACCU_SCRATCH_BEFORE(medium_rows, medium_commands);
ACCU_SCRATCH_BEFORE(medium_commands, medium_code);
ACCU_SCRATCH_BEFORE(medium_code, medium_clock);
ACCU_SCRATCH_BEFORE(medium_clock, probe_packet);
ACCU_SCRATCH_BEFORE(cache_probe_scan, cache_probe_pcm);
ACCU_SCRATCH_BEFORE(cache_probe_pcm, cache_probe_arena);
ACCU_SCRATCH_BEFORE(cache_probe_arena, cache_probe_code);
ACCU_SCRATCH_BEFORE(cache_probe_code, probe_packet);
ACCU_SCRATCH_BEFORE(cache_probe_code, cache_spacing_code);
ACCU_SCRATCH_BEFORE(cache_spacing_code, probe_packet);
ACCU_SCRATCH_BEFORE(cache_spacing_code, beam_copy_code);
ACCU_SCRATCH_BEFORE(beam_copy_code, beam_copy_source);
ACCU_SCRATCH_BEFORE(beam_copy_source, beam_first_same);
ACCU_SCRATCH_BEFORE(beam_first_same, beam_copy_dest);
ACCU_SCRATCH_BEFORE(beam_copy_dest, beam_store_trial);
ACCU_SCRATCH_BEFORE(beam_store_trial, beam_gates_guard);
ACCU_SCRATCH_BEFORE(beam_gates_guard, row_age_trial);
ACCU_SCRATCH_BEFORE(row_age_trial, row_age_stack);
ACCU_SCRATCH_BEFORE(row_age_stack, beam_first_other);
ACCU_SCRATCH_BEFORE(beam_first_other, probe_packet);
ACCU_SCRATCH_BEFORE(fill4, probe_packet);
ACCU_SCRATCH_CHECK(grant_order_code, 0x400, 32);
ACCU_SCRATCH_BEFORE(grant_order_code, probe_packet);
ACCU_SCRATCH_CHECK(grant_inc_code, 0x800, 32);
ACCU_SCRATCH_BEFORE(grant_inc_code, probe_packet);
ACCU_SCRATCH_CHECK(yield_dpc_list, 0x4000, 64);
ACCU_SCRATCH_BEFORE(yield_dpc_list, grant_release_code);
ACCU_SCRATCH_CHECK(grant_release_code, 0xc00, 32);
ACCU_SCRATCH_BEFORE(grant_release_code, probe_packet);

/* Contention profiles. */
enum {
    ACCU_contention_launched_OFFSET = ACCU_CONTENTION_LAUNCHED_OFFSET,
    ACCU_contention_launched_BYTES = 4,
    ACCU_contention_pixels_OFFSET = 0x76480, ACCU_contention_pixels_BYTES = 0x80000,
    ACCU_contention_scanout_OFFSET = 0x16480, ACCU_contention_scanout_BYTES = 0x25800,
    ACCU_contention_sp_OFFSET = 0x3bd00, ACCU_contention_sp_BYTES = 0x20000,
    ACCU_contention_pi_OFFSET = 0x5bd00, ACCU_contention_pi_BYTES = 0x8000,
    ACCU_contention_matched_code_OFFSET = 0x63f00, ACCU_contention_matched_code_BYTES = 0x400,
    ACCU_contention_matched_live_OFFSET = 0x64300, ACCU_contention_matched_live_BYTES = 0x74,
    ACCU_contention_audio_OFFSET = 0x66000, ACCU_contention_audio_BYTES = 0x400,
    ACCU_contention_commands_OFFSET = 0x66400, ACCU_contention_commands_BYTES = 0x48,
    ACCU_contention_ring_OFFSET = 0x67fe0, ACCU_contention_ring_BYTES = 0x400,
    ACCU_contention_pif_OFFSET = 0x6c1f0, ACCU_contention_pif_BYTES = 0x40,
    ACCU_contention_si_OFFSET = 0x6d230, ACCU_contention_si_BYTES = 0x40,
};

/* Memory tests. */
enum {
    ACCU_memory_source_OFFSET = 0x1ecd8, ACCU_memory_source_BYTES = 0x40,
    ACCU_memory_commands_OFFSET = 0x1ed50, ACCU_memory_commands_BYTES = 0x30,
    ACCU_memory_scanout_OFFSET = 0x1ed80, ACCU_memory_scanout_BYTES = 0x25800,
    ACCU_memory_pool_OFFSET = 0x66000, ACCU_memory_pool_BYTES = 0x40000,
    ACCU_memory_dma_OFFSET = 0xa6000, ACCU_memory_dma_BYTES = 0x20000,
    ACCU_memory_fill_OFFSET = 0xc6d80, ACCU_memory_fill_BYTES = 0x20000,
};

/* Paced VI and RDP, with optional SP, AI and SI traffic. The combined
 * tests use only the leading descriptors of the full PCM view. */
enum {
    ACCU_paced_scanout_OFFSET = 0x0ed80, ACCU_paced_scanout_BYTES = 0x25800,
    ACCU_mapped_sp_packet_OFFSET = 0x40000, ACCU_mapped_sp_packet_BYTES = 0x34400,
    ACCU_matched_placement_code_OFFSET = 0x40000, ACCU_matched_placement_code_BYTES = MCP_CODE_BYTES,
    ACCU_matched_placement_live_OFFSET = 0x41800, ACCU_matched_placement_live_BYTES = MCP_LIVE_BYTES,
    ACCU_matched_fetch_work_OFFSET = 0x35ac0, ACCU_matched_fetch_work_BYTES = 0xb000,
    ACCU_matched_fetch_release_OFFSET = 0x40ac0, ACCU_matched_fetch_release_BYTES = 0x400,
    ACCU_matched_fetch_code_OFFSET = 0x41000, ACCU_matched_fetch_code_BYTES = ACCU_MATCHED_FETCH_CODE_BYTES,
    ACCU_matched_fetch_sample_OFFSET = ACCU_matched_fetch_code_OFFSET + ACCU_matched_fetch_code_BYTES,
    ACCU_matched_fetch_sample_BYTES = 0xa0,
    ACCU_matched_fetch_offer_code_OFFSET = ACCU_matched_fetch_sample_OFFSET + ACCU_matched_fetch_sample_BYTES,
    ACCU_matched_fetch_offer_code_BYTES = ACCU_MATCHED_FETCH_OFFER_CODE_BYTES,
    ACCU_paced_pixels_OFFSET = 0x34580, ACCU_paced_pixels_BYTES = 0x25800,
    ACCU_paced_commands_OFFSET = 0x59d80, ACCU_paced_commands_BYTES = 0xe8,
    ACCU_wrapping_prefix_packet_OFFSET = 0x5c000, ACCU_wrapping_prefix_packet_BYTES = 0x1e000,
    ACCU_paced_yield_work_OFFSET = 0x5b290, ACCU_paced_yield_work_BYTES = 0xcf0,
    ACCU_paced_wrap_code_OFFSET = 0x8000, ACCU_paced_wrap_code_BYTES = 0x1000,
    ACCU_paced_wrap_plan_OFFSET = 0x5c680, ACCU_paced_wrap_plan_BYTES = 0x90,
    ACCU_paced_wrap_work_OFFSET = 0x5c000, ACCU_paced_wrap_work_BYTES = 0x1c0,
    ACCU_resume_edges_code_OFFSET = 0x5c200, ACCU_resume_edges_code_BYTES = 0x400,
    ACCU_resume_edges_work_OFFSET = 0x5c600, ACCU_resume_edges_work_BYTES = 0x44,
    ACCU_frame_commands_OFFSET = 0x5c9d0, ACCU_frame_commands_BYTES = 0x848,
    ACCU_bandwidth_reads_OFFSET = 0x05840, ACCU_bandwidth_reads_BYTES = 0x1000,
    ACCU_max_cpu_words_OFFSET = 0xf5840, ACCU_max_cpu_words_BYTES = 0x100,
    ACCU_ai_pcm_OFFSET = 0x6a000, ACCU_ai_pcm_BYTES = 0x42000,
    ACCU_si_visibility_OFFSET = 0x6e800, ACCU_si_visibility_BYTES = 0x80,
    ACCU_si_scratch_OFFSET = 0x6eba0, ACCU_si_scratch_BYTES = 0x180,
    ACCU_si_repeat_other_OFFSET = 0x6e420, ACCU_si_repeat_other_BYTES = 0x10,
    ACCU_si_stream_code_OFFSET = ACCU_SI_STREAM_CODE_OFFSET, ACCU_si_stream_code_BYTES = 0x400,
    ACCU_rsp_active_source_OFFSET = 0x03800, ACCU_rsp_active_source_BYTES = 0x1678,
    ACCU_rsp_imem_queue_work_OFFSET = 0x06720, ACCU_rsp_imem_queue_work_BYTES = 0x828,
    ACCU_sp_dma_response_source_OFFSET = 0x40000, ACCU_sp_dma_response_source_BYTES = 0x88,
    ACCU_sp_dma_response_code_OFFSET = 0x40400, ACCU_sp_dma_response_code_BYTES = 0x240,
    ACCU_rsp_progress_source_OFFSET = 0x6f000, ACCU_rsp_progress_source_BYTES = 0x7eef0,
    ACCU_rsp_dma_scratch_OFFSET = 0x6e460, ACCU_rsp_dma_scratch_BYTES = 0x80,
    ACCU_rsp_branch_trials_OFFSET = 0x010e8, ACCU_rsp_branch_trials_BYTES = 0x600,
    ACCU_rsp_beam_load_OFFSET = 0x86e40, ACCU_rsp_beam_load_BYTES = 0x1000,
    ACCU_rsp_beam_scanout_OFFSET = 0x07e40, ACCU_rsp_beam_scanout_BYTES = 0x25800,
    ACCU_rsp_cpu_words_OFFSET = 0x03680, ACCU_rsp_cpu_words_BYTES = 0x20,
    ACCU_overlap_commands_OFFSET = 0xfb870, ACCU_overlap_commands_BYTES = 0x30,
    ACCU_overlap_draw_OFFSET = 0xfb8c0, ACCU_overlap_draw_BYTES = 0x3000,
    ACCU_overlap_admission_short_OFFSET = 0x008c0, ACCU_overlap_admission_short_BYTES = 0x5f8,
    ACCU_overlap_admission_OFFSET = 0x00eb8, ACCU_overlap_admission_BYTES = 0x5f8,
    ACCU_overlap_onset_work_OFFSET = 0x05b20, ACCU_overlap_onset_work_BYTES = 0x2b8,
    ACCU_overlap_audio_work_OFFSET = 0x05dd8, ACCU_overlap_audio_work_BYTES = 0x3c0,
    ACCU_overlap_poll_work_OFFSET = 0x06198, ACCU_overlap_poll_work_BYTES = 0x410,
};

ACCU_SCRATCH_BEFORE(contention_launched, contention_scanout);
ACCU_SCRATCH_BEFORE(contention_scanout, contention_sp);
ACCU_SCRATCH_BEFORE(contention_sp, contention_pi);
ACCU_SCRATCH_BEFORE(contention_pi, contention_matched_code);
ACCU_SCRATCH_BEFORE(contention_matched_code, contention_matched_live);
ACCU_SCRATCH_BEFORE(contention_matched_live, contention_audio);
ACCU_SCRATCH_BEFORE(contention_audio, contention_commands);
ACCU_SCRATCH_BEFORE(contention_commands, contention_ring);
ACCU_SCRATCH_BEFORE(contention_ring, contention_pif);
ACCU_SCRATCH_BEFORE(contention_pif, contention_si);
ACCU_SCRATCH_BEFORE(contention_si, contention_pixels);
ACCU_SCRATCH_BEFORE(memory_source, memory_commands);
ACCU_SCRATCH_BEFORE(memory_commands, memory_scanout);
ACCU_SCRATCH_BEFORE(memory_scanout, memory_pool);
ACCU_SCRATCH_BEFORE(memory_pool, memory_dma);
ACCU_SCRATCH_BEFORE(memory_dma, memory_fill);
ACCU_SCRATCH_BEFORE(rsp_cpu_words, rsp_active_source);
ACCU_SCRATCH_BEFORE(rsp_branch_trials, rsp_beam_scanout);
ACCU_SCRATCH_BEFORE(rsp_beam_scanout, rsp_beam_load);
ACCU_SCRATCH_BEFORE(rsp_beam_scanout, rsp_progress_source);
ACCU_SCRATCH_BEFORE(bandwidth_reads, paced_scanout);
ACCU_SCRATCH_BEFORE(paced_scanout, paced_pixels);
ACCU_SCRATCH_CHECK(mapped_sp_packet, 0x34400, 16);
ACCU_SCRATCH_BEFORE(paced_scanout, mapped_sp_packet);
ACCU_SCRATCH_CHECK(matched_fetch_work, 0xb000, 64);
ACCU_SCRATCH_CHECK(matched_fetch_release, 0x400, 64);
ACCU_SCRATCH_CHECK(matched_fetch_code, ACCU_MATCHED_FETCH_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(matched_fetch_sample, 0xa0, 16);
ACCU_SCRATCH_CHECK(matched_fetch_offer_code, ACCU_MATCHED_FETCH_OFFER_CODE_BYTES, 32);
ACCU_SCRATCH_BEFORE(paced_scanout, matched_fetch_work);
ACCU_SCRATCH_BEFORE(matched_fetch_work, matched_fetch_release);
ACCU_SCRATCH_BEFORE(matched_fetch_release, matched_fetch_code);
ACCU_SCRATCH_BEFORE(matched_fetch_code, matched_fetch_sample);
ACCU_SCRATCH_BEFORE(matched_fetch_sample, matched_fetch_offer_code);
ACCU_SCRATCH_BEFORE(paced_pixels, paced_commands);
ACCU_SCRATCH_BEFORE(paced_commands, paced_yield_work);
ACCU_SCRATCH_BEFORE(paced_yield_work, paced_wrap_work);
ACCU_SCRATCH_BEFORE(paced_wrap_work, frame_commands);
ACCU_SCRATCH_BEFORE(paced_wrap_work, resume_edges_code);
ACCU_SCRATCH_BEFORE(resume_edges_code, resume_edges_work);
ACCU_SCRATCH_BEFORE(resume_edges_work, frame_commands);
ACCU_SCRATCH_BEFORE(frame_commands, ai_pcm);

ACCU_SCRATCH_BEFORE(si_visibility, si_scratch);
ACCU_SCRATCH_BEFORE(si_scratch, rsp_progress_source);
ACCU_SCRATCH_BEFORE(rsp_progress_source, overlap_commands);
ACCU_SCRATCH_BEFORE(overlap_commands, overlap_draw);
ACCU_SCRATCH_BEFORE(overlap_admission_short, overlap_admission);
ACCU_SCRATCH_BEFORE(overlap_admission, overlap_draw);
ACCU_SCRATCH_BEFORE(rsp_active_source, overlap_onset_work);
ACCU_SCRATCH_BEFORE(overlap_onset_work, overlap_audio_work);
ACCU_SCRATCH_BEFORE(overlap_audio_work, overlap_poll_work);
ACCU_SCRATCH_BEFORE(overlap_poll_work, rsp_imem_queue_work);

/* CPU/RSP beam timings retain the qualified RAM offsets. */
enum {
    ACCU_beam_counter_scanout_OFFSET = 0x87e40, ACCU_beam_counter_scanout_BYTES = 0x25800,
    ACCU_beam_counter_source_OFFSET = 0xaf000, ACCU_beam_counter_source_BYTES = 0x4eec8,
};
ACCU_SCRATCH_BEFORE(rsp_beam_load, beam_counter_scanout);
ACCU_SCRATCH_BEFORE(beam_counter_scanout, beam_counter_source);

/* FullSync and second-retrace tests use the color surface across the
 * 2 MiB boundary, with the same offsets within each MiB as calibration. */
enum {
    /* The paced trace and the retrace workspaces are separate tests.
     * Keep the former's calibrated 0x250 D-cache index off the stack. */
    ACCU_timed_trace_OFFSET = 0x08250, ACCU_timed_trace_BYTES = 0x410,
    ACCU_timed_scanout_OFFSET = 0x2ed80, ACCU_timed_scanout_BYTES = 0x25800,
    ACCU_timed_pixels_OFFSET = 0x54580, ACCU_timed_pixels_BYTES = 0x25800,
    ACCU_timed_commands_OFFSET = 0x79d80, ACCU_timed_commands_BYTES = 0xe8,
    ACCU_retrace_commands_OFFSET = 0x7c9d0, ACCU_retrace_commands_BYTES = 0x848,
    ACCU_retrace_frames_work_OFFSET = 0x081d0, ACCU_retrace_frames_work_BYTES = 0x1128,
    ACCU_retrace_queues_work_OFFSET = 0x092f8, ACCU_retrace_queues_work_BYTES = 0x2a0,
    ACCU_retrace_title_work_OFFSET = 0x095d0, ACCU_retrace_title_work_BYTES = 0xcc0,
    ACCU_retrace_receive_work_OFFSET = 0x0ad18, ACCU_retrace_receive_work_BYTES = 0x804,
    ACCU_fill_end_code_OFFSET = 0x0b600, ACCU_fill_end_code_BYTES = 0x400,
    ACCU_fill_end_work_OFFSET = ACCU_fill_end_code_OFFSET + ACCU_fill_end_code_BYTES,
    ACCU_fill_end_work_BYTES = 0x90,
    /* Keep the refill observer's I-cache indices with room for a second body. */
    ACCU_integer_backedge_code_OFFSET = ACCU_fill_end_code_OFFSET + 0x4000,
    ACCU_integer_backedge_code_BYTES = ACCU_INTEGER_BACKEDGE_CODE_BYTES,
    ACCU_triple_replacement_code_OFFSET = ACCU_integer_backedge_code_OFFSET,
    ACCU_triple_replacement_code_BYTES = ACCU_TRIPLE_REPLACEMENT_CODE_BYTES,
    ACCU_fill_geometry_far_OFFSET = 0x8ed80, ACCU_fill_geometry_far_BYTES = ACCU_timed_scanout_BYTES,
};
ACCU_SCRATCH_BEFORE(timed_trace, timed_scanout);
ACCU_SCRATCH_BEFORE(timed_scanout, timed_pixels);
ACCU_SCRATCH_BEFORE(timed_pixels, timed_commands);
ACCU_SCRATCH_BEFORE(timed_commands, retrace_commands);
ACCU_SCRATCH_BEFORE(retrace_frames_work, retrace_queues_work);
ACCU_SCRATCH_BEFORE(retrace_queues_work, retrace_title_work);
ACCU_SCRATCH_BEFORE(retrace_title_work, retrace_receive_work);
ACCU_SCRATCH_BEFORE(retrace_receive_work, fill_end_code);
ACCU_SCRATCH_BEFORE(fill_end_code, fill_end_work);
ACCU_SCRATCH_BEFORE(fill_end_work, integer_backedge_code);
ACCU_SCRATCH_BEFORE(fill_end_work, timed_scanout);
ACCU_SCRATCH_BEFORE(timed_commands, fill_geometry_far);
ACCU_SCRATCH_BEFORE(fill_geometry_far, probe_packet);

enum {
    ACCU_ai_graphics_code_OFFSET = 0x8000, ACCU_ai_graphics_code_BYTES = AI_GRAPHICS_CODE_BYTES,
    ACCU_ai_graphics_live_OFFSET = 0x8400, ACCU_ai_graphics_live_BYTES = 0x40,
    ACCU_ai_idle_refill_code_OFFSET = ACCU_ai_graphics_code_OFFSET,
    ACCU_ai_idle_refill_code_BYTES = AI_REFILL_CODE_BYTES,
    ACCU_ai_restart_code_OFFSET = ACCU_ai_graphics_code_OFFSET,
    ACCU_ai_restart_code_BYTES = 0x2c0,
    ACCU_ai_idle_refill_live_OFFSET = ACCU_ai_graphics_live_OFFSET,
    ACCU_ai_idle_refill_live_BYTES = AIR_LIVE_BYTES,
    ACCU_ai_idle_refill_report_OFFSET = ACCU_PROBE_PACKET_OFFSET + 0x2000,
    ACCU_ai_idle_refill_report_BYTES = 57980,
    ACCU_ai_graphics_color_OFFSET = 0x40000, ACCU_ai_graphics_color_BYTES = 0xc040,
    ACCU_ai_graphics_depth_OFFSET = 0x4c800, ACCU_ai_graphics_depth_BYTES = 0xc040,
    ACCU_ai_graphics_list_OFFSET = 0x59000, ACCU_ai_graphics_list_BYTES = 0x2000,
    ACCU_ai_graphics_prime_OFFSET = 0x5b000, ACCU_ai_graphics_prime_BYTES = 0x100,
};
ACCU_SCRATCH_BEFORE(ai_graphics_code, ai_graphics_live);
ACCU_SCRATCH_BEFORE(ai_idle_refill_code, ai_idle_refill_live);
ACCU_SCRATCH_BEFORE(ai_idle_refill_live, ai_pcm);
ACCU_SCRATCH_CHECK(ai_idle_refill_code, AI_REFILL_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(ai_idle_refill_live, AIR_LIVE_BYTES, 16);
ACCU_SCRATCH_BEFORE(ai_pcm, ai_idle_refill_report);
ACCU_SCRATCH_BEFORE(ai_graphics_live, ai_graphics_color);
ACCU_SCRATCH_BEFORE(ai_graphics_color, ai_graphics_depth);
ACCU_SCRATCH_BEFORE(ai_graphics_depth, ai_graphics_list);
ACCU_SCRATCH_BEFORE(ai_graphics_list, ai_graphics_prime);
ACCU_SCRATCH_BEFORE(ai_graphics_prime, ai_pcm);
ACCU_SCRATCH_CHECK(ai_graphics_code, AI_GRAPHICS_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(ai_graphics_live, 0x40, 16);
ACCU_SCRATCH_CHECK(ai_graphics_color, 0xc040, 64);
ACCU_SCRATCH_CHECK(ai_graphics_depth, 0xc040, 64);
ACCU_SCRATCH_CHECK(ai_graphics_list, 0x2000, 64);

enum {
    ACCU_blend_scanout_code_OFFSET = BLEND_LAUNCH_CODE_OFFSET,
    ACCU_blend_scanout_code_BYTES = BLEND_LAUNCH_CODE_BYTES,
    ACCU_blend_scanout_live_OFFSET = 0x8200,
    ACCU_blend_scanout_live_BYTES = BLEND_LAUNCH_BYTES,
};
ACCU_SCRATCH_BEFORE(blend_scanout_code, blend_scanout_live);
ACCU_SCRATCH_CHECK(blend_scanout_code, BLEND_LAUNCH_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(blend_scanout_live, BLEND_LAUNCH_BYTES, 16);

/* Opaque RDP placement and rendering. */
enum {
    ACCU_opaque_cross_workspace_OFFSET = 0x36800, ACCU_opaque_cross_workspace_BYTES = 0x2e000,
    ACCU_opaque_low_workspace_OFFSET = 0x16800, ACCU_opaque_low_workspace_BYTES = 0x2e000,
    ACCU_successor_primer_code_OFFSET = 0xa0000, ACCU_successor_primer_code_BYTES = PRIMER_CODE_BYTES,
    ACCU_successor_primer_live_OFFSET = 0xa0800, ACCU_successor_primer_live_BYTES = PRIMER_LIVE_BYTES,
    ACCU_successor_primer_report_OFFSET = 0xa1000, ACCU_successor_primer_report_BYTES = 0x3000,
    ACCU_opaque_workspace_OFFSET = 0xc0000, ACCU_opaque_workspace_BYTES = 0x2e000,
    ACCU_rdp_owner_end_report_OFFSET = ACCU_opaque_workspace_OFFSET + ACCU_opaque_workspace_BYTES,
    ACCU_rdp_owner_end_report_BYTES = 0x4000,
    ACCU_rdp_owner_end_code_OFFSET = ACCU_rdp_owner_end_report_OFFSET + ACCU_rdp_owner_end_report_BYTES,
    ACCU_rdp_owner_end_code_BYTES = 0x100,
    ACCU_rdp_owner_fifo_code_OFFSET = ACCU_rdp_owner_end_code_OFFSET + ACCU_rdp_owner_end_code_BYTES,
    ACCU_rdp_owner_fifo_code_BYTES = 0x200,
    ACCU_rdp_owner_fifo_report_OFFSET = ACCU_rdp_owner_fifo_code_OFFSET + ACCU_rdp_owner_fifo_code_BYTES,
    ACCU_rdp_owner_fifo_report_BYTES = 0xd000,
    ACCU_blend_zero_workspace_OFFSET = ACCU_opaque_workspace_OFFSET,
    ACCU_blend_zero_workspace_BYTES = 0x30000,
};

/* Independent workspaces. */
enum {
    ACCU_vi_setup_scanout_OFFSET = 0x00000, ACCU_vi_setup_scanout_BYTES = 0x2000,
    ACCU_rsp_row_arena_OFFSET = 0x00000, ACCU_rsp_row_arena_BYTES = 0x2000,
    ACCU_rsp_prefix_ram_OFFSET = 0x00000, ACCU_rsp_prefix_ram_BYTES = 0x1820,
    ACCU_rdp_freeze_arena_OFFSET = 0x00000, ACCU_rdp_freeze_arena_BYTES = 0x6010,
    ACCU_rdp_deferred_list_OFFSET = 0x00000, ACCU_rdp_deferred_list_BYTES = 0x1810,
    ACCU_rdp_deferred_surface_OFFSET = 0x01840, ACCU_rdp_deferred_surface_BYTES = 0x1020,
    ACCU_rdp_deferred_thaw_work_OFFSET = 0x02900, ACCU_rdp_deferred_thaw_work_BYTES = 104,
    ACCU_rdp_deferred_thaw_code_OFFSET = 0x03000, ACCU_rdp_deferred_thaw_code_BYTES = 0x200,
    ACCU_rdp_block_work_OFFSET = 0x00000, ACCU_rdp_block_work_BYTES = 0xb000,
    ACCU_rdp_tlut_work_OFFSET = 0x00000, ACCU_rdp_tlut_work_BYTES = 0x30c0,
    ACCU_rdp_tmem_seed_OFFSET = 0x00000, ACCU_rdp_tmem_seed_BYTES = 0x2020,
    ACCU_rdp_copy_latch_OFFSET = 0x02040, ACCU_rdp_copy_latch_BYTES = 0x2c0,
};
ACCU_SCRATCH_BEFORE(rdp_deferred_list, rdp_deferred_surface);
ACCU_SCRATCH_BEFORE(rdp_deferred_surface, rdp_deferred_thaw_work);
ACCU_SCRATCH_BEFORE(rdp_deferred_thaw_work, rdp_deferred_thaw_code);
ACCU_SCRATCH_BEFORE(rdp_tmem_seed, rdp_copy_latch);

enum {
    ACCU_refresh_memory_OFFSET = 0xd6000, ACCU_refresh_memory_BYTES = 0x10000,
    ACCU_refresh_device_code_OFFSET = 0xe6000, ACCU_refresh_device_code_BYTES = 0x100,
    ACCU_refresh_commands_OFFSET = 0xfbea0, ACCU_refresh_commands_BYTES = 0x30,
    ACCU_copy_marks_OFFSET = 0x03c80, ACCU_copy_marks_BYTES = 0x10,
    ACCU_copy_texture_OFFSET = 0x03cc0, ACCU_copy_texture_BYTES = 0x20,
    ACCU_copy_depth_OFFSET = 0x03d00, ACCU_copy_depth_BYTES = 0x4000,
    ACCU_copy_color_OFFSET = 0x07d00, ACCU_copy_color_BYTES = 0x8000,
    ACCU_copy_commands_OFFSET = 0x0fd00, ACCU_copy_commands_BYTES = 0x200,
    ACCU_cop1_cache_window_OFFSET = 0x1c000, ACCU_cop1_cache_window_BYTES = 0x2c00,
    ACCU_pi_scratch_OFFSET = 0x06940, ACCU_pi_scratch_BYTES = 0x200,
    ACCU_rdp_wrap_pixel_OFFSET = 0x06b80, ACCU_rdp_wrap_pixel_BYTES = 0x10,
    ACCU_refill_code_OFFSET = 0x06c00, ACCU_refill_code_BYTES = 0x200,
    ACCU_refill_armed_OFFSET = ACCU_REFILL_ARMED_OFFSET, ACCU_refill_armed_BYTES = 4,
    ACCU_refill_runner_OFFSET = 0x06e00, ACCU_refill_runner_BYTES = 0x200,
    ACCU_refill_refresh_code_OFFSET = ACCU_refill_code_OFFSET, ACCU_refill_refresh_code_BYTES = 0x500,
    ACCU_manual_mode_recovery_OFFSET = 0x36c00, ACCU_manual_mode_recovery_BYTES = 0x58,
    ACCU_manual_route_recovery_OFFSET = 0x36c80, ACCU_manual_route_recovery_BYTES = 0x8c,
    ACCU_reuse_ram_OFFSET = 0x1e000, ACCU_reuse_ram_BYTES = 0x12130,
    ACCU_refresh_cadence_text_OFFSET = 0xf0000, ACCU_refresh_cadence_text_BYTES = 0x10000,
    ACCU_dcache_scratch_OFFSET = 0x1a000, ACCU_dcache_scratch_BYTES = 0x2000,
    ACCU_index_spacing_runner_OFFSET = ACCU_INDEX_SPACING_RUNNER_OFFSET, ACCU_index_spacing_runner_BYTES = 0x400,
    ACCU_dcache_index_wave_OFFSET = 0x1c6e0, ACCU_dcache_index_wave_BYTES = 0x78,
    ACCU_dcache_index_guard_OFFSET = 0x1c758, ACCU_dcache_index_guard_BYTES = 0x20,
    ACCU_dcache_index_sample_OFFSET = 0x1c778, ACCU_dcache_index_sample_BYTES = 0x88,
    ACCU_dcache_index_burst_plan_OFFSET = 0x1d000, ACCU_dcache_index_burst_plan_BYTES = 0x140,
};
ACCU_SCRATCH_BEFORE(integer_backedge_code, cop1_cache_window);

ACCU_SCRATCH_BEFORE(dcache_scratch, dcache_index_sample);
ACCU_SCRATCH_BEFORE(mapped_sp_packet, opaque_workspace);
ACCU_SCRATCH_BEFORE(matched_fetch_offer_code, opaque_workspace);
ACCU_SCRATCH_BEFORE(opaque_low_workspace, opaque_workspace);
ACCU_SCRATCH_BEFORE(opaque_cross_workspace, opaque_workspace);
ACCU_SCRATCH_BEFORE(opaque_workspace, refresh_cadence_text);
ACCU_SCRATCH_BEFORE(reuse_ram, refresh_cadence_text);
ACCU_SCRATCH_CHECK(refresh_cadence_text, 0x10000, 16);
ACCU_SCRATCH_BEFORE(refresh_memory, refresh_commands);
ACCU_SCRATCH_BEFORE(copy_marks, copy_texture);
ACCU_SCRATCH_BEFORE(copy_texture, copy_depth);
ACCU_SCRATCH_BEFORE(copy_depth, copy_color);
ACCU_SCRATCH_BEFORE(copy_color, copy_commands);

#define ACCU_AI_PCM_ALIGN 0x2000
#define ACCU_AI_PCM_BYTES ACCU_ai_pcm_BYTES
#define ACCU_REFRESH_MEMORY_ALIGN 0x2000
#define ACCU_REFRESH_MEMORY_BYTES ACCU_refresh_memory_BYTES
#define ACCU_OPAQUE_ALIGN 0x800
#define ACCU_OPAQUE_BYTES ACCU_opaque_workspace_BYTES
#define ACCU_OPAQUE_DEVICE_BYTES 0x200000

#define ACCU_EXPANSION_BASE 0x400000u
#define ACCU_BASE_RAM_BYTES ACCU_EXPANSION_BASE
/* Include the base-RAM tail for tests that cross the 4 MiB boundary.
 * Leave the SDK's top 64 KiB available for the stack. */
#define ACCU_EXPANSION_FIXTURE_END 0x7f0000u
#define ACCU_EXPANSION_CPU_PAGE_END 0x337000u

/* A cached view of a fixed interval reserved only with the Expansion Pak. */
void *accu_expansion_workspace(uint32_t first, size_t bytes);

#endif
#endif
