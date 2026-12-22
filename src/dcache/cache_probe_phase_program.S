#define ACCU64_WALK_DEPENDENCY
#define ACCU64_WALK_WINDOW
#define ACCU64_WALK_PHASE
#define paired_dependent phase_paired_dependent
#define paired_preloaded phase_paired_preloaded
#define window_first_demand phase_window_first_demand
#define window_second_demand phase_window_second_demand
#define window_second_return phase_window_second_return
#include "../../tests/cache_victim_walk/paired_walk.S"
