/* Use IDR1's lead-in, warm instruction path and timed demand loop. */
#include "icache_demand_locality_layout.h"
#define IDR_LOCALITY_PROFILE
#define idr_runner idl_runner
#define idr_open idl_open
#define idr_pair idl_pair
#define idr_close idl_close
#include "icache_demand_repeat_program.S"
