#define ACCU64_RDP_RETAINED
#define ACCU64_RDP_UPLOAD_CUTS
#define ACCU64_RDP_UPLOAD_VISIBILITY
#define PROBE_ID ACCU_RDP_VI_UPLOAD_VISIBILITY
#include "rdp_vi_fetch.inc"

ACCU_TEST_TABLE(accu_rdp_vi_upload_visibility_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_VI_UPLOAD_VISIBILITY, "rdp.vi-upload-visibility [ppm]", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
