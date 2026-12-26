#include "rdram_fixtures.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

#define DCT_ISSUE_PROFILE
#define DCT_REPLACEMENT_PROFILE
#define DCT_IMAGE_BYTES ACCU_TRIPLE_REPLACEMENT_CODE_BYTES
#define accu_triples_image dtr_image
#define accu_triples_loop dtr_loop
#define accu_triples_middle dtr_middle
#define accu_triples_last dtr_last
#define accu_triples_end dtr_end
#define dti_late_gap dtr_late_gap
#include "cop1_cache_triples_program.S"
