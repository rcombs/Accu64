#include "code_store_latch_layout.h"
#include "count_phase.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "refresh_hw.h"
#include "scratch_code.h"
#include "semantic.h"
#include "test_policy.h"

#include <stddef.h>

enum {
    ID = 2498, MAGIC = 0x43534c31, /* CSL1 */
    OLD_WORD = SEM_I(13, 0, 2, 1), NEW_WORD = SEM_I(13, 0, 2, 2),
    STORE = SEM_I(0x2b, 4, 6, 0), INVALIDATE = SEM_I(0x2f, 5, 0, 0),
    JR_TARGET = SEM_R(7, 0, 0, 0, 8),
    RI_REFRESH = 0xa4700010u, BANK = 0x10000, ENABLE = 0x20000,
};
enum { CACHED_INDEX, UNCACHED_INDEX, OTHER_INDEX, NO_CACHE, INDEX_MODES };
enum { BEFORE_JR, NOP_BEFORE_JR, IN_JR_SLOT, BRANCH_MODES };
enum { BAD_SETUP = 1, BAD_TAG = 2, BAD_EXECUTION = 4, BAD_BACKING = 8, BAD_STAMP = 16 };

struct trace {
    uint32_t stamp[6], executed, backing, guard, bank_lo, bank_hi, bank_word;
    uint32_t before[3], after[3], stage, issue, operand, patch, entry, flags, origin, phase;
};
struct visit {
    uint32_t group, mode, gap, cut, setup, sham, clocks, errors;
    struct trace trace;
};
struct packet {
    uint32_t magic, version, profile, count, errors, elapsed, ri_before, ri_after;
    uint32_t code, wrapper, h_sync, leap;
    struct visit visits[];
};
struct branch_cut { uint16_t patch, entry; };
static const struct branch_cut targets[] = {
    {CSL_TARGET, CSL_TARGET}, {CSL_TARGET, CSL_TARGET - 4},
    {CSL_TARGET, CSL_TARGET - 32}, {CSL_TARGET, CSL_TARGET - 16},
    {CSL_TARGET + 4, CSL_TARGET},
};
#define ARRAY_COUNT(a) (sizeof(a) / sizeof *(a))
#define PACKET ((struct packet *)ACCU_SCRATCH(probe_packet))
enum { INDEX_VISITS = 2 * 2 * 3 * INDEX_MODES * 2, BRANCH_VISITS = ARRAY_COUNT(targets) * BRANCH_MODES * 2 };
extern const uint32_t csl_runner[], csl_open[], csl_close[], csl_close_end[];

_Static_assert(ACCU_SCRATCH_BASE + ACCU_grant_release_code_OFFSET == CSL_RUNNER &&
               CSL_RUNNER_BYTES <= ACCU_grant_release_code_BYTES &&
               ACCU_SCRATCH_BASE + ACCU_semantic_code_OFFSET == CSL_BODY &&
               CSL_BODY_BYTES == ACCU_semantic_code_BYTES &&
               (CSL_BODY & 0x3fff) + CSL_BODY_BYTES <= (CSL_RUNNER & 0x3fff) &&
               (CSL_RUNNER & 0x3fff) + CSL_RUNNER_BYTES < 0x4000, "CSL1 disjoint instruction lines");
_Static_assert(offsetof(struct trace, bank_lo) == CSL_BANK_LO &&
               offsetof(struct trace, before) == CSL_TAGS_BEFORE &&
               offsetof(struct trace, after) == CSL_TAGS_AFTER &&
               offsetof(struct trace, phase) == CSL_PHASE &&
               sizeof(struct visit) == 136 && offsetof(struct packet, visits) == 48 &&
               sizeof(struct packet) + (INDEX_VISITS + BRANCH_VISITS) * 6 * sizeof(struct visit) <= ACCU_probe_packet_BYTES,
               "CSL1 report layout");

static bool valid_tag(uint32_t tag, uint32_t address)
{
    return (tag & 0x0fffff80) == (((address & 0x1ffff000) >> 4) | 0x80);
}

static unsigned grade(volatile struct visit *v, uint32_t initial)
{
    const volatile struct trace *const s = &v->trace;
    unsigned errors = 0;
    uint32_t cycles = 0;
    if (!s->stage || !accu_count_phase_cycles(s->stamp, &cycles) ||
            s->bank_hi - s->bank_lo > 64 || s->stamp[0] - s->bank_hi - CSL_BANK_LEAD > 64 ||
            ((s->bank_word ^ initial) & ~(uint32_t)BANK))
        errors |= BAD_STAMP;
    const unsigned half = s->stamp[1] - s->stamp[0] - 1;
    if (half >= 2 || 2 * ((s->stamp[0] - s->origin) % 3) + half != s->phase)
        errors |= BAD_STAMP;
    v->clocks = cycles;
    const bool warm = v->group == CSL_INDEX_GROUP || v->setup;
    if ((warm && (!valid_tag(s->before[0], s->patch) || !valid_tag(s->before[1], s->entry))) ||
            (!warm && ((s->before[0] | s->before[1]) & 0x80)) ||
            !valid_tag(s->before[2], CSL_BODY + CSL_SENTINEL) ||
            (v->group == CSL_INDEX_GROUP && v->mode == OTHER_INDEX ? s->after[2] & 0x80 :
                 !valid_tag(s->after[2], CSL_BODY + CSL_SENTINEL)) ||
            !valid_tag(s->after[0], s->patch))
        errors |= BAD_TAG;
    const bool current_index = v->mode == CACHED_INDEX || v->mode == UNCACHED_INDEX;
    const bool older_target = v->cut == 0 || v->cut == 1 || v->cut == 4;
    const bool new_instruction = v->group == CSL_INDEX_GROUP ?
        !v->sham && current_index && v->cut >= 2 :
        !warm && (v->mode != IN_JR_SLOT || !older_target);
    if (s->guard != CSL_RETURN_GUARD || s->executed != (new_instruction ? 2u : 1u))
        errors |= BAD_EXECUTION;
    const uint32_t sink = refresh_read((CSL_BODY + CSL_SHAM) | 0x20000000u);
    if (s->backing != (v->sham ? OLD_WORD : NEW_WORD) || sink != (v->sham ? NEW_WORD : 0))
        errors |= BAD_BACKING;
    return errors;
}

static void run_visit(volatile struct packet *p, volatile struct visit *v)
{
    uint32_t image[CSL_BODY_BYTES / 4] = {0};
    memcpy(image, csl_open, CSL_SEQUENCE);
    uint32_t *const sequence = &image[CSL_SEQUENCE / 4];
    volatile struct trace *const s = &v->trace;
    size_t close = CSL_BRANCH_CLOSE;
    s->origin = p->elapsed;
    s->flags = v->group;
    if (v->group == CSL_INDEX_GROUP) {
        const unsigned cache = v->setup ? 4 : 2;
        const unsigned patch = cache + v->cut;
        sequence[cache - v->gap - 1] = STORE;
        sequence[cache] = v->mode == NO_CACHE ? 0 : INVALIDATE;
        s->patch = CSL_BODY + CSL_SEQUENCE + 4 * patch;
        s->entry = CSL_BODY + CSL_SEQUENCE;
        s->operand = v->mode == OTHER_INDEX ? CSL_BODY + CSL_SENTINEL :
                     s->patch | (v->mode == UNCACHED_INDEX ? 0x20000000u : 0);
        close = CSL_INDEX_CLOSE;
    } else {
        static const unsigned store_slots[] = {3, 2, 5};
        sequence[4] = JR_TARGET;
        sequence[store_slots[v->mode]] = STORE;
        s->patch = CSL_BODY + targets[v->cut].patch;
        s->entry = CSL_BODY + targets[v->cut].entry;
        s->flags |= v->setup ? CSL_WARM_TARGET : 0;
    }
    image[(s->patch - CSL_BODY) / 4] = OLD_WORD;
    memcpy(&image[close / 4], csl_close, 4 * (csl_close_end - csl_close));
    s->issue = (v->sham ? CSL_BODY + CSL_SHAM : s->patch) | 0x20000000u;
    accu_install_code((void *)CSL_BODY, image, sizeof image);
    ((void (*)(volatile struct trace *))CSL_RUNNER)(s);
    v->errors = grade(v, p->ri_before);
    p->errors |= v->errors;
}

static void index_visits(volatile struct packet *p, unsigned phase)
{
    for (unsigned layout = 0; layout < 2; ++layout)
        for (unsigned gap = 0; gap < 2; ++gap)
            for (unsigned cut = 1; cut <= 3; ++cut)
                for (unsigned mode = 0; mode < INDEX_MODES; ++mode)
                    for (unsigned sham = 0; sham < 2; ++sham) {
                        volatile struct visit *const v = &p->visits[p->count++];
                        v->group = CSL_INDEX_GROUP;
                        v->mode = mode;
                        v->gap = gap;
                        v->cut = cut;
                        v->setup = layout;
                        v->sham = sham;
                        v->trace.phase = phase;
                        run_visit(p, v);
                    }
}

static void branch_visits(volatile struct packet *p, unsigned phase)
{
    for (unsigned mode = 0; mode < BRANCH_MODES; ++mode)
        for (unsigned cut = 0; cut < ARRAY_COUNT(targets); ++cut)
            for (unsigned warm = 0; warm < 2; ++warm) {
                volatile struct visit *const v = &p->visits[p->count++];
                v->mode = mode;
                v->cut = cut;
                v->setup = warm;
                v->trace.phase = phase;
                run_visit(p, v);
            }
}

static void score_timing(struct accu_result *result, const volatile struct packet *p)
{
    static const uint8_t warm[] = {22, 23, 30, 26, 22};
    static const uint8_t cold[BRANCH_MODES][ARRAY_COUNT(targets)][2] = {
        {{75, 76}, {119, 121}, {126, 127}, {122, 124}, {75, 76}},
        {{74, 75}, {118, 120}, {125, 126}, {121, 123}, {74, 75}},
        {{65, 66}, {109, 111}, {120, 121}, {120, 121}, {65, 66}},
    };
    for (unsigned i = 0; i < p->count; ++i) {
        const volatile struct visit *const v = &p->visits[i];
        if (v->group != CSL_INDEX_GROUP) {
            if (v->setup)
                accu_timing_check(result, v->clocks, warm[v->cut], warm[v->cut]);
            else
                accu_timing_check(result, v->clocks, cold[v->mode][v->cut][0], cold[v->mode][v->cut][1]);
        } else if (v->mode <= UNCACHED_INDEX) {
            accu_timing_check(result, v->clocks, 69 - v->gap, 70 - v->gap);
        } else {
            const int32_t clocks = v->mode == OTHER_INDEX ? 21 : 16;
            accu_timing_check(result, v->clocks, clocks, clocks);
        }
        /* Each pair is emitted as patch, sham. The adjacent alias
           pair shares its layout, phase and all other controls. */
        if (v->group == CSL_INDEX_GROUP && v->sham) {
            const volatile struct visit *const patch = v - 1;
            accu_timing_check(result, (int32_t)(patch->clocks - v->clocks), 0, 0);
            if (v->mode == UNCACHED_INDEX) {
                const volatile struct visit *const cached = v - 2;
                accu_timing_check(result, (int32_t)(v->clocks - cached->clocks), 0, 0);
            }
        }
    }
}

static void code_store_latch(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (accu_refresh_devices_busy()) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    const unsigned profile = accu_test_argument();
    const unsigned phases = profile ? 6 : 2;
    const uint32_t origin = TICKS_READ();
    accu_probe_clear_buffers(PACKET, sizeof(*PACKET) + phases * (INDEX_VISITS + BRANCH_VISITS) * sizeof(struct visit));
    volatile struct packet *const p = UncachedAddr(PACKET);
    p->magic = MAGIC;
    p->version = 1;
    p->profile = profile;
    p->elapsed = origin;
    p->code = CSL_BODY;
    p->wrapper = CSL_RUNNER;
    p->ri_before = refresh_read(RI_REFRESH);
    if (!(p->ri_before & ENABLE) || !accu_probe_quiet_ntsc_video()) {
        p->errors = BAD_SETUP;
        goto done;
    }
    p->h_sync = refresh_read(0xa440001c);
    p->leap = refresh_read(0xa4400020);
    accu_install_code((void *)CSL_RUNNER, csl_runner, CSL_RUNNER_BYTES);
    for (unsigned i = 0; i < phases; ++i) {
        const unsigned phase = profile ? i : 3 * i;
        index_visits(p, phase);
        branch_visits(p, phase);
    }
done:
    p->ri_after = refresh_read(RI_REFRESH);
    p->elapsed = TICKS_READ() - origin;
    if (((p->ri_before ^ p->ri_after) & ~(uint32_t)BANK) || accu_refresh_devices_busy())
        p->errors |= BAD_SETUP;
    accu_probe_capture(ID, (const void *)p, sizeof(*p) + p->count * sizeof(struct visit));
    accu_exact(result, p->errors, 0);
    if (!p->errors)
        score_timing(result, p);
}

static const struct accu_parameter_range ranges[] = {{1, 1, 1, "All six CPU phases"}};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = ARRAY_COUNT(ranges)};
const struct accu_test_meta accu_meta_2498 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_code_store_latch_tests) = {
    {ID, "cpu.smc.posted-store-latch", code_store_latch,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2498},
    {0},
};
