#define ACCU64_RDP_RETAINED
#define PROBE_ID ACCU_RDP_VI_RETAINED
#include "rdp_vi_fetch.inc"

ACCU_TEST_TABLE(accu_rdp_vi_retained_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_VI_RETAINED, "rdp.vi-retained [ppm]", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
