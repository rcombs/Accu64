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

ACCU_TEST_TABLE(accu_rdp_dma_start_original_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_DMA_START, "rdp.dma-start", accu_rdp_dma_start_profiles),
    {0},
};
