#include "test_policy.h"
#include "memory/memory_map.h"

#define ACCU64_RDP_POST_SP
#define ACCU64_RDP_POST_SP_DEPTH
#define post_sp_rsp rdp_vi_post_sp_rsp
#define post_sp_rsp_end rdp_vi_post_sp_rsp_end
#define PROBE_ID ACCU_RDP_VI_POST_SP_DEPTH
#include "memory/memory_map.h"
#include "rdp_vi_fetch.inc"

static const struct accu_parameter_range ranges_1486[] = {
    {0x1, 0x5, 1, "Depth mode"},
    {0x8, 0x8, 4, "Scope"},
};

static const struct accu_parameters parameters_1486 = {
    .ranges = ranges_1486,
    .range_count = 2
};

const struct accu_test_meta accu_meta_1486 = {
    .parameters = &parameters_1486
};

ACCU_TEST_TABLE(accu_rdp_vi_post_sp_depth_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_VI_POST_SP_DEPTH, "rdp.vi-post-sp-depth [ppm]", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_1486),
    {0},
};
