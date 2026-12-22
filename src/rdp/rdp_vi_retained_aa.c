#define ACCU64_RDP_RETAINED
#define ACCU64_RDP_RETAINED_AA
#define PROBE_ID ACCU_RDP_VI_RETAINED_AA
#include "rdp_vi_fetch.inc"

ACCU_TEST_TABLE(accu_rdp_vi_retained_aa_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_VI_RETAINED_AA, "rdp.vi-retained-aa [ppm]", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
