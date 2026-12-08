#define PROBE_ID ACCU_RDP_LOADTILE_FOUR_BACK
#define PROBE_WORKSPACE rdp_loadtile_width_four_back
#define PROBE_CASE 3
#include "rdp_loadtile_width.inc"

ACCU_TEST_TABLE(accu_rdp_loadtile_width_four_back_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_LOADTILE_FOUR_BACK, "rdp.loadtile-four-back", test),
    {0},
};
