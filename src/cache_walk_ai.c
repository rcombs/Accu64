#define accu_cpu_weighted_walk accu_cache_walk_ai_accu_cpu_weighted_walk
#define PROBE_ID ACCU_CACHE_WALK_AI
#define PROBE_WORKSPACE cache_walk_ai
#include "cache_walk_ai.inc"

ACCU_TEST_TABLE(accu_cache_walk_ai_tests) = {
    ACCU_ON_DEMAND(ACCU_CACHE_WALK_AI, "cpu.cache-walk-ai", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
