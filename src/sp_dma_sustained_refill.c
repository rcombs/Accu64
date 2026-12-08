#define DMA_REFILL
#define PROBE_ID ACCU_SP_DMA_CACHE_REFILL
#define PROBE_WORKSPACE sp_dma_sustained_refill
#include "sp_dma_sustained.inc"

ACCU_TEST_TABLE(accu_sp_dma_sustained_refill_tests) = {
    ACCU_ON_DEMAND(ACCU_SP_DMA_CACHE_REFILL, "sp.dma-cache-refill", test),
    {0},
};
