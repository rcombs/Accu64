#define mi_init_probe accu_mi_init_mode_mi_init_probe
#define mi_init_probe_end accu_mi_init_mode_mi_init_probe_end
#define PROBE_ID ACCU_MI_INIT_MODE
#define PROBE_WORKSPACE mi_init_mode
#include "mi_init_mode.inc"

ACCU_TEST_TABLE(accu_mi_init_mode_tests) = {
    {ACCU_MI_INIT_MODE, "mi.init-mode", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {0},
};
