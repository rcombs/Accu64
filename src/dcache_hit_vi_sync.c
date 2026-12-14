#define hit_code accu_dcache_hit_vi_sync_code
#define hit_measure accu_dcache_hit_vi_sync_hit_measure
#define hit_short accu_dcache_hit_vi_sync_hit_short
#define hit_short_end accu_dcache_hit_vi_sync_hit_short_end
#define hit_full accu_dcache_hit_vi_sync_hit_full
#define hit_full_end accu_dcache_hit_vi_sync_hit_full_end
#define DCACHE_HIT_SHORT_BODY 0
#define PROBE_ID ACCU_DCACHE_HIT_VI_SYNC
#define PROBE_WORKSPACE dcache_hit_vi_sync
#include "dcache_hit_vi.inc"

ACCU_TEST_TABLE(accu_dcache_hit_vi_sync_tests) = {
    ACCU_ON_DEMAND(ACCU_DCACHE_HIT_VI_SYNC, "cpu.dcache-hit-vi.sync", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
