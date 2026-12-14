#define producer accu_rsp_scalar_imem_dma_producer
#define scalar_load accu_rsp_scalar_imem_dma_scalar_load
#define terminal_loop accu_rsp_scalar_imem_dma_terminal_loop
#define stopped accu_rsp_scalar_imem_dma_stopped
#define producer_end accu_rsp_scalar_imem_dma_producer_end
#define PROBE_ID ACCU_RSP_SCALAR_IMEM_DMA
#define PROBE_WORKSPACE rsp_scalar_imem_dma
#include "rsp_scalar_imem_dma.inc"

ACCU_TEST_TABLE(accu_rsp_scalar_imem_dma_tests) = {
    {ACCU_RSP_SCALAR_IMEM_DMA, "rsp.scalar-imem-dma", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {0},
};
