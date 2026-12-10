#define producer accu_rdp_second_yield_terminal_producer
#define producer_end accu_rdp_second_yield_terminal_producer_end
#define audio_entry accu_rdp_second_yield_terminal_audio_entry
#define audio_return accu_rdp_second_yield_terminal_audio_return
#define yield_first accu_rdp_second_yield_terminal_yield_first
#define yield_second accu_rdp_second_yield_terminal_yield_second
#define graphics_return accu_rdp_second_yield_terminal_graphics_return
#define ACCU64_TERMINAL_PUBLICATION
#define ACCU64_PUBLICATION_DISPATCH
#define PROBE_ID ACCU_RDP_SECOND_YIELD_PUBLICATION
#define PROBE_WORKSPACE rdp_second_yield_ordinary
#include "rdp_second_yield.inc"

#include "memory_map.h"

void accu_rdp_second_yield_cadence(struct accu_result *);
__attribute__((section(".text.accu64.after_timing.rdp_publication_select")))
static void publication_profile(struct accu_result *result)
{
    if (accu_memory_map_argument() == ACCU_RDP_PUBLICATION_CADENCE)
        accu_rdp_second_yield_cadence(result);
    else
        test(result);
}

ACCU_TEST_TABLE(accu_rdp_second_yield_terminal_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_SECOND_YIELD_PUBLICATION, "rdp.second-yield-publication", publication_profile),
    {0},
};
