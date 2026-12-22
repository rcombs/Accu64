#define absent_start accu_sp_rdram_absent_start
#define absent_spaced accu_sp_rdram_absent_spaced
#define absent_load_slot accu_sp_rdram_absent_load_slot
#define absent_end accu_sp_rdram_absent_end
#define PROBE_ID ACCU_SP_RDRAM_ABSENT
#include "sp_rdram_absent.inc"

ACCU_TEST_TABLE(accu_sp_rdram_absent_tests) = {
    ACCU_ON_DEMAND(ACCU_SP_RDRAM_ABSENT, "sp.rdram-absent", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
