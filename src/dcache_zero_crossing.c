#define ZERO_CROSSING
#define zero_phase_work accu_dcache_zero_crossing_work
#define PROBE_ID ACCU_DCACHE_ZERO_CROSSING
#define PROBE_WORKSPACE dcache_zero_crossing
#include "dcache_zero_phase.inc"

ACCU_TEST_TABLE(accu_dcache_zero_crossing_tests) = {
    ACCU_ON_DEMAND(ACCU_DCACHE_ZERO_CROSSING, "cpu.dcache-zero-crossing", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
