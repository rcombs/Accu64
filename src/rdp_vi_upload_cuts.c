#define ACCU64_RDP_RETAINED
#define ACCU64_RDP_UPLOAD_CUTS
#define PROBE_ID ACCU_RDP_VI_UPLOAD_CUTS
#include "rdp_vi_fetch.inc"

ACCU_TEST_TABLE(accu_rdp_vi_upload_cuts_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_VI_UPLOAD_CUTS, "rdp.vi-upload-cuts", test),
    {0},
};
