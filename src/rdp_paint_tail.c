#define producer accu_rdp_paint_tail_producer
#define producer_end accu_rdp_paint_tail_producer_end
#define write_start accu_rdp_paint_tail_write_start
#define after_break accu_rdp_paint_tail_after_break
#define PROBE_ID ACCU_RDP_PAINT_TAIL
#define PROBE_WORKSPACE rdp_paint_tail
#include "rdp_paint_tail.inc"

ACCU_TEST_TABLE(accu_rdp_paint_tail_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_PAINT_TAIL, "rdp.paint-tail", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
