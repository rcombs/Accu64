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
enum { PATCH_STORE, SHAM_STORE, NO_STORE };
enum { COMPACT, ORIGINAL, OVERLAP, PAIR_FORWARD, PAIR_REVERSE };
enum { BAD_SETUP = 1, BAD_TAG = 2, BAD_EXECUTION = 4, BAD_BACKING = 8, BAD_STAMP = 16 };

struct trace {
    uint32_t stamp[6], executed, backing, guard, bank_lo, bank_hi, bank_word;
    uint32_t before[3], after[3], stage, issue, operand, patch, entry, flags, origin, phase;
};
struct visit {
    uint32_t group, mode, gap, cut, setup, store, clocks, errors;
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
    {CSL_TARGET, CSL_TARGET - 8}, {CSL_TARGET, CSL_TARGET - 12},
};
struct overlap_gap { uint8_t nops, clocks_lo, clocks_hi, extra_lo, extra_hi; };
/* Same-index timings and excess over the matched no-store visit.
   The posted SW (VR4300 §4.9) overlaps the refill through gap 4. */
static const struct overlap_gap gaps[] = {
    {0, 117, 118, 4, 6}, {1, 116, 117, 4, 5}, {4, 113, 114, 1, 2},
    {8, 112, 113, 0, 0}, {16, 112, 113, 0, 0}, {32, 112, 113, 0, 0},
};
#define ARRAY_COUNT(a) (sizeof(a) / sizeof *(a))
#define PACKET ((struct packet *)ACCU_SCRATCH(probe_packet))
enum {
    ORIGINAL_CUTS = 5, OVERLAP_CUTS = 2, COMPACT_GAPS = 2,
    INDEX_VISITS = 2 * 2 * 3 * INDEX_MODES * 2,
    BRANCH_VISITS = ARRAY_COUNT(targets) * BRANCH_MODES * 2,
    COMPACT_VISITS = 2 * (INDEX_VISITS + BRANCH_VISITS + (COMPACT_GAPS * 2 + 1) * OVERLAP_CUTS * INDEX_MODES),
    ORIGINAL_VISITS = 6 * (INDEX_VISITS + ORIGINAL_CUTS * BRANCH_MODES * 2),
    OVERLAP_VISITS = 6 * (BRANCH_VISITS + (ARRAY_COUNT(gaps) * 2 + 1) * OVERLAP_CUTS * INDEX_MODES),
    PAIR_PLACEMENTS = 4, PAIR_CUTS = 2,
    PAIR_MODE_STRIDE = PAIR_PLACEMENTS * PAIR_CUTS,
    PAIR_STORE_STRIDE = PAIR_MODE_STRIDE * INDEX_MODES,
    PAIR_GAP_STRIDE = 2 * PAIR_STORE_STRIDE,
    PAIR_PHASE_VISITS = 2 * PAIR_GAP_STRIDE,
    PAIR_HISTORY_VISITS = 2 * PAIR_CUTS * 2,
    PAIR_COMPACT_PHASE_VISITS = PAIR_PLACEMENTS * PAIR_CUTS,
    PAIR_VISITS = 6 * (PAIR_PHASE_VISITS + PAIR_HISTORY_VISITS),
};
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
               COMPACT_VISITS + 2 * PAIR_COMPACT_PHASE_VISITS <= OVERLAP_VISITS &&
               ORIGINAL_VISITS <= OVERLAP_VISITS && PAIR_VISITS <= OVERLAP_VISITS &&
               sizeof(struct packet) + OVERLAP_VISITS * sizeof(struct visit) <= ACCU_probe_packet_BYTES,
               "CSL1 report layout");
_Static_assert(CSL_PAIR_LINE + 20 + 4 * PAIR_CUTS < CSL_OVERLAP_CLOSE &&
               CSL_PAIR_LINE + 8 - 4 * 9 >= CSL_SEQUENCE &&
               CSL_PAIR_PRIME / 2048 == CSL_PAIR_LINE / 2048, "CSL1 pair body layout");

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
    const bool indexed = v->group != 0;
    const bool pair = v->group == CSL_PAIR_GROUP;
    const bool warm = indexed || v->setup;
    if (pair && !(s->bank_word & BANK))
        errors |= BAD_STAMP;
    if ((warm && (!valid_tag(s->before[0], s->patch) || !valid_tag(s->before[1], s->entry))) ||
            (!warm && ((s->before[0] | s->before[1]) & 0x80)) ||
            !valid_tag(s->before[2], CSL_BODY + CSL_SENTINEL) ||
            (indexed && v->mode == OTHER_INDEX ? s->after[2] & 0x80 :
                 !valid_tag(s->after[2], CSL_BODY + CSL_SENTINEL)) ||
            !valid_tag(s->after[0], s->patch) ||
            ((pair || v->group == CSL_OVERLAP_GROUP || (!indexed && v->cut >= ORIGINAL_CUTS)) &&
             !valid_tag(s->after[1], s->entry)))
        errors |= BAD_TAG;

    const bool current_index = v->mode == CACHED_INDEX || v->mode == UNCACHED_INDEX;
    const bool older_target = v->cut == 0 || v->cut == 1 || v->cut == 4;
    const bool new_instruction = indexed ?
        v->store == PATCH_STORE && current_index && v->cut >= 2 :
        !warm && (v->mode != IN_JR_SLOT || !older_target);
    if (s->guard != CSL_RETURN_GUARD || s->executed != (new_instruction ? 2u : 1u))
        errors |= BAD_EXECUTION;
    const uint32_t sink = refresh_read((CSL_BODY + CSL_SHAM) | 0x20000000u);
    if (s->backing != (v->store == PATCH_STORE ? NEW_WORD : OLD_WORD) ||
            sink != (v->store == SHAM_STORE ? NEW_WORD : 0))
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
    s->flags |= v->group;

    if (v->group) {
        const bool pair = v->group == CSL_PAIR_GROUP;
        const bool overlap = v->group == CSL_OVERLAP_GROUP;
        const unsigned cache = pair ? CSL_PAIR_LINE / 4 + v->setup :
                               overlap ? CSL_OVERLAP_CACHE / 4 :
                                         CSL_SEQUENCE / 4 + (v->setup ? 4 : 2);
        if (v->store != NO_STORE)
            image[cache - v->gap - 1] = STORE;
        if (s->flags & CSL_PAIR_HOT_LOAD) {
            /* Same warmed LW and OR PCs. Only the OR's dependency changes
             * (VR4300 §4.6.5, load interlock). */
            image[cache - 2] = SEM_I(0x23, 7, 24, 0);
            image[cache - 1] = SEM_R((s->flags & CSL_PAIR_LOAD_USE) ? 24 : 0, 0, 24, 0, 0x25);
        }
        image[cache] = v->mode == NO_CACHE ? 0 : INVALIDATE;
        s->patch = CSL_BODY + 4 * (cache + v->cut);
        s->entry = CSL_BODY + CSL_SEQUENCE;
        s->operand = v->mode == OTHER_INDEX ? CSL_BODY + CSL_SENTINEL :
                     s->patch | (v->mode == UNCACHED_INDEX ? 0x20000000u : 0);
        close = pair || overlap ? CSL_OVERLAP_CLOSE : CSL_INDEX_CLOSE;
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
    s->issue = (v->store == SHAM_STORE ? CSL_BODY + CSL_SHAM : s->patch) | 0x20000000u;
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
                    for (unsigned store = PATCH_STORE; store <= SHAM_STORE; ++store) {
                        volatile struct visit *const v = &p->visits[p->count++];
                        v->group = CSL_INDEX_GROUP;
                        v->mode = mode;
                        v->gap = gap;
                        v->cut = cut;
                        v->setup = layout;
                        v->store = store;
                        v->trace.phase = phase;
                        run_visit(p, v);
                    }
}

static void overlap_visits(volatile struct packet *p, unsigned phase, bool compact)
{
    for (unsigned cut = 1; cut <= OVERLAP_CUTS; ++cut)
        for (unsigned mode = 0; mode < INDEX_MODES; ++mode)
            for (unsigned i = 0; i < ARRAY_COUNT(gaps); i += compact ? ARRAY_COUNT(gaps) - 1 : 1)
                for (unsigned store = PATCH_STORE; store <= (i ? SHAM_STORE : NO_STORE); ++store) {
                    volatile struct visit *const v = &p->visits[p->count++];
                    v->group = CSL_OVERLAP_GROUP;
                    v->mode = mode;
                    v->gap = gaps[i].nops;
                    v->cut = cut;
                    v->store = store;
                    v->trace.phase = phase;
                    run_visit(p, v);
                }
}

static void branch_visits(volatile struct packet *p, unsigned phase, unsigned cuts)
{
    for (unsigned mode = 0; mode < BRANCH_MODES; ++mode)
        for (unsigned cut = 0; cut < cuts; ++cut)
            for (unsigned warm = 0; warm < 2; ++warm) {
                volatile struct visit *const v = &p->visits[p->count++];
                v->mode = mode;
                v->cut = cut;
                v->setup = warm;
                v->trace.phase = phase;
                run_visit(p, v);
            }
}

/* Step CACHE across both halves of two instruction pairs. The store
 * position follows CACHE at constant spacing. For neighboring placements
 * the first and second successor can be the exact same patch address.
 * VR4300 §§4.6.3 and 4.6.8 describe refill and CACHE interlocks without
 * specifying how many already fetched instructions survive the invalidate. */
static void pair_visits(volatile struct packet *p, unsigned phase, bool compact, bool reverse)
{
    const unsigned count = compact ? PAIR_COMPACT_PHASE_VISITS : PAIR_PHASE_VISITS + PAIR_HISTORY_VISITS;
    for (unsigned i = 0; i < count; ++i) {
        const unsigned slot = reverse ? count - 1 - i : i;
        volatile struct visit *const v = &p->visits[p->count++];
        v->group = CSL_PAIR_GROUP;
        if (slot < PAIR_PHASE_VISITS) {
            v->setup = 2 + slot % PAIR_PLACEMENTS;
            v->cut = 1 + slot / PAIR_PLACEMENTS % PAIR_CUTS;
            v->mode = slot / PAIR_MODE_STRIDE % INDEX_MODES;
            v->store = slot / PAIR_STORE_STRIDE % 2;
            v->gap = slot / PAIR_GAP_STRIDE ? 0 : 8;
        } else {
            /* Odd/even pair at the same PCs with an independent or
             * dependent OR just before CACHE. Keep the eight-slot gap. */
            const unsigned history = slot - PAIR_PHASE_VISITS;
            v->setup = 3 + history % 2;
            v->cut = 1 + history / 2 % PAIR_CUTS;
            v->gap = 8;
            v->trace.flags = CSL_PAIR_HOT_LOAD | (history / (2 * PAIR_CUTS) ? CSL_PAIR_LOAD_USE : 0);
        }
        v->trace.phase = phase;
        run_visit(p, v);
    }
}

/* Compare the instruction that ran with the word left behind by the store. A
 * correct final word does not establish which version was fetched during the
 * overlap. */
static void score_overlap(struct accu_result *result, const volatile struct visit *row,
                          bool compact)
{
    const unsigned gap_count = compact ? COMPACT_GAPS : ARRAY_COUNT(gaps);
    const unsigned per_mode = 2 * gap_count + 1;
    const unsigned gap_step = compact ? ARRAY_COUNT(gaps) - 1 : 1;
    for (unsigned cut = 1; cut <= OVERLAP_CUTS; ++cut) {
        const volatile struct visit *const cached = row;
        for (unsigned mode = 0; mode < INDEX_MODES; ++mode, row += per_mode) {
            const bool same_index = mode <= UNCACHED_INDEX;
            const int32_t no_store = row[2].clocks;
            const int32_t control = mode == OTHER_INDEX ? 69 : 64;
            const int32_t base_lo = same_index ? 112 : control;
            const int32_t base_hi = same_index ? 113 : control;
            accu_timing_check(result, no_store, base_lo, base_hi);
            if (mode == UNCACHED_INDEX)
                accu_timing_check(result, no_store - (int32_t)cached[2].clocks, 0, 0);
            /* Each gap emits patch, sham. The first pair is followed
               by no-store. Visits here share a witnessed CPU phase. */
            for (unsigned i = 0; i < gap_count; ++i) {
                const unsigned pair = i ? 2 * i + 1 : 0;
                const struct overlap_gap band = gaps[i * gap_step];
                for (unsigned j = pair; j < pair + 2; ++j) {
                    const int32_t clocks = row[j].clocks;
                    accu_timing_check(result, clocks, same_index ? band.clocks_lo : control,
                                      same_index ? band.clocks_hi : control);
                    accu_timing_check(result, clocks - no_store, same_index ? band.extra_lo : 0,
                                      same_index ? band.extra_hi : 0);
                    if (mode == UNCACHED_INDEX)
                        accu_timing_check(result, clocks - (int32_t)cached[j].clocks, 0, 0);
                }
                accu_timing_check(result, (int32_t)(row[pair].clocks - row[pair + 1].clocks), 0, 0);
            }
        }
    }
}

static void score_pair_delta(struct accu_result *result, const volatile struct visit *row,
                             int offset, bool reverse, int lo, int hi)
{
    const volatile struct visit *const control = row + (reverse ? -offset : offset);
    const volatile struct trace *const a = &row->trace, *const b = &control->trace;
    /* A contrast needs the same CPU phase and a shared age since the
     * witnessed rising RI edge. Individual timing bounds still apply. */
    const bool matched = a->phase == b->phase &&
                         a->stamp[0] - a->bank_hi <= b->stamp[0] - b->bank_lo &&
                         b->stamp[0] - b->bank_hi <= a->stamp[0] - a->bank_lo;
    if (!matched) {
        accu_exact(result, BAD_STAMP, 0);
        return;
    }
    accu_timing_check(result, (int32_t)row->clocks - (int32_t)control->clocks, lo, hi);
}

static void score_pair(struct accu_result *result, const volatile struct visit *v, unsigned profile)
{
    const bool same = v->mode <= UNCACHED_INDEX;
    const bool history = v->trace.flags & CSL_PAIR_HOT_LOAD;
    const bool reverse = profile == PAIR_REVERSE;
    const int base = same ? (v->gap ? 112 : 117) : v->mode == OTHER_INDEX ? 69 : 64;

    if (history) {
        const bool dependent = v->trace.flags & CSL_PAIR_LOAD_USE;
        accu_timing_check(result, v->clocks, base + dependent, base + dependent + 1);
        if (dependent)
            score_pair_delta(result, v, -(PAIR_HISTORY_VISITS / 2), reverse, 0, 2);
        return;
    }
    accu_timing_check(result, v->clocks, base, base + same);
    if (profile == COMPACT)
        return;
    if (v->store == PATCH_STORE)
        score_pair_delta(result, v, PAIR_STORE_STRIDE, reverse, 0, 0);
    if (v->mode == UNCACHED_INDEX)
        score_pair_delta(result, v, -PAIR_MODE_STRIDE, reverse, 0, 0);
    if (!v->gap)
        score_pair_delta(result, v, -PAIR_GAP_STRIDE, reverse, same ? 4 : 0, same ? 6 : 0);
    if (v->cut == 1 && v->setup > 2)
        score_pair_delta(result, v, PAIR_PLACEMENTS - 1, reverse, same ? -1 : 0, same ? 1 : 0);
}

static void score_timing(struct accu_result *result, const volatile struct packet *p)
{
    static const uint8_t warm[] = {22, 23, 30, 26, 22, 24, 25};
    static const uint8_t cold[BRANCH_MODES][ARRAY_COUNT(targets)][2] = {
        {{75, 76}, {119, 121}, {126, 127}, {122, 124}, {75, 76}, {120, 121}, {122, 123}},
        {{74, 75}, {118, 120}, {125, 126}, {121, 123}, {74, 75}, {119, 120}, {121, 122}},
        {{65, 66}, {109, 111}, {120, 121}, {120, 121}, {65, 66}, {120, 121}, {120, 121}},
    };
    const bool compact = p->profile == COMPACT;

    for (unsigned i = 0; i < p->count; ++i) {
        const volatile struct visit *const v = &p->visits[i];
        if (v->group == CSL_PAIR_GROUP) {
            score_pair(result, v, p->profile);
        } else if (v->group == CSL_OVERLAP_GROUP) {
            score_overlap(result, v, compact);
            i += OVERLAP_CUTS * INDEX_MODES * ((compact ? COMPACT_GAPS : ARRAY_COUNT(gaps)) * 2 + 1) - 1;
        } else if (!v->group) {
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
        if (v->group == CSL_INDEX_GROUP && v->store == SHAM_STORE) {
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
    const bool pair_only = profile == PAIR_FORWARD || profile == PAIR_REVERSE;
    const unsigned phases = profile == COMPACT ? 2 : 6;
    const unsigned visits = profile == ORIGINAL ? ORIGINAL_VISITS :
                            profile == OVERLAP ? OVERLAP_VISITS :
                            pair_only ? PAIR_VISITS : COMPACT_VISITS + 2 * PAIR_COMPACT_PHASE_VISITS;
    const uint32_t origin = TICKS_READ();
    accu_probe_clear_buffers(PACKET, sizeof(*PACKET) + visits * sizeof(struct visit));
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
        const unsigned phase = profile == COMPACT ? 3 * i : profile == PAIR_REVERSE ? phases - 1 - i : i;

        if (pair_only) {
            pair_visits(p, phase, false, profile == PAIR_REVERSE);
            continue;
        }
        if (profile != OVERLAP)
            index_visits(p, phase);
        branch_visits(p, phase, profile == ORIGINAL ? ORIGINAL_CUTS : ARRAY_COUNT(targets));
        if (profile != ORIGINAL)
            overlap_visits(p, phase, profile == COMPACT);
        if (profile == COMPACT)
            pair_visits(p, phase, true, false);
    }
done:
    p->ri_after = refresh_read(RI_REFRESH);
    p->elapsed = TICKS_READ() - origin;

    if (p->count != visits || ((p->ri_before ^ p->ri_after) & ~(uint32_t)BANK) || accu_refresh_devices_busy())
        p->errors |= BAD_SETUP;
    accu_probe_capture(ID, (const void *)p, sizeof(*p) + p->count * sizeof(struct visit));
    accu_exact(result, p->errors, 0);
    if (!p->errors)
        score_timing(result, p);
}

static const struct accu_parameter_range ranges[] = {
    {1, 1, 1, "Original six-phase matrix"},
    {2, 2, 1, "JR boundary and store-gap sweep"},
    {3, 3, 1, "Fetch-pair parity sweep"},
    {4, 4, 1, "Fetch-pair parity sweep (reciprocal)"},
};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = ARRAY_COUNT(ranges)};
const struct accu_test_meta accu_meta_2498 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_code_store_latch_tests) = {
    {ID, "cpu.smc.posted-store-latch", code_store_latch,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2498},
    {0},
};
