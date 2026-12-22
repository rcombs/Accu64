#define IFETCH_ROW48
#define measure_row13 accu_ifetch_row48_measure_row13
#define row13_hot accu_ifetch_row48_row13_hot
#define row13_hot_end accu_ifetch_row48_row13_hot_end
#define opcode_row13 accu_ifetch_row48_opcode_row13
#define opcode_row13_end accu_ifetch_row48_opcode_row13_end
#define PROBE_ID ACCU_IFETCH_ROW48
#include "ifetch_opcode_row.inc"

ACCU_TEST_TABLE(accu_ifetch_row48_tests) = {
    ACCU_ON_DEMAND(ACCU_IFETCH_ROW48, "cpu.ifetch-uncached-row48", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
