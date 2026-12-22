#define OPAQUE_WORD_ALIGNMENT
#define PROBE_ID ACCU_RDP_OPAQUE_WORD_ALIGNMENT
#include "rdp_opaque_width_cadence.inc"

ACCU_TEST_TABLE(accu_rdp_opaque_width_alignment_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_OPAQUE_WORD_ALIGNMENT, "rdp.opaque-word-alignment [ppm]", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
