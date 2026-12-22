#include "test_policy.h"
#define ACCU64_REFILL_VICTIMS
#define stage_refill_evictions accu_sp_cache_refill_victims_stage_refill_evictions
#define stage_refill_evictions_relative accu_sp_cache_refill_victims_stage_refill_evictions_relative
#define stage_refill_aperture accu_sp_cache_refill_victims_stage_refill_aperture
#define refill_program accu_sp_cache_refill_victims_refill_program
#define refill_program_end accu_sp_cache_refill_victims_refill_program_end
#define refill_program_offer accu_sp_cache_refill_victims_refill_program_offer
#define PROBE_ID ACCU_SP_CACHE_REFILL_VICTIMS
#include "sp_cache_refill.inc"
#include "memory/memory_map.h"
#include "sp_cache_refill_single.inc"
#include "sp_read_victims_refresh.inc"
#include "sp_inpage_read_visibility.inc"


/* The single-victim case lives in sp_cache_refill_single.inc. Other selections
 * use the shared refill probe built with ACCU64_REFILL_VICTIMS. */
static SV_LATE void victim_profile(struct accu_result *result)
{
    if (accu_test_argument() == ACCU_SP_SINGLE_VICTIM_SCOPE)
        single_victim(result);
    else
        test(result);
}

static const struct accu_parameter_range ranges_1498[] = {
    {0x4, 0x4, 4, "Scope"},
};

static const struct accu_parameters parameters_1498 = {
    .ranges = ranges_1498,
    .range_count = 1
};

const struct accu_test_meta accu_meta_1498 = {
    .parameters = &parameters_1498
};

ACCU_TEST_TABLE(accu_sp_cache_refill_victims_tests) = {
    ACCU_ON_DEMAND(ACCU_SP_CACHE_REFILL_VICTIMS, "sp.cache-refill-victims", victim_profile, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_1498),
    {BVR_ID, "sp.read-victims-refresh-phase (Count)", bvr_test, .expansion = 1,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2474},
    {BRV_ID, "sp.inpage-read-visibility (RSP slots)", brv_test, .expansion = 1,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2481},

    {0},
};
