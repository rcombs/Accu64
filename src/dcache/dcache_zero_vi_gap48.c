#define zero_vi_work accu_dcache_zero_vi_gap48_zero_vi_work
#define DCACHE_ZERO_FIRST8_GAP 48
#define PROBE_ID ACCU_DCACHE_ZERO_VI_GAP48
#include "dcache_zero_vi.inc"

ACCU_TEST_TABLE(accu_dcache_zero_vi_gap48_tests) = {
    ACCU_ON_DEMAND(ACCU_DCACHE_ZERO_VI_GAP48, "cpu.dcache-zero-vi.gap48", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
