#include "test_policy.h"
#define ACCU64_RDP_POST_SP
#define ACCU64_RDP_PRE_YIELD
#define post_sp_rsp rdp_vi_pre_yield_rsp
#define post_sp_rsp_end rdp_vi_pre_yield_rsp_end
#define pre_yield_resume rdp_vi_pre_yield_resume
#define PROBE_ID ACCU_RDP_VI_PRE_YIELD
#include "rdp_vi_fetch.inc"
#include "rdp_cpu_sp.inc"

static const struct accu_parameter_range ranges_1487[] = {
    {0x4, 0xb, 1, "Joint progress"},
};

static const struct accu_parameters parameters_1487 = {
    .ranges = ranges_1487,
    .range_count = 1
};

const struct accu_test_meta accu_meta_1487 = {
    .parameters = &parameters_1487
};

ACCU_TEST_TABLE(accu_rdp_vi_pre_yield_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_VI_PRE_YIELD, "rdp.vi-pre-yield [ppm]", joint_profile, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_1487),
    {0},
};
