#define SP_QUEUE_DEFERRED
#define PROBE_ID ACCU_SP_QUEUE_IRQ_DEFERRED
#include "sp_queued_irq_break.inc"

ACCU_TEST_TABLE(accu_sp_queued_irq_break_deferred_tests) = {
    ACCU_EXPANSION_TEST(ACCU_SP_QUEUE_IRQ_DEFERRED, "sp.queued-irq-deferred", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
