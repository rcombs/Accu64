#define PROBE_ID ACCU_RDP_LOADTILE_LEGAL_BACK
#define PROBE_WORKSPACE rdp_loadtile_width_legal_back
#define PROBE_CASE 1
#include "rdp_loadtile_width.inc"

ACCU_TEST_TABLE(accu_rdp_loadtile_width_legal_back_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_LOADTILE_LEGAL_BACK, "rdp.loadtile-legal-back", test),
    {0},
};
