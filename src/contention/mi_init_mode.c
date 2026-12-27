#define mi_init_probe accu_mi_init_mode_mi_init_probe
#define mi_init_probe_end accu_mi_init_mode_mi_init_probe_end
#define PROBE_ID ACCU_MI_INIT_MODE
#define PROBE_WORKSPACE mi_init_mode
#include "mi_init_mode.inc"
#include "mi_init_consume.inc"

static void mi_init_mode(struct accu_result *result)
{
    const unsigned parameter = accu_test_argument();
    if (parameter)
        mi_init_consume(result, parameter);
    else
        test(result);
}

static const struct accu_parameter_range init_ranges[] = {{1, 2, 1, "INIT-consuming stores"}};
static const struct accu_parameters init_parameters = {.ranges = init_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_1438 = {.parameters = &init_parameters};

ACCU_TEST_TABLE(accu_mi_init_mode_tests) = {
    {ACCU_MI_INIT_MODE, "mi.init-mode", mi_init_mode, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI,
     .meta = &accu_meta_1438},
    {0},
};
