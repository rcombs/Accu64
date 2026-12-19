#include "test_policy.h"
#include "probe_capture.h"
#define PROBE_WORKSPACE rdp_pending_wrap
#include "rdp_pending_wrap.inc"

static void test_early(struct accu_result *result)
{
    test(result, false);
}

static void test_late(struct accu_result *result)
{
    test(result, true);
}

static const struct accu_parameter_alias aliases_1431[] = {
    {"conflict", &accu_pending_wrap_profile, 1, sizeof accu_pending_wrap_profile},
    {"disjoint", &accu_pending_wrap_profile, 2, sizeof accu_pending_wrap_profile},
};

static const struct accu_parameter_range ranges_1431[] = {
    {0x20, 0x30, 4, "Scope"},
    {RPW_FIXED_OBSERVER, RPW_FIXED_OBSERVER, 1, "Fixed 192-Count observer"},
};

static const struct accu_parameters parameters_1431 = {
    .ranges = ranges_1431,
    .range_count = sizeof ranges_1431 / sizeof *ranges_1431,
    .aliases = aliases_1431,
    .alias_count = 2
};

const struct accu_test_meta accu_meta_1431 = {
    .parameters = &parameters_1431
};

ACCU_TEST_TABLE(accu_rdp_pending_wrap_tests) = {
    {ACCU_RDP_PENDING_WRAP, "rdp.pending-wrap", test_early, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_1431},
    ACCU_ON_DEMAND(ACCU_RDP_PENDING_WRAP_LATE, "rdp.pending-wrap-late-poll", test_late, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
