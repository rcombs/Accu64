#define tutorial_producer accu_vi_mailbox_backlog_tutorial_producer
#define tutorial_yield_pc accu_vi_mailbox_backlog_tutorial_yield_pc
#define tutorial_done_pc accu_vi_mailbox_backlog_tutorial_done_pc
#define tutorial_producer_end accu_vi_mailbox_backlog_tutorial_producer_end
#define PROBE_ID ACCU_VI_MAILBOX_BACKLOG
#define PROBE_WORKSPACE vi_mailbox_backlog
#include "vi_mailbox_backlog.inc"

ACCU_TEST_TABLE(accu_vi_mailbox_backlog_tests) = {
    ACCU_ON_DEMAND(ACCU_VI_MAILBOX_BACKLOG, "vi.mailbox-rsp-backlog", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
