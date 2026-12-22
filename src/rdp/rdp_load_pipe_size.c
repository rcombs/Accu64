/* Match the previously qualified compiler schedule between END offers. */
#pragma GCC optimize("O2")
#define LOAD_PIPE_PAIR
#define LOAD_PIPE_SIZE
#define PROBE_ID ACCU_RDP_LOAD_PIPE_SIZE
#define PROBE_WORKSPACE rdp_load_pipe_size
#include "rdp_load_pipe.inc"

ACCU_TEST_TABLE(accu_rdp_load_pipe_size_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_LOAD_PIPE_SIZE, "rdp.load-pipe-size [ppm]", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
