#define ABSENT_SPACING
#define absent_start accu_sp_rdram_absent_spacing_start
#define absent_spaced accu_sp_rdram_absent_spacing_spaced
#define absent_load_slot accu_sp_rdram_absent_spacing_load_slot
#define absent_end accu_sp_rdram_absent_spacing_end
#define PROBE_ID ACCU_SP_RDRAM_ABSENT_SPACING
#include "sp_rdram_absent.inc"

ACCU_TEST_TABLE(accu_sp_rdram_absent_spacing_tests) = {
    ACCU_ON_DEMAND(ACCU_SP_RDRAM_ABSENT_SPACING, "sp.rdram-absent-spacing", test),
    {0},
};
