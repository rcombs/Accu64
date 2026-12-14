#define DMA_CROSSING
#define PROBE_ID ACCU_SP_DMA_CROSSING
#define PROBE_WORKSPACE sp_dma_sustained_crossing
#include "sp_dma_sustained.inc"

ACCU_TEST_TABLE(accu_sp_dma_sustained_crossing_tests) = {
    ACCU_ON_DEMAND(ACCU_SP_DMA_CROSSING, "sp.dma-crossing", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
