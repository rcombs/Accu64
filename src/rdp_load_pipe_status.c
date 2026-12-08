#define LOAD_PIPE_PAIR
#define LOAD_PIPE_STATUS
#define PROBE_ID ACCU_RDP_LOAD_PIPE_STATUS
#define PROBE_WORKSPACE rdp_load_pipe_status
#include "rdp_load_pipe.inc"

ACCU_TEST_TABLE(accu_rdp_load_pipe_status_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_LOAD_PIPE_STATUS, "rdp.load-pipe-status", test),
    {0},
};
