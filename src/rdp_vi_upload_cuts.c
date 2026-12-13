#define ACCU64_RDP_RETAINED
#define ACCU64_RDP_UPLOAD_CUTS
#define PROBE_ID ACCU_RDP_VI_UPLOAD_CUTS
#include "rdp_vi_fetch.inc"
#include "memory_map.h"

extern void accu_rdp_texture_rows(struct accu_result *result);

static void upload_profile(struct accu_result *result)
{
    if (accu_memory_map_argument() == ACCU_RDP_TEXTURE_ROW_SCOPE)
        accu_rdp_texture_rows(result);
    else
        test(result);
}

ACCU_TEST_TABLE(accu_rdp_vi_upload_cuts_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_VI_UPLOAD_CUTS, "rdp.vi-upload-cuts [ppm]", upload_profile),
    {0},
};
