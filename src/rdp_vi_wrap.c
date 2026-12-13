#define PROBE_ID ACCU_RDP_VI_WRAP
#define PROBE_WORKSPACE rdp_vi_wrap
#include "rdp_vi_wrap.inc"
#include "rdp_0e_retirement.inc"
#include "rdp_0e_color_latch.inc"
#include "rdp_command_slots.inc"
#include "rdp_fifo_credit.inc"
#include "rdp_staggered_clock.inc"
#include "rdp_long_fetch_beam.inc"
#include "rdp_first_span.inc"
#include "rdp_fifo_bursts.inc"

__attribute__((noipa)) static void profile(struct accu_result *result)
{
    const unsigned scope = accu_memory_map_argument();
    if (scope == ACCU_RDP_COMMAND_SLOTS)
        rdp_command_slot_scope(result);
    else if (scope == ACCU_RDP_FIFO_CREDIT)
        rdp_fifo_credit_scope(result);
    else if (scope == ACCU_RDP_0E_COLOR_LATCH || scope == ACCU_RDP_0E_LATCH_DIRECTION)
        r0e_latch_scope(result, scope == ACCU_RDP_0E_LATCH_DIRECTION);
    else if (scope - ACCU_RDP_0E_RETIREMENT <=
        ACCU_RDP_0E_SERVICE_DIRECTION - ACCU_RDP_0E_RETIREMENT)
        r0e_scope(result);
    else
        test(result);
}

/* Keep the established dispatcher and adjacent #1431 code at their
 * qualified addresses as this late scope grows. */
STAGGER_CODE static void profile_with_stagger(struct accu_result *result)
{
    if (accu_memory_map_argument() == ACCU_RDP_STAGGERED_CLOCK)
        rdp_stagger_clock_scope(result);
    else
        profile(result);
}

FETCH_BEAM_CODE static void profile_with_long_fetch_beam(struct accu_result *result)
{
    const unsigned scope = accu_memory_map_argument();
    if (scope == ACCU_RDP_LONG_FETCH_BEAM || scope == ACCU_RDP_FIRST_FETCH_PAUSE)
        rdp_long_fetch_beam_scope(result, scope == ACCU_RDP_FIRST_FETCH_PAUSE);
    else
        profile_with_stagger(result);
}

/* Let the existing setup keep its linked placement as the RFS1 scope grows. */
SPAN_CODE static void first_span_profile(struct accu_result *result)
{
    if (accu_memory_map_argument() == ACCU_RDP_FIRST_SPAN)
        rdp_first_span_scope(result);
    else
        profile_with_long_fetch_beam(result);
}

BURST_CODE static void fifo_bursts_profile(struct accu_result *result)
{
    const unsigned scope = accu_memory_map_argument();
    if (scope == ACCU_RDP_FIFO_BURSTS || scope == ACCU_RDP_FIFO_ADDRESS)
        rdp_fifo_bursts_scope(result, scope == ACCU_RDP_FIFO_ADDRESS);
    else
        first_span_profile(result);
}

#include "rdp_vi_transition.inc"

ACCU_TEST_TABLE(accu_rdp_vi_wrap_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_VI_WRAP, "rdp.vi-wrap", vi_transition_profile),
    {0},
};
