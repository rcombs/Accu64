#include "test_policy.h"
#define ACCU64_RDP_RETAINED
#define ACCU64_RDP_UPLOAD_CUTS
#define PROBE_ID ACCU_RDP_VI_UPLOAD_CUTS
#include "rdp_vi_fetch.inc"
#include "memory/memory_map.h"

extern void accu_rdp_texture_rows(struct accu_result *result);

/* The ordinary path selects upload observations in rdp_vi_fetch.inc through
 * ACCU64_RDP_UPLOAD_CUTS. Scope 1 dispatches the separate texture row probe. */
static void upload_profile(struct accu_result *result)
{
    if (accu_test_argument() == ACCU_RDP_TEXTURE_ROW_SCOPE)
        accu_rdp_texture_rows(result);
    else
        test(result);
}

static const struct accu_parameter_range ranges_1483[] = {
    {0x1, 0x1, 1, "Texture row"},
};

static const struct accu_parameters parameters_1483 = {
    .ranges = ranges_1483,
    .range_count = 1
};

const struct accu_test_meta accu_meta_1483 = {
    .parameters = &parameters_1483
};

ACCU_TEST_TABLE(accu_rdp_vi_upload_cuts_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_VI_UPLOAD_CUTS, "rdp.vi-upload-cuts [ppm]", upload_profile, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_1483),
    {0},
};
