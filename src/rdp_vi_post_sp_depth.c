#include "memory_map.h"

#define ACCU64_RDP_POST_SP
#define ACCU64_RDP_POST_SP_DEPTH
#define post_sp_rsp rdp_vi_post_sp_rsp
#define post_sp_rsp_end rdp_vi_post_sp_rsp_end
#define PROBE_ID ACCU_RDP_VI_POST_SP_DEPTH
#include "memory_map.h"
#include "rdp_vi_fetch.inc"

ACCU_TEST_TABLE(accu_rdp_vi_post_sp_depth_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_VI_POST_SP_DEPTH, "rdp.vi-post-sp-depth [ppm]", test),
    {0},
};
