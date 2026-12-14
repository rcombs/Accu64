/* Match the previously qualified compiler schedule between END offers. */
#pragma GCC optimize("O2")
#define PROBE_ID ACCU_RDP_LOAD_PIPE
#define PROBE_WORKSPACE rdp_load_pipe_stream
#include "rdp_load_pipe.inc"

ACCU_TEST_TABLE(accu_rdp_load_pipe_stream_tests) = {
    {ACCU_RDP_LOAD_PIPE, "rdp.load-pipe [ppm]", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {0},
};
