#define ZERO_FIRST_STORE
#define zero_phase_work accu_dcache_zero_first_store_work
#define PROBE_ID ACCU_DCACHE_ZERO_FIRST_STORE
#define PROBE_WORKSPACE dcache_zero_first_store
#include "dcache_zero_phase.inc"

ACCU_TEST_TABLE(accu_dcache_zero_first_store_tests) = {
    ACCU_ON_DEMAND(ACCU_DCACHE_ZERO_FIRST_STORE, "cpu.dcache-zero-first-store", test),
    {0},
};
