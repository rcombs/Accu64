#define PROBE_ID ACCU_RDP_OPAQUE_WIDTH_CADENCE
#include "rdp_opaque_width_cadence.inc"

ACCU_TEST_TABLE(accu_rdp_opaque_width_cadence_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_OPAQUE_WIDTH_CADENCE, "rdp.opaque-width-cadence [ppm]", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
