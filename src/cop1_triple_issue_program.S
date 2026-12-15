/* Share DCT1's fixed spill, beam gate, drain and tag observer. */
#define DCT_ISSUE_PROFILE
#define accu_triples_image dti_image
#define accu_triples_loop dti_loop
#define accu_triples_middle dti_middle
#define accu_triples_last dti_last
#define accu_triples_end dti_end
#include "cop1_cache_triples_program.S"
