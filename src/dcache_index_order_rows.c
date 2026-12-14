#define ACCU64_INDEX_ROWS
#define index_order_work accu_dcache_index_order_rows_work
#define PROBE_ID ACCU_DCACHE_INDEX_ORDER_ROWS
#include "dcache_index_order.inc"

ACCU_TEST_TABLE(accu_dcache_index_order_rows_tests) = {
    ACCU_ON_DEMAND(ACCU_DCACHE_INDEX_ORDER_ROWS, "cpu.dcache-index-order-rows", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
