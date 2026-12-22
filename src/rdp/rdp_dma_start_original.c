#include "test_policy.h"
#define bootstrap accu_rdp_dma_start_original_bootstrap
#define bootstrap_end accu_rdp_dma_start_original_bootstrap_end
#define producer accu_rdp_dma_start_original_producer
#define producer_end accu_rdp_dma_start_original_producer_end
#define PROBE_ID ACCU_RDP_DMA_START
#define PROBE_WORKSPACE rdp_dma_start_original
#include "rdp_dma_start.inc"
#include "rdp_dma_suffix.inc"

void accu_rdp_dma_start_default(struct accu_result *) __attribute__((alias("start_profile")));
void accu_rdp_dma_start_profiles(struct accu_result *);

static const struct accu_parameter_range ranges_1434[] = {
    {0x1, 0x6, 1, "DMA suffix"},
    {0x4, 0x24, 4, "Scope"},
    {0x28, 0x2c, 4, "Scope"},
    {0x30, 0x34, 4, "Scope"},
    {ACCU_DMA_START_CLOSE_APERTURE, ACCU_DMA_START_CLOSE_APERTURE, 1, "Scanout close aperture"},
    {ACCU_WIDE_AI_RESERVE_SCOPE, ACCU_WIDE_AI_RESERVE_SCOPE, 1, "AI queued reserve at a matched refill"},
};

static const struct accu_parameters parameters_1434 = {
    .ranges = ranges_1434,
    .range_count = sizeof ranges_1434 / sizeof *ranges_1434
};

const struct accu_test_meta accu_meta_1434 = {
    .parameters = &parameters_1434
};

ACCU_TEST_TABLE(accu_rdp_dma_start_original_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_DMA_START, "rdp.dma-start", accu_rdp_dma_start_profiles, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_1434),
    {0},
};
