#define PROBE_ID ACCU_RSP_SCALAR_PACING
#define PROBE_WORKSPACE rsp_scalar_pacing
#include "rsp_scalar_pacing.inc"

ACCU_TEST_TABLE(accu_rsp_scalar_pacing_tests) = {
    {ACCU_RSP_SCALAR_PACING, "rsp.scalar-pacing", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {0},
};
