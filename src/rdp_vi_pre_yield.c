#define ACCU64_RDP_POST_SP
#define ACCU64_RDP_PRE_YIELD
#define post_sp_rsp rdp_vi_pre_yield_rsp
#define post_sp_rsp_end rdp_vi_pre_yield_rsp_end
#define pre_yield_resume rdp_vi_pre_yield_resume
#define PROBE_ID ACCU_RDP_VI_PRE_YIELD
#include "rdp_vi_fetch.inc"
#include "rdp_cpu_sp.inc"

ACCU_TEST_TABLE(accu_rdp_vi_pre_yield_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_VI_PRE_YIELD, "rdp.vi-pre-yield [ppm]", joint_profile),
    {0},
};
