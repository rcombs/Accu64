#define index_order_work accu_dcache_index_order_writeback_work
#define PROBE_ID ACCU_DCACHE_INDEX_ORDER_WRITEBACK
#include "dcache_index_order.inc"

ACCU_TEST_TABLE(accu_dcache_index_order_writeback_tests) = {
    ACCU_ON_DEMAND(ACCU_DCACHE_INDEX_ORDER_WRITEBACK, "cpu.dcache-index-order-writeback", test),
    {0},
};
