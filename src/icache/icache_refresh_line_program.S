/* Use the same VI-relative I-fetch with a bounded refresh intervention. */
#include "icache_demand_locality_layout.h"
#define IDR_LOCALITY_PROFILE
#define IDR_CLOSED_PROFILE
#define IDR_SINGLE_PROFILE
#define IDR_COMPARE_PROFILE
#define IDR_REFRESH_PROFILE
#define idr_runner icl_refresh_runner
#define idr_open icl_refresh_open
#define idr_pair icl_refresh_pair
#define idr_close icl_refresh_close
#undef IDR_RUNNER_BYTES
#define IDR_RUNNER_BYTES ICL_REFRESH_RUNNER_BYTES
#include "icache_demand_repeat_program.S"
