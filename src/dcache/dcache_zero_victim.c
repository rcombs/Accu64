#define ZERO_ORIGIN
#define ZERO_VICTIM
#define zero_phase_work accu_dcache_zero_victim_work
#define PROBE_ID ACCU_DCACHE_ZERO_VICTIM
#define PROBE_WORKSPACE dcache_zero_victim
#include "dcache_zero_phase.inc"
#include "dcache_word_store.inc"
#include "dcache_store_scanline.inc"
#include "dcache_dense_word.inc"
#include "dcache_dense_word_ai.inc"
#include "dcache_dense_word_origin.inc"
#include "dcache_dirty_vertical.inc"
#include "dcache_posted_admission.inc"
#include "dcache_posted_gap.inc"
#include "dcache_posted_page.inc"
#include "dcache_posted_origin.inc"
#include "dcache_paired_store.inc"
#include "dcache_primed_store.inc"
#include "visible_dirty_read.inc"
ACCU_TEST_TABLE(accu_dcache_zero_victim_tests) = {
    ACCU_ON_DEMAND(ACCU_DCACHE_ZERO_VICTIM, "cpu.dcache-zero-victim", victim_select,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_1472),
    {DWS_ID, "cpu.dcache-dense-word-sweep", dws_test, .expansion = 1,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2415},
    {DTX_ID, "vi.dirty-allocation-horizontal-phase (CPU clocks)", dtx_default, .expansion = 1,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {DWA_ID, "cpu.dcache-dense-word-silent-ai", dwa_test, .expansion = 1,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2432},
    {DWO_ID, "cpu.dcache-dense-word-origin (Count)", dwo_test, .expansion = 1,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2448},
    {DSV_ID, "cpu.dcache-dirty-vertical-stream (Count)", dsv_test, .expansion = 1,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2455},
    ACCU_EXPANSION_TEST(DPT_ID, "cpu.dcache-dirty-page-posted-train (Count)", dpt_test,
                        .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2843),
    {DVT_ID, "vi.dirty-stream-first-passing-line (Count)", dvt_default, .expansion = 1,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {DSP_ID, "cpu.dcache-dirty-posted-tail (Count)", dsp_test, .expansion = 1,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {DSM_ID, "cpu.dcache-dirty-hit-spacing (Count)", dsm_test, .expansion = 1,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {WPS_ID, "cpu.dcache-paired-word-stores (Count)", paired_store_default, .expansion = 1,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {ISP_ID, "cpu.dcache-primed-store (Count)", primed_store_default, .expansion = 1,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    ACCU_EXPANSION_TEST(DPA_ID, "cpu.posted-word-after-victim (CPU clocks)", dpa_test,
                        .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2464),
    ACCU_EXPANSION_TEST(DPP_ID, "cpu.posted-word-successor-page (CPU clocks)", dpp_test,
                        .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    ACCU_EXPANSION_TEST(DSO_ID, "cpu.posted-sixth-store-origin (CPU clocks)", dso_test,
                        .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2479),
    ACCU_EXPANSION_TEST(VDR_ID, "cpu.dcache-visible-dirty-read-recovery (CPU clocks)", vdr_test,
                        .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4001),
    {0},
};
