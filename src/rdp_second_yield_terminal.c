#include "test_policy.h"
#define producer accu_rdp_second_yield_terminal_producer
#define producer_end accu_rdp_second_yield_terminal_producer_end
#define audio_entry accu_rdp_second_yield_terminal_audio_entry
#define audio_return accu_rdp_second_yield_terminal_audio_return
#define yield_first accu_rdp_second_yield_terminal_yield_first
#define yield_second accu_rdp_second_yield_terminal_yield_second
#define graphics_return accu_rdp_second_yield_terminal_graphics_return
#define ACCU64_TERMINAL_PUBLICATION
#define ACCU64_PUBLICATION_DISPATCH
#define PROBE_ID ACCU_RDP_SECOND_YIELD_PUBLICATION
#define PROBE_WORKSPACE rdp_second_yield_ordinary
#include "rdp_second_yield.inc"

#include "memory_map.h"

void accu_rdp_second_yield_cadence(struct accu_result *);
void accu_rdp_publication_dispatch(struct accu_result *);
__attribute__((noinline, section(".text.accu64.after_timing.rdp_publication_select")))
void accu_rdp_publication_legacy(struct accu_result *result)
{
    if (accu_test_argument() == ACCU_RDP_PUBLICATION_CADENCE)
        accu_rdp_second_yield_cadence(result);
    else
        test(result);
}

static const struct accu_parameter_range ranges_1510[] = {
    {1, ACCU_RDP_PUBLICATION_LOADBLOCK_CLOCK, 1, "Publication"},
    {ACCU_RDP_PUBLICATION_LOADBLOCK_LIVE_BEAM, ACCU_RDP_PUBLICATION_LOADBLOCK_LIVE_BEAM, 1, "LoadBlock live beam"},
    {ACCU_RDP_PUBLICATION_LOADBLOCK_INTAKE, ACCU_RDP_PUBLICATION_LOADBLOCK_INTAKE, 1, "LoadBlock intake"},
    {ACCU_RDP_PUBLICATION_CPU_COVERAGE_RESTORE, ACCU_RDP_PUBLICATION_CPU_COVERAGE_RESTORE, 1, "CPU coverage restore"},
    {ACCU_RDP_PUBLICATION_IA16_INTAKE, ACCU_RDP_PUBLICATION_IA16_INTAKE, 1, "IA16 DXT-512"},
    {ACCU_RDP_PUBLICATION_NO_Z_CONTENTION, ACCU_RDP_PUBLICATION_NO_Z_CONTENTION, 1, "No-Z CPU reads"},
    {ACCU_RDP_PUBLICATION_NO_Z_PAGES, ACCU_RDP_PUBLICATION_NO_Z_PAGES, 1, "No-Z RDRAM pages"},
    {ACCU_RDP_PUBLICATION_NO_Z_WIDTH, ACCU_RDP_PUBLICATION_NO_Z_WIDTH, 1, "No-Z read width"},
    {ACCU_RDP_PUBLICATION_CACHE_PRESSURE, ACCU_RDP_PUBLICATION_CACHE_PRESSURE, 1, "Cached CPU pressure"},
    {ACCU_RDP_PUBLICATION_TRIANGLE_PIPELINE, ACCU_RDP_PUBLICATION_TRIANGLE_PIPELINE, 1, "Triangle startup/drain"},
    {ACCU_RDP_PUBLICATION_ISOLATED_FILL, ACCU_RDP_PUBLICATION_ISOLATED_FILL, 1, "Isolated CPU fills"},
    {ACCU_RDP_PUBLICATION_TERMINAL_BURST, ACCU_RDP_PUBLICATION_TERMINAL_BURST, 1, "Terminal END phase"},
    {ACCU_RDP_PUBLICATION_SHORT_DEPTH, ACCU_RDP_PUBLICATION_SHORT_DEPTH, 1, "Short depth slopes"},
    {ACCU_RDP_PUBLICATION_DENSE_FILL, ACCU_RDP_PUBLICATION_DENSE_FILL, 1, "Dense CPU fills"},
    {ACCU_RDP_PUBLICATION_DEPTH_WIDTH, ACCU_RDP_PUBLICATION_DEPTH_WIDTH, 1, "Depth span widths"},
    {ACCU_RDP_PUBLICATION_HORIZONTAL_REFILL, ACCU_RDP_PUBLICATION_HORIZONTAL_REFILL, 1, "Horizontal refill phase"},
    {ACCU_RDP_PUBLICATION_POPULATED_TILE_PAIRS, ACCU_RDP_PUBLICATION_POPULATED_TILE_PAIRS, 1, "Populated 0E tile pairs"},
    {ACCU_RDP_PUBLICATION_LOADBLOCK_PAGE_OFFSETS, ACCU_RDP_PUBLICATION_LOADBLOCK_PAGE_OFFSETS, 1, "LoadBlock page offsets"},
    {ACCU_RDP_PUBLICATION_SUSTAINED_RSP, ACCU_RDP_PUBLICATION_SUSTAINED_RSP, 1, "Sustained RSP with CPU and raster"},
    {ACCU_RDP_PUBLICATION_SP_DESCRIPTORS, ACCU_RDP_PUBLICATION_SP_DESCRIPTORS, 1, "Sustained SP descriptors"},
    {ACCU_RDP_PUBLICATION_NO_Z_CREDIT, ACCU_RDP_PUBLICATION_NO_Z_CREDIT, 1, "No-Z color and command credit"},
    {ACCU_RDP_PUBLICATION_LOADBLOCK_RECURRENCE, ACCU_RDP_PUBLICATION_LOADBLOCK_RECURRENCE, 1, "LoadBlock recurrence"},
    {ACCU_RDP_PUBLICATION_SP_WRITE_DRAIN, ACCU_RDP_PUBLICATION_SP_WRITE_DRAIN, 1, "SP write parcel drain"},
    {ACCU_RDP_PUBLICATION_LOADSYNC_SERVICE, ACCU_RDP_PUBLICATION_LOADSYNC_SERVICE, 1, "LoadSync service"},
    {ACCU_RDP_PUBLICATION_NO_Z_TALL_CREDIT, ACCU_RDP_PUBLICATION_NO_Z_TALL_CREDIT, 1, "No-Z tall successor credit"},
    {ACCU_RDP_PUBLICATION_NO_Z_HORIZONTAL_CREDIT, ACCU_RDP_PUBLICATION_NO_Z_HORIZONTAL_CREDIT, 1, "No-Z successor phase"},
    {ACCU_RDP_PUBLICATION_SP_DRAIN_CURSOR, ACCU_RDP_PUBLICATION_SP_DRAIN_CURSOR, 1, "SP write drain and cursor"},
    {ACCU_RDP_PUBLICATION_NO_Z_FREEZE, ACCU_RDP_PUBLICATION_NO_Z_FREEZE, 1, "No-Z freeze publication"},
    {ACCU_RDP_PUBLICATION_SPAN_BUFFER_COHERENCY, ACCU_RDP_PUBLICATION_SPAN_BUFFER_COHERENCY, 1, "Span buffer coherency"},
    {ACCU_RDP_PUBLICATION_FIXED_SPAN_LENGTH, ACCU_RDP_PUBLICATION_FIXED_SPAN_LENGTH, 1, "No-Z fixed span length"},
    {ACCU_RDP_PUBLICATION_SP_PARCEL_REFILL, ACCU_RDP_PUBLICATION_SP_PARCEL_REFILL, 1, "One CPU refill vs SP parcel"},
    {ACCU_RDP_PUBLICATION_SP_PARCEL_HORIZONTAL, ACCU_RDP_PUBLICATION_SP_PARCEL_HORIZONTAL, 1, "SP parcel horizontal phase"},
    {ACCU_RDP_PUBLICATION_SP_WRITE_LOAD_WIDTH, ACCU_RDP_PUBLICATION_SP_WRITE_LOAD_WIDTH, 1, "SP write vs uncached LD and LW"},
    {ACCU_RDP_PUBLICATION_SP_PARCEL_LENGTH, ACCU_RDP_PUBLICATION_SP_PARCEL_LENGTH, 1, "SP parcel length and VI phase"},
    {ACCU_RDP_PUBLICATION_SP_WRITE_QUEUE_ADMISSION, ACCU_RDP_PUBLICATION_SP_WRITE_QUEUE_ADMISSION, 1, "SP queued write admission"},
    {ACCU_RDP_PUBLICATION_MIXED_TILE_PAIRS, ACCU_RDP_PUBLICATION_MIXED_TILE_PAIRS, 1, "Blank tile pairs with mixed SP"},
    {ACCU_RDP_PUBLICATION_SP_CPU_PRESSURE, ACCU_RDP_PUBLICATION_SP_CPU_PRESSURE, 1, "SP service under CPU refills"},
    {ACCU_RDP_PUBLICATION_SP_ROW_WIDTH, ACCU_RDP_PUBLICATION_SP_ROW_WIDTH, 1, "SP row widths and BUSY phase"},
    {ACCU_RDP_PUBLICATION_SP_WRITE_FULL_LOCAL, ACCU_RDP_PUBLICATION_SP_WRITE_FULL_LOCAL, 1, "SP-local write FULL and BUSY"},
    {ACCU_RDP_PUBLICATION_SP_ROW_PAGE_ORDER, ACCU_RDP_PUBLICATION_SP_ROW_PAGE_ORDER, 1, "Closed SP row page order"},
    {ACCU_RDP_PUBLICATION_SP_WRITE_THIRD_OFFER, ACCU_RDP_PUBLICATION_SP_WRITE_THIRD_OFFER, 1, "Third SP write admission"},
    {ACCU_RDP_PUBLICATION_SP_INSTRUCTION_MISS, ACCU_RDP_PUBLICATION_SP_INSTRUCTION_MISS, 1, "One CPU instruction miss vs SP parcel"},
    {ACCU_RDP_PUBLICATION_SP_LINE_EDGE, ACCU_RDP_PUBLICATION_SP_LINE_EDGE, 1, "SP row widths at the VI line edge"},
    {ACCU_RDP_PUBLICATION_SP_THIRD_ADDRESS, ACCU_RDP_PUBLICATION_SP_THIRD_ADDRESS, 1, "Third SP address-write order"},
    {ACCU_RDP_PUBLICATION_SP_INSTRUCTION_EDGE, ACCU_RDP_PUBLICATION_SP_INSTRUCTION_EDGE, 1, "Instruction refill at SP parcel edges"},
    {ACCU_RDP_PUBLICATION_SP_LOCAL_TAP, ACCU_RDP_PUBLICATION_SP_LOCAL_TAP, 1, "SP BUSY and DMEM tap timing"},
    {ACCU_RDP_PUBLICATION_SP_OUTGOING_CURSOR, ACCU_RDP_PUBLICATION_SP_OUTGOING_CURSOR, 1, "Outgoing SP local cursor"},
    {ACCU_RDP_PUBLICATION_HORIZONTAL_REFILL_ROW, ACCU_RDP_PUBLICATION_HORIZONTAL_REFILL_ROW, 1, "Refill row and horizontal end"},
    {ACCU_RDP_PUBLICATION_SP_TAP_EDGES, ACCU_RDP_PUBLICATION_SP_TAP_EDGES, 1, "SP local read timing edges"},
    {ACCU_RDP_PUBLICATION_HORIZONTAL_REFILL_PREFIX, ACCU_RDP_PUBLICATION_HORIZONTAL_REFILL_PREFIX, 1, "Horizontal refill train prefixes"},
    {ACCU_RDP_PUBLICATION_SP_LOCAL_SECOND_END, ACCU_RDP_PUBLICATION_SP_LOCAL_SECOND_END, 1, "Outgoing SP second cursor end"},
    {ACCU_RDP_PUBLICATION_UNCACHED_PRIOR_ROW, ACCU_RDP_PUBLICATION_UNCACHED_PRIOR_ROW, 1, "Uncached predecessor row"},
    {ACCU_RDP_PUBLICATION_SP_LOCAL_BEAT_PHASE, ACCU_RDP_PUBLICATION_SP_LOCAL_BEAT_PHASE, 1, "SP local reads at later parcels"},
};

static const struct accu_parameters parameters_1510 = {
    .ranges = ranges_1510,
    .range_count = sizeof ranges_1510 / sizeof *ranges_1510
};

const struct accu_test_meta accu_meta_1510 = {
    .parameters = &parameters_1510
};

ACCU_TEST_TABLE(accu_rdp_second_yield_terminal_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_SECOND_YIELD_PUBLICATION, "rdp.second-yield-publication", accu_rdp_publication_dispatch, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_1510),
    {0},
};
