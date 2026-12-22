#define QDR_STOP_AGE 16000
#define QDR_STORE_SCOPE
#define accu_qdr_code accu_span_code
#define accu_qdr_end accu_span_end
#define accu_qdr_offer accu_span_offer
#define accu_qdr_lw accu_span_lw
#define accu_qdr_marker accu_span_marker
    .globl accu_span_store
#include "fixture_rdp_queued_refill.S"
