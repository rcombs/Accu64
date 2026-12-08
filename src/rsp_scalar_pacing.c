#define PROBE_ID ACCU_RSP_SCALAR_PACING
#define PROBE_WORKSPACE rsp_scalar_pacing
#include "rsp_scalar_pacing.inc"

ACCU_TEST_TABLE(accu_rsp_scalar_pacing_tests) = {
    ACCU_ON_DEMAND(ACCU_RSP_SCALAR_PACING, "rsp.scalar-pacing", test),
    {0},
};
