#define PROBE_ID ACCU_RDP_LOADBLOCK_SHORT
#define PROBE_WORKSPACE rdp_loadblock_4k_short
#define ACCU64_LOADBLOCK_SHORT
#include "rdp_loadblock_4k.inc"

ACCU_TEST_TABLE(accu_rdp_loadblock_4k_short_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_LOADBLOCK_SHORT, "rdp.loadblock-short", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
