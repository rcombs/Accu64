#define PROBE_ID ACCU_RDP_VI_FETCH
#include "rdp_vi_fetch.inc"

ACCU_TEST_TABLE(accu_rdp_vi_fetch_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_VI_FETCH, "rdp.vi-fetch [ppm]", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
