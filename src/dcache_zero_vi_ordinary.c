#define zero_vi_work accu_dcache_zero_vi_ordinary_zero_vi_work
#define PROBE_ID ACCU_DCACHE_ZERO_VI
#include "dcache_zero_vi.inc"

ACCU_TEST_TABLE(accu_dcache_zero_vi_ordinary_tests) = {
    ACCU_ON_DEMAND(ACCU_DCACHE_ZERO_VI, "cpu.dcache-zero-vi", test),
    {0},
};
