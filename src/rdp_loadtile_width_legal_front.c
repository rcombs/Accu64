#define PROBE_ID ACCU_RDP_LOADTILE_LEGAL_FRONT
#define PROBE_WORKSPACE rdp_loadtile_width_legal_front
#define PROBE_CASE 0
#include "rdp_loadtile_width.inc"

ACCU_TEST_TABLE(accu_rdp_loadtile_width_legal_front_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_LOADTILE_LEGAL_FRONT, "rdp.loadtile-legal-front", test),
    {0},
};
