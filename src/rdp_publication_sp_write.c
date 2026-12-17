#include "rdp_publication.h"
#include "rdp_publication_fixtures.inc"
#include "rdp_raster_right_edge.inc"
#include "rdp_mapped_texture_composition.inc"
#include "rdp_mapped_texture_scanout.inc"
#include "rdp_cache_pressure.inc"
#include "rdp_horizontal_refill.inc"
#include "rdp_sustained_rsp.inc"
#include "rsp_descriptor_contention.inc"
#include "rsp_write_drain.inc"
#include "sp_parcel_refill.inc"
#include "sp_row_width.inc"
#include "sp_visible_write_phase.inc"
#include "rsp_write_full_local.inc"
#include "rsp_write_third_offer.inc"
#include "rsp_write_third_address.inc"

static void run_sp_descriptors(struct accu_result *result)
{
    raster_sp_descriptors(result, false);
}

static void run_sp_write_drain(struct accu_result *result)
{
    raster_sp_descriptors(result, true);
}

static void run_sp_drain_cursor(struct accu_result *result)
{
    raster_sp_drain_cursor(result);
}

static void run_sp_write_load_width(struct accu_result *result)
{
    raster_sp_write_load_width(result);
}

static void run_sp_write_queue_admission(struct accu_result *result)
{
    raster_sp_write_queue_admission(result);
}

static void run_sp_write_full_local(struct accu_result *result)
{
    raster_sp_write_full_local(result, ACCU_RDP_PUBLICATION_SP_WRITE_FULL_LOCAL);
}

static void run_sp_write_third_offer(struct accu_result *result)
{
    raster_sp_write_third_offer(result, ACCU_RDP_PUBLICATION_SP_WRITE_THIRD_OFFER);
}

static void run_sp_third_address(struct accu_result *result)
{
    raster_sp_write_third_address(result);
}

static void run_sp_outgoing_cursor(struct accu_result *result)
{
    raster_sp_write_third_offer(result, ACCU_RDP_PUBLICATION_SP_OUTGOING_CURSOR);
}

static void run_sp_local_second_end(struct accu_result *result)
{
    raster_sp_write_third_offer(result, ACCU_RDP_PUBLICATION_SP_LOCAL_SECOND_END);
}

static void run_sp_second_address_phase(struct accu_result *result)
{
    raster_sp_write_third_offer(result, ACCU_RDP_PUBLICATION_SP_SECOND_ADDRESS_PHASE);
}

static void run_sp_visible_write_phase(struct accu_result *result)
{
    raster_sp_visible_write_phase(result);
}

static void run_sp_outgoing_address_issue(struct accu_result *result)
{
    raster_sp_write_full_local(result, ACCU_RDP_PUBLICATION_SP_OUTGOING_ADDRESS_ISSUE);
}

static void run_sp_write_last_group(struct accu_result *result)
{
    raster_sp_write_full_local(result, ACCU_RDP_PUBLICATION_SP_WRITE_LAST_GROUP);
}

static void run_sp_write_issue_aperture(struct accu_result *result)
{
    raster_sp_write_full_local(result, ACCU_RDP_PUBLICATION_SP_WRITE_ISSUE_APERTURE);
}

static void run_sp_write_successor_length(struct accu_result *result)
{
    raster_sp_write_full_local(result, ACCU_RDP_PUBLICATION_SP_WRITE_SUCCESSOR_LENGTH);
}

ACCU_TEST_TABLE(accu_rdp_publication_sp_write_tests) = {
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_SP_DESCRIPTORS), "rdp.sp-descriptors",
                   run_sp_descriptors, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_SP_WRITE_DRAIN), "rdp.sp-write-drain",
                   run_sp_write_drain, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_SP_DRAIN_CURSOR), "rdp.sp-drain-cursor",
                   run_sp_drain_cursor, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_SP_WRITE_LOAD_WIDTH), "rdp.sp-write-load-width",
                   run_sp_write_load_width, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_SP_WRITE_QUEUE_ADMISSION), "rdp.sp-write-queue-admission",
                   run_sp_write_queue_admission, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_SP_WRITE_FULL_LOCAL), "rdp.sp-write-full-local",
                   run_sp_write_full_local, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_SP_WRITE_THIRD_OFFER), "rdp.sp-write-third-offer",
                   run_sp_write_third_offer, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_SP_THIRD_ADDRESS), "rdp.sp-third-address",
                   run_sp_third_address, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_SP_OUTGOING_CURSOR), "rdp.sp-outgoing-cursor",
                   run_sp_outgoing_cursor, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_SP_LOCAL_SECOND_END), "rdp.sp-local-second-end",
                   run_sp_local_second_end, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_SP_SECOND_ADDRESS_PHASE), "rdp.sp-second-address-phase",
                   run_sp_second_address_phase, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_SP_VISIBLE_WRITE_PHASE), "rdp.sp-visible-write-phase",
                   run_sp_visible_write_phase, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_SP_OUTGOING_ADDRESS_ISSUE), "rdp.sp-outgoing-address-issue",
                   run_sp_outgoing_address_issue, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_SP_WRITE_LAST_GROUP), "rdp.sp-write-last-group",
                   run_sp_write_last_group, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_SP_WRITE_ISSUE_APERTURE), "rdp.sp-write-issue-aperture",
                   run_sp_write_issue_aperture, .flags = RDP_PUBLICATION_FLAGS),
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_SP_WRITE_SUCCESSOR_LENGTH), "rdp.sp-write-successor-length",
                   run_sp_write_successor_length, .flags = RDP_PUBLICATION_FLAGS),
    {0},
};
