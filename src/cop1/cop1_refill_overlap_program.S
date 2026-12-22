/* Reuse DTI1's warmed wrapper, resident spill, and pre/post tag observer. */
#include "cop1_refill_overlap_layout.h"
#define DCT_ISSUE_PROFILE
#define DCT_REFILL_PROFILE
#define accu_triples_image rso_image
#define accu_triples_loop rso_loop
#define accu_triples_middle rso_middle
#define accu_triples_last rso_last
#define accu_triples_end rso_end
#include "cop1_cache_triples_program.S"
