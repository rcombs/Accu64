#define QDR_STOP_AGE 16000
#define QDR_STORE_SCOPE
#define QDR_HORIZONTAL_SCOPE
#define accu_qdr_code accu_horizontal_code
#define accu_qdr_end accu_horizontal_end
#define accu_qdr_offer accu_horizontal_offer
#define accu_qdr_lw accu_horizontal_lw
#define accu_qdr_marker accu_horizontal_marker
#define accu_span_store accu_horizontal_store
    .globl accu_horizontal_store
#include "fixture_rdp_queued_refill.S"
