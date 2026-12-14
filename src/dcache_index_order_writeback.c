#include "test_policy.h"
#include "probe_capture.h"
#define index_order_work accu_dcache_index_order_writeback_work
#define PROBE_ID ACCU_DCACHE_INDEX_ORDER_WRITEBACK
#include "dcache_index_order.inc"

bool accu_index_writeback_paired;

bool accu_index_writeback_rsp;

static const struct accu_parameter_alias aliases_1468[] = {
    {"paired", &accu_index_writeback_paired, 1, sizeof accu_index_writeback_paired},
    {"rsp", &accu_index_writeback_rsp, 1, sizeof accu_index_writeback_rsp},
};

static const struct accu_parameter_range ranges_1468[] = {
    {0x10, 0x14, 4, "Scope"},
};

static const struct accu_parameters parameters_1468 = {
    .ranges = ranges_1468,
    .range_count = 1,
    .aliases = aliases_1468,
    .alias_count = 2
};

const struct accu_test_meta accu_meta_1468 = {
    .parameters = &parameters_1468
};

ACCU_TEST_TABLE(accu_dcache_index_order_writeback_tests) = {
    ACCU_ON_DEMAND(ACCU_DCACHE_INDEX_ORDER_WRITEBACK, "cpu.dcache-index-order-writeback", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_1468),
    {0},
};
