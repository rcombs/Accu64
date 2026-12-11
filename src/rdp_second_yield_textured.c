#include "rdp_second_yield_textured.inc"

void accu_rdp_second_yield_textured_core(struct accu_result *) __attribute__((alias("test")));
void accu_rdp_second_yield_textured_profile(struct accu_result *);

ACCU_TEST_TABLE(accu_rdp_second_yield_textured_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_SECOND_YIELD_TEXTURED, "rdp.second-yield-textured", accu_rdp_second_yield_textured_profile),
    {0},
};
