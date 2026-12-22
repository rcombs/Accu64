#define ZERO_ORIGIN
#define zero_phase_work accu_dcache_zero_ordinary_work
#define PROBE_ID ACCU_DCACHE_ZERO_ORIGIN
#define PROBE_WORKSPACE dcache_zero_origin
#include "dcache_zero_phase.inc"

ACCU_TEST_TABLE(accu_dcache_zero_origin_tests) = {
    ACCU_ON_DEMAND(ACCU_DCACHE_ZERO_ORIGIN, "cpu.dcache-zero-origin", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
