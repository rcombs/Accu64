#define ACCU64_REFILL_VICTIMS
#define stage_refill_evictions accu_sp_cache_refill_victims_stage_refill_evictions
#define stage_refill_evictions_relative accu_sp_cache_refill_victims_stage_refill_evictions_relative
#define stage_refill_aperture accu_sp_cache_refill_victims_stage_refill_aperture
#define refill_program accu_sp_cache_refill_victims_refill_program
#define refill_program_end accu_sp_cache_refill_victims_refill_program_end
#define refill_program_offer accu_sp_cache_refill_victims_refill_program_offer
#define PROBE_ID ACCU_SP_CACHE_REFILL_VICTIMS
#include "sp_cache_refill.inc"
#include "memory_map.h"
#include "sp_cache_refill_single.inc"

static SV_LATE void victim_profile(struct accu_result *result)
{
    if (accu_memory_map_argument() == ACCU_SP_SINGLE_VICTIM_SCOPE)
        single_victim(result);
    else
        test(result);
}

ACCU_TEST_TABLE(accu_sp_cache_refill_victims_tests) = {
    ACCU_ON_DEMAND(ACCU_SP_CACHE_REFILL_VICTIMS, "sp.cache-refill-victims", victim_profile),
    {0},
};
