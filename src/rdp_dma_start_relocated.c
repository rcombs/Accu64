#define bootstrap accu_rdp_dma_start_relocated_bootstrap
#define bootstrap_end accu_rdp_dma_start_relocated_bootstrap_end
#define producer accu_rdp_dma_start_relocated_producer
#define producer_end accu_rdp_dma_start_relocated_producer_end
#define RDP_START_RELOCATED
#define PROBE_ID ACCU_RDP_DMA_START_RELOCATED
#define PROBE_WORKSPACE rdp_dma_start_relocated
#include "rdp_dma_start.inc"

ACCU_TEST_TABLE(accu_rdp_dma_start_relocated_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_DMA_START_RELOCATED, "rdp.dma-start-relocated", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
