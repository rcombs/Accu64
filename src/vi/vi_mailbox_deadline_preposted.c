#define mailbox_producer accu_vi_mailbox_deadline_deadline_mailbox_producer
#define mailbox_producer_end accu_vi_mailbox_deadline_deadline_mailbox_producer_end
#define ACCU64_VI_PREPOSTED
#define PROBE_ID ACCU_VI_MAILBOX_PREPOSTED
#define PROBE_WORKSPACE vi_mailbox_deadline_preposted
#include "vi_mailbox_deadline.inc"

ACCU_TEST_TABLE(accu_vi_mailbox_deadline_preposted_tests) = {
    ACCU_ON_DEMAND(ACCU_VI_MAILBOX_PREPOSTED, "vi.mailbox-preposted", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
