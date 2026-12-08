#define PROBE_ID ACCU_RDP_VI_WRAP
#define PROBE_WORKSPACE rdp_vi_wrap
#include "rdp_vi_wrap.inc"

ACCU_TEST_TABLE(accu_rdp_vi_wrap_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_VI_WRAP, "rdp.vi-wrap", test),
    {0},
};
