#include "test_policy.h"
#include "probe_capture.h"
#define ZERO_FIRST_STORE
#define ZERO_OVERLONG_GATE 7
#define ZERO_OVERLONG_DEFAULT_ID 2417
#define zero_phase_work accu_dcache_zero_first_store_work
#define PROBE_ID ACCU_DCACHE_ZERO_FIRST_STORE
#define PROBE_WORKSPACE dcache_zero_first_store
#include "dcache_zero_phase.inc"

uint8_t accu_dcache_zero_profile;

static const struct accu_parameter_alias aliases_1473[] = {
    {"scale", &accu_dcache_zero_profile, 1, sizeof accu_dcache_zero_profile},
    {"ring", &accu_dcache_zero_profile, 2, sizeof accu_dcache_zero_profile},
};

static const struct accu_parameter_range ranges_1473[] = {
    {0x1, 0x6, 1, "Dwell / VI"},
    {ZERO_OVERLONG_GATE, ZERO_OVERLONG_GATE, 1, "Horizontal end across line end"},
};

static const struct accu_parameters parameters_1473 = {
    .ranges = ranges_1473,
    .range_count = sizeof ranges_1473 / sizeof *ranges_1473,
    .aliases = aliases_1473,
    .alias_count = 2
};

const struct accu_test_meta accu_meta_1473 = {
    .parameters = &parameters_1473
};

ACCU_TEST_TABLE(accu_dcache_zero_first_store_tests) = {
    ACCU_ON_DEMAND(ACCU_DCACHE_ZERO_FIRST_STORE, "cpu.dcache-zero-first-store", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_1473),
    {ZERO_OVERLONG_DEFAULT_ID, "cpu.dcache-overlong-horizontal-end", test_overlong_default,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {0},
};
