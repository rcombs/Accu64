#define producer accu_rdp_second_yield_ordinary_producer
#define producer_end accu_rdp_second_yield_ordinary_producer_end
#define audio_entry accu_rdp_second_yield_ordinary_audio_entry
#define audio_return accu_rdp_second_yield_ordinary_audio_return
#define yield_first accu_rdp_second_yield_ordinary_yield_first
#define yield_second accu_rdp_second_yield_ordinary_yield_second
#define graphics_return accu_rdp_second_yield_ordinary_graphics_return
#define ACCU64_VI_ORIGIN
#define PROBE_ID ACCU_RDP_SECOND_YIELD_ORIGIN
#define PROBE_WORKSPACE rdp_second_yield_origin
#include "rdp_second_yield.inc"

ACCU_TEST_TABLE(accu_rdp_second_yield_origin_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_SECOND_YIELD_ORIGIN, "rdp.second-yield-origin", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
