/* Locate the dirty-bank transition without changing the timed body. */
#include "icache_demand_locality_layout.h"
#define IDR_LOCALITY_PROFILE
#define IDR_CLOSED_PROFILE
#define IDR_SINGLE_PROFILE
#define IDR_COMPARE_PROFILE
#define IDR_SOURCE_PROFILE
#define idr_runner icl_source_runner
#define idr_open icl_source_open
#define idr_pair icl_source_pair
#define idr_close icl_source_close
#undef IDR_RUNNER_BYTES
#define IDR_RUNNER_BYTES ICL_COMPARE_RUNNER_BYTES
#include "icache_demand_repeat_program.S"
