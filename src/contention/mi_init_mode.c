#include "test_policy.h"

#define mi_init_probe accu_mi_init_mode_mi_init_probe
#define mi_init_probe_end accu_mi_init_mode_mi_init_probe_end
#define PROBE_ID ACCU_MI_INIT_MODE
#define PROBE_WORKSPACE mi_init_mode
#include "mi_init_mode.inc"
#include "mi_init_consume.inc"
#include "mi_init_delay.inc"
#include "mi_length.inc"

static void mi_init_mode(struct accu_result *result)
{
    const unsigned parameter = accu_test_argument();
    if (parameter == 0)
        test(result);
    else if (parameter == 1 || parameter == 2)
        mi_init_consume(result, parameter);
    else if (parameter == DELAY_TRANSITION || parameter == DELAY_REPRESENTATION)
        mi_init_delay(result, parameter);
    else if (parameter == MI_LENGTH_FORWARD || parameter == MI_LENGTH_REVERSE)
        mi_length(result, parameter == MI_LENGTH_REVERSE);
    else
        accu_skip(result, ACCU_SKIP_TARGETED);
}

static const struct accu_parameter_range init_ranges[] = {
    {1, 2, 1, "INIT-consuming stores"},
    {DELAY_TRANSITION, DELAY_TRANSITION, 1, "Broadcast DELAY INIT consumption"},
    {DELAY_REPRESENTATION, DELAY_REPRESENTATION, 1, "Broadcast DELAY register value"},
    {MI_LENGTH_FORWARD, MI_LENGTH_REVERSE, 1, "INIT-clear length latch, reciprocal orders"},
};
static const struct accu_parameters init_parameters = {
    .ranges = init_ranges, .range_count = sizeof init_ranges / sizeof *init_ranges,
};
const struct accu_test_meta accu_meta_1438 = {.parameters = &init_parameters};

ACCU_TEST_TABLE(accu_mi_init_mode_tests) = {
    {ACCU_MI_INIT_MODE, "mi.init-mode", mi_init_mode, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI,
     .meta = &accu_meta_1438},
    {0},
};
