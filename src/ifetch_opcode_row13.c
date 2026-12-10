#define measure_row13 accu_ifetch_row13_measure_row13
#define row13_hot accu_ifetch_row13_row13_hot
#define row13_hot_end accu_ifetch_row13_row13_hot_end
#define opcode_row13 accu_ifetch_row13_opcode_row13
#define opcode_row13_end accu_ifetch_row13_opcode_row13_end
#define PROBE_ID ACCU_IFETCH_ROW13
#define ROW13_LEGACY_LINKAGE static __attribute__((noinline))
#include "ifetch_opcode_row.inc"

#include "memory_map.h"

void accu_ifetch_row13_late(struct accu_result *result);

static __attribute__((noipa, section(".text.accu64.after_scopes.row13_select")))
void row13_profile(struct accu_result *result)
{
    if (accu_memory_map_argument() == ACCU_IFETCH_ROW13_LATE_SCOPE)
        accu_ifetch_row13_late(result);
    else
        test(result);
}

ACCU_TEST_TABLE(accu_ifetch_row13_tests) = {
    ACCU_ON_DEMAND(ACCU_IFETCH_ROW13, "cpu.ifetch-uncached-row13", row13_profile),
    {0},
};
