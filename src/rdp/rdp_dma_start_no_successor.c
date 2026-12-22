#define bootstrap accu_rdp_dma_start_no_successor_bootstrap
#define bootstrap_end accu_rdp_dma_start_no_successor_bootstrap_end
#define producer accu_rdp_dma_start_no_successor_producer
#define producer_end accu_rdp_dma_start_no_successor_producer_end
#define RDP_START_RELOCATED
#define RDP_START_NO_SUCCESSOR
#define PROBE_ID ACCU_RDP_DMA_START_NO_SUCCESSOR
#define PROBE_WORKSPACE rdp_dma_start_no_successor
#include "rdp_dma_start.inc"

ACCU_TEST_TABLE(accu_rdp_dma_start_no_successor_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_DMA_START_NO_SUCCESSOR, "rdp.dma-start-no-successor", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
