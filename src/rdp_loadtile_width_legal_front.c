#define PROBE_ID ACCU_RDP_LOADTILE_LEGAL_FRONT
#define PROBE_WORKSPACE rdp_loadtile_width_legal_front
#define PROBE_CASE 0
#include "rdp_loadtile_width.inc"

ACCU_TEST_TABLE(accu_rdp_loadtile_width_legal_front_tests) = {
    {ACCU_RDP_LOADTILE_LEGAL_FRONT, "rdp.loadtile-legal-front", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {0},
};
