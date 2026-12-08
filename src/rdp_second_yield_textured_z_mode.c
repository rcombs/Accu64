#define ACCU64_TEXTURED_Z_MODE
#include "rdp_second_yield_textured.inc"

void accu_rdp_second_yield_textured_core(struct accu_result *);

void accu_rdp_second_yield_run_textured(struct accu_result *result)
{
    if (accu_rdp_textured_z_modes)
        test(result);
    else
        accu_rdp_second_yield_textured_core(result);
}
