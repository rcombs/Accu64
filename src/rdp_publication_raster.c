#include "rdp_publication.h"
#include "rdp_publication_fixtures.inc"
#include "rdp_raster_edge_coverage.inc"
#include "rdp_raster_edge_alignment.inc"
#include "rdp_raster_right_edge.inc"
#include "rdp_raster_edge_height.inc"
#include "rdp_mapped_texture_composition.inc"
#include "rdp_mapped_texture_scanout.inc"
#include "rdp_mapped_texture_empty.inc"
#include "rdp_loadblock_clock.inc"
#include "rdp_cpu_coverage_restore.inc"
#include "rdp_narrow_mixed_z.inc"
#include "rdp_cache_pressure.inc"
#include "rdp_triangle_pipeline.inc"
#include "rdp_isolated_fill.inc"
#include "rdp_terminal_burst.inc"
#include "rdp_short_depth.inc"
#include "rdp_dense_fill.inc"
#include "rdp_depth_width.inc"
#include "rdp_populated_tile_pairs.inc"

static void run_footprint(struct accu_result *result)
{
    raster_footprint(result);
}

static void run_narrow(struct accu_result *result)
{
    raster_narrow(result);
}

static void run_edge(struct accu_result *result)
{
    raster_edge(result);
}

static void run_edge_coverage(struct accu_result *result)
{
    raster_edge_coverage(result);
}

static void run_edge_alignment(struct accu_result *result)
{
    raster_edge_alignment(result);
}

static void run_right_edge(struct accu_result *result)
{
    raster_right_edge(result);
}

static void run_edge_height(struct accu_result *result)
{
    raster_edge_height(result);
}

static void run_mixed_z(struct accu_result *result)
{
    raster_mixed_z(result);
}

static void run_cpu_coverage_restore(struct accu_result *result)
{
    raster_cpu_coverage_restore(result);
}

static void run_triangle_pipeline(struct accu_result *result)
{
    raster_triangle_pipeline(result);
}

static void run_isolated_fill(struct accu_result *result)
{
    raster_isolated_fill(result);
}

static void run_terminal_burst(struct accu_result *result)
{
    raster_terminal_burst(result);
}

static void run_short_depth(struct accu_result *result)
{
    raster_short_depth(result);
}

static void run_dense_fill(struct accu_result *result)
{
    raster_dense_fill(result);
}

static void run_depth_width(struct accu_result *result)
{
    raster_depth_width(result);
}

static void run_populated_tile_pairs(struct accu_result *result)
{
    raster_populated_tile_pairs(result);
}

ACCU_TEST_TABLE(accu_rdp_publication_raster_tests) = {
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_FOOTPRINT), "rdp.raster-footprint",
                   run_footprint, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_NARROW), "rdp.narrow-raster",
                   run_narrow, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_EDGE), "rdp.raster-edge",
                   run_edge, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_EDGE_COVERAGE), "rdp.edge-coverage",
                   run_edge_coverage, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_EDGE_ALIGNMENT), "rdp.edge-alignment",
                   run_edge_alignment, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_RIGHT_EDGE), "rdp.raster-right-edge",
                   run_right_edge, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_EDGE_HEIGHT), "rdp.edge-height",
                   run_edge_height, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_MIXED_Z), "rdp.mixed-z",
                   run_mixed_z, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_CPU_COVERAGE_RESTORE), "rdp.cpu-coverage-restore",
                   run_cpu_coverage_restore, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_TRIANGLE_PIPELINE), "rdp.triangle-pipeline",
                   run_triangle_pipeline, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_ISOLATED_FILL), "rdp.isolated-cpu-fill",
                   run_isolated_fill, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_TERMINAL_BURST), "rdp.terminal-end-phase",
                   run_terminal_burst, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_SHORT_DEPTH), "rdp.short-depth-slope",
                   run_short_depth, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_DENSE_FILL), "rdp.dense-cpu-fill",
                   run_dense_fill, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_DEPTH_WIDTH), "rdp.depth-width",
                   run_depth_width, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_POPULATED_TILE_PAIRS), "rdp.populated-tile-pairs",
                   run_populated_tile_pairs, .flags = RDP_PUBLICATION_FLAGS),
    {0},
};
