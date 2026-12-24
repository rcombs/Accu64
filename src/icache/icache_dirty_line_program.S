/* Compare clean and dirty open rows with the same timed B fetch. */
#include "icache_demand_locality_layout.h"
#define IDR_LOCALITY_PROFILE
#define IDR_CLOSED_PROFILE
#define IDR_SINGLE_PROFILE
#define IDR_COMPARE_PROFILE
#define IDR_REFRESH_PROFILE
#define IDR_BANK_PROFILE
#define idr_runner icl_dirty_runner
#define idr_open icl_dirty_open
#define idr_pair icl_dirty_pair
#define idr_close icl_dirty_close
#undef IDR_RUNNER_BYTES
#define IDR_RUNNER_BYTES ICL_REFRESH_RUNNER_BYTES
#include "icache_demand_repeat_program.S"
