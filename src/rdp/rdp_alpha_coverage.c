#include "rdp_alpha_fixture.h"
#include "rdp_alpha_vectors.inc"

#define ROW(name,id,data) static void name(struct accu_result *r) { rda_run(r,id,data,sizeof data/sizeof *data); }
ROW(geometry,2650,raa_geometry)
ROW(clamp,2651,raa_store_0)
ROW(wrap,2652,raa_store_1)
ROW(zap,2653,raa_store_2)
ROW(save,2654,raa_store_3)
ROW(automatic,2655,raa_automatic)
ROW(alpha_1_0,2656,raa_alpha_1_0)
ROW(alpha_1_1,2657,raa_alpha_1_1)
ROW(alpha_1_2,2658,raa_alpha_1_2)
ROW(alpha_1_3,2659,raa_alpha_1_3)
ROW(alpha_0_0,2660,raa_alpha_0_0)
ROW(alpha_0_1,2661,raa_alpha_0_1)
ROW(alpha_0_2,2662,raa_alpha_0_2)
ROW(alpha_0_3,2663,raa_alpha_0_3)
ROW(color_on_coverage,2664,raa_color_on_coverage)
#undef ROW
ACCU_TEST_TABLE(accu_rdp_alpha_tests) = {
    {2650,"rdp.coverage.geometry",geometry,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2651,"rdp.coverage.clamp",clamp,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2652,"rdp.coverage.wrap",wrap,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2653,"rdp.coverage.zap",zap,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2654,"rdp.coverage.save",save,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2655,"rdp.coverage.automatic",automatic,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2656,"rdp.coverage.alpha-1-0",alpha_1_0,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2657,"rdp.coverage.alpha-1-1",alpha_1_1,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2658,"rdp.coverage.alpha-1-2",alpha_1_2,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2659,"rdp.coverage.alpha-1-3",alpha_1_3,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2660,"rdp.coverage.alpha-0-0",alpha_0_0,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2661,"rdp.coverage.alpha-0-1",alpha_0_1,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2662,"rdp.coverage.alpha-0-2",alpha_0_2,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2663,"rdp.coverage.alpha-0-3",alpha_0_3,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2664,"rdp.coverage.color-on-coverage",color_on_coverage,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {0},
};
