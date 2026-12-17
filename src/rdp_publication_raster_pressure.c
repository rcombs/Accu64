#include "rdp_publication.h"
#include "rdp_publication_fixtures.inc"
#include "rdp_raster_right_edge.inc"
#include "rdp_raster_edge_height.inc"
#include "rdp_mapped_texture_composition.inc"
#include "rdp_mapped_texture_scanout.inc"
#include "rdp_mapped_texture_empty.inc"
#include "rdp_loadblock_clock.inc"
#include "rdp_no_z_contention.inc"
#include "rdp_cache_pressure.inc"
#include "rdp_isolated_fill.inc"
#include "rdp_horizontal_refill.inc"
#include "rdp_populated_tile_pairs.inc"
#include "rdp_no_z_credit.inc"
#include "rdp_no_z_tall_credit.inc"
#include "rdp_no_z_horizontal_credit.inc"
#include "rdp_sustained_rsp.inc"
#include "rdp_no_z_freeze.inc"
#include "rdp_span_buffer_coherency.inc"
#include "rdp_fixed_span_length.inc"
#include "rdp_mixed_tile_pairs.inc"
#include "rdp_sp_cpu_pressure.inc"
#include "rdp_mixed_refills.inc"

static void run_no_z_contention(struct accu_result *result)
{
    raster_no_z_contention(result, ACCU_RDP_PUBLICATION_NO_Z_CONTENTION == ACCU_RDP_PUBLICATION_NO_Z_PAGES);
}

static void run_no_z_pages(struct accu_result *result)
{
    raster_no_z_contention(result, ACCU_RDP_PUBLICATION_NO_Z_PAGES == ACCU_RDP_PUBLICATION_NO_Z_PAGES);
}

static void run_no_z_width(struct accu_result *result)
{
    raster_no_z_width(result);
}

static void run_cache_pressure(struct accu_result *result)
{
    raster_cache_pressure(result);
}

static void run_horizontal_refill(struct accu_result *result)
{
    raster_horizontal_refill(result, ACCU_RDP_PUBLICATION_HORIZONTAL_REFILL);
}

static void run_sustained_rsp(struct accu_result *result)
{
    raster_sustained_rsp(result);
}

static void run_no_z_credit(struct accu_result *result)
{
    raster_no_z_credit(result);
}

static void run_no_z_tall_credit(struct accu_result *result)
{
    raster_no_z_tall_credit(result);
}

static void run_no_z_horizontal_credit(struct accu_result *result)
{
    raster_no_z_horizontal_credit(result);
}

static void run_no_z_freeze(struct accu_result *result)
{
    raster_no_z_freeze(result);
}

static void run_span_buffer_coherency(struct accu_result *result)
{
    raster_span_buffer_coherency(result);
}

static void run_fixed_span_length(struct accu_result *result)
{
    raster_fixed_span_length(result);
}

static void run_mixed_tile_pairs(struct accu_result *result)
{
    raster_mixed_tile_pairs(result);
}

static void run_sp_cpu_pressure(struct accu_result *result)
{
    raster_sp_cpu_pressure(result);
}

static void run_horizontal_refill_row(struct accu_result *result)
{
    raster_horizontal_refill(result, ACCU_RDP_PUBLICATION_HORIZONTAL_REFILL_ROW);
}

static void run_horizontal_refill_prefix(struct accu_result *result)
{
    raster_horizontal_refill(result, ACCU_RDP_PUBLICATION_HORIZONTAL_REFILL_PREFIX);
}

ACCU_TEST_TABLE(accu_rdp_publication_raster_pressure_tests) = {
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_NO_Z_CONTENTION), "rdp.no-z-contention",
                   run_no_z_contention, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_NO_Z_PAGES), "rdp.no-z-pages",
                   run_no_z_pages, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_NO_Z_WIDTH), "rdp.no-z-width",
                   run_no_z_width, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_CACHE_PRESSURE), "rdp.cache-pressure",
                   run_cache_pressure, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_HORIZONTAL_REFILL), "rdp.horizontal-refill",
                   run_horizontal_refill, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_SUSTAINED_RSP), "rdp.sustained-rsp",
                   run_sustained_rsp, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_NO_Z_CREDIT), "rdp.no-z-credit",
                   run_no_z_credit, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_NO_Z_TALL_CREDIT), "rdp.no-z-tall-credit",
                   run_no_z_tall_credit, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_NO_Z_HORIZONTAL_CREDIT), "rdp.no-z-horizontal-credit",
                   run_no_z_horizontal_credit, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_NO_Z_FREEZE), "rdp.no-z-freeze",
                   run_no_z_freeze, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_SPAN_BUFFER_COHERENCY), "rdp.span-buffer-coherency",
                   run_span_buffer_coherency, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_FIXED_SPAN_LENGTH), "rdp.fixed-span-length",
                   run_fixed_span_length, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_MIXED_TILE_PAIRS), "rdp.mixed-tile-pairs",
                   run_mixed_tile_pairs, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_SP_CPU_PRESSURE), "rdp.sp-cpu-pressure",
                   run_sp_cpu_pressure, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_HORIZONTAL_REFILL_ROW), "rdp.horizontal-refill-row",
                   run_horizontal_refill_row, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_HORIZONTAL_REFILL_PREFIX), "rdp.horizontal-refill-prefix",
                   run_horizontal_refill_prefix, .flags = RDP_PUBLICATION_FLAGS),
    {0},
};
