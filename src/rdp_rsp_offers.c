#define producer_code accu_rdp_rsp_offers_producer_code
#define producer_code_end accu_rdp_rsp_offers_producer_code_end
#define PROBE_ID ACCU_RDP_RSP_OFFERS
#define PROBE_WORKSPACE rdp_rsp_offers
#include "rdp_rsp_offers.inc"

ACCU_TEST_TABLE(accu_rdp_rsp_offers_tests) = {
    ACCU_ON_DEMAND(ACCU_RDP_RSP_OFFERS, "rdp.rsp-offers", test),
    {0},
};
