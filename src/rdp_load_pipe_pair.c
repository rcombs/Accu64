/* Match the previously qualified compiler schedule between END offers. */
#pragma GCC optimize("O2")
#define LOAD_PIPE_PAIR
#define LOAD_PIPE_PAIR_OBSERVER
#define PROBE_ID ACCU_RDP_LOAD_PIPE_PAIR
#define PROBE_WORKSPACE rdp_load_pipe_pair
#include "rdp_load_pipe.inc"
#include "test_policy.h"

static const char *const prefill_forbidden[] = {"trial.*", "paced", "paced.*"};
static const struct accu_prefill_contract prefill_contracts[] = {
    {.object="rdp_load_pipe_pair.o", .body="trial", .span="accu_load_pipe_pair_prefill_bytes",
     .forbidden=prefill_forbidden, .forbidden_count=3, .alignment=32, .capacity=0x4000},
};
const struct accu_test_meta accu_meta_load_pipe_pair = {
    .prefills=prefill_contracts, .prefill_count=1,
};

ACCU_TEST_TABLE(accu_rdp_load_pipe_pair_tests) = {
    {ACCU_RDP_LOAD_PIPE_PAIR, "rdp.load-pipe-pair [ppm]", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta=&accu_meta_load_pipe_pair},
    {0},
};
