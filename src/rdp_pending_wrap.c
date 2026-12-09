#define PROBE_WORKSPACE rdp_pending_wrap
#include "rdp_pending_wrap.inc"

static void test_early(struct accu_result *result)
{
    test(result, false);
}

static void test_late(struct accu_result *result)
{
    test(result, true);
}

ACCU_TEST_TABLE(accu_rdp_pending_wrap_tests) = {
    {ACCU_RDP_PENDING_WRAP, "rdp.pending-wrap", test_early},
    ACCU_ON_DEMAND(ACCU_RDP_PENDING_WRAP_LATE, "rdp.pending-wrap-late-poll", test_late),
    {0},
};
