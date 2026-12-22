#include "test_policy.h"
#define producer_code accu_rdp_rsp_offers_producer_code
#define producer_code_end accu_rdp_rsp_offers_producer_code_end
#define PROBE_ID ACCU_RDP_RSP_OFFERS
#define PROBE_WORKSPACE rdp_rsp_offers
#include "rdp_rsp_offers.inc"

static const struct accu_parameter_range ranges_1433[] = {
    {0x2, 0xc, 1, "RSP offers"},
};

static const struct accu_parameters parameters_1433 = {
    .ranges = ranges_1433,
    .range_count = 1
};

const struct accu_test_meta accu_meta_1433 = {
    .parameters = &parameters_1433
};

ACCU_TEST_TABLE(accu_rdp_rsp_offers_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_RSP_OFFERS, "rdp.rsp-offers", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_1433),
    {0},
};
