#define ABSENT_SPACING
#define absent_start accu_sp_rdram_absent_spacing_start
#define absent_spaced accu_sp_rdram_absent_spacing_spaced
#define absent_load_slot accu_sp_rdram_absent_spacing_load_slot
#define absent_end accu_sp_rdram_absent_spacing_end
#define PROBE_ID ACCU_SP_RDRAM_ABSENT_SPACING
#include "sp_rdram_absent.inc"

void accu_sp_absent_spacing_profile(struct accu_result *result);

/* A separate dispatcher keeps this qualified body's call graph and slots. */
__attribute__((section(".rodata.accu64.after_scopes.final.sp_absent_spacing")))
void (*const accu_sp_absent_spacing_legacy)(struct accu_result *) = test;

ACCU_TEST_TABLE(accu_sp_rdram_absent_spacing_tests) = {
    ACCU_ON_DEMAND(ACCU_SP_RDRAM_ABSENT_SPACING, "sp.rdram-absent-spacing", accu_sp_absent_spacing_profile),
    {0},
};
