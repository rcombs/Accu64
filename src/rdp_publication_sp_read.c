#include "rdp_publication.h"
#include "rdp_publication_fixtures.inc"
#include "rdp_raster_right_edge.inc"
#include "rdp_mapped_texture_composition.inc"
#include "rdp_mapped_texture_scanout.inc"
#include "rdp_cache_pressure.inc"
#include "rdp_horizontal_refill.inc"
#include "rdp_sustained_rsp.inc"
#include "rsp_descriptor_contention.inc"
#include "sp_parcel_refill.inc"
#include "sp_row_width.inc"
#include "sp_instruction_miss.inc"
#include "sp_row_edge.inc"

static void run_sp_parcel_refill(struct accu_result *result)
{
    raster_sp_parcel_refill(result);
}

static void run_sp_parcel_horizontal(struct accu_result *result)
{
    raster_sp_parcel_horizontal(result);
}

static void run_sp_parcel_length(struct accu_result *result)
{
    raster_sp_parcel_length(result);
}

static void run_sp_row_width(struct accu_result *result)
{
    raster_sp_row_width(result, ACCU_RDP_PUBLICATION_SP_ROW_WIDTH);
}

static void run_sp_row_page_order(struct accu_result *result)
{
    raster_sp_row_width(result, ACCU_RDP_PUBLICATION_SP_ROW_PAGE_ORDER);
}

static void run_sp_instruction_miss(struct accu_result *result)
{
    raster_sp_instruction_miss(result, ACCU_RDP_PUBLICATION_SP_INSTRUCTION_MISS == ACCU_RDP_PUBLICATION_SP_INSTRUCTION_EDGE);
}

static void run_sp_line_edge(struct accu_result *result)
{
    raster_sp_row_edge(result, ACCU_RDP_PUBLICATION_SP_LINE_EDGE);
}

static void run_sp_instruction_edge(struct accu_result *result)
{
    raster_sp_instruction_miss(result, ACCU_RDP_PUBLICATION_SP_INSTRUCTION_EDGE == ACCU_RDP_PUBLICATION_SP_INSTRUCTION_EDGE);
}

static void run_sp_local_tap(struct accu_result *result)
{
    raster_sp_row_edge(result, ACCU_RDP_PUBLICATION_SP_LOCAL_TAP);
}

static void run_sp_tap_edges(struct accu_result *result)
{
    raster_sp_row_edge(result, ACCU_RDP_PUBLICATION_SP_TAP_EDGES);
}

static void run_uncached_prior_row(struct accu_result *result)
{
    raster_uncached_prior_row(result, ACCU_RDP_PUBLICATION_UNCACHED_PRIOR_ROW == ACCU_RDP_PUBLICATION_PRIMED_INSTRUCTION_EDGES);
}

static void run_sp_local_beat_phase(struct accu_result *result)
{
    raster_sp_row_edge(result, ACCU_RDP_PUBLICATION_SP_LOCAL_BEAT_PHASE);
}

static void run_sp_clean_refill_prefix(struct accu_result *result)
{
    raster_sp_row_width(result, ACCU_RDP_PUBLICATION_SP_CLEAN_REFILL_PREFIX);
}

static void run_sp_first_refill_handoff(struct accu_result *result)
{
    raster_sp_row_width(result, ACCU_RDP_PUBLICATION_SP_FIRST_REFILL_HANDOFF);
}

static void run_primed_instruction_edges(struct accu_result *result)
{
    raster_uncached_prior_row(result, ACCU_RDP_PUBLICATION_PRIMED_INSTRUCTION_EDGES == ACCU_RDP_PUBLICATION_PRIMED_INSTRUCTION_EDGES);
}

static void run_sp_refill_region(struct accu_result *result)
{
    raster_sp_row_width(result, ACCU_RDP_PUBLICATION_SP_REFILL_REGION);
}

ACCU_TEST_TABLE(accu_rdp_publication_sp_read_tests) = {
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_SP_PARCEL_REFILL), "rdp.sp-parcel-refill",
                   run_sp_parcel_refill, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_SP_PARCEL_HORIZONTAL), "rdp.sp-parcel-horizontal",
                   run_sp_parcel_horizontal, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_SP_PARCEL_LENGTH), "rdp.sp-parcel-length",
                   run_sp_parcel_length, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_SP_ROW_WIDTH), "rdp.sp-row-width",
                   run_sp_row_width, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_SP_ROW_PAGE_ORDER), "rdp.sp-row-page-order",
                   run_sp_row_page_order, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_SP_INSTRUCTION_MISS), "rdp.sp-instruction-miss",
                   run_sp_instruction_miss, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_SP_LINE_EDGE), "rdp.sp-line-edge",
                   run_sp_line_edge, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_SP_INSTRUCTION_EDGE), "rdp.sp-instruction-edge",
                   run_sp_instruction_edge, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_SP_LOCAL_TAP), "rdp.sp-local-tap",
                   run_sp_local_tap, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_SP_TAP_EDGES), "rdp.sp-tap-edges",
                   run_sp_tap_edges, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_UNCACHED_PRIOR_ROW), "rdp.uncached-prior-row",
                   run_uncached_prior_row, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_SP_LOCAL_BEAT_PHASE), "rdp.sp-local-beat-phase",
                   run_sp_local_beat_phase, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_SP_CLEAN_REFILL_PREFIX), "rdp.sp-clean-refill-prefix",
                   run_sp_clean_refill_prefix, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_SP_FIRST_REFILL_HANDOFF), "rdp.sp-first-refill-handoff",
                   run_sp_first_refill_handoff, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_PRIMED_INSTRUCTION_EDGES), "rdp.primed-instruction-edges",
                   run_primed_instruction_edges, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_SP_REFILL_REGION), "rdp.sp-refill-region",
                   run_sp_refill_region, .flags = RDP_PUBLICATION_FLAGS),
    {0},
};
