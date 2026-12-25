/* Sweep a cold B refill past a VI edge with independent return stamps. */
#include "icache_demand_locality_layout.h"
#define IDR_LOCALITY_PROFILE
#define IDR_CLOSED_PROFILE
#define IDR_SINGLE_PROFILE
#define IDR_ROW_PRIME_PROFILE
#define IDR_COMPARE_PROFILE
#define IDR_ARRIVAL_PROFILE
#define idr_runner icl_arrival_runner
#define idr_open icl_arrival_open
#define idr_pair icl_arrival_pair
#define idr_close icl_arrival_close
#undef IDR_RUNNER_BYTES
#define IDR_RUNNER_BYTES ICL_ARRIVAL_RUNNER_BYTES
#include "icache_demand_repeat_program.S"
