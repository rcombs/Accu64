#define LOAD_PIPE_PAIR
#define LOAD_PIPE_STATUS
#define PROBE_ID ACCU_RDP_LOAD_PIPE_STATUS
#define PROBE_WORKSPACE rdp_load_pipe_status
#include "rdp_load_pipe.inc"
#include "rdp_load_pipe_short.inc"
#include "rdp_load_pipe_fullsync.inc"
#include "rdp_load_pipe_freeze.inc"
#include "rdp_fullsync_producer.inc"

SHORT_CODE static void profile(struct accu_result *result)
{
    if (accu_load_pipe_plan == ACCU_RDP_SHORT_TMEM)
        short_tmem(result);
    else if (accu_load_pipe_plan == ACCU_RDP_SHORT_FULLSYNC)
        short_fullsync(result);
    else
        fullsync_profiles(result);
}

FREEZE_CODE static void freeze_profile(struct accu_result *result)
{
    if (accu_load_pipe_plan - ACCU_RDP_SHORT_FREEZE <= 2u)
        short_freeze(result, accu_load_pipe_plan - ACCU_RDP_SHORT_FREEZE);
    else
        profile(result);
}

ACCU_TEST_TABLE(accu_rdp_load_pipe_status_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_LOAD_PIPE_STATUS, "rdp.load-pipe-status [ppm]", freeze_profile),
    {0},
};
