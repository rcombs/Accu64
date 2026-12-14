#define zero_vi_work accu_dcache_zero_vi_gap0_zero_vi_work
#define DCACHE_ZERO_FIRST8_GAP 0
#define PROBE_ID ACCU_DCACHE_ZERO_VI_GAP0
#include "dcache_zero_vi.inc"

ACCU_TEST_TABLE(accu_dcache_zero_vi_gap0_tests) = {
    ACCU_ON_DEMAND(ACCU_DCACHE_ZERO_VI_GAP0, "cpu.dcache-zero-vi.gap0", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
