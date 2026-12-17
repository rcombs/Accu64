#include "rdp_publication.h"
#define producer accu_rdp_second_yield_terminal_producer
#define producer_end accu_rdp_second_yield_terminal_producer_end
#define audio_entry accu_rdp_second_yield_terminal_audio_entry
#define audio_return accu_rdp_second_yield_terminal_audio_return
#define yield_first accu_rdp_second_yield_terminal_yield_first
#define yield_second accu_rdp_second_yield_terminal_yield_second
#define graphics_return accu_rdp_second_yield_terminal_graphics_return
#define ACCU64_TERMINAL_PUBLICATION
#define ACCU64_PUBLICATION_CADENCE
#define PROBE_ID accu_test_running_id()
#define PROBE_WORKSPACE rdp_second_yield_ordinary
#include "rdp_second_yield.inc"

ACCU_TEST_TABLE(accu_rdp_publication_cadence_tests) = {
    ACCU_ON_DEMAND(RDP_PUBLICATION_ROW(ACCU_RDP_PUBLICATION_CADENCE), "rdp.second-yield-cadence",
                   test, .flags = RDP_PUBLICATION_FLAGS),
    {0},
};
