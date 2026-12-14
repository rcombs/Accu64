#define ACCU64_RDP_RETAINED
#define ACCU64_RDP_RETAINED_AA
#define ACCU64_RDP_AA_CURSOR
#define PROBE_ID ACCU_RDP_VI_RETAINED_AA_CURSOR
#include "rdp_vi_fetch.inc"

ACCU_TEST_TABLE(accu_rdp_vi_retained_aa_cursor_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_VI_RETAINED_AA_CURSOR, "rdp.vi-retained-aa-cursor [ppm]", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
