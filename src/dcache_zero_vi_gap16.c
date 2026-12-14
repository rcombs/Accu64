#define zero_vi_work accu_dcache_zero_vi_gap16_zero_vi_work
#define DCACHE_ZERO_FIRST8_GAP 16
#define PROBE_ID ACCU_DCACHE_ZERO_VI_GAP16
#include "dcache_zero_vi.inc"

ACCU_TEST_TABLE(accu_dcache_zero_vi_gap16_tests) = {
    ACCU_ON_DEMAND(ACCU_DCACHE_ZERO_VI_GAP16, "cpu.dcache-zero-vi.gap16", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
