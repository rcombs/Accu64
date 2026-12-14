#define producer accu_rdp_second_yield_event_producer
#define producer_end accu_rdp_second_yield_event_producer_end
#define audio_entry accu_rdp_second_yield_event_audio_entry
#define audio_return accu_rdp_second_yield_event_audio_return
#define yield_first accu_rdp_second_yield_event_yield_first
#define yield_second accu_rdp_second_yield_event_yield_second
#define graphics_return accu_rdp_second_yield_event_graphics_return
#define ACCU64_EVENT_SCHEDULER
#define PROBE_ID ACCU_RDP_SECOND_YIELD_EVENTS
#define PROBE_WORKSPACE rdp_second_yield_ordinary
#include "rdp_second_yield.inc"

ACCU_TEST_TABLE(accu_rdp_second_yield_event_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_SECOND_YIELD_EVENTS, "rdp.second-yield-events", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
