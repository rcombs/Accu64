#include "test_policy.h"
#include "probe_capture.h"
#include "rdp_second_yield_textured.inc"

void accu_rdp_second_yield_textured_core(struct accu_result *) __attribute__((alias("test")));
void accu_rdp_second_yield_textured_scopes(struct accu_result *);

bool accu_rdp_textured_z_modes;

static const struct accu_parameter_alias aliases_1477[] = {
    {"z-mode", &accu_rdp_textured_z_modes, 1, sizeof accu_rdp_textured_z_modes},
};

static const struct accu_parameter_range ranges_1477[] = {
    {0x4, 0x8, 4, "Scope"},
};

static const struct accu_parameters parameters_1477 = {
    .ranges = ranges_1477,
    .range_count = 1,
    .aliases = aliases_1477,
    .alias_count = 1
};

const struct accu_test_meta accu_meta_1477 = {
    .parameters = &parameters_1477
};

ACCU_TEST_TABLE(accu_rdp_second_yield_textured_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_SECOND_YIELD_TEXTURED, "rdp.second-yield-textured", accu_rdp_second_yield_textured_scopes, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_1477),
    {0},
};
