#define PROBE_ID ACCU_RDP_LOADTILE_FOUR_FRONT
#define PROBE_WORKSPACE rdp_loadtile_width_four_front
#define PROBE_CASE 2
#include "rdp_loadtile_width.inc"

ACCU_TEST_TABLE(accu_rdp_loadtile_width_four_front_tests) = {
    {ACCU_RDP_LOADTILE_FOUR_FRONT, "rdp.loadtile-four-front", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {0},
};
