#define producer accu_sp_fifo_address_producer
#define producer_end accu_sp_fifo_address_producer_end
#define PROBE_ID ACCU_SP_FIFO_ADDRESS
#define PROBE_WORKSPACE sp_fifo_address
#include "sp_fifo_address.inc"

ACCU_TEST_TABLE(accu_sp_fifo_address_tests) = {
    {ACCU_SP_FIFO_ADDRESS, "sp.fifo-address", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {0},
};
