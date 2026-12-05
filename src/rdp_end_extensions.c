#include "rdp_test.h"
#include "rdram_fixtures.h"

#include <libdragon.h>
#include <malloc.h>
#include <string.h>

enum {
    COLOR = 0, COMMANDS = 0x10000, TEXTURE = 0x14000, DEPTH = 0x20000,
    WIDTH = 256, HEIGHT = 104, SURFACE_WORDS = WIDTH * HEIGHT / 2,
    X = 8, Y_TOP = 16, Y_BOTTOM = 72, DRAW_WIDTH = 64, DRAW_ROWS = 24,
    GROUPS = 16, GROUP_DRAWS = 4, TRIANGLE_WORDS = 44, OFFERS = GROUPS + 2,
    TEX_BANK_WORDS = 512, OFFER_STEP = 8192, PRE_OFFER = 512,
    CLEAR_DP = 0x800, END_LIMIT = 2000000, TRIALS = 6,
};
enum { PACED, BULK, NOP_CONTROL, ARMS };
enum draw_mode { ORIGINAL, TEXEL0_SHADE, SHADE_0F, SHADE_0D };
enum { TEXTURE_ARMS = 6, TEXTURE_TRIALS = 2 * TEXTURE_ARMS, TEXTURE_WORDS = 16 };
enum {
    FIRST_OFFERS = 3, FIRST_TRIALS = 6,
    FREEZE = 2, SET_FREEZE = 8, CLEAR_FREEZE = 4,
    HOLD_AT = 2 * OFFER_STEP - 2 * PRE_OFFER, THAW_AT = 4 * OFFER_STEP,
    HELD_AT = 3 * OFFER_STEP,
};
enum {
    SETUP = 1, SCHEDULE = 2, REGISTER_STATE = 4, FETCH_BACKLOG = 8,
    COMPLETION = 16, DRAW = 32, GUARDS = 64,
};
enum { SUCCESSOR_STATE = FETCH_BACKLOG, FIRST_PAIR = 128 };
static const uint32_t paint[2] = {0x07c107c1u, 0xf801f801u};
static const uint32_t clear_color = 0x22232223, clear_depth = 0xfffcfffc, guard = 0x716d9bc3;
static volatile uint32_t *const vi = (void *)0xa4400000;
static volatile uint32_t *const ai = (void *)0xa4500000;
extern _Alignas(ACCU_OPAQUE_ALIGN) uint8_t accu_opaque_workspace[ACCU_OPAQUE_BYTES];

struct bracket { uint32_t lo, hi; };
struct sample {
    struct bracket ticks;
    uint32_t end, current, status, mi;
};
struct offer {
    uint32_t target, end;
    struct bracket write;
    struct sample before, after;
};
struct trial {
    uint32_t arm, count, failed, from, end, sp, vi, ai_len, ai_status, ack;
    uint32_t color_hash, depth_hash, color[2], depth[2], guard[2], backlogged;
    struct bracket fetched, dp;
    struct sample terminal;
    struct offer offers[OFFERS];
};
struct status_write {
    struct bracket ticks;
    struct sample before, after;
};
struct first_trial {
    struct trial stream;
    struct status_write hold, thaw;
    struct sample held, first_retry;
    uint32_t frozen;
};
static struct trial *trials;
static unsigned trial_count;
static struct trial *texture_trials;
static unsigned texture_trial_count;
static struct first_trial *first_trials;
static unsigned first_trial_count;
static bool inflight;

static uint32_t *area(unsigned offset)
{
    return (void *)(accu_opaque_workspace + offset);
}

static uint32_t bus(const void *p)
{
    return (uintptr_t)p & 0xffffffu;
}

static void command(uint32_t **p, uint32_t hi, uint32_t lo)
{
    *(*p)++ = hi;
    *(*p)++ = lo;
}

static void draw_triangle(uint32_t **p, unsigned tile, unsigned draw, enum draw_mode mode)
{
    const unsigned y = tile ? Y_BOTTOM : Y_TOP;
    const unsigned bottom = (y + DRAW_ROWS) * 4;
    const bool padded = mode == SHADE_0D;
    const uint32_t triangle[TRIANGLE_WORDS] = {
        [0] = (padded ? 0x0d800000 : 0x0f800000) | bottom,
        [1] = (bottom << 16) | (y * 4),
        [2] = X << 16,
        [4] = X << 16,
        [6] = (X + DRAW_WIDTH) << 16,
        [7] = 0u - (DRAW_WIDTH << 16) / DRAW_ROWS,
        /* Saturated shades reproduce the two constant textures in both combiners. */
        [8] = mode == ORIGINAL ? 0x00ff00ff : (tile ? 0x00ff0000 : 0x000000ff),
        [9] = mode == ORIGINAL ? 0x00ff00ff : 0x000000ff,
        [25] = 0x40000000, /* Constant W, sample the first texel. */
        [40] = (0x20000u - draw * 0x800u) << 13, /* Descending Z. */
    };
    if (padded) {
        /* Move Z next to shade and replace the removed STW coefficients with NOPs. */
        memcpy(*p, triangle, 24 * sizeof **p);
        memcpy(*p + 24, triangle + 40, 4 * sizeof **p);
        memset(*p + 28, 0, TEXTURE_WORDS * sizeof **p);
    } else {
        memcpy(*p, triangle, sizeof triangle);
    }
    *p += TRIANGLE_WORDS;
}

static bool prime(void)
{
    uint32_t *const base = area(COMMANDS);
    uint32_t *p = base;
    command(&p, 0xe7000000, 0);
    command(&p, 0xed000000, (WIDTH * 4 << 12) | (HEIGHT * 4));
    command(&p, 0xef300000, 0);
    command(&p, 0xfe000000, bus(area(DEPTH)));
    command(&p, 0xff100000 | (WIDTH - 1), bus(area(DEPTH)));
    command(&p, 0xf7000000, clear_depth);
    command(&p, 0xf6000000 | ((WIDTH - 1) * 4 << 12) | ((HEIGHT - 1) * 4), 0);
    command(&p, 0xe7000000, 0);
    command(&p, 0xff100000 | (WIDTH - 1), bus(area(COLOR)));
    command(&p, 0xf7000000, clear_color);
    command(&p, 0xf6000000 | ((WIDTH - 1) * 4 << 12) | ((HEIGHT - 1) * 4), 0);
    command(&p, 0xe9000000, 0);
    data_cache_hit_writeback(base, (p - base) * sizeof *p);

    dpc[DPC_START] = bus(base);
    dma_barrier();
    inflight = true;
    dpc[DPC_END] = bus(p);
    dma_barrier();
    if (!accu_rdp_wait_dp())
        return false;
    inflight = false;
    *mi_mode = CLEAR_DP;
    dma_barrier();
    return dpc[DPC_CURRENT] == bus(p) && !(*mi_interrupt & MI_DP) && !(dpc[DPC_STATUS] & DPC_BUSY);
}

static void build_list(uint32_t ends[OFFERS], bool nops, enum draw_mode mode)
{
    uint32_t *const base = area(COMMANDS);
    uint32_t *p = base;
    command(&p, 0xe7000000, 0); /* Opening PipeSync in every arm. */
    if (!nops) {
        const uint64_t combiner = mode == SHADE_0F || mode == SHADE_0D ?
                                  RDPQ_COMBINER_SHADE : RDPQ_COMBINER_TEX_SHADE;
        command(&p, 0xfc000000 | ((combiner >> 32) & 0xffffff), (uint32_t)combiner);
        command(&p, 0xef882c3f, 0x00552078); /* One cycle, Z compare/update and image read. */
        command(&p, 0xf5101000, 0x00080200); /* Render tile: RGBA16, 32 texels per line. */
        command(&p, 0xf2000000, (31 * 4 << 12) | 4);
    }
    ends[0] = bus(p);
    for (unsigned group = 0; group < GROUPS; ++group) {
        if (nops) {
            command(&p, 0, 0);
        } else {
            const unsigned tile = group / (GROUPS / 2);
            command(&p, 0xe7000000, 0);
            command(&p, 0xfd10001f, bus(area(TEXTURE) + tile * TEX_BANK_WORDS));
            command(&p, 0xf5100000, 0x07000000); /* Load tile, TMEM zero. */
            command(&p, 0xe6000000, 0);
            command(&p, 0xf3000000, 0x07000000 | (63 << 12) | 256);
            for (unsigned i = 0; i < GROUP_DRAWS; ++i)
                draw_triangle(&p, tile, (group % (GROUPS / 2)) * GROUP_DRAWS + i, mode);
        }
        ends[group + 1] = bus(p);
    }
    command(&p, 0xe9000000, 0);
    ends[OFFERS - 1] = bus(p);
    data_cache_hit_writeback(base, (p - base) * sizeof *p);

    _Static_assert((6 + GROUPS * (5 + GROUP_DRAWS * TRIANGLE_WORDS / 2)) * 8 <= TEXTURE - COMMANDS,
                   "Command stream must end before the texture");
    _Static_assert(DEPTH + (SURFACE_WORDS + 1) * 4 <= ACCU_OPAQUE_BYTES,
                   "Surfaces and guards must fit the arena");
}

static struct sample observe(uint32_t start)
{
    struct sample s;
    s.ticks.lo = TICKS_READ() - start;
    s.end = dpc[DPC_END];
    s.current = dpc[DPC_CURRENT];
    s.status = dpc[DPC_STATUS];
    s.mi = *mi_interrupt;
    s.ticks.hi = TICKS_READ() - start;
    return s;
}

static void wait_until(uint32_t start, uint32_t target)
{
    while (TICKS_READ() - start < target) {}
}

static void offer_end(struct offer *o, uint32_t start)
{
    if (o->target)
        wait_until(start, o->target - PRE_OFFER);
    o->before = observe(start);
    wait_until(start, o->target);
    o->write.lo = TICKS_READ() - start;
    dpc[DPC_END] = o->end;
    dma_barrier();
    o->write.hi = TICKS_READ() - start;
    o->after = observe(start);
}

static void finish(struct trial *r, uint32_t start)
{
    const uint32_t last_offer = r->offers[r->count - 1].write.lo;
    r->fetched.lo = r->dp.lo = last_offer;
    do {
        if (!r->fetched.hi) {
            const uint32_t before = TICKS_READ() - start;
            if (dpc[DPC_CURRENT] == r->end)
                r->fetched.hi = TICKS_READ() - start;
            else
                r->fetched.lo = before;
        }
        if (!r->dp.hi) {
            const uint32_t before = TICKS_READ() - start;
            if (*mi_interrupt & MI_DP)
                r->dp.hi = TICKS_READ() - start;
            else
                r->dp.lo = before;
        }
    } while ((!r->fetched.hi || !r->dp.hi) && TICKS_READ() - start < END_LIMIT);
    r->terminal = observe(start);
    if (r->dp.hi) {
        *mi_mode = CLEAR_DP;
        dma_barrier();
    }
    r->ack = *mi_interrupt;
}

static uint32_t surface_hash(volatile const uint32_t *surface)
{
    uint32_t hash = 2166136261u;
    for (unsigned i = 0; i < SURFACE_WORDS; ++i)
        hash = (hash ^ surface[i]) * 16777619u;
    return hash;
}

static void check_surfaces(struct trial *r, bool nops)
{
    volatile const uint32_t *color = UncachedAddr(area(COLOR));
    volatile const uint32_t *depth = UncachedAddr(area(DEPTH));
    static const unsigned rows[] = {Y_TOP, Y_BOTTOM};
    for (unsigned i = 0; i < 2; ++i) {
        const unsigned word = (rows[i] * WIDTH + X + 8) / 2;
        r->color[i] = color[word];
        r->depth[i] = depth[word];
        if (nops ? r->color[i] != clear_color || r->depth[i] != clear_depth :
            r->color[i] != paint[i] || (r->depth[i] & 0xfffcfffcu) != 0x10801080)
            r->failed |= DRAW;
    }
    r->color_hash = surface_hash(color);
    r->depth_hash = surface_hash(depth);
    r->guard[0] = color[SURFACE_WORDS];
    r->guard[1] = depth[SURFACE_WORDS];
    if (r->guard[0] != guard || r->guard[1] != guard || color[0] != clear_color || depth[0] != clear_depth)
        r->failed |= GUARDS;
}

static bool measure(struct trial *r, unsigned arm, enum draw_mode mode)
{
    r->arm = arm;
    if (!prime()) {
        r->failed = SETUP;
        return false;
    }
    uint32_t ends[OFFERS];
    build_list(ends, arm == NOP_CONTROL, mode);
    r->from = bus(area(COMMANDS));
    r->end = ends[OFFERS - 1];
    r->sp = *sp_status;
    r->vi = vi[0];
    r->ai_len = ai[1];
    r->ai_status = ai[3];
    if ((r->sp & 0xfu) != 1 || (r->vi & 3u) || r->ai_len || (r->ai_status & 0x80000000u))
        r->failed |= SETUP;

    dpc[DPC_START] = r->from;
    dma_barrier();
    inflight = true;
    const uint32_t start = TICKS_READ();
    uint32_t previous = r->from;
    const unsigned count = arm == BULK ? 1 : OFFERS;
    for (unsigned i = 0; i < count; ++i) {
        struct offer *o = &r->offers[i];
        o->target = i * OFFER_STEP;
        o->end = arm == BULK ? r->end : ends[i];
        offer_end(o, start);
        r->count = i + 1;
        if (i && (o->write.lo < o->target || o->write.hi > o->target + 128))
            r->failed |= SCHEDULE;
        if (((o->before.status | o->after.status) & 2u) || (o->before.mi & MI_DP) ||
            (i + 1 < count && (o->after.mi & MI_DP)))
            r->failed |= REGISTER_STATE;
        if (i) {
            if (o->before.end != previous || o->before.current < r->from || o->before.current > previous ||
                (o->before.current & 7u))
                r->failed |= REGISTER_STATE;
            if (o->before.current < previous)
                ++r->backlogged;
        }
        previous = o->end;
    }

    finish(r, start);
    const struct sample *s = &r->terminal;
    if (!r->fetched.hi || !r->dp.hi || s->end != r->end || s->current != r->end ||
        (s->status & (DPC_BUSY | 2u)) || !(s->mi & MI_DP) || (r->ack & MI_DP)) {
        r->failed |= COMPLETION;
        return false;
    }
    inflight = false;
    if (arm == PACED && mode == ORIGINAL) {
        const struct offer *last = &r->offers[OFFERS - 1];
        if (r->backlogged < 2 || last->before.current >= ends[OFFERS - 2] ||
            last->after.current >= ends[OFFERS - 2] || !(last->before.status & COMMAND_BUSY) ||
            (last->after.mi & MI_DP))
            r->failed |= FETCH_BACKLOG;
    } else if (arm == NOP_CONTROL && r->backlogged) {
        r->failed |= FETCH_BACKLOG;
    }
    check_surfaces(r, arm == NOP_CONTROL);
    return true;
}

static void restore_extensions(void)
{
    if (inflight && (dpc[DPC_STATUS] & (DPC_BUSY | 0x20u))) {
        dpc[DPC_STATUS] = 0x20;
        dma_barrier();
    }
    accu_rdp_restore();
}

static bool idle(struct accu_result *result)
{
    if ((*sp_status & 0xfu) != 1 || (vi[0] & 3u) || ai[1] || (ai[3] & 0x80000000u)) {
        accu_skip(result, 1);
        return false;
    }
    return true;
}

static bool prepare(struct accu_result *result)
{
    if (!accu_rdp_claim(result))
        return false;
    inflight = false;
    accu_on_cleanup(restore_extensions);
    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");

    volatile uint32_t *texture = UncachedAddr(area(TEXTURE));
    data_cache_hit_writeback_invalidate(accu_opaque_workspace, ACCU_OPAQUE_BYTES);
    for (unsigned i = 0; i < 2 * TEX_BANK_WORDS; ++i)
        texture[i] = paint[i / TEX_BANK_WORDS];
    ((volatile uint32_t *)UncachedAddr(area(COLOR)))[SURFACE_WORDS] = guard;
    ((volatile uint32_t *)UncachedAddr(area(DEPTH)))[SURFACE_WORDS] = guard;
    dma_barrier();
    return true;
}

__attribute__((cold)) void accu_rdp_end_extensions(struct accu_result *result)
{
    trial_count = 0;
    if (!idle(result))
        return;
    if (!trials)
        trials = malloc(TRIALS * sizeof *trials);
    if (!trials) {
        accu_skip(result, 2);
        return;
    }
    if (!prepare(result))
        return;

    uint32_t failed = 0;
    for (unsigned i = 0; i < TRIALS; ++i) {
        const unsigned arm = i < ARMS ? i : TRIALS - 1 - i;
        struct trial *r = &trials[i];
        *r = (struct trial){0};
        ++trial_count;
        const bool complete = measure(r, arm, ORIGINAL);
        if (arm != NOP_CONTROL && i &&
            (r->color_hash != trials[0].color_hash || r->depth_hash != trials[0].depth_hash))
            r->failed |= DRAW;
        failed |= r->failed << (arm * 8);
        if (!complete)
            break;
    }
    accu_exact(result, failed, 0);
}

/* The second pass reverses both draw modes and submission schedules. */
static unsigned texture_arm(unsigned index)
{
    return index < TEXTURE_ARMS ? index : TEXTURE_TRIALS - 1 - index;
}

__attribute__((cold)) void accu_rdp_texture_use(struct accu_result *result)
{
    texture_trial_count = 0;
    if (!idle(result))
        return;
    if (!texture_trials)
        texture_trials = malloc(TEXTURE_TRIALS * sizeof *texture_trials);
    if (!texture_trials) {
        accu_skip(result, 2);
        return;
    }
    if (!prepare(result))
        return;

    uint32_t failed = 0;
    for (unsigned i = 0; i < TEXTURE_TRIALS; ++i) {
        unsigned arm = texture_arm(i);
        enum draw_mode mode = TEXEL0_SHADE + arm / 2;
        struct trial *r = &texture_trials[i];
        *r = (struct trial){0};
        ++texture_trial_count;
        const bool complete = measure(r, arm & 1, mode);
        if (complete && i &&
            (r->color_hash != texture_trials[0].color_hash || r->depth_hash != texture_trials[0].depth_hash))
            r->failed |= DRAW;
        failed |= r->failed;
        if (!complete)
            break;
    }
    accu_exact(result, failed, 0);
}

static void write_status(struct status_write *w, uint32_t start, uint32_t target, uint32_t word)
{
    wait_until(start, target - PRE_OFFER);
    w->before = observe(start);
    wait_until(start, target);
    w->ticks.lo = TICKS_READ() - start;
    dpc[DPC_STATUS] = word;
    dma_barrier();
    w->ticks.hi = TICKS_READ() - start;
    w->after = observe(start);
}

static void check_first_surfaces(struct trial *r)
{
    volatile const uint32_t *color = UncachedAddr(area(COLOR));
    volatile const uint32_t *depth = UncachedAddr(area(DEPTH));
    static const unsigned rows[] = {Y_TOP, Y_BOTTOM};
    for (unsigned i = 0; i < 2; ++i) {
        const unsigned word = (rows[i] * WIDTH + X + 8) / 2;
        r->color[i] = color[word];
        r->depth[i] = depth[word];
    }
    r->color_hash = surface_hash(color);
    r->depth_hash = surface_hash(depth);
    r->guard[0] = color[SURFACE_WORDS];
    r->guard[1] = depth[SURFACE_WORDS];
    if (r->color[0] != paint[0] || r->depth[0] != 0x1e801e80 ||
        r->color[1] != clear_color || r->depth[1] != clear_depth)
        r->failed |= DRAW;
    if (color[0] != clear_color || depth[0] != clear_depth ||
        r->guard[0] != guard || r->guard[1] != guard)
        r->failed |= GUARDS;
}

static bool measure_first(struct first_trial *t, bool freeze)
{
    struct trial *r = &t->stream;
    t->frozen = freeze;
    r->arm = freeze;
    if (!prime()) {
        r->failed = SETUP;
        return false;
    }

    uint32_t ends[OFFERS];
    /* Retain #1135's prologue and first work group, then offer one FullSync. */
    build_list(ends, false, ORIGINAL);
    r->from = bus(area(COMMANDS));
    uint32_t *next = area(COMMANDS) + (ends[1] - r->from) / 4;
    uint32_t *const fullsync = next;
    command(&next, 0xe9000000, 0);
    data_cache_hit_writeback(fullsync, 8);
    r->end = bus(next);
    r->sp = *sp_status;
    r->vi = vi[0];
    r->ai_len = ai[1];
    r->ai_status = ai[3];

    r->offers[0] = (struct offer){.end = ends[0]};
    r->offers[1] = (struct offer){.target = OFFER_STEP, .end = ends[1]};
    r->offers[2] = (struct offer){.target = 2 * OFFER_STEP, .end = r->end};
    dpc[DPC_START] = r->from;
    dma_barrier();
    inflight = true;
    const uint32_t start = TICKS_READ();
    offer_end(&r->offers[0], start);
    struct offer *first = &r->offers[1];
    offer_end(first, start);
    /* An early read can still see the prologue cursor and DMA busy.
     * Retain it and take one more sample before the status write. */
    if (first->after.current == ends[0] && first->after.status == 0x1a8)
        t->first_retry = observe(start);
    write_status(&t->hold, start, HOLD_AT, freeze ? SET_FREEZE : 0);
    offer_end(&r->offers[2], start);
    wait_until(start, HELD_AT);
    t->held = observe(start);
    write_status(&t->thaw, start, THAW_AT, freeze ? CLEAR_FREEZE : 0);
    r->count = FIRST_OFFERS;
    finish(r, start);

    for (unsigned i = 0; i < FIRST_OFFERS; ++i) {
        const struct offer *o = &r->offers[i];
        if (i && (o->write.lo < o->target || o->write.hi > o->target + 128))
            r->failed |= SCHEDULE;
        if (i && o->before.current < r->offers[i - 1].end)
            ++r->backlogged;
        if (o->after.end != o->end || o->after.current < r->from || o->after.current > o->end ||
            (o->after.current & 7u) ||
            !!(o->before.status & FREEZE) != (freeze && i == 2) ||
            !!(o->after.status & FREEZE) != (freeze && i == 2) ||
            (o->before.mi & MI_DP) || (i < 2 && (o->after.mi & MI_DP)))
            r->failed |= REGISTER_STATE;
    }
    if (r->offers[1].before.end != ends[0] || r->offers[1].before.current != ends[0] ||
        (t->hold.before.status & FREEZE) || !!(t->hold.after.status & FREEZE) != freeze ||
        !!(t->held.status & FREEZE) != freeze || (t->thaw.after.status & FREEZE) ||
        t->held.end != r->end || t->thaw.after.end != r->end ||
        (freeze && ((r->offers[2].after.mi | t->held.mi | t->thaw.before.mi) & MI_DP)))
        r->failed |= REGISTER_STATE;
    const struct offer *successor = &r->offers[2];
    if (t->hold.ticks.lo < HOLD_AT || t->hold.ticks.hi > HOLD_AT + 128 ||
        t->thaw.ticks.lo < THAW_AT || t->thaw.ticks.hi > THAW_AT + 128 ||
        first->after.ticks.lo < first->write.hi || first->after.ticks.hi - first->write.lo > 96)
        r->failed |= SCHEDULE;
    /* The first extension must expose the calibrated pair before the status write. */
    const struct sample *pair = t->first_retry.ticks.hi ? &t->first_retry : &first->after;
    if (pair->current != r->from + 0x78 || pair->status != 0x1e8 ||
        pair->end != first->end || (pair->mi & MI_DP) ||
        pair->ticks.hi - first->write.lo > 128)
        r->failed |= FIRST_PAIR;
    if (!(successor->after.status & COMMAND_BUSY) ||
        (freeze ? (t->held.current != successor->after.current || !(t->held.status & COMMAND_BUSY)) :
                  (t->held.current != r->end || (t->held.status & COMMAND_BUSY) || !(t->held.mi & MI_DP))))
        r->failed |= SUCCESSOR_STATE;

    const struct sample *done = &r->terminal;
    if (!r->fetched.hi || !r->dp.hi || done->end != r->end || done->current != r->end ||
        (done->status & (DPC_BUSY | FREEZE)) || !(done->mi & MI_DP) || (r->ack & MI_DP)) {
        r->failed |= COMPLETION;
        return false;
    }
    inflight = false;
    check_first_surfaces(r);
    return true;
}

__attribute__((cold)) void accu_rdp_first_extension(struct accu_result *result)
{
    first_trial_count = 0;
    if (!idle(result))
        return;
    if (!first_trials)
        first_trials = malloc(FIRST_TRIALS * sizeof *first_trials);
    if (!first_trials) {
        accu_skip(result, 2);
        return;
    }
    if (!prepare(result))
        return;

    uint32_t failed = 0;
    for (unsigned i = 0; i < FIRST_TRIALS; ++i) {
        const bool freeze = (i + i / 2) & 1;
        struct first_trial *t = &first_trials[i];
        *t = (struct first_trial){0};
        ++first_trial_count;
        const bool complete = measure_first(t, freeze);
        struct trial *r = &t->stream;
        if (complete && i &&
            (r->color_hash != first_trials[0].stream.color_hash || r->depth_hash != first_trials[0].stream.depth_hash))
            r->failed |= DRAW;
        failed |= r->failed << (8 * freeze);
        if (!complete)
            break;
    }
    accu_exact(result, failed, 0);
}

__attribute__((cold)) static void emit_sample(struct text_chunk *chunk, rdp_text_line emit,
                                             const char *kind, unsigned trial, unsigned offer, unsigned phase, const struct sample *s)
{
    emit(chunk, "ACCU64/1 %sSAMPLE %u %u %u %u %u %06x %06x %03x %02x\n",
         kind, trial, offer, phase, s->ticks.lo, s->ticks.hi, s->end, s->current, s->status, s->mi);
}

__attribute__((cold)) static void emit_trial(unsigned id, unsigned i, const struct trial *r,
                                            const char *kind, struct text_chunk *chunk, rdp_text_line emit)
{
    emit(chunk, "ACCU64/1 %s %u %u %u %u %02x %06x %06x %03x %08x %u %08x %u %02x %u %u %u %u\n",
         kind, id, i, r->arm, r->count, r->failed, r->from, r->end, r->sp, r->vi, r->ai_len, r->ai_status,
         r->backlogged, r->ack, r->fetched.lo, r->fetched.hi, r->dp.lo, r->dp.hi);
    emit(chunk, "ACCU64/1 %sPIXELS %u %08x %08x %08x %08x %08x %08x %08x %08x\n",
         kind, i, r->color_hash, r->depth_hash, r->color[0], r->color[1], r->depth[0], r->depth[1],
         r->guard[0], r->guard[1]);
    for (unsigned j = 0; j < r->count; ++j) {
        const struct offer *o = &r->offers[j];
        emit(chunk, "ACCU64/1 %sOFFER %u %u %u %06x %u %u\n",
             kind, i, j, o->target, o->end, o->write.lo, o->write.hi);
        emit_sample(chunk, emit, kind, i, j, 0, &o->before);
        emit_sample(chunk, emit, kind, i, j, 1, &o->after);
    }
    if (r->terminal.ticks.hi)
        emit_sample(chunk, emit, kind, i, r->count, 2, &r->terminal);
}

__attribute__((cold)) static void emit_first(unsigned i, const struct first_trial *t,
                                            struct text_chunk *chunk, rdp_text_line emit)
{
    emit_trial(RDP_FIRST_EXTENSION_ID, i, &t->stream, "RDPFIRST", chunk, emit);
    const struct status_write *writes[] = {&t->hold, &t->thaw};
    for (unsigned j = 0; j < 2; ++j) {
        const struct status_write *w = writes[j];
        if (!w->ticks.hi)
            continue;
        const unsigned word = t->frozen ? (j ? CLEAR_FREEZE : SET_FREEZE) : 0;
        emit(chunk, "ACCU64/1 RDPFIRSTSTATUS %u %u %02x %u %u\n", i, j, word, w->ticks.lo, w->ticks.hi);
        emit_sample(chunk, emit, "RDPFIRST", i, j, 3, &w->before);
        emit_sample(chunk, emit, "RDPFIRST", i, j, 4, &w->after);
    }
    if (t->held.ticks.hi)
        emit_sample(chunk, emit, "RDPFIRST", i, 0, 5, &t->held);
    if (t->first_retry.ticks.hi)
        emit_sample(chunk, emit, "RDPFIRST", i, 1, 6, &t->first_retry);
}

__attribute__((cold)) void accu_rdp_end_extensions_emit(unsigned id, struct text_chunk *chunk, rdp_text_line emit)
{
    if (id == RDP_FIRST_EXTENSION_ID) {
        for (unsigned i = 0; i < first_trial_count; ++i)
            emit_first(i, &first_trials[i], chunk, emit);
        return;
    }
    const bool textured = id == RDP_TEXTURE_USE_ID;
    if (id != RDP_END_EXTENSIONS_ID && !textured)
        return;
    const char *kind = textured ? "RDPTEXUSE" : "RDPEXT";
    const struct trial *runs = textured ? texture_trials : trials;
    const unsigned count = textured ? texture_trial_count : trial_count;
    for (unsigned i = 0; i < count; ++i) {
        if (textured)
            emit(chunk, "ACCU64/1 RDPTEXUSEMODE %u %u\n", i, texture_arm(i) / 2);
        emit_trial(id, i, &runs[i], kind, chunk, emit);
    }
}
