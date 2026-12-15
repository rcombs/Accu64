#include "rdram_fixtures.h"
#define DCT_IMAGE_BYTES ACCU_INTEGER_BACKEDGE_CODE_BYTES
#include "cop1_refill_overlap_layout.h"
#define DCT_ISSUE_PROFILE
#define DCT_REFILL_PROFILE
#define DCT_RECURRENCE_PROFILE
#define DCT_BACKEDGE_PROFILE
#define accu_triples_image irb_image
#define accu_triples_loop irb_loop
#define accu_triples_middle irb_middle
#define accu_triples_last irb_last
#define accu_triples_end irb_end
#define rrp_middle_transfer irb_middle_transfer
#define rrp_last_witness irb_last_witness
#define rrp_backedge irb_backedge
#define rso_runway irb_runway
#define rso_consumer irb_consumer
#include "cop1_cache_triples_program.S"
