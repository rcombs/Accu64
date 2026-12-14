#include "test_policy.h"
#define ABSENT_SPACING
#define absent_start accu_sp_rdram_absent_spacing_start
#define absent_spaced accu_sp_rdram_absent_spacing_spaced
#define absent_load_slot accu_sp_rdram_absent_spacing_load_slot
#define absent_end accu_sp_rdram_absent_spacing_end
#define PROBE_ID ACCU_SP_RDRAM_ABSENT_SPACING
#include "sp_rdram_absent.inc"

void accu_sp_absent_spacing_profile(struct accu_result *result);

/* A separate dispatcher keeps this qualified body's call graph and slots. */
__attribute__((section(".rodata.accu64.after_scopes.final.sp_absent_spacing")))
void (*const accu_sp_absent_spacing_legacy)(struct accu_result *) = test;

static const struct accu_parameter_range ranges_1494[] = {
    {0x1, 0x8, 1, "Absent spacing"},
};

static const struct accu_parameters parameters_1494 = {
    .ranges = ranges_1494,
    .range_count = 1
};

const struct accu_test_meta accu_meta_1494 = {
    .parameters = &parameters_1494
};

ACCU_TEST_TABLE(accu_sp_rdram_absent_spacing_tests) = {
    ACCU_ON_DEMAND(ACCU_SP_RDRAM_ABSENT_SPACING, "sp.rdram-absent-spacing", accu_sp_absent_spacing_profile, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_1494),
    {0},
};
