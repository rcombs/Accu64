/* Add a phase gate around the original ICL1 body at the same scratch PCs. */
#include "icache_demand_locality_layout.h"
#define IDR_LOCALITY_PROFILE
#define IDR_CLOSED_PROFILE
#define IDR_GUARDED_PROFILE
#define idr_runner icl_near_runner
#define idr_open icl_near_open
#define idr_pair icl_near_pair
#define idr_close icl_near_close
#undef IDR_RUNNER_BYTES
#define IDR_RUNNER_BYTES ICL_NEAR_RUNNER_BYTES
#include "icache_demand_repeat_program.S"
