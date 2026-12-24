/* Use the single-refill body with a CPU-side VI compare observer. */
#include "icache_demand_locality_layout.h"
#define IDR_LOCALITY_PROFILE
#define IDR_CLOSED_PROFILE
#define IDR_SINGLE_PROFILE
#define IDR_ROW_PRIME_PROFILE
#define IDR_COMPARE_PROFILE
#define idr_runner icl_compare_runner
#define idr_open icl_compare_open
#define idr_pair icl_compare_pair
#define idr_close icl_compare_close
#undef IDR_RUNNER_BYTES
#define IDR_RUNNER_BYTES ICL_COMPARE_RUNNER_BYTES
#include "icache_demand_repeat_program.S"
