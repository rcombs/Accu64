#define PROBE_ID ACCU_RDP_LOADTILE_REVERSED
#define PROBE_WORKSPACE rdp_loadtile_tmem_reversed
#define ACCU64_LOADTILE_REVERSED_T
#include "rdp_loadtile_tmem.inc"

ACCU_TEST_TABLE(accu_rdp_loadtile_tmem_reversed_tests) = {
    {ACCU_RDP_LOADTILE_REVERSED, "rdp.loadtile-reversed-t", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {0},
};
