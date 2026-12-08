/* Match the previously qualified compiler schedule between END offers. */
#pragma GCC optimize("O2")
#define LOAD_PIPE_PAIR
#define PROBE_ID ACCU_RDP_LOAD_PIPE_PAIR
#define PROBE_WORKSPACE rdp_load_pipe_pair
#include "rdp_load_pipe.inc"

ACCU_TEST_TABLE(accu_rdp_load_pipe_pair_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_LOAD_PIPE_PAIR, "rdp.load-pipe-pair", test),
    {0},
};
