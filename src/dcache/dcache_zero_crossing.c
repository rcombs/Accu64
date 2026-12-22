#define ZERO_CROSSING
#define zero_phase_work accu_dcache_zero_crossing_work
#define PROBE_ID ACCU_DCACHE_ZERO_CROSSING
#define PROBE_WORKSPACE dcache_zero_crossing
#include "dcache_zero_phase.inc"
#include "test_policy.h"

extern void accu_dcache_store_scanline(struct accu_result *);

static void crossing_select(struct accu_result *result)
{
    if (accu_test_argument() == 1)
        accu_dcache_store_scanline(result);
    else
        test(result);
}

static const struct accu_parameter_range crossing_ranges[] = {
    {1, 1, 1, "Word-store scanline crossing"},
};
static const struct accu_parameters crossing_parameters = {
    .ranges = crossing_ranges, .range_count = sizeof crossing_ranges / sizeof *crossing_ranges,
};
const struct accu_test_meta accu_meta_1474 = {.parameters = &crossing_parameters};

ACCU_TEST_TABLE(accu_dcache_zero_crossing_tests) = {
    ACCU_ON_DEMAND(ACCU_DCACHE_ZERO_CROSSING, "cpu.dcache-zero-crossing", crossing_select,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_1474),
    {0},
};
