#include "test_policy.h"
#define LOAD_PIPE_PAIR
#define LOAD_PIPE_STATUS
#define PROBE_ID ACCU_RDP_LOAD_PIPE_STATUS
#define PROBE_WORKSPACE rdp_load_pipe_status
#include "rdp_load_pipe.inc"
#include "rdp_load_pipe_short.inc"
#include "rdp_load_pipe_fullsync.inc"
#include "rdp_load_pipe_freeze.inc"
#include "rdp_fullsync_producer.inc"

#include "run_options.h"
#include "rdp_load_pipe_running.inc"

#define COUNT(a) (sizeof(a) / sizeof *(a))

/* Choices and selector encoding belong to this test group. The shared
 * form handles presentation and editing without knowing their meaning. */
static const struct accu_run_choice load_observers[] = {
    {"STATUS only", 0}, {"STATUS then CURRENT", 1},
    {"CURRENT then STATUS", 2}, {"CLOCK / TMEM", 3},
};
static const struct accu_run_choice load_references[] = {
    {"First data END", 0}, {"Second data END", 1},
};
static const struct accu_run_choice load_freeze_choices[] = {
    {"STATUS", 0}, {"TMEM", 1}, {"Raw IRQ", 2}, {"Restart offer", 3},
};
static const struct accu_run_limit load_delay_limits[] = {{1, 0, 1, 383}, {1, 1, 1, 16383}};
static const struct accu_run_field load_fields[] = {
    {.label="Observer", .choices=load_observers, .choice_count=COUNT(load_observers), .shift=24},
    {.label="Reference", .choices=load_references, .choice_count=COUNT(load_references), .shift=16},
    {.label="Delay", .unit="Count", .initial=224, .min=1, .max=16383,
     .limits=load_delay_limits, .limit_count=COUNT(load_delay_limits)},
    {.label="Probe", .choices=load_freeze_choices, .choice_count=COUNT(load_freeze_choices)},
};
static const struct accu_run_profile load_profiles[] = {
    {.label="Two-upload cut", .fields=7},
    {.label="Short TMEM", .base=ACCU_RDP_SHORT_TMEM},
    {.label="Short FullSync", .base=ACCU_RDP_SHORT_FULLSYNC},
    {.label="Short freeze", .hint="Cold boot for each capture", .base=ACCU_RDP_SHORT_FREEZE, .fields=8},
    {.label="Resident producer", .base=ACCU_RDP_SHORT_PRODUCER},
};
const struct accu_run_schema accu_rdp_load_pipe_options = {
    "Load/pipe sampling", load_fields, COUNT(load_fields),
    load_profiles, COUNT(load_profiles),
};

SHORT_CODE static void profile(struct accu_result *result)
{
    if (accu_load_pipe_plan == ACCU_RDP_SHORT_TMEM)
        short_tmem(result);
    else if (accu_load_pipe_plan == ACCU_RDP_SHORT_FULLSYNC)
        short_fullsync(result);
    else
        fullsync_profiles(result);
}

FREEZE_CODE static void freeze_profile(struct accu_result *result)
{
    if (accu_load_pipe_plan - ACCU_RDP_SHORT_FREEZE <= 2u)
        short_freeze(result, accu_load_pipe_plan - ACCU_RDP_SHORT_FREEZE);
    else
        profile(result);
}

uint32_t accu_load_pipe_plan = 224;

bool accu_load_pipe_select_plan(uint32_t plan)
{
    const unsigned delay = plan & 0xffff;
    const unsigned limit = plan & 0x10000 ? 16384 : 384;
    const bool short_scope = plan == ACCU_RDP_SHORT_TMEM || plan == ACCU_RDP_SHORT_FULLSYNC ||
                             plan - ACCU_RDP_SHORT_FREEZE <= ACCU_RDP_SHORT_RESTART_OFFER - ACCU_RDP_SHORT_FREEZE ||
                             plan == ACCU_RDP_SHORT_PRODUCER;
    if (!short_scope && plan && (!delay || delay >= limit || (plan & 0x00fe0000) || plan >> 24 > 3))
        return false;
    accu_load_pipe_plan = plan ? plan : 224;
    return true;
}



static const struct accu_parameters parameters_1467 = {
    .select = accu_load_pipe_select_plan
};

const struct accu_test_meta accu_meta_1467 = {
    .parameters = &parameters_1467
};

ACCU_TEST_TABLE(accu_rdp_load_pipe_status_tests) = {
    {ACCU_RDP_LOAD_PIPE_STATUS, "rdp.load-pipe-status [ppm]", freeze_profile,
                   .options = &accu_rdp_load_pipe_options, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_1467},
    {RUNNING_ID, "rdp.short-tmem-running", running_tmem, .options = &accu_rdp_short_running_options,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2428},
    {0},
};
