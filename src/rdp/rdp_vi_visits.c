#define ACCU64_RDP_VISITS
#define PROBE_ID ACCU_RDP_VI_VISITS
#include "rdp_vi_fetch.inc"

ACCU_TEST_TABLE(accu_rdp_vi_visits_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_VI_VISITS, "rdp.vi-visits [ppm]", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
