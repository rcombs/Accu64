#define PROBE_ID ACCU_RDP_LOADBLOCK_4K
#define PROBE_WORKSPACE rdp_loadblock_4k_wide
#include "rdp_loadblock_4k.inc"

ACCU_TEST_TABLE(accu_rdp_loadblock_4k_wide_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_LOADBLOCK_4K, "rdp.loadblock-4k", test),
    {0},
};
