#include "rdp_publication.h"
#include "rdp_publication_fixtures.inc"
#include "rdp_raster_right_edge.inc"
#include "rdp_mapped_texture_composition.inc"
#include "rdp_mapped_texture_scanout.inc"
#include "rdp_mapped_texture_empty.inc"
#include "rdp_loadblock_clock.inc"
#include "rdp_loadblock_live_beam.inc"
#include "rdp_loadblock_intake.inc"
#include "rdp_cache_pressure.inc"
#include "rdp_loadblock_page_offsets.inc"
#include "rdp_loadblock_recurrence.inc"

static void run_texture_composition(struct accu_result *result)
{
    raster_texture_composition(result);
}

static void run_texture_scanout(struct accu_result *result)
{
    raster_texture_scanout(result);
}

static void run_texture_empty(struct accu_result *result)
{
    raster_texture_empty(result);
}

static void run_loadblock_clock(struct accu_result *result)
{
    raster_loadblock_clock(result);
}

static void run_loadblock_live_beam(struct accu_result *result)
{
    raster_loadblock_live_beam(result);
}

static void run_loadblock_intake(struct accu_result *result)
{
    raster_loadblock_intake(result, false);
}

static void run_ia16_intake(struct accu_result *result)
{
    raster_loadblock_intake(result, true);
}

static void run_loadblock_page_offsets(struct accu_result *result)
{
    raster_loadblock_page_offsets(result);
}

static void run_loadblock_recurrence(struct accu_result *result)
{
    raster_loadblock_recurrence(result, false);
}

static void run_loadsync_service(struct accu_result *result)
{
    raster_loadblock_recurrence(result, true);
}

ACCU_TEST_TABLE(accu_rdp_publication_texture_tests) = {
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_TEXTURE_COMPOSITION), "rdp.texture-composition",
                   run_texture_composition, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_TEXTURE_SCANOUT), "rdp.texture-scanout",
                   run_texture_scanout, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_TEXTURE_EMPTY), "rdp.texture-empty",
                   run_texture_empty, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_LOADBLOCK_CLOCK), "rdp.loadblock-clock",
                   run_loadblock_clock, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_LOADBLOCK_LIVE_BEAM), "rdp.loadblock-live-beam",
                   run_loadblock_live_beam, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_LOADBLOCK_INTAKE), "rdp.loadblock-intake",
                   run_loadblock_intake, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_IA16_INTAKE), "rdp.ia16-intake",
                   run_ia16_intake, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_LOADBLOCK_PAGE_OFFSETS), "rdp.loadblock-page-offsets",
                   run_loadblock_page_offsets, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_LOADBLOCK_RECURRENCE), "rdp.loadblock-recurrence",
                   run_loadblock_recurrence, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_LOADSYNC_SERVICE), "rdp.loadsync-service",
                   run_loadsync_service, .flags = RDP_PUBLICATION_FLAGS),
    {0},
};
