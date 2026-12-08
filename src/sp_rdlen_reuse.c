#define PROBE_ID ACCU_SP_RDLEN_REUSE
#define PROBE_WORKSPACE sp_rdlen_reuse
#include "sp_rdlen_reuse.inc"

ACCU_TEST_TABLE(accu_sp_rdlen_reuse_tests) = {
    ACCU_ON_DEMAND(ACCU_SP_RDLEN_REUSE, "sp.rdlen-reuse", test),
    {0},
};
