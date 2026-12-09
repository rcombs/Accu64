#include "cache_victim.h"
#include "dcache_index_spacing.h"
#include "dcache_index.h"
#include "rdp_vi.h"

#include <libdragon.h>
#include <string.h>

enum {
    VISITS = 2, MODES = 2, GAPS = 5, BURSTS = 5, SUFFIXES = 2, VARIANTS = 2,
    LINE_WORDS = INDEX_SPACING_LINE_BYTES / 4, DATA_WORD = INDEX_SPACING_DATA_OFFSET / 4,
    CODE_WORD = INDEX_SPACING_CODE_OFFSET / 4, DISTINCT_WORD = INDEX_SPACING_READ_OFFSET / 4,
    BODY_WORDS = INDEX_SPACING_BODY_WORDS, ARMS_PER_MODE = GAPS * BURSTS * SUFFIXES * VARIANTS,
    ARMS = VISITS * MODES * ARMS_PER_MODE,
    BEFORE = DATA_WORD - 1, AFTER = DATA_WORD + (INDEX_SPACING_LINES + 1) * LINE_WORDS,
    VI_MODE = 0x13016, H_VISIBLE = 0x006c02ec, MI_VI = 8,
    BAD_DEVICE = 1, BAD_VIDEO = 2, BAD_EDGE = 4, BAD_ISSUE_PHASE = 8, BAD_DATA = 16, BAD_ORDER_PHASE = 32,
    BAD_COUNTS = 64, BAD_PAIR_PHASE = 128, BAD_TIMING = 256, BAD_COMPLETE = 512,
    BODY_I_INDEX = (ACCU_SCRATCH_BASE + ACCU_dcache_scratch_OFFSET + INDEX_SPACING_CODE_OFFSET) %
                   INDEX_SPACING_I_BYTES,
    RUNNER_I_INDEX = (ACCU_SCRATCH_BASE + ACCU_index_spacing_runner_OFFSET) % INDEX_SPACING_I_BYTES,
};

static const unsigned clocks[GAPS] = {0, 2, 4, 8, INDEX_SPACING_MAX_GAP};
/* Same-population change from the zero-gap issue duration. The two VI
 * configurations have different stalls during a dense dirty burst. */
static const struct issue_bounds { int16_t min, max; } dirty_gap_delta[MODES][GAPS] = {
    {{0, 0}, {-1, 1}, {-1, 1}, {-1, 2}, {57, 62}},
    {{0, 0}, {-6, 6}, {-5, 5}, {-3, 3}, {26, 40}},
};
/* Keep the original small-data object so timing-sensitive resident state
 * in other overlays stays at the same cache indices. */
static const unsigned populations[] = {2, INDEX_SPACING_LINES};
static volatile uint32_t *const vi = (void *)0xa4400000u;
#define SCANOUT ACCU_SCRATCH_ARRAY(beam_counter_scanout, uint16_t)
#define DISTINCT_TAG UINT32_C(0x4b852c3d)
#define GUARD_TAG UINT32_C(0xcbd38764)
ACCU_SCRATCH_CHECK(dcache_scratch, 8192, 8192);
ACCU_SCRATCH_CHECK(index_spacing_runner, INDEX_SPACING_RUNNER_BYTES, INDEX_SPACING_I_LINE);
ACCU_SCRATCH_BEFORE(dcache_scratch, index_spacing_runner);
ACCU_SCRATCH_BEFORE(index_spacing_runner, beam_counter_scanout);
_Static_assert(INDEX_SPACING_CODE_OFFSET % INDEX_SPACING_I_LINE == 0 &&
               RUNNER_I_INDEX + INDEX_SPACING_RUNNER_BYTES <= BODY_I_INDEX &&
               BODY_I_INDEX + INDEX_SPACING_CODE_BYTES <= INDEX_SPACING_I_BYTES,
               "Runner and CACHE body must occupy disjoint instruction-cache indices");
_Static_assert(INDEX_SPACING_READ_FLAG > INDEX_SPACING_LINES, "Dirty count must fit below read flag");
ACCU_SCRATCH_BEFORE(beam_counter_scanout, probe_packet);
_Static_assert((DISTINCT_WORD + 1) * sizeof(uint32_t) <= ACCU_dcache_scratch_BYTES, "Index work area");
ACCU_SCRATCH_CHECK(beam_counter_scanout, 320 * 240 * sizeof(uint16_t), 64);
_Static_assert(CODE_WORD + BODY_WORDS + 2 < DISTINCT_WORD && AFTER < CODE_WORD, "Disjoint working sets");

struct timing {
    uint32_t edge_before, edge_after, line_at_arm, line_after_order;
    uint32_t issue_begin, issue_end, order_begin, order_end, sync_end, value, line_end;
    uint32_t prime_errors, writeback_errors, invalid_errors;
};

struct devices {
    uint32_t sp, dp, mi, ai, length, pi, si, vi, horizontal;
};

struct sample {
    uint32_t sequence, visible, spacing, burst, read, dirty, errors;
    struct timing time;
    struct devices before, after;
};

struct spacing_report {
    uint32_t magic, version, count, failures, target, distinct, code, origin;
    struct sample samples[ARMS];
};
_Static_assert(sizeof(struct spacing_report) <= ACCU_probe_packet_BYTES, "Capture size");
_Static_assert(offsetof(struct timing, invalid_errors) == IX_INVALID_ERRORS &&
               sizeof(struct timing) == IX_TIMING_BYTES && sizeof(struct sample) == 156,
               "Capture layout");
extern const uint32_t accu_index_spacing_runner[INDEX_SPACING_RUNNER_BYTES / sizeof(uint32_t)];
typedef unsigned spacing_runner(const uint32_t *, volatile struct timing *, const uint32_t *, unsigned);


static void barrier(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static uint32_t reg(uint32_t address)
{
    return *(volatile const uint32_t *)(uintptr_t)address;
}

static struct devices devices(void)
{
    return (struct devices){reg(0xa4040010), reg(0xa410000c), reg(0xa4300008),
                            reg(0xa450000c), reg(0xa4500004), reg(0xa4600010),
                            reg(0xa4800018), vi[0], vi[9]};
}

static bool quiet(struct devices d, bool visible)
{
    /* VI and the idle overlay-load PI interrupt may already be pending. */
    return (d.sp & 0xd) == 1 && !(d.dp & 0x742) && !(d.mi & 0x27) &&
           !(d.ai & 0xc0000000) && !d.length && !((d.pi | d.si) & 3) &&
           d.vi == VI_MODE && d.horizontal == (visible ? H_VISIBLE : 0);
}

static bool wait_line(unsigned line)
{
    uint32_t start = TICKS_READ();
    do {
        if ((vi[4] & 0x3fe) == line)
            return true;
    } while (TICKS_READ() - start < TICKS_FROM_MS(40));
    return false;
}

static bool setup_video(bool visible)
{
    accu_vi_stop_scanout();
    const uint32_t geometry[] = {
        0, PhysicalAddr(SCANOUT), 320, INDEX_SPACING_BEAM, 0, 0x03e52239,
        525, 3093, 0x0c150c15, 0, 0x03ff0000, 0x000e0204, 512, 1024,
    };
    for (unsigned i = 1; i < sizeof geometry / sizeof *geometry; ++i)
        if (i != 4)
            vi[i] = geometry[i];
    vi[0] = VI_MODE;
    barrier();
    if (!wait_line(0) || !wait_line(522))
        return false;
    vi[9] = visible ? H_VISIBLE : 0;
    vi[10] = 0x002501ff;
    barrier();
    return wait_line(0);
}

static uint32_t neighbor(unsigned index, unsigned word)
{
    return GUARD_TAG ^ (index << 8) ^ word;
}

static void prepare_data(unsigned burst, bool dirty)
{
    data_cache_hit_writeback_invalidate(accu_dcache_scratch + BEFORE,
                                        (AFTER - BEFORE + 1) * sizeof(uint32_t));
    data_cache_hit_writeback_invalidate(accu_dcache_scratch + DISTINCT_WORD, sizeof(uint32_t));
    volatile uint32_t *ram = UncachedAddr(accu_dcache_scratch);
    ram[BEFORE] = GUARD_TAG;
    ram[AFTER] = ~GUARD_TAG;
    ram[DISTINCT_WORD] = DISTINCT_TAG;
    for (unsigned i = 0; i <= INDEX_SPACING_LINES; ++i) {
        const bool matched_clean = !dirty && i >= INDEX_SPACING_LINES - burst && i < INDEX_SPACING_LINES;
        ram[DATA_WORD + i * LINE_WORDS] = (matched_clean ? INDEX_SPACING_DIRTY : INDEX_SPACING_INITIAL) | i;
        for (unsigned w = 1; w < LINE_WORDS; ++w)
            ram[DATA_WORD + i * LINE_WORDS + w] = neighbor(i, w);
    }
    barrier();
}

static const uint32_t *prepare_code(unsigned spacing)
{
    uint32_t *code = accu_dcache_scratch + CODE_WORD;
    data_cache_hit_writeback_invalidate(code, (BODY_WORDS + 2) * sizeof(*code));
    volatile uint32_t *ram = UncachedAddr(code);
    for (unsigned i = 0; i < BODY_WORDS; ++i)
        ram[i] = 0;  /* NOP */
    for (unsigned i = 0; i < INDEX_SPACING_LINES; ++i) {
        unsigned word = BODY_WORDS - 1 - (INDEX_SPACING_LINES - 1 - i) * (1 + spacing);
        ram[word] = 0xbc810000u | (i * INDEX_SPACING_LINE_BYTES);  /* CACHE 0x01, offset(a0) */
    }
    ram[BODY_WORDS] = 0x00600008u;  /* JR v1 */
    ram[BODY_WORDS + 1] = 0;
    barrier();
    inst_cache_hit_invalidate(code, (BODY_WORDS + 2) * sizeof(*code));
    /* Start at the first CACHE at every gap. The final CACHE remains
       at the same PC, and every clean/dirty pair runs identical code. */
    return code + BODY_WORDS - 1 - (INDEX_SPACING_LINES - 1) * (1 + spacing);
}

static bool ordered_counts(volatile const struct timing *t)
{
    /* Signed differences preserve ordering across a Count wrap. */
    return (int32_t)(t->issue_end - t->issue_begin) > 0 &&
           (int32_t)(t->order_begin - t->issue_end) > 0 &&
           (int32_t)(t->order_end - t->order_begin) > 0 &&
           (int32_t)(t->sync_end - t->order_end) > 0;
}

static bool phases_overlap(volatile const struct timing *clean, volatile const struct timing *dirty,
                           uint32_t clean_phase, uint32_t dirty_phase)
{
    return clean_phase - clean->edge_after <= dirty_phase - dirty->edge_before &&
           dirty_phase - dirty->edge_after <= clean_phase - clean->edge_before;
}

static int32_t issue_delta(volatile const struct timing *base, volatile const struct timing *other)
{
    return (int32_t)(other->issue_end - other->issue_begin) -
           (int32_t)(base->issue_end - base->issue_begin);
}

static bool admission_in_bounds(volatile const struct sample *sample, int32_t issue)
{
    switch (sample->burst) {
    case 1: return issue >= 1 && issue <= 3;
    case 2: return issue >= 3 && issue <= 5;
    case 3: return issue >= 4 && issue <= 8;
    case 4:
        if (sample->spacing == 0)
            return issue >= 8 && issue <= 12;
        if (sample->visible && sample->spacing == 4)
            return issue >= 19 && issue <= 23;
        return issue >= 6 && issue <= 10;
    default:
        return sample->visible || sample->spacing != INDEX_SPACING_MAX_GAP ||
               (issue >= 31 && issue <= 33);
    }
}

static uint32_t score_pair(volatile const struct sample *first, volatile const struct sample *second)
{
    volatile const struct timing *clean = first->dirty ? &second->time : &first->time;
    volatile const struct timing *dirty = first->dirty ? &first->time : &second->time;
    if (!phases_overlap(clean, dirty, clean->issue_begin, dirty->issue_begin) ||
        !phases_overlap(clean, dirty, clean->order_begin, dirty->order_begin))
        return BAD_PAIR_PHASE;

    const int32_t issue = issue_delta(clean, dirty);
    const bool legacy_suffix = first->burst == 2 || first->burst == INDEX_SPACING_LINES;
    const int32_t ordered = (int32_t)(dirty->order_end - dirty->order_begin) -
                            (int32_t)(clean->order_end - clean->order_begin);
    const bool same_final_sync = dirty->sync_end - dirty->order_end == clean->sync_end - clean->order_end;
    return !admission_in_bounds(first, issue) ||
           (legacy_suffix && (ordered < -1 || ordered > 2)) || !same_final_sync ? BAD_TIMING : 0;
}

static uint32_t score_spacing(volatile const struct sample *zero, volatile const struct sample *sample,
                              unsigned gap)
{
    volatile const struct timing *base = &zero->time;
    volatile const struct timing *other = &sample->time;
    if (!phases_overlap(base, other, base->issue_begin, other->issue_begin))
        return BAD_PAIR_PHASE;

    const int32_t expected = (INDEX_SPACING_LINES - 1) * clocks[gap] / 2;
    const struct issue_bounds bounds = sample->dirty ? dirty_gap_delta[sample->visible][gap] :
                                                       (struct issue_bounds){expected - 1, expected + 1};
    const int32_t delta = issue_delta(base, other);
    return delta < bounds.min || delta > bounds.max ? BAD_TIMING : 0;
}

static uint32_t score_spacing_group(volatile struct sample *group, bool reverse)
{
    const unsigned per_gap = BURSTS * SUFFIXES * VARIANTS;
    uint32_t failures = 0;
    for (unsigned gap = 1; gap < GAPS; ++gap)
        for (unsigned arm = per_gap - SUFFIXES * VARIANTS; arm < per_gap; ++arm) {
            const unsigned spaced_arm = gap * per_gap + arm;
            volatile const struct sample *zero = &group[reverse ? ARMS_PER_MODE - 1 - arm : arm];
            volatile struct sample *s = &group[reverse ? ARMS_PER_MODE - 1 - spaced_arm : spaced_arm];
            if (!((zero->errors | s->errors) & ~BAD_TIMING))
                s->errors |= score_spacing(zero, s, gap);
            failures |= s->errors;
        }
    return failures;
}

static void measure(volatile struct sample *s)
{
    prepare_data(s->burst, s->dirty);
    const uint32_t *entry = prepare_code(s->spacing);
    spacing_runner *const run = (void *)ACCU_SCRATCH(index_spacing_runner);
    const unsigned args = s->burst | (s->dirty ? INDEX_SPACING_DIRTY_FLAG : 0) |
                          (s->read ? INDEX_SPACING_READ_FLAG : 0);
    s->before = devices();
    if (!quiet(s->before, s->visible) || reg(0xa430000cu) != MI_VI) {
        s->errors = BAD_DEVICE;
        return;
    }
    if (run(accu_dcache_scratch + DATA_WORD, &s->time, entry, args)) {
        s->errors = BAD_EDGE;
        return;
    }
    s->after = devices();
    if (!quiet(s->after, s->visible))
        s->errors |= BAD_DEVICE;
    volatile const struct timing *t = &s->time;
    if (!(s->after.mi & MI_VI) || (t->line_after_order & 0x3fe) != INDEX_SPACING_BEAM ||
        (t->line_end & 0x3fe) != INDEX_SPACING_BEAM)
        s->errors |= BAD_VIDEO;
    const uint32_t edge_width = t->edge_after - t->edge_before;
    if (!edge_width || edge_width > 10 || !ordered_counts(t))
        s->errors |= BAD_COUNTS;
    /* Keep visits in the original-console apertures for the +324 Count launch. */
    const uint32_t issue_age = t->issue_begin - t->edge_after;
    const uint32_t order_age = t->order_begin - t->edge_after;
    if (issue_age < 327 || issue_age > 328)
        s->errors |= BAD_ISSUE_PHASE;
    if (order_age < 838 || order_age > 844)
        s->errors |= BAD_ORDER_PHASE;
    volatile const uint32_t *ram = UncachedAddr(accu_dcache_scratch);
    if (t->prime_errors || t->writeback_errors || t->invalid_errors ||
        t->value != (s->read ? DISTINCT_TAG : 0) ||
        ram[BEFORE] != GUARD_TAG || ram[AFTER] != ~GUARD_TAG || ram[DISTINCT_WORD] != DISTINCT_TAG)
        s->errors |= BAD_DATA;
    for (unsigned i = 0; i <= INDEX_SPACING_LINES; ++i)
        for (unsigned w = 1; w < LINE_WORDS; ++w)
            if (ram[DATA_WORD + i * LINE_WORDS + w] != neighbor(i, w))
                s->errors |= BAD_DATA;
}

static void accu_index_spacing(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, 1);
        return;
    }
    if (!accu_cache_probe_claim_vi_irq(result))
        return;
    void *const runner = ACCU_SCRATCH(index_spacing_runner);
    data_cache_hit_writeback_invalidate(runner, INDEX_SPACING_RUNNER_BYTES);
    volatile uint32_t *const runner_ram = UncachedAddr(runner);
    for (unsigned i = 0; i < INDEX_SPACING_RUNNER_BYTES / sizeof *runner_ram; ++i)
        runner_ram[i] = accu_index_spacing_runner[i];
    barrier();
    inst_cache_hit_invalidate(runner, INDEX_SPACING_RUNNER_BYTES);

    struct spacing_report *report = (void *)ACCU_SCRATCH(probe_packet);
    memset(report, 0, sizeof *report);
    data_cache_hit_writeback_invalidate(report, sizeof *report);
    volatile struct spacing_report *p = UncachedAddr(report);
    p->magic = 0x49585331;
    p->version = 4;
    p->target = PhysicalAddr(accu_dcache_scratch + DATA_WORD);
    p->distinct = PhysicalAddr(accu_dcache_scratch + DISTINCT_WORD);
    p->code = PhysicalAddr(accu_dcache_scratch + CODE_WORD);
    p->origin = PhysicalAddr(SCANOUT);
    data_cache_hit_writeback_invalidate(SCANOUT, sizeof SCANOUT);
    volatile uint16_t *pixels = UncachedAddr(SCANOUT);
    for (unsigned i = 0; i < 320 * 240; ++i)
        pixels[i] = 0x296b;
    barrier();
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned order = 0; order < MODES; ++order) {
            unsigned visible = order ^ visit;
            if (!setup_video(visible)) {
                p->failures |= BAD_VIDEO;
                goto done;
            }
            volatile struct sample *group = &p->samples[p->count];
            for (unsigned n = 0; n < ARMS_PER_MODE; ++n) {
                unsigned arm = visit ? ARMS_PER_MODE - 1 - n : n;
                const unsigned population = arm / (VARIANTS * SUFFIXES) % BURSTS;
                const unsigned gap = arm / (VARIANTS * SUFFIXES * BURSTS);
                unsigned index = p->count;
                volatile struct sample *s = &p->samples[index];
                s->sequence = index;
                s->visible = visible;
                s->dirty = arm % VARIANTS;
                s->read = arm / VARIANTS % SUFFIXES;
                s->burst = population == 1 || population == BURSTS - 1 ?
                           populations[population == BURSTS - 1] : population + 1;
                s->spacing = clocks[gap];
                measure(s);
                if ((n & 1) && !s->errors && !s[-1].errors)
                    s->errors = score_pair(&s[-1], s);
                p->failures |= s->errors;
                p->count = index + 1;
            }
            p->failures |= score_spacing_group(group, visit != 0);
        }
done:
    if (p->count != ARMS)
        p->failures |= BAD_COMPLETE;
    barrier();
    accu_probe_capture(ACCU_INDEX_SPACING_ID, report, sizeof *report);
    accu_exact(result, p->failures, 0);
}

ACCU_TEST_TABLE(accu_index_spacing_tests) = {
    ACCU_ON_DEMAND(ACCU_INDEX_SPACING_ID, "cpu.dcache-index-writeback-spacing", accu_index_spacing),
    {0},
};
