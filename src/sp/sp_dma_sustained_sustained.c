#define PROBE_ID ACCU_SP_DMA_SUSTAINED
#define PROBE_WORKSPACE sp_dma_sustained_sustained
#include "sp_dma_sustained.inc"

ACCU_TEST_TABLE(accu_sp_dma_sustained_sustained_tests) = {
    ACCU_ON_DEMAND(ACCU_SP_DMA_SUSTAINED, "sp.dma-sustained", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
