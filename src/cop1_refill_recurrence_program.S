/* Reuse RSO1's cache preparation, beam gate, spill, and cold tail demand. */
#include "cop1_refill_overlap_layout.h"
#define DCT_ISSUE_PROFILE
#define DCT_REFILL_PROFILE
#define DCT_RECURRENCE_PROFILE
#define accu_triples_image rrp_image
#define accu_triples_loop rrp_loop
#define accu_triples_middle rrp_middle
#define accu_triples_last rrp_last
#define accu_triples_end rrp_end
#define rso_runway rrp_runway
#define rso_consumer rrp_consumer
#include "cop1_cache_triples_program.S"
