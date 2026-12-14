#define ACCU64_REFILL_APERTURE
#define stage_refill_evictions accu_sp_cache_refill_aperture_stage_refill_evictions
#define stage_refill_evictions_relative accu_sp_cache_refill_aperture_stage_refill_evictions_relative
#define stage_refill_aperture accu_sp_cache_refill_aperture_stage_refill_aperture
#define refill_program accu_sp_cache_refill_aperture_refill_program
#define refill_program_end accu_sp_cache_refill_aperture_refill_program_end
#define refill_program_offer accu_sp_cache_refill_aperture_refill_program_offer
#define PROBE_ID ACCU_SP_CACHE_REFILL_APERTURE
#include "sp_cache_refill.inc"

ACCU_TEST_TABLE(accu_sp_cache_refill_aperture_tests) = {
    ACCU_ON_DEMAND(ACCU_SP_CACHE_REFILL_APERTURE, "sp.cache-refill-aperture", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
