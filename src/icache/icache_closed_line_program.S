/* Reuse the IDL1 demand loop and keep it at the same execution address. */
#include "icache_demand_locality_layout.h"
#define IDR_LOCALITY_PROFILE
#define IDR_CLOSED_PROFILE
#define IDR_CLOSED_LINE_DEFAULT
#define idr_runner icl_runner
#define idr_open icl_open
#define idr_pair icl_pair
#define idr_close icl_close
#undef IDR_RUNNER_BYTES
#define IDR_RUNNER_BYTES ICL_DEFAULT_RUNNER_BYTES
#include "icache_demand_repeat_program.S"
