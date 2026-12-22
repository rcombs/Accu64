#define stage_refill_evictions accu_sp_cache_refill_stage_refill_evictions
#define stage_refill_evictions_relative accu_sp_cache_refill_stage_refill_evictions_relative
#define stage_refill_aperture accu_sp_cache_refill_stage_refill_aperture
#define refill_program accu_sp_cache_refill_refill_program
#define refill_program_end accu_sp_cache_refill_refill_program_end
#define refill_program_offer accu_sp_cache_refill_refill_program_offer
#define PROBE_ID ACCU_SP_CACHE_REFILL
#include "sp_cache_refill.inc"

ACCU_TEST_TABLE(accu_sp_cache_refill_tests) = {
    ACCU_EXPANSION_TEST(ACCU_SP_CACHE_REFILL, "sp.cache-refill", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
