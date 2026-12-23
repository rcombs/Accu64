#include "test_policy.h"
#include "boot/boot_probe.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "refresh.h"

#include <rdk.h>

enum {
    ID = 2686, MAGIC = 0x52534331, SELECTORS = 8, REGISTERS = 5, PASSES = 2, REPEATS = 2,
};
enum { BOOT_LANES, UPPER_WORD, UPPER_GROUP, SCHEDULES };
enum { BAD_SETUP = 1, BAD_MI = 2, BAD_REPEAT = 4, BAD_GROUP = 8 };

static volatile const uint32_t *const mi = (void *)0xa4300000;
static volatile const uint32_t *const ri = (void *)0xa4700000;
extern const uint32_t rdram_selector_program[], rdram_selector_program_end[];
extern const uint32_t rdram_selector_word[], rdram_selector_group[];

struct state { uint32_t mi_mode, mi_version, mi_irq, ri_mode, config, select, refresh, beam; };
struct sample {
    uint32_t pass, stride, repeat, schedule, selector, address;
    uint32_t open, close, raw[REGISTERS], settled_mi, refresh;
};
struct report {
    uint32_t magic, version, argument, failure, rows, memory, restore[4];
    struct state before, after;
    struct sample samples[PASSES * (8 + 4 + 2) * REPEATS * SCHEDULES];
};
#define report_area (*(struct report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report_area <= ACCU_probe_packet_BYTES, "Selector census packet fits");
_Static_assert(sizeof(struct sample) == 60 && offsetof(struct sample, open) == 24,
               "Selector census assembly output");

static struct state snapshot(void)
{
    volatile const uint32_t *const current = (void *)0xa4400010;
    return (struct state){mi[0], mi[1], mi[2], ri[0], ri[1], ri[3], ri[4], *current};
}

typedef void (*observer)(uint32_t, uint32_t, volatile uint32_t *);
enum { IMEM = 0xa4001600, DMEM = 0xa4000300 };

static bool install(void)
{
    const unsigned words = rdram_selector_program_end - rdram_selector_program;
    if (words > (0xa4002000u - IMEM) / 4)
        return false;
    volatile uint32_t *const imem = (void *)IMEM;
    for (unsigned i = 0; i < words; ++i)
        imem[i] = rdram_selector_program[i];
    __asm__ volatile("sync" ::: "memory");
    for (unsigned i = 0; i < words; ++i)
        if (imem[i] != rdram_selector_program[i])
            return false;
    return true;
}

static void visit(struct report *p, unsigned pass, unsigned stride, unsigned repeat,
                  unsigned schedule, unsigned selector, observer read)
{
    volatile uint32_t *const result = (void *)DMEM;
    const uint32_t address = 0xa3f00000u + selector * 0x400u;
    const uint32_t start = TICKS_READ();
    while (TICKS_READ() - start < 256) {}
    read(address, p->before.mi_mode & 0x7f, result);

    struct sample *const sample = &p->samples[p->rows++];
    *sample = (struct sample){.pass = pass, .stride = stride, .repeat = repeat, .schedule = schedule,
        .selector = selector, .address = address, .open = result[0], .close = result[1],
        .settled_mi = mi[0], .refresh = ri[4]};
    for (unsigned i = 0; i < REGISTERS; ++i)
        sample->raw[i] = result[i + 2];
    if (sample->settled_mi != p->before.mi_mode)
        p->failure |= BAD_MI;
}

static void score(struct report *p, unsigned first, unsigned count)
{
    const struct sample *const baseline = &p->samples[first];
    /* Same-lane reads must retain the read-only registers over a settled
     * repeat and when the gate remains selected. MODE is retained raw. */
    const unsigned stable[] = {0, 1, 3, 4};
    for (unsigned j = 0; j < count; ++j) {
        const struct sample *const r = baseline + j;
        for (unsigned k = 0; k < j; ++k) {
            const struct sample *const earlier = baseline + k;
            if ((r->schedule == BOOT_LANES) != (earlier->schedule == BOOT_LANES))
                continue;
            for (unsigned i = 0; i < sizeof stable / sizeof *stable; ++i)
                if (r->raw[stable[i]] != earlier->raw[stable[i]])
                    p->failure |= r->schedule == earlier->schedule ? BAD_REPEAT : BAD_GROUP;
        }
    }
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    const bool scoped = accu_test_argument() != 0;
    const unsigned memory = get_memory_size();
    if (scoped && memory != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct report *const p = &report_area;
    memset(p, 0, sizeof *p);
    p->magic = MAGIC;
    p->version = 1;
    p->argument = accu_test_argument();
    p->memory = memory;
    for (unsigned slot = 0; slot < 4; ++slot)
        p->restore[slot] = accu_boot_mode_restore(slot);
    const bool parked = accu_probe_quiet_ntsc_video();
    p->before = snapshot();
    /* The gated window touches only halted-SP memory, MI and the five
     * defined RDRAM registers. Ordinary memory and clients stay outside it. */
    if (!parked || accu_refresh_devices_busy() || (p->before.mi_mode & ~0x7fu) ||
            !(p->before.refresh & 0x20000u) || !install()) {
        p->failure = BAD_SETUP;
        goto done;
    }
    const observer readers[] = {
        (observer)IMEM,
        (observer)(IMEM + (rdram_selector_word - rdram_selector_program) * 4),
        (observer)(IMEM + (rdram_selector_group - rdram_selector_program) * 4),
    };
    const unsigned selectors = scoped ? SELECTORS : 4;
    for (unsigned pass = 0; pass < PASSES && !(p->failure & BAD_MI); ++pass) {
        const bool reverse = (pass ^ (p->argument == 2)) != 0;
        for (unsigned step = 0; step < (scoped ? 3u : 1u) && !(p->failure & BAD_MI); ++step) {
            const unsigned stride = scoped ? 1u << (reverse ? 2 - step : step) : 1;
            for (unsigned cell = 0; cell < selectors / stride && !(p->failure & BAD_MI); ++cell) {
                const unsigned selector = (reverse ? selectors / stride - cell - 1 : cell) * stride;
                const unsigned first = p->rows;
                for (unsigned repeat = 0; repeat < REPEATS && !(p->failure & BAD_MI); ++repeat)
                    for (unsigned m = 0; m < SCHEDULES && !(p->failure & BAD_MI); ++m) {
                        const unsigned schedule = reverse ? SCHEDULES - m - 1 : m;
                        visit(p, pass, stride, repeat, schedule, selector, readers[schedule]);
                    }
                score(p, first, p->rows - first);
            }
        }
    }
done:
    p->after = snapshot();
    if (p->before.mi_mode != p->after.mi_mode || p->before.mi_irq != p->after.mi_irq ||
            p->before.ri_mode != p->after.ri_mode || p->before.config != p->after.config ||
            p->before.select != p->after.select || ((p->before.refresh ^ p->after.refresh) & ~0x10000u))
        p->failure |= BAD_MI;
    accu_probe_capture(ID, p, offsetof(struct report, samples) + p->rows * sizeof p->samples[0]);
    accu_exact(result, p->failure, 0);
}

static const struct accu_parameter_range ranges[] = {{1, 2, 1, "Full census, opposite cold orders"}};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = 1};
const struct accu_test_meta accu_meta_selector_census = {.parameters = &parameters};
ACCU_TEST_TABLE(accu_rdram_selector_census_tests) = {
    {ID, "memory.rdram-selector-census", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI,
     .meta = &accu_meta_selector_census},
    {0},
};
