#define ZERO_FIRST_STORE
/* This worker supplies CURRENT and its predecessor in a2 and a3. */
#define ZERO_PHASE_BEAM_ARGUMENTS
#define zero_phase_work accu_dcache_zero_first_store_work
#include "dcache_zero_phase_work.inc"
