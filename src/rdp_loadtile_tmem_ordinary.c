#define PROBE_ID ACCU_RDP_LOADTILE_TMEM
#define PROBE_WORKSPACE rdp_loadtile_tmem_ordinary
#include "rdp_loadtile_tmem.inc"

ACCU_TEST_TABLE(accu_rdp_loadtile_tmem_ordinary_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_LOADTILE_TMEM, "rdp.loadtile-tmem", test),
    {0},
};
