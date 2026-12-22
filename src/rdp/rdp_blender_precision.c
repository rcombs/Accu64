#include "rdp_alpha_fixture.h"
#include "rdp_blender_vectors.inc"

#define ROW(name,id,data) static void name(struct accu_result *r) { rda_run(r,id,data,sizeof data/sizeof *data); }
ROW(fog_alpha,2665,rab_fog_alpha)
ROW(rgb_sources,2666,rab_rgb_sources)
ROW(alpha_sources,2667,rab_alpha_sources)
ROW(memory_alpha_low,2668,rab_memory_alpha_0)
ROW(memory_alpha_high,2669,rab_memory_alpha_1)
ROW(two_cycle,2670,rab_two_cycle)
ROW(compare_two,2671,rab_compare_two)
ROW(normalization,2672,rab_normalization)
ROW(compare_one,2673,rab_compare_one)
#undef ROW
ACCU_TEST_TABLE(accu_rdp_blender_precision_tests) = {
    {2665,"rdp.blender.fog-alpha",fog_alpha,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2666,"rdp.blender.rgb-sources",rgb_sources,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2667,"rdp.blender.alpha-sources",alpha_sources,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2668,"rdp.blender.memory-alpha-low",memory_alpha_low,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2669,"rdp.blender.memory-alpha-high",memory_alpha_high,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2670,"rdp.blender.two-cycle",two_cycle,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2671,"rdp.blender.compare-two",compare_two,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2672,"rdp.blender.normalization",normalization,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2673,"rdp.blender.compare-one",compare_one,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {0},
};
