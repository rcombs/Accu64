#define ACCU64_RDP_POST_SP
#define post_sp_rsp rdp_vi_post_sp_rsp
#define post_sp_rsp_end rdp_vi_post_sp_rsp_end
#define PROBE_ID ACCU_RDP_VI_POST_SP
#include "rdp_vi_fetch.inc"

ACCU_TEST_TABLE(accu_rdp_vi_post_sp_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_VI_POST_SP, "rdp.vi-post-sp [ppm]", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
