#define PROBE_ID ACCU_RDP_PENDING_WRAP
#define PROBE_WORKSPACE rdp_pending_wrap
#include "rdp_pending_wrap.inc"

ACCU_TEST_TABLE(accu_rdp_pending_wrap_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_PENDING_WRAP, "rdp.pending-wrap", test),
    {0},
};
