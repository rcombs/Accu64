#define PROBE_ID ACCU_RDP_LOADTILE_FOUR_FRONT
#define PROBE_WORKSPACE rdp_loadtile_width_four_front
#define PROBE_CASE 2
#include "rdp_loadtile_width.inc"

ACCU_TEST_TABLE(accu_rdp_loadtile_width_four_front_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_LOADTILE_FOUR_FRONT, "rdp.loadtile-four-front", test),
    {0},
};
