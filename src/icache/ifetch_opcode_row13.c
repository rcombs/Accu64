#include "test_policy.h"
#define measure_row13 accu_ifetch_row13_measure_row13
#define row13_hot accu_ifetch_row13_row13_hot
#define row13_hot_end accu_ifetch_row13_row13_hot_end
#define opcode_row13 accu_ifetch_row13_opcode_row13
#define opcode_row13_end accu_ifetch_row13_opcode_row13_end
#define PROBE_ID ACCU_IFETCH_ROW13
#define ROW13_LEGACY_LINKAGE static __attribute__((noinline))
#include "ifetch_opcode_row.inc"

#include "memory/memory_map.h"

void accu_ifetch_row13_late(struct accu_result *result);

static __attribute__((noipa, section(".text.accu64.after_scopes.row13_select")))
void row13_profile(struct accu_result *result)
{
    if (accu_test_argument() == ACCU_IFETCH_ROW13_LATE_SCOPE)
        accu_ifetch_row13_late(result);
    else
        test(result);
}

static const struct accu_parameter_range ranges_1458[] = {
    {0x4, 0x4, 4, "Scope"},
};

static const struct accu_parameters parameters_1458 = {
    .ranges = ranges_1458,
    .range_count = 1
};

const struct accu_test_meta accu_meta_1458 = {
    .parameters = &parameters_1458
};

ACCU_TEST_TABLE(accu_ifetch_row13_tests) = {
    ACCU_ON_DEMAND(ACCU_IFETCH_ROW13, "cpu.ifetch-uncached-row13", row13_profile, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_1458),
    {0},
};
