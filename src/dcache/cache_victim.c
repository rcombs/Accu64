#include "test_policy.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "cache_victim.h"
#include "contention/device_overlap.h"
#include "memory/memory_map.h"
#include "rdp/rdp_vi.h"

#include <rdk.h>

static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const mi = (void *)0xa4300008u;
static uint32_t saved_vi[14];
static volatile uint32_t *const mi_mask = (void *)0xa430000cu;
static bool selected_vi_irq;
static uint32_t saved_mi_mask;

static void restore(void)
{
    accu_vi_stop_scanout();
    accu_overlap_ai_restore();
    for (unsigned i = 1; i < 14; ++i)
        vi[i] = i == 4 ? 0 : saved_vi[i];
    if (selected_vi_irq) {
        unsigned command = 0;
        for (unsigned i = 0; i < 6; ++i)
            command |= ((saved_mi_mask & (1u << i)) ? 2u : 1u) << (2 * i);
        *mi_mask = command;
        selected_vi_irq = false;
    }
    vi[0] = saved_vi[0];
    __asm__ volatile("sync" ::: "memory");
}

bool accu_cache_probe_claim(struct accu_result *result)
{
    if (*mi & 4) {
        accu_skip(result, 1);
        return false;
    }
    if (!accu_overlap_ai_claim(result))
        return false;
    for (unsigned i = 0; i < 14; ++i)
        saved_vi[i] = vi[i];
    accu_on_cleanup(restore);

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    return true;
}

bool accu_cache_probe_claim_vi_irq(struct accu_result *result)
{
    if (!accu_cache_probe_claim(result))
        return false;
    saved_mi_mask = *mi_mask;
    selected_vi_irq = true;
    *mi_mask = 0x595; /* Select VI as the only source on CPU IP2. */
    __asm__ volatile("sync" ::: "memory");
    return true;
}

static void restore_with_sp(void)
{
    accu_probe_restore_sp_video();
    restore();
}

bool accu_cache_probe_claim_vi_irq_sp(struct accu_result *result)
{
    if (!accu_cache_probe_claim_vi_irq(result) || !accu_probe_claim_sp_video(result))
        return false;
    accu_on_cleanup(restore_with_sp);
    return true;
}

void accu_cache_sustain(struct accu_result *);

__attribute__((section(".text.accu64.after_timing.cache_refill_dispatch")))

/* The accesses leading up to the final miss are part of the input. They determine
 * which line the miss displaces and whether it needs writing back. */
static void cache_short_profile(struct accu_result *result)
{
    if (accu_test_argument())
        accu_cache_sustain(result);
    else
        accu_cache_short(result);
}

enum cache_short_profile accu_cache_short_profile;

static const struct accu_parameter_alias aliases_1362[] = {
    {"regions", &accu_cache_short_profile, 1, sizeof accu_cache_short_profile},
    {"retouch", &accu_cache_short_profile, 2, sizeof accu_cache_short_profile},
};

static const struct accu_parameter_range ranges_1362[] = {
    {0x1, 0x7, 1, "Cache profile"},
};

static const struct accu_parameters parameters_1362 = {
    .ranges = ranges_1362,
    .range_count = 1,
    .aliases = aliases_1362,
    .alias_count = 2
};

const struct accu_test_meta accu_meta_1362 = {
    .parameters = &parameters_1362
};

ACCU_TEST_TABLE(accu_cache_victim_tests) = {
    ACCU_ON_DEMAND(CACHE_VICTIM_FIRST, "cpu.dcache-victim-walk", accu_cache_walk, .flags = ACCU_TEST_QUIET),
    ACCU_ON_DEMAND(CACHE_VICTIM_FIRST + 1, "cpu.dcache-victim-dependency", accu_cache_dependency, .flags = ACCU_TEST_QUIET),
    ACCU_ON_DEMAND(CACHE_VICTIM_FIRST + 2, "cpu.dcache-victim-window", accu_cache_window, .flags = ACCU_TEST_QUIET),
    ACCU_ON_DEMAND(CACHE_VICTIM_FIRST + 3, "cpu.dcache-victim-phase", accu_cache_phase, .flags = ACCU_TEST_QUIET),
    ACCU_ON_DEMAND(CACHE_VICTIM_FIRST + 4, "cpu.dcache-victim-admission", accu_cache_admission, .flags = ACCU_TEST_QUIET),
    ACCU_ON_DEMAND(CACHE_VICTIM_FIRST + 5, "cpu.dcache-victim-history", accu_cache_history, .flags = ACCU_TEST_QUIET),
    {CACHE_VICTIM_SHORT, "cpu.dcache-short-refill-history", cache_short_profile,
     .on_demand = true, .expansion = true, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI,
     .meta = &accu_meta_1362},
    {0},
};
