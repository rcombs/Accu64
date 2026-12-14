#define hit_code accu_dcache_hit_vi_empty_code
#define hit_measure accu_dcache_hit_vi_empty_hit_measure
#define hit_short accu_dcache_hit_vi_empty_hit_short
#define hit_short_end accu_dcache_hit_vi_empty_hit_short_end
#define hit_full accu_dcache_hit_vi_empty_hit_full
#define hit_full_end accu_dcache_hit_vi_empty_hit_full_end
#define DCACHE_HIT_SHORT_BODY 1
#define PROBE_ID ACCU_DCACHE_HIT_VI_EMPTY
#define PROBE_WORKSPACE dcache_hit_vi_empty
#include "dcache_hit_vi.inc"

ACCU_TEST_TABLE(accu_dcache_hit_vi_empty_tests) = {
    ACCU_ON_DEMAND(ACCU_DCACHE_HIT_VI_EMPTY, "cpu.dcache-hit-vi.empty", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
