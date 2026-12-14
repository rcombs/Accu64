#define index_vi_work accu_dcache_index_vi_index_vi_work
#define PROBE_ID ACCU_DCACHE_INDEX_VI
#define PROBE_WORKSPACE dcache_index_vi
#include "dcache_index_vi.inc"

ACCU_TEST_TABLE(accu_dcache_index_vi_tests) = {
    ACCU_ON_DEMAND(ACCU_DCACHE_INDEX_VI, "cpu.dcache-index-vi", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
