#define zero_phase_work accu_dcache_zero_ordinary_work
#define PROBE_ID ACCU_DCACHE_ZERO_PHASE
#define PROBE_WORKSPACE dcache_zero_phase
#include "dcache_zero_phase.inc"

ACCU_TEST_TABLE(accu_dcache_zero_phase_tests) = {
    ACCU_ON_DEMAND(ACCU_DCACHE_ZERO_PHASE, "cpu.dcache-zero-phase", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
