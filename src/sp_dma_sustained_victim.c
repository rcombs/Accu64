#define DMA_VICTIM
#define PROBE_ID ACCU_SP_DMA_CACHE_VICTIM
#define PROBE_WORKSPACE sp_dma_sustained_victim
#include "sp_dma_sustained.inc"

ACCU_TEST_TABLE(accu_sp_dma_sustained_victim_tests) = {
    ACCU_ON_DEMAND(ACCU_SP_DMA_CACHE_VICTIM, "sp.dma-cache-victim", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
