#include "test_policy.h"
#include "rdp_test.h"
#include "memory_map.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp_medium_row_layout.h"
#include "rdp_sparse_writer_layout.h"
#include "device_overlap.h"
#include "dmem_bandwidth.h"
#include "cpu_rsp_timing.h"
#include "rdp_startup.h"
#include "rdp_mapped_prefix.h"
#include "rdp_fetch_program.h"
#include "rsp_prefix.h"
#include "rdp_vi.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "refresh_hw.h"
#include "scratch_code.h"
#include "test_overlay.h"

#include <libdragon.h>
#include <string.h>

enum {
    COLOR = 0, COMMANDS = RDP_MAPPED_COMMANDS, TEXTURE = 0x14000, DEPTH = 0x20000,
    WIDTH = 256, HEIGHT = 104, SURFACE_WORDS = WIDTH * HEIGHT / 2,
    X = 8, Y_TOP = 16, Y_BOTTOM = 72, DRAW_WIDTH = 64, DRAW_ROWS = 24,
    GROUPS = 16, GROUP_DRAWS = 4, TRIANGLE_WORDS = 44, OFFERS = GROUPS + 2,
    TEX_BANK_WORDS = 512, OFFER_STEP = 8192, PRE_OFFER = RDP_FETCH_PRE_OFFER,
    CLEAR_DP = 0x800, END_LIMIT = RDP_FETCH_END_LIMIT, TRIALS = 6,
};
enum { PACED, BULK, NOP_CONTROL, ARMS };
enum draw_mode { ORIGINAL, TEXEL0_SHADE, SHADE_0F, SHADE_0D };
enum { TEXTURE_ARMS = 6, TEXTURE_TRIALS = 2 * TEXTURE_ARMS, TEXTURE_WORDS = 16 };
enum {
    FIRST_OFFERS = 3, FIRST_TRIALS = 6,
    FREEZE = 2, SET_FREEZE = 8, CLEAR_FREEZE = 4,
    START_GCLK = 0x08, TMEM_BUSY = 0x10,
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
#define accu_opaque_workspace ACCU_SCRATCH_ARRAY(opaque_workspace, uint8_t)
ACCU_SCRATCH_CHECK(opaque_workspace, (ACCU_OPAQUE_BYTES) * sizeof(uint8_t), ACCU_OPAQUE_ALIGN);
ACCU_SCRATCH_BEFORE(trace_work, opaque_workspace);
ACCU_SCRATCH_BEFORE(trace_work, refresh_cadence_text);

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
#define TRIAL_WITNESSES \
    uint32_t arm, count, failed, from, end, sp, vi, ai_len, ai_status, ack; \
    uint32_t color_hash, depth_hash, color[2], depth[2], guard[2], backlogged; \
    struct bracket fetched, dp; \
    struct sample terminal;

struct trial {
    TRIAL_WITNESSES
    struct offer offers[OFFERS];
};

struct short_trial {
    TRIAL_WITNESSES
    struct offer offers[FIRST_OFFERS];
};

#undef TRIAL_WITNESSES
_Static_assert(sizeof(struct short_trial) ==
               offsetof(struct trial, offers) + FIRST_OFFERS * sizeof(struct offer),
               "Short and full trial records share their initial witnesses");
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
static unsigned first_cache_scope;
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

static inline __attribute__((always_inline)) bool prime_depth_rows(uint32_t depth, unsigned rows)
{
    uint32_t *const base = area(COMMANDS);
    uint32_t *p = base;
    command(&p, 0xe7000000, 0);
    command(&p, 0xed000000, (WIDTH * 4 << 12) | (rows * 4));
    command(&p, 0xef300000, 0);
    command(&p, 0xfe000000, bus(area(DEPTH)));
    command(&p, 0xff100000 | (WIDTH - 1), bus(area(DEPTH)));
    command(&p, 0xf7000000, depth);
    command(&p, 0xf6000000 | ((WIDTH - 1) * 4 << 12) | ((rows - 1) * 4), 0);
    command(&p, 0xe7000000, 0);
    command(&p, 0xff100000 | (WIDTH - 1), bus(area(COLOR)));
    command(&p, 0xf7000000, clear_color);
    command(&p, 0xf6000000 | ((WIDTH - 1) * 4 << 12) | ((rows - 1) * 4), 0);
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

static bool prime_depth(uint32_t depth)
{
    return prime_depth_rows(depth, HEIGHT);
}

static bool prime(void)
{
    return prime_depth(clear_depth);
}

static void build_group_list(uint32_t ends[OFFERS], bool nops, enum draw_mode mode,
                             unsigned groups, bool reverse)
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
    for (unsigned group = 0; group < groups; ++group) {
        if (nops) {
            command(&p, 0, 0);
        } else {
            const unsigned tile = (group / (groups / 2)) ^ reverse;
            command(&p, 0xe7000000, 0);
            command(&p, 0xfd10001f, bus(area(TEXTURE) + tile * TEX_BANK_WORDS));
            command(&p, 0xf5100000, 0x07000000); /* Load tile, TMEM zero. */
            command(&p, 0xe6000000, 0);
            command(&p, 0xf3000000, 0x07000000 | (63 << 12) | 256);
            const unsigned first_draw = (GROUPS - groups) * GROUP_DRAWS / 2;
            const unsigned index = first_draw + (group % (groups / 2)) * GROUP_DRAWS;
            for (unsigned i = 0; i < GROUP_DRAWS; ++i)
                draw_triangle(&p, tile, index + i, mode);
        }
        ends[group + 1] = bus(p);
    }
    command(&p, 0xe9000000, 0);
    ends[groups + 1] = bus(p);
    data_cache_hit_writeback(base, (p - base) * sizeof *p);

    _Static_assert((6 + GROUPS * (5 + GROUP_DRAWS * TRIANGLE_WORDS / 2)) * 8 <= TEXTURE - COMMANDS,
                   "Command stream must end before the texture");
    _Static_assert(DEPTH + (SURFACE_WORDS + 1) * 4 <= ACCU_OPAQUE_BYTES,
                   "Surfaces and guards must fit the arena");
}

static void build_list(uint32_t ends[OFFERS], bool nops, enum draw_mode mode)
{
    build_group_list(ends, nops, mode, GROUPS, false);
}

static inline __attribute__((always_inline)) struct sample sample_dpc(uint32_t start)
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

static inline __attribute__((always_inline)) void sample_dpc_into(volatile struct sample *out, uint32_t start)
{
    const struct sample s = sample_dpc(start);
    out->ticks.lo = s.ticks.lo;
    out->ticks.hi = s.ticks.hi;
    out->end = s.end;
    out->current = s.current;
    out->status = s.status;
    out->mi = s.mi;
}

static struct sample observe(uint32_t start)
{
    return sample_dpc(start);
}

static inline __attribute__((always_inline)) void wait_for_count(uint32_t start, uint32_t target)
{
    while (TICKS_READ() - start < target) {}
}

static void wait_until(uint32_t start, uint32_t target)
{
    wait_for_count(start, target);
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

static void check_surface_mode(struct trial *r, bool nops, bool update_z)
{
    volatile const uint32_t *color = UncachedAddr(area(COLOR));
    volatile const uint32_t *depth = UncachedAddr(area(DEPTH));
    static const unsigned rows[] = {Y_TOP, Y_BOTTOM};
    for (unsigned i = 0; i < 2; ++i) {
        const unsigned word = (rows[i] * WIDTH + X + 8) / 2;
        r->color[i] = color[word];
        r->depth[i] = depth[word];
        if (r->color[i] != (nops ? clear_color : paint[i]) ||
            (update_z ? (r->depth[i] & 0xfffcfffcu) != 0x10801080 : r->depth[i] != clear_depth))
            r->failed |= DRAW;
    }
    r->color_hash = surface_hash(color);
    r->depth_hash = surface_hash(depth);
    r->guard[0] = color[SURFACE_WORDS];
    r->guard[1] = depth[SURFACE_WORDS];
    if (r->guard[0] != guard || r->guard[1] != guard || color[0] != clear_color || depth[0] != clear_depth)
        r->failed |= GUARDS;
}

static void check_surfaces(struct trial *r, bool nops)
{
    check_surface_mode(r, nops, !nops);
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
    static __typeof__(*trials) layout[TRIALS] ACCU_TRACE_LAYOUT;
    trials = accu_trace_work(&layout, sizeof layout);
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
    static __typeof__(*texture_trials) layout[TEXTURE_TRIALS] ACCU_TRACE_LAYOUT;
    texture_trials = accu_trace_work(&layout, sizeof layout);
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

static bool first_extension_prefix(const struct sample *s, uint32_t prologue)
{
    if (s->current == prologue)
        return (s->status & ~COMMAND_BUSY) == 0x1a8;
    return s->current > prologue && s->current < prologue + 0x50 &&
           !(s->current & 7u) && s->status == 0x1e8;
}

static bool first_extension_pair(const struct sample *s, uint32_t base, uint32_t write)
{
    return s->current == base + 0x78 && s->status == 0x1e8 && s->ticks.hi - write <= 128;
}

static bool first_extension_later_pair(const struct sample *s, uint32_t base, uint32_t write)
{
    return s->current == base + 0x118 && (s->status & ~(START_GCLK | TMEM_BUSY)) == 0x160 &&
           s->ticks.hi - write <= 192;
}

/* Keep the initial END and observation window in warm instructions and
 * registers. The generic C path can spill a timestamp between END and
 * the first sample as the trial/stack cache overlap changes. */
static struct sample observe_first_end(uint32_t end, uint32_t start, uint32_t target,
                                       uint32_t prologue, struct bracket *write_ticks,
                                       struct sample *retry)
{
    struct sample s, next;
    uint32_t write, issued, gate;
    __asm__ volatile(
        ".set push\n\t"
        ".set noreorder\n\t"
        "la %[t],1f\n\t"
        "cache 0x14,0(%[t])\n\t"
        "cache 0x14,32(%[t])\n\t"
        "cache 0x14,64(%[t])\n\t"
        "cache 0x14,96(%[t])\n\t"
        "cache 0x14,128(%[t])\n\t"
        "cache 0x14,160(%[t])\n\t"
        "b 1f\n\t"
        " nop\n\t"
        ".balign 32\n"
        "1: mfc0 %[write],$9\n\t"
        "subu %[t],%[write],%[deadline]\n\t"
        "bltz %[t],1b\n\t"
        " nop\n\t"
        "mfc0 %[write],$9\n\t"
        "sw %[end],4(%[dpc])\n\t"
        "sync\n\t"
        "mfc0 %[issued],$9\n\t"
        ".rept 11\n\t"
        "nop\n\t"
        ".endr\n\t"
        "mfc0 %[lo],$9\n\t"
        "lw %[seen_end],4(%[dpc])\n\t"
        "lw %[current],8(%[dpc])\n\t"
        "lw %[status],12(%[dpc])\n\t"
        "lw %[seen_mi],0(%[mi])\n\t"
        "mfc0 %[hi],$9\n\t"
        /* Follow a prefix in registers before returning to the trace.
         * The retry samples CURRENT until either qualified cursor or the
         * original close deadline. The usual first pair skips this loop. */
        "sltu %[t],%[current],%[pair]\n\t"
        "beqz %[t],4f\n\t"
        " move %[next_hi],$zero\n\t"
        "2: mfc0 %[next_lo],$9\n\t"
        "lw %[next_end],4(%[dpc])\n\t"
        "lw %[next_current],8(%[dpc])\n\t"
        "lw %[next_status],12(%[dpc])\n\t"
        "lw %[next_mi],0(%[mi])\n\t"
        "mfc0 %[next_hi],$9\n\t"
        "bne %[next_end],%[end],4f\n\t"
        " andi %[t],%[next_mi],0x20\n\t"
        "bnez %[t],4f\n\t"
        " sltu %[t],%[next_current],%[later]\n\t"
        "beqz %[t],4f\n\t"
        " addiu %[t],$zero,0x1e8\n\t"
        "bne %[next_current],%[pair],3f\n\t"
        " nop\n\t"
        "beq %[next_status],%[t],4f\n\t"
        " nop\n\t"
        "3: subu %[t],%[next_hi],%[write]\n\t"
        "sltiu %[t],%[t],192\n\t"
        "bnez %[t],2b\n\t"
        " nop\n\t"
        /* Preserve the linked placement of the following timing probes. */
        "b 4f\n\t"
        " nop\n\t"
        ".space 44\n\t"
        "4:\n\t"
        ".set pop"
        : [t] "=&r"(gate), [write] "=&r"(write), [issued] "=&r"(issued),
          [lo] "=&r"(s.ticks.lo), [hi] "=&r"(s.ticks.hi), [seen_end] "=&r"(s.end),
          [current] "=&r"(s.current), [status] "=&r"(s.status), [seen_mi] "=&r"(s.mi),
          [next_lo] "=&r"(next.ticks.lo), [next_hi] "=&r"(next.ticks.hi),
          [next_end] "=&r"(next.end), [next_current] "=&r"(next.current),
          [next_status] "=&r"(next.status), [next_mi] "=&r"(next.mi)
        : [dpc] "r"(dpc), [mi] "r"(mi_interrupt), [deadline] "r"(start + target), [end] "r"(end),
          [pair] "r"(prologue + 0x50), [later] "r"(prologue + 0xf0)
        : "memory");
    *write_ticks = (struct bracket){write - start, issued - start};
    s.ticks.lo -= start;
    s.ticks.hi -= start;
    if (s.current < prologue + 0x50 && first_extension_prefix(&s, prologue)) {
        next.ticks.lo -= start;
        next.ticks.hi -= start;
        *retry = next;
    }
    return s;
}

static void offer_first_extension(struct offer *o, struct sample *retry, uint32_t start,
                                  uint32_t prologue)
{
    const uint32_t target = o->target, end = o->end;
    wait_until(start, target - PRE_OFFER);
    o->before = observe(start);
    struct bracket issued;
    const struct sample after = observe_first_end(end, start, target, prologue, &issued, retry);
    o->write = issued;
    o->after = after;
}

static __attribute__((noipa, section(".text.accu64.after_scopes.first_extension_cache")))
void offer_first_extension_cache(struct offer *o, struct sample *retry, uint32_t start,
                                  uint32_t base, uint32_t prologue, bool invalidated)
{
    const uint32_t target = o->target, end = o->end;
    wait_until(start, target - PRE_OFFER);
    o->before = observe(start);
    uint32_t write, issued, prep, elapsed;
    struct sample after;
    /* Warm three consecutive lines from the adjacent preloader line. The
     * optional hit invalidation leaves only the sampling line cold.
     * The wait and END write never fetch from the sampling line. */
    __asm__ volatile(
        ".set push\n\t"
        ".set noreorder\n\t"
        "b 1f\n\t"
        " nop\n\t"
        ".balign 32\n"
        "1: lui %[prep],%%hi(3f)\n\t"
        "addiu %[prep],%[prep],%%lo(3f)\n\t"
        "cache 0x14,0(%[prep])\n\t"
        "cache 0x14,32(%[prep])\n\t"
        "beqz %[miss],2f\n\t"
        " cache 0x14,64(%[prep])\n\t"
        "cache 0x10,64(%[prep])\n"
        "2: sync\n\t"
        ".org 1b + 32\n"
        "3: mfc0 %[elapsed],$9\n\t"
        "subu %[elapsed],%[elapsed],%[start]\n\t"
        "sltu %[elapsed],%[elapsed],%[target]\n\t"
        "bnez %[elapsed],3b\n\t"
        " nop\n\t"
        "nop\n\t"
        "nop\n\t"
        "mfc0 %[write],$9\n\t"
        "sw %[value],4(%[dpc])\n\t"
        "sync\n\t"
        "mfc0 %[issued],$9\n\t"
        ".rept 5\n\t"
        "nop\n\t"
        ".endr\n\t"
        ".org 3b + 64\n\t"
        "nop\n\t"
        "mfc0 %[lo],$9\n\t"
        "lw %[end],4(%[dpc])\n\t"
        "lw %[current],8(%[dpc])\n\t"
        "lw %[status],12(%[dpc])\n\t"
        "lw %[irq],0(%[mi])\n\t"
        "mfc0 %[hi],$9\n\t"
        "nop\n\t"
        ".org 3b + 96\n\t"
        ".set pop"
        : [write] "=&r"(write), [issued] "=&r"(issued), [prep] "=&r"(prep),
          [elapsed] "=&r"(elapsed), [lo] "=&r"(after.ticks.lo), [hi] "=&r"(after.ticks.hi),
          [end] "=&r"(after.end), [current] "=&r"(after.current),
          [status] "=&r"(after.status), [irq] "=&r"(after.mi)
        : [start] "r"(start), [target] "r"(target), [value] "r"(end),
          [dpc] "r"(dpc), [mi] "r"(mi_interrupt), [miss] "r"(invalidated)
        : "memory");
    write -= start;
    issued -= start;
    after.ticks.lo -= start;
    after.ticks.hi -= start;
    if (first_extension_prefix(&after, prologue)) {
        /* Watch through the prefix before publishing the offer to the trace. */
        struct sample next;
        do {
            next = observe(start);
        } while (next.ticks.hi - write < 192 && next.end == end && !(next.mi & MI_DP) &&
                 next.current <= base + 0x118 && !first_extension_pair(&next, base, write) &&
                 !first_extension_later_pair(&next, base, write));
        *retry = next;
    }
    o->write = (struct bracket){write, issued};
    o->after = after;
}

static bool measure_first(struct first_trial *t, bool freeze, unsigned cache_scope)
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
    if (cache_scope)
        offer_first_extension_cache(first, &t->first_retry, start, r->from, ends[0],
                                    cache_scope == RDP_FIRST_EXTENSION_COLD_SCOPE);
    else
        offer_first_extension(first, &t->first_retry, start, ends[0]);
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
    /* A delayed observer entry can still capture the exact first pair.
     * Bound its entry and read separately from the END write. */
    const uint32_t open_since_write = first->after.ticks.lo - first->write.hi;
    const uint32_t close_since_write = first->after.ticks.hi - first->write.lo;
    const bool cache_aperture = cache_scope == RDP_FIRST_EXTENSION_COLD_SCOPE ?
        open_since_write >= 24 && open_since_write <= 29 && close_since_write <= 94 :
        open_since_write >= 3 && open_since_write <= 4 && close_since_write <= 78;
    const bool delayed_pair = first_extension_pair(&first->after, r->from, first->write.lo) &&
                              first->after.ticks.lo - first->write.hi <= 72 &&
                              first->after.ticks.hi - first->after.ticks.lo <= 44;
    if (t->hold.ticks.lo < HOLD_AT || t->hold.ticks.hi > HOLD_AT + 128 ||
        t->thaw.ticks.lo < THAW_AT || t->thaw.ticks.hi > THAW_AT + 128 ||
        first->after.ticks.lo < first->write.hi ||
        (cache_scope ? !cache_aperture : close_since_write > 96 && !delayed_pair))
        r->failed |= SCHEDULE;
    /* A prefix followed by the calibrated later state can bracket
     * the 10-qword state without observing it directly. */
    const struct sample *pair = t->first_retry.ticks.hi ? &t->first_retry : &first->after;
    const bool first_pair = first_extension_pair(pair, r->from, first->write.lo);
    /* The prefix retry can reach the later cursor with CBUF_READY and
     * START_GCLK still set. Grade the bracket after measurement. */
    const bool later_ready = pair->current == r->from + 0x118 && pair->status == 0x1e8 &&
                             pair->ticks.lo - first->write.lo >= 128 &&
                             pair->ticks.hi - first->write.lo <= 208;
    const bool skipped_pair = t->first_retry.ticks.hi &&
                              (first_extension_later_pair(pair, r->from, first->write.lo) || later_ready);
    if ((!first_pair && !skipped_pair) || pair->end != first->end || (pair->mi & MI_DP))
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
    first_cache_scope = accu_test_argument();
    if (!idle(result))
        return;
    static __typeof__(*first_trials) layout[FIRST_TRIALS] ACCU_TRACE_LAYOUT;
    first_trials = accu_trace_work(&layout, sizeof layout);
    if (!prepare(result))
        return;

    uint32_t failed = 0;
    for (unsigned i = 0; i < FIRST_TRIALS; ++i) {
        const bool freeze = (i + i / 2) & 1;
        struct first_trial *t = &first_trials[i];
        *t = (struct first_trial){0};
        ++first_trial_count;
        const bool complete = measure_first(t, freeze, first_cache_scope);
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
    if (first_cache_scope)
        emit(chunk, "ACCU64/1 RDPFIRSTMODE %u %u\n", i,
             first_cache_scope == RDP_FIRST_EXTENSION_COLD_SCOPE);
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

enum {
    BLEND_COVERED, BLEND_MODE_OFF, BLEND_ZERO_AREA, BLEND_PADDED_NOP,
    BLEND_ARMS, BLEND_TRIALS = 2 * BLEND_ARMS,
    BLEND_DRAWS = 24, BLEND_WIDTH = 128, BLEND_ROWS = 64, BLEND_SETUP = 9,
    BLEND_MODE = 0x005045d8, BLEND_IMAGE_READ = 0x40, BLEND_FORCE_BLEND = 0x4000,
};
static const uint32_t bulk_targets[] = {64, 128, 256, 512, 1024, 2048, 4096, 8192, 16384, 32768};
enum { BULK_SAMPLES = sizeof bulk_targets / sizeof *bulk_targets };
struct bulk_trial {
    uint32_t arm, failed, from, end, sp, vi, ai_len, ai_status, ack;
    uint32_t color_hash, depth_hash, color[2], depth[2], guard[2];
    struct bracket offered, fetched, dp;
    struct sample fixed[BULK_SAMPLES], terminal;
};
static struct bulk_trial *blend_trials;
static unsigned blend_trial_count;

static inline __attribute__((always_inline)) void blend_preamble(uint32_t **p, uint32_t mode)
{
    const uint64_t combiner = RDPQ_COMBINER_TEX_SHADE;
    command(p, 0xe7000000, 0);
    command(p, 0xfd10001f, bus(area(TEXTURE)));
    command(p, 0xf5100000, 0x07000000); /* RGBA16 load tile, TMEM zero. */
    command(p, 0xe6000000, 0);
    command(p, 0xf3000000, 0x07000000 | (63 << 12) | 256);
    command(p, 0xf5101000, 0x00080200); /* RGBA16 render tile, 32 texels per line. */
    command(p, 0xf2000000, (31 * 4 << 12) | 4);
    command(p, 0xfc000000 | ((combiner >> 32) & 0xffffff), (uint32_t)combiner);
    command(p, 0xef882c3f, mode);
}

static void build_blend_list(struct bulk_trial *r)
{
    uint32_t *const base = area(COMMANDS);
    uint32_t *p = base;
    const uint32_t mode = r->arm == BLEND_MODE_OFF ?
                          BLEND_MODE & ~(BLEND_IMAGE_READ | BLEND_FORCE_BLEND) : BLEND_MODE;
    blend_preamble(&p, mode);

    const unsigned y_end = (Y_TOP + BLEND_ROWS) * 4;
    const unsigned width = r->arm == BLEND_ZERO_AREA ? 0 : BLEND_WIDTH;
    for (unsigned i = 0; i < BLEND_DRAWS; ++i) {
        const uint32_t triangle[TRIANGLE_WORDS] = {
            [0] = 0x0f800000 | y_end,
            [1] = (y_end << 16) | (Y_TOP * 4),
            [2] = X << 16, [4] = X << 16, [6] = (X + width) << 16,
            [7] = 0u - (width << 16) / BLEND_ROWS,
            [8] = 0x00ff00ff, [9] = 0x00ff00ff, /* White shade and full alpha. */
            [25] = 0x40000000, /* Constant W, sample texel zero. */
            [40] = (0x20000u - i * 0x800u) << 13,
        };
        if (r->arm == BLEND_PADDED_NOP)
            memset(p, 0, sizeof triangle);
        else
            memcpy(p, triangle, sizeof triangle);
        p += TRIANGLE_WORDS;
    }
    command(&p, 0xe9000000, 0);
    r->from = bus(base);
    r->end = bus(p);
    data_cache_hit_writeback(base, (p - base) * sizeof *p);
    _Static_assert((BLEND_SETUP + 1) * 8 + BLEND_DRAWS * TRIANGLE_WORDS * 4 <= TEXTURE - COMMANDS,
                   "Keep the blended list outside the texture source");
    _Static_assert(X + BLEND_WIDTH < WIDTH && Y_TOP + BLEND_ROWS < HEIGHT,
                   "Leave a border around the triangle");
}

static void poll_bulk(struct bulk_trial *r, uint32_t start, uint32_t target)
{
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
        if (r->fetched.hi && r->dp.hi) {
            if (target != END_LIMIT)
                wait_until(start, target);
            return;
        }
    } while (TICKS_READ() - start < target);
}

enum { BLEND_FIFO_BYTES = 480, BLEND_FIRST_STALL = 4, BLEND_SECOND_STALL = 5, BLEND_TIMING = 128 };

static inline void check_blend_render(struct bulk_trial *r)
{
    static const uint32_t color_hash[] = {0xe3d86185, 0x6bd470c5, 0x9e4901c5, 0x9e4901c5};
    const uint32_t expected_color = r->arm < BLEND_ZERO_AREA ? paint[0] : clear_color;
    if (r->color_hash != color_hash[r->arm] || r->depth_hash != 0x80a09dc5 ||
        r->color[0] != expected_color || r->color[1] != expected_color ||
        r->depth[0] != clear_depth || r->depth[1] != clear_depth)
        r->failed |= DRAW;
}

static void check_blend(struct bulk_trial *r)
{
    /* Wide bounds enclose the cold and targeted physical runs. The samples
     * preserve the actual brackets for comparisons within each bound. */
    static const uint32_t elapsed[BLEND_ARMS][2][2] = {
        {{270000, 288000}, {295000, 313000}},
        {{199000, 215000}, {217000, 235000}},
        {{52000, 59500}, {56500, 65000}},
        {{1024, 1536}, {1024, 1536}},
    };
    check_blend_render(r);

    uint32_t previous = r->from;
    struct bracket fetched = r->fetched, dp = r->dp;
    for (unsigned i = 0; i < BULK_SAMPLES; ++i) {
        const struct sample *const s = &r->fixed[i];
        if (s->end != r->end || s->current < previous || s->current > r->end ||
            (s->current & 7u) || (s->status & FREEZE))
            r->failed |= REGISTER_STATE;
        previous = s->current;
        /* Fixed snapshots also bound events seen between poll iterations. */
        if (s->current == r->end) {
            if (s->ticks.hi < fetched.hi)
                fetched.hi = s->ticks.hi;
        } else if (s->ticks.lo > fetched.lo) {
            fetched.lo = s->ticks.lo;
        }
        if (s->mi & MI_DP) {
            if (s->ticks.hi < dp.hi)
                dp.hi = s->ticks.hi;
        } else if (s->ticks.lo > dp.lo) {
            dp.lo = s->ticks.lo;
        }
    }
    const struct sample *const first = &r->fixed[BLEND_FIRST_STALL];
    const struct sample *const second = &r->fixed[BLEND_SECOND_STALL];
    if (r->arm == BLEND_PADDED_NOP) {
        if (second->current != r->end || !(second->mi & MI_DP))
            r->failed |= FETCH_BACKLOG;
    } else {
        const uint32_t busy = DMA_BUSY | COMMAND_BUSY;
        if (first->current != r->from + BLEND_FIFO_BYTES || second->current != first->current ||
            (first->status & busy) != busy || (second->status & busy) != busy || ((first->mi | second->mi) & MI_DP))
            r->failed |= FETCH_BACKLOG;
    }
    const struct bracket events[] = {fetched, dp};
    for (unsigned i = 0; i < sizeof events / sizeof *events; ++i) {
        const uint32_t lower = r->offered.hi + elapsed[r->arm][i][0];
        if ((!accu_timing_at_least(events[i].lo, lower) ||
             !accu_timing_at_most(events[i].hi, r->offered.lo + elapsed[r->arm][i][1])))
            r->failed |= BLEND_TIMING;
    }
}

static bool measure_bulk(struct bulk_trial *r)
{
    r->sp = *sp_status;
    r->vi = vi[0];
    r->ai_len = ai[1];
    r->ai_status = ai[3];
    if ((r->sp & 0xfu) != 1 || (r->vi & 3u) || r->ai_len || (r->ai_status & 0x80000000u)) {
        r->failed = SETUP;
        return false;
    }
    /* Warm the poll and the report lines after constructing the list. */
    poll_bulk(r, TICKS_READ(), 0);
    r->fetched.hi = r->dp.hi = 0;
    const volatile uint8_t *const report = (const volatile uint8_t *)r;
    for (size_t offset = 0; offset < sizeof *r; offset += 16)
        (void)report[offset];
    dpc[DPC_START] = r->from;
    dma_barrier();
    inflight = true;
    const uint32_t start = TICKS_READ();
    r->fetched.lo = r->dp.lo = r->offered.lo = TICKS_READ() - start;
    dpc[DPC_END] = r->end;
    dma_barrier();
    r->offered.hi = TICKS_READ() - start;
    for (unsigned i = 0; i < BULK_SAMPLES; ++i) {
        poll_bulk(r, start, bulk_targets[i]);
        /* Publish each field directly to keep memcpy out of the sample gap. */
        sample_dpc_into(&r->fixed[i], start);
    }
    poll_bulk(r, start, END_LIMIT);
    r->terminal = observe(start);
    if (r->dp.hi) {
        *mi_mode = CLEAR_DP;
        dma_barrier();
    }
    r->ack = *mi_interrupt;
    if (!r->fetched.hi || !r->dp.hi || r->terminal.end != r->end || r->terminal.current != r->end ||
        (r->terminal.status & (DPC_BUSY | FREEZE)) || !(r->terminal.mi & MI_DP) || (r->ack & MI_DP)) {
        r->failed |= COMPLETION;
        return false;
    }
    inflight = false;

    return true;
}

static void read_bulk_surfaces(struct bulk_trial *r, unsigned first, unsigned last, uint32_t initial_depth)
{
    volatile const uint32_t *color = UncachedAddr(area(COLOR));
    volatile const uint32_t *depth = UncachedAddr(area(DEPTH));
    r->color[0] = color[first];
    r->color[1] = color[last];
    r->depth[0] = depth[first];
    r->depth[1] = depth[last];
    r->color_hash = surface_hash(color);
    r->depth_hash = surface_hash(depth);
    r->guard[0] = color[SURFACE_WORDS];
    r->guard[1] = depth[SURFACE_WORDS];
    if (r->guard[0] != guard || r->guard[1] != guard || color[0] != clear_color || depth[0] != initial_depth)
        r->failed |= GUARDS;
}

static bool measure_blend(struct bulk_trial *r)
{
    if (!prime()) {
        r->failed = SETUP;
        return false;
    }
    build_blend_list(r);
    if (!measure_bulk(r))
        return false;
    read_bulk_surfaces(r, (Y_TOP * WIDTH + X + 16) / 2, ((Y_TOP + 48) * WIDTH + X + 12) / 2, clear_depth);
    check_blend(r);
    return true;
}

#include "rdp_compare_scanout.inc"
#include "rdp_zero_width.inc"

__attribute__((cold)) void accu_rdp_blend_fifo(struct accu_result *result)
{
    blend_trial_count = 0;
    if (accu_test_argument() == ACCU_BLEND_SCANOUT_SCOPE) {
        blend_scanout_scope(result);
        return;
    }
    if (accu_test_argument() == ACCU_BLEND_ZERO_WIDTH_SCOPE) {
        blend_zero_width_scope(result);
        return;
    }
    if (!idle(result))
        return;
    static __typeof__(*blend_trials) layout[BLEND_TRIALS] ACCU_TRACE_LAYOUT;
    blend_trials = accu_trace_work(&layout, sizeof layout);
    if (!prepare(result))
        return;
    uint32_t failed = 0;
    for (unsigned i = 0; i < BLEND_TRIALS; ++i) {
        struct bulk_trial *const r = &blend_trials[blend_trial_count++];
        *r = (struct bulk_trial){.arm = i < BLEND_ARMS ? i : BLEND_TRIALS - 1 - i};
        const bool complete = measure_blend(r);
        failed |= r->failed << (r->arm * 8);
        if (!complete)
            break;
    }
    accu_exact_scored(result, failed, UINT32_C(0x80808080));
}

__attribute__((cold)) static void emit_bulk(unsigned id, const char *kind, unsigned i, const struct bulk_trial *r,
                                           struct text_chunk *chunk, rdp_text_line emit)
{
    emit(chunk, "ACCU64/1 %s %u %u %u %02x %06x %06x %03x %08x %u %08x %02x\n",
         kind, id, i, r->arm, r->failed, r->from, r->end, r->sp, r->vi, r->ai_len, r->ai_status, r->ack);
    emit(chunk, "ACCU64/1 %sTIME %u %u %u %u %u %u %u\n",
         kind, i, r->offered.lo, r->offered.hi, r->fetched.lo, r->fetched.hi, r->dp.lo, r->dp.hi);
    emit(chunk, "ACCU64/1 %sPIXELS %u %08x %08x %08x %08x %08x %08x %08x %08x\n",
         kind, i, r->color_hash, r->depth_hash, r->color[0], r->color[1], r->depth[0], r->depth[1], r->guard[0], r->guard[1]);
    for (unsigned j = 0; j < BULK_SAMPLES; ++j)
        if (r->fixed[j].ticks.hi)
            emit_sample(chunk, emit, kind, i, j, 0, &r->fixed[j]);
    if (r->terminal.ticks.hi)
        emit_sample(chunk, emit, kind, i, BULK_SAMPLES, 1, &r->terminal);
}

enum {
    OPAQUE_PASS_0F, OPAQUE_PASS_0D, OPAQUE_PASS_TEX,
    OPAQUE_REJECT_0F, OPAQUE_REJECT_0D, OPAQUE_REJECT_TEX,
    OPAQUE_NOPS, OPAQUE_ARMS, OPAQUE_TRIALS = 2 * OPAQUE_ARMS,
    OPAQUE_FOREGROUND = 0,
};
static struct bulk_trial *opaque_trials;
static unsigned opaque_trial_count;

static bool prime_opaque(uint32_t depth)
{
    if (!prime_depth(depth))
        return false;
    uint32_t *const base = area(COMMANDS);
    uint32_t *p = base;
    command(&p, 0xe7000000, 0);
    command(&p, 0xfd10001f, bus(area(TEXTURE)));
    command(&p, 0xf5100000, 0x07000000);
    command(&p, 0xe6000000, 0);
    command(&p, 0xf3000000, 0x07000000 | (63 << 12) | 256); /* 64 RGBA16 texels. */
    command(&p, 0xe9000000, 0);
    data_cache_hit_writeback(base, (p - base) * sizeof *p);
    dpc[DPC_START] = bus(base);
    dma_barrier();
    inflight = true;
    dpc[DPC_END] = bus(p);
    dma_barrier();
    if (!accu_rdp_wait_dp())
        return false;
    *mi_mode = CLEAR_DP;
    dma_barrier();
    inflight = false;
    return dpc[DPC_CURRENT] == bus(p) && !(dpc[DPC_STATUS] & DPC_BUSY) && !(*mi_interrupt & MI_DP);
}

static void build_opaque_list(struct bulk_trial *r)
{
    static const enum draw_mode modes[] = {SHADE_0F, SHADE_0D, TEXEL0_SHADE};
    const enum draw_mode mode = modes[r->arm % 3];
    const uint64_t combiner = mode == TEXEL0_SHADE ? RDPQ_COMBINER_TEX_SHADE : RDPQ_COMBINER_SHADE;
    uint32_t *const base = area(COMMANDS);
    uint32_t *p = base;
    command(&p, 0xe7000000, 0);
    command(&p, 0xef882c3f, 0x00552078); /* One cycle, Z compare/update and image read. */
    command(&p, 0xfc000000 | ((combiner >> 32) & 0xffffff), (uint32_t)combiner);
    command(&p, 0xf5101000, 0x00080200);
    command(&p, 0xf2000000, (31 * 4 << 12) | 4);
    if (r->arm == OPAQUE_NOPS) {
        const unsigned words = GROUPS * GROUP_DRAWS * TRIANGLE_WORDS;
        memset(p, 0, words * sizeof *p);
        p += words;
    } else {
        for (unsigned group = 0; group < GROUPS; ++group) {
            const unsigned tile = group / (GROUPS / 2);
            for (unsigned i = 0; i < GROUP_DRAWS; ++i)
                draw_triangle(&p, tile, (group % (GROUPS / 2)) * GROUP_DRAWS + i, mode);
        }
    }
    command(&p, 0xe9000000, 0);
    r->from = bus(base);
    r->end = bus(p);
    data_cache_hit_writeback(base, (p - base) * sizeof *p);
}

static bool measure_opaque(struct bulk_trial *r)
{
    const bool pass = r->arm <= OPAQUE_PASS_TEX;
    const bool reject = r->arm >= OPAQUE_REJECT_0F && r->arm <= OPAQUE_REJECT_TEX;
    const uint32_t initial_depth = reject ? OPAQUE_FOREGROUND : clear_depth;
    if (!prime_opaque(initial_depth)) {
        r->failed = SETUP;
        return false;
    }
    build_opaque_list(r);
    if (!measure_bulk(r))
        return false;
    read_bulk_surfaces(r, (Y_TOP * WIDTH + X + 8) / 2, (Y_BOTTOM * WIDTH + X + 8) / 2, initial_depth);
    for (unsigned i = 0; i < 2; ++i) {
        if (r->color[i] != (pass ? paint[i] : clear_color) ||
            (pass ? (r->depth[i] & 0xfffcfffcu) != 0x10801080u : r->depth[i] != initial_depth))
            r->failed |= DRAW;
    }
    /* #1136 uses the same vertex and depth inputs. The reject and NOP
     * arms retain their corresponding uniform initial surfaces. */
    const uint32_t color_hash = pass ? 0x438d4965 : 0x9e4901c5;
    const uint32_t depth_hash = pass ? 0x16f0eec5 : reject ? 0xec8b2dc5 : 0x80a09dc5;
    if (r->color_hash != color_hash || r->depth_hash != depth_hash)
        r->failed |= DRAW;
    return true;
}

struct opaque_interval { int32_t lo, hi; };

static struct opaque_interval opaque_elapsed(const struct bulk_trial *r, struct bracket edge)
{
    return (struct opaque_interval){
        (int32_t)(edge.lo - r->offered.hi), (int32_t)(edge.hi - r->offered.lo),
    };
}

static struct opaque_interval opaque_difference(struct opaque_interval a, struct opaque_interval b)
{
    return (struct opaque_interval){a.lo - b.hi, a.hi - b.lo};
}

static bool opaque_outside(struct opaque_interval actual, int32_t lo, int32_t hi)
{
    return !accu_timing_in_range(actual.lo, lo, hi) || !accu_timing_in_range(actual.hi, lo, hi);
}

__attribute__((cold)) static uint32_t score_opaque_timing(void)
{
    uint32_t failed = 0;
    for (unsigned i = 0; i < OPAQUE_TRIALS; ++i) {
        const struct bulk_trial *const r = &opaque_trials[i];
        const struct opaque_interval dp = opaque_elapsed(r, r->dp);
        const bool passing = r->arm <= OPAQUE_PASS_TEX;
        const bool nops = r->arm == OPAQUE_NOPS;
        if (opaque_outside(dp, nops ? 2400 : passing ? 240000 : 130000,
                               nops ? 3700 : passing ? 249000 : 139000))
            failed |= 1u << (21 + r->arm);
    }
    for (unsigned order = 0; order < 2; ++order) {
        const struct bulk_trial *const base = order ? &opaque_trials[OPAQUE_TRIALS - 1] : opaque_trials;
        const int step = order ? -1 : 1;
        for (int mode = 0; mode < 3; ++mode) {
            const struct bulk_trial *const pass = base + step * mode;
            const struct bulk_trial *const reject = base + step * (OPAQUE_REJECT_0F + mode);
            const struct opaque_interval fetch = opaque_difference(opaque_elapsed(reject, reject->fetched),
                                                                    opaque_elapsed(pass, pass->fetched));
            const struct opaque_interval dp = opaque_difference(opaque_elapsed(reject, reject->dp),
                                                                 opaque_elapsed(pass, pass->dp));
            if (opaque_outside(fetch, -111000, -102000))
                failed |= 1u << (15 + mode);
            if (opaque_outside(dp, -113000, -105000))
                failed |= 1u << (18 + mode);
        }
    }
    return failed;
}

__attribute__((cold)) void accu_rdp_opaque_opcode(struct accu_result *result)
{
    opaque_trial_count = 0;
    if (!idle(result))
        return;
    static __typeof__(*opaque_trials) layout[OPAQUE_TRIALS] ACCU_TRACE_LAYOUT;
    opaque_trials = accu_trace_work(&layout, sizeof layout);
    if (!prepare(result))
        return;

    volatile uint32_t *const texture = UncachedAddr(area(TEXTURE));
    for (unsigned i = 0; i < 32; ++i)
        texture[i] = 0xffffffffu; /* White texels preserve both vertex shades. */
    dma_barrier();

    uint32_t failed = 0;
    for (unsigned i = 0; i < OPAQUE_TRIALS; ++i) {
        struct bulk_trial *const r = &opaque_trials[opaque_trial_count++];
        *r = (struct bulk_trial){.arm = i < OPAQUE_ARMS ? i : OPAQUE_TRIALS - 1 - i};
        const bool complete = measure_opaque(r);
        failed |= r->failed;
        if (r->failed)
            failed |= 1u << (8 + r->arm);
        if (!complete)
            break;
    }
    if (opaque_trial_count == OPAQUE_TRIALS && opaque_trials[OPAQUE_TRIALS - 1].dp.hi &&
        opaque_trials[OPAQUE_TRIALS - 1].fetched.hi)
        failed |= score_opaque_timing();
    accu_exact_scored(result, failed, UINT32_C(0xffff8000));
}

static void emit_opaque_delta(struct text_chunk *chunk, rdp_text_line emit, unsigned pass,
                              const struct bulk_trial *a, const struct bulk_trial *b)
{
    const struct opaque_interval fetch = opaque_difference(opaque_elapsed(a, a->fetched),
                                                            opaque_elapsed(b, b->fetched));
    const struct opaque_interval dp = opaque_difference(opaque_elapsed(a, a->dp), opaque_elapsed(b, b->dp));
    emit(chunk, "ACCU64/1 RDPOPDELTA %u %u %u %+d %+d %+d %+d\n", pass, a->arm, b->arm,
         fetch.lo, fetch.hi, dp.lo, dp.hi);
}

static void emit_opaque_opcode(struct text_chunk *chunk, rdp_text_line emit)
{
    for (unsigned i = 0; i < opaque_trial_count; ++i)
        emit_bulk(RDP_OPAQUE_OPCODE_ID, "RDPOP", i, &opaque_trials[i], chunk, emit);
    if (opaque_trial_count != OPAQUE_TRIALS || !opaque_trials[OPAQUE_TRIALS - 1].dp.hi)
        return;
    for (unsigned pass = 0; pass < 2; ++pass) {
        const struct bulk_trial *const base = pass ? &opaque_trials[OPAQUE_TRIALS - 1] : opaque_trials;
        const int step = pass ? -1 : 1;
        emit_opaque_delta(chunk, emit, pass, base + step * OPAQUE_PASS_0D, base + step * OPAQUE_PASS_0F);
        emit_opaque_delta(chunk, emit, pass, base + step * OPAQUE_REJECT_0D, base + step * OPAQUE_REJECT_0F);
        for (int mode = 0; mode < 3; ++mode)
            emit_opaque_delta(chunk, emit, pass, base + step * (OPAQUE_REJECT_0F + mode), base + step * mode);
    }
}

enum {
    CP0_IP2 = 0x400, MI_CLEAR_MASKS = 0x555, MI_SET_DP_MASK = 0x800,
    DP_IP2_ARMS = 4, DP_IP2_TRIALS = 2 * DP_IP2_ARMS, DP_IP2_OBSERVE = 512,
    DP_IP2_MASKED = 1, DP_IP2_DRAW = 2, DP_IP2_PUBLISH = 128,
    DP_IP2_MASK = 256, DP_IP2_ACK = 512,
};
static volatile uint32_t *const dp_mi_mask = (void *)0xa430000c;
static uint32_t dp_saved_mask;

struct ip2_sample {
    struct bracket ticks, cause_ticks;
    uint32_t mi_before, cause, mi_after;
};
struct ip2_trial {
    struct bulk_trial rdp;
    struct bracket ip2, unmask, ack_write, raw_clear, ip2_clear;
    struct ip2_sample before, first_dp, first_both, held, settled, after_ack;
    uint32_t cpu_status, mask_before, mask_after;
};
static struct ip2_trial ip2_trials[DP_IP2_TRIALS];
static unsigned ip2_trial_count;

static void restore_ip2(void)
{
    restore_extensions();
    uint32_t command = 0;
    for (unsigned bit = 0; bit < 6; ++bit)
        command |= (dp_saved_mask & (1u << bit) ? 2u : 1u) << (2 * bit);
    *dp_mi_mask = command;
    dma_barrier();
}

static struct ip2_sample sample_ip2(uint32_t start)
{
    struct ip2_sample s;
    s.ticks.lo = TICKS_READ() - start;
    s.mi_before = *mi_interrupt;
    s.cause_ticks.lo = TICKS_READ() - start;
    __asm__ volatile("mfc0 %0,$13" : "=r"(s.cause) :: "memory");
    s.cause_ticks.hi = TICKS_READ() - start;
    s.mi_after = *mi_interrupt;
    s.ticks.hi = TICKS_READ() - start;
    return s;
}

static bool dp_seen(const struct ip2_sample *s)
{
    return ((s->mi_before | s->mi_after) & MI_DP) != 0;
}

static bool dp_brackets_cause(const struct ip2_sample *s)
{
    return ((s->mi_before & s->mi_after) & MI_DP) != 0;
}

static void observe_ip2_rise(struct ip2_trial *r, const struct ip2_sample *s)
{
    if (!r->ip2.hi) {
        if (s->cause & CP0_IP2)
            r->ip2.hi = s->cause_ticks.hi;
        else
            r->ip2.lo = s->cause_ticks.lo;
    }
    if (!r->first_both.ticks.hi && dp_brackets_cause(s))
        r->first_both = *s;
}

static bool measure_ip2(struct ip2_trial *r)
{
    struct bulk_trial *const b = &r->rdp;
    const bool masked = b->arm & DP_IP2_MASKED;
    const bool drawing = b->arm & DP_IP2_DRAW;
    /* Use the qualified opaque #1141 draw and the same surface setup in both arms. */
    *dp_mi_mask = MI_CLEAR_MASKS;
    dma_barrier();
    if (!prime_opaque(clear_depth)) {
        b->failed = SETUP;
        return false;
    }
    const unsigned arm = b->arm;
    if (drawing) {
        b->arm = OPAQUE_PASS_0F;
        build_opaque_list(b);
        b->arm = arm;
    } else {
        uint32_t *const base = area(COMMANDS);
        uint32_t *p = base;
        command(&p, 0xe9000000, 0);
        b->from = bus(base);
        b->end = bus(p);
        data_cache_hit_writeback(base, (p - base) * sizeof *p);
    }

    if (!masked)
        *dp_mi_mask = MI_SET_DP_MASK;
    dma_barrier();
    r->mask_before = *dp_mi_mask;
    __asm__ volatile("mfc0 %0,$12" : "=r"(r->cpu_status));
    const uint32_t start = TICKS_READ();
    r->before = sample_ip2(start);
    if (r->mask_before != (masked ? 0 : MI_DP) || (r->cpu_status & 1) ||
        dp_seen(&r->before) || (r->before.cause & CP0_IP2)) {
        b->failed = SETUP;
        return false;
    }
    b->dp.lo = r->before.ticks.lo;
    r->ip2.lo = r->before.cause_ticks.lo;
    inflight = true;
    dpc[DPC_START] = b->from;
    dma_barrier();
    b->offered.lo = TICKS_READ() - start;
    dpc[DPC_END] = b->end;
    dma_barrier();
    b->offered.hi = TICKS_READ() - start;

    struct ip2_sample s;
    do {
        if (!b->fetched.hi) {
            const uint32_t before = TICKS_READ() - start;
            if (dpc[DPC_CURRENT] == b->end)
                b->fetched.hi = TICKS_READ() - start;
            else
                b->fetched.lo = before;
        }
        s = sample_ip2(start);
        if (masked && (s.cause & CP0_IP2))
            b->failed |= DP_IP2_MASK;
        if (!masked) {
            observe_ip2_rise(r, &s);
            if ((s.cause & CP0_IP2) && !dp_seen(&s))
                b->failed |= DP_IP2_PUBLISH;
        }
        if (dp_seen(&s)) {
            r->first_dp = s;
            b->dp.hi = s.ticks.hi;
            break;
        }
        b->dp.lo = s.ticks.lo;
    } while (s.ticks.hi < END_LIMIT);
    if (!b->dp.hi) {
        b->failed |= COMPLETION;
        b->terminal = observe(start);
        return false;
    }
    if (masked) {
        wait_until(start, b->dp.hi + DP_IP2_OBSERVE);
        r->held = sample_ip2(start);
        if (!dp_brackets_cause(&r->held) || (r->held.cause & CP0_IP2))
            b->failed |= DP_IP2_MASK;
        r->ip2.lo = r->held.cause_ticks.lo;
        r->unmask.lo = TICKS_READ() - start;
        *dp_mi_mask = MI_SET_DP_MASK;
        dma_barrier();
        r->unmask.hi = TICKS_READ() - start;
    }
    const uint32_t rise_deadline = (masked ? r->unmask.hi : b->dp.hi) + DP_IP2_OBSERVE;
    do {
        s = sample_ip2(start);
        observe_ip2_rise(r, &s);
    } while (s.ticks.hi < rise_deadline);
    r->settled = s;
    if (!r->ip2.hi || !r->first_both.ticks.hi || !dp_brackets_cause(&s) || !(s.cause & CP0_IP2))
        b->failed |= DP_IP2_PUBLISH;
    r->mask_after = *dp_mi_mask;
    if (r->mask_after != MI_DP)
        b->failed |= DP_IP2_MASK;
    b->terminal = observe(start);
    if (!b->fetched.hi && b->terminal.current == b->end)
        b->fetched.hi = b->terminal.ticks.hi;
    if (b->terminal.current != b->end || b->terminal.end != b->end ||
        (b->terminal.status & (DPC_BUSY | FREEZE)))
        b->failed |= COMPLETION;

    r->raw_clear.lo = s.ticks.lo;
    r->ip2_clear.lo = s.cause_ticks.lo;
    r->ack_write.lo = TICKS_READ() - start;
    *mi_mode = CLEAR_DP;
    dma_barrier();
    r->ack_write.hi = TICKS_READ() - start;
    do {
        s = sample_ip2(start);
        if (!r->raw_clear.hi) {
            if (!dp_seen(&s))
                r->raw_clear.hi = s.ticks.hi;
            else
                r->raw_clear.lo = s.ticks.lo;
        }
        if (!r->ip2_clear.hi) {
            if (!(s.cause & CP0_IP2))
                r->ip2_clear.hi = s.cause_ticks.hi;
            else
                r->ip2_clear.lo = s.cause_ticks.lo;
        }
    } while (s.ticks.hi < r->ack_write.hi + DP_IP2_OBSERVE);
    r->after_ack = s;
    if (dp_seen(&s) || (s.cause & CP0_IP2) || !r->raw_clear.hi || !r->ip2_clear.hi)
        b->failed |= DP_IP2_ACK;
    inflight = (b->failed & COMPLETION) || dp_seen(&s);
    if (inflight)
        return false;

    read_bulk_surfaces(b, (Y_TOP * WIDTH + X + 8) / 2, (Y_BOTTOM * WIDTH + X + 8) / 2, clear_depth);
    if (b->color_hash != (drawing ? 0x438d4965 : 0x9e4901c5) ||
        b->depth_hash != (drawing ? 0x16f0eec5 : 0x80a09dc5))
        b->failed |= DRAW;
    return true;
}

__attribute__((cold)) void accu_rdp_dp_ip2(struct accu_result *result)
{
    ip2_trial_count = 0;
    if (!idle(result))
        return;
    dp_saved_mask = *dp_mi_mask;
    if (!prepare(result))
        return;
    accu_on_cleanup(restore_ip2);
    uint32_t failed = 0;
    for (unsigned i = 0; i < DP_IP2_TRIALS; ++i) {
        struct ip2_trial *const r = &ip2_trials[ip2_trial_count++];
        *r = (struct ip2_trial){0};
        r->rdp.arm = i < DP_IP2_ARMS ? i : DP_IP2_TRIALS - 1 - i;
        const bool complete = measure_ip2(r);
        failed |= r->rdp.failed;
        if (r->rdp.failed)
            failed |= 1u << (12 + r->rdp.arm);
        if (!complete)
            break;
    }
    accu_exact(result, failed, 0);
}

static void emit_ip2_sample(struct text_chunk *chunk, rdp_text_line emit, unsigned i,
                            const char *label, const struct ip2_sample *s)
{
    emit(chunk, "ACCU64/1 RDPIP2S %u %s %lu %lu %lu %lu %08lX %08lX %08lX\n",
         i, label, s->ticks.lo, s->ticks.hi, s->cause_ticks.lo, s->cause_ticks.hi,
         s->mi_before, s->cause, s->mi_after);
}

static void emit_dp_ip2(struct text_chunk *chunk, rdp_text_line emit)
{
    for (unsigned i = 0; i < ip2_trial_count; ++i) {
        const struct ip2_trial *const r = &ip2_trials[i];
        const struct bulk_trial *const b = &r->rdp;
        emit(chunk, "ACCU64/1 RDPIP2 %u %lu %08lX %08lX %08lX %08lX %06lX %06lX %06lX %03lX %08lX %08lX %08lX %08lX\n",
             i, b->arm, b->failed, r->cpu_status, r->mask_before, r->mask_after,
             b->from, b->end, b->terminal.current, b->terminal.status,
             b->color_hash, b->depth_hash, b->guard[0], b->guard[1]);
        emit(chunk, "ACCU64/1 RDPIP2EDGE %u %lu %lu %lu %lu %lu %lu %lu %lu %lu %lu %lu %lu %lu %lu %lu %lu\n",
             i, b->offered.lo, b->offered.hi, b->fetched.lo, b->fetched.hi, b->dp.lo, b->dp.hi,
             r->ip2.lo, r->ip2.hi, r->unmask.lo, r->unmask.hi, r->ack_write.lo, r->ack_write.hi,
             r->raw_clear.lo, r->raw_clear.hi, r->ip2_clear.lo, r->ip2_clear.hi);
        if (r->ip2.hi && b->dp.hi) {
            const struct bracket reference = b->arm & DP_IP2_MASKED ? r->unmask : b->dp;
            emit(chunk, "ACCU64/1 RDPIP2DELTA %u %ld %ld\n", i,
                 (int32_t)r->ip2.lo - (int32_t)reference.hi, (int32_t)r->ip2.hi - (int32_t)reference.lo);
        }
        emit_ip2_sample(chunk, emit, i, "pre", &r->before);
        emit_ip2_sample(chunk, emit, i, "raw", &r->first_dp);
        emit_ip2_sample(chunk, emit, i, "both", &r->first_both);
        if (b->arm & DP_IP2_MASKED)
            emit_ip2_sample(chunk, emit, i, "held", &r->held);
        emit_ip2_sample(chunk, emit, i, "settled", &r->settled);
        emit_ip2_sample(chunk, emit, i, "ack", &r->after_ack);
    }
}

__attribute__((cold)) static void emit_lookahead(struct text_chunk *, rdp_text_line);
__attribute__((cold)) static void emit_drained_freeze(struct text_chunk *, rdp_text_line);
__attribute__((cold)) static void emit_shade_blend(unsigned, struct text_chunk *, rdp_text_line);
__attribute__((cold)) static void emit_shade_carryover(struct text_chunk *, rdp_text_line);
__attribute__((cold)) static void emit_end_issue(struct text_chunk *, rdp_text_line);
__attribute__((cold)) static void emit_ring_restart(struct text_chunk *, rdp_text_line);
__attribute__((cold)) static void emit_short_dma(struct text_chunk *, rdp_text_line);
__attribute__((cold)) static void emit_dma_visibility(struct text_chunk *, rdp_text_line);
__attribute__((cold)) static void emit_short_sp(struct text_chunk *, rdp_text_line);
__attribute__((cold)) static void emit_short_rows(struct text_chunk *, rdp_text_line);
__attribute__((cold)) static void emit_fetch_dma(unsigned, struct text_chunk *, rdp_text_line);
__attribute__((cold)) static void emit_dmem_read(struct text_chunk *, rdp_text_line);

__attribute__((cold)) static void emit_terminal_owner(struct text_chunk *, rdp_text_line);

__attribute__((cold)) void accu_rdp_end_extensions_emit(unsigned id, struct text_chunk *chunk, rdp_text_line emit)
{
    if (id == RDP_TERMINAL_OWNER_ID) {
        emit_terminal_owner(chunk, emit);
        return;
    }
    if (id == RDP_RING_RESTART_ID) {
        emit_ring_restart(chunk, emit);
        return;
    }
    if (id == RSP_DMEM_READ_ID) {
        emit_dmem_read(chunk, emit);
        return;
    }
    if (id == RSP_DMA_512_VIS_ID) {
        emit_dma_visibility(chunk, emit);
        return;
    }
    if (id == RSP_DMA_512_ID) {
        emit_short_dma(chunk, emit);
        return;
    }
    if (id == RDP_FETCH_DMA_ID || id == RDP_LATE_SP_ID) {
        emit_fetch_dma(id, chunk, emit);
        return;
    }
    if (id == RDP_SHORT_ROWS_ID) {
        emit_short_rows(chunk, emit);
        return;
    }
    if (id == RDP_SHORT_SP_ID) {
        emit_short_sp(chunk, emit);
        return;
    }
    if (id == RDP_END_ISSUE_ID) {
        emit_end_issue(chunk, emit);
        return;
    }
    if (id == RDP_SHADE_BLEND_ID || id == RDP_SHADE_NARROW_ID) {
        emit_shade_blend(id, chunk, emit);
        return;
    }
    if (id == RDP_SHADE_CARRYOVER_ID) {
        emit_shade_carryover(chunk, emit);
        return;
    }
    if (id == RDP_DRAINED_FREEZE_ID) {
        emit_drained_freeze(chunk, emit);
        return;
    }
    if (id == RDP_NOP_LOOKAHEAD_ID) {
        emit_lookahead(chunk, emit);
        return;
    }
    if (id == RDP_DP_IP2_ID) {
        emit_dp_ip2(chunk, emit);
        return;
    }
    if (id == RDP_OPAQUE_OPCODE_ID) {
        emit_opaque_opcode(chunk, emit);
        return;
    }
    if (id == RDP_BLEND_FIFO_ID) {
        for (unsigned i = 0; i < blend_trial_count; ++i)
            emit_bulk(id, "RDPBLEND", i, &blend_trials[i], chunk, emit);
        return;
    }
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

enum {
    PADDING_QWORDS = TEXTURE_WORDS / 2, PAYLOAD_WORDS = TRIANGLE_WORDS - TEXTURE_WORDS,
    NOP_PLACEMENTS = PADDING_QWORDS + 1, LOOKAHEAD_ARMS = 2 * NOP_PLACEMENTS,
    LOOKAHEAD_TRIALS = 2 * LOOKAHEAD_ARMS,
};

struct lookahead_trial {
    unsigned moved;
    bool bulk;
    uint32_t failed, from, end, packet, schedule, backlogged, ack;
    uint32_t color_hash, depth_hash, color[2], depth[2], guard[2];
    struct offer final;
    struct bracket accepted, payload, fetched, dp;
    struct sample acceptance, terminal;
};

static struct lookahead_trial *lookahead_trials;
static unsigned lookahead_count;

__attribute__((cold)) static void place_penultimate_nops(struct lookahead_trial *r, uint32_t group_end)
{
    const uint32_t slot = group_end - 2 * TRIANGLE_WORDS * sizeof(uint32_t);
    uint32_t *const words = area(COMMANDS) + (slot - r->from) / sizeof *words;
    const unsigned moved_words = 2 * r->moved;
    /* Retain all eight padding qwords within the original penultimate slot.
     * Everything following this slot stays at its #1136 address. */
    memmove(words + moved_words, words, PAYLOAD_WORDS * sizeof *words);
    memset(words, 0, moved_words * sizeof *words);
    data_cache_hit_writeback(words, TRIANGLE_WORDS * sizeof *words);
    r->packet = slot + moved_words * sizeof *words;
}

__attribute__((cold)) static void note_payload(struct lookahead_trial *r, uint32_t current, struct bracket observed)
{
    if (!r->payload.hi) {
        if (current >= r->packet + PAYLOAD_WORDS * sizeof(uint32_t))
            r->payload.hi = observed.hi;
        else
            r->payload.lo = observed.lo;
    }
}

__attribute__((cold)) static void note_acceptance(struct lookahead_trial *r, const struct sample *s)
{
    if (s->end == r->end && !(s->status & END_VALID)) {
        r->accepted.hi = s->ticks.hi;
        r->acceptance = *s;
    } else {
        r->accepted.lo = s->ticks.lo;
    }
}

__attribute__((cold)) static void finish_lookahead(struct lookahead_trial *r, uint32_t start)
{
    r->accepted.lo = r->fetched.lo = r->dp.lo = r->final.write.lo;
    note_acceptance(r, &r->final.after);
    do {
        if (!r->accepted.hi) {
            const struct sample s = observe(start);
            note_acceptance(r, &s);
        }
        if (!r->fetched.hi) {
            const uint32_t lo = TICKS_READ() - start;
            const uint32_t current = dpc[DPC_CURRENT];
            const struct bracket sample = {lo, TICKS_READ() - start};
            note_payload(r, current, sample);
            if (current == r->end)
                r->fetched.hi = sample.hi;
            else
                r->fetched.lo = lo;
        }
        if (!r->dp.hi) {
            const uint32_t lo = TICKS_READ() - start;
            if (*mi_interrupt & MI_DP)
                r->dp.hi = TICKS_READ() - start;
            else
                r->dp.lo = lo;
        }
    } while ((!r->accepted.hi || !r->fetched.hi || !r->dp.hi) && TICKS_READ() - start < END_LIMIT);
    r->terminal = observe(start);
    if (r->dp.hi) {
        *mi_mode = CLEAR_DP;
        dma_barrier();
    }
    r->ack = *mi_interrupt;
}

/* Keep this body in the appended fixture entry point so adding the sweep
 * does not relocate the qualified early END poll in #1137. */
static inline __attribute__((always_inline)) bool measure_lookahead(struct lookahead_trial *r)
{
    if (!prime()) {
        r->failed = SETUP;
        return false;
    }
    uint32_t ends[OFFERS];
    build_list(ends, false, SHADE_0D);
    r->from = bus(area(COMMANDS));
    r->end = ends[OFFERS - 1];
    place_penultimate_nops(r, ends[GROUPS]);

    dpc[DPC_START] = r->from;
    dma_barrier();
    inflight = true;
    const uint32_t start = TICKS_READ();
    uint32_t previous = r->from;
    r->schedule = 2166136261u;
    const unsigned count = r->bulk ? 1 : OFFERS;
    for (unsigned i = 0; i < count; ++i) {
        struct offer o = {
            .target = i * OFFER_STEP,
            .end = r->bulk ? r->end : ends[i],
        };
        offer_end(&o, start);
        if (i && (o.write.lo < o.target || o.write.hi > o.target + 128))
            r->failed |= SCHEDULE;
        if ((o.before.status | o.after.status) & FREEZE || o.before.mi & MI_DP ||
            (i + 1 < count && o.after.mi & MI_DP))
            r->failed |= REGISTER_STATE;
        if (i) {
            if (o.before.end != previous || o.before.current < r->from ||
                o.before.current > previous || (o.before.current & 7u))
                r->failed |= REGISTER_STATE;
            if (o.before.current < previous)
                ++r->backlogged;
        }
        r->schedule = (r->schedule ^ o.target) * 16777619u;
        r->schedule = (r->schedule ^ (o.end - r->from)) * 16777619u;
        previous = o.end;
        note_payload(r, o.before.current, o.before.ticks);
        note_payload(r, o.after.current, o.after.ticks);
        if (i + 1 == count)
            r->final = o;
    }

    finish_lookahead(r, start);
    const struct sample *const s = &r->terminal;
    if (!r->accepted.hi || !r->payload.hi || !r->fetched.hi || !r->dp.hi ||
        s->end != r->end || s->current != r->end || (s->status & (DPC_BUSY | FREEZE)) ||
        !(s->mi & MI_DP) || (r->ack & MI_DP)) {
        r->failed |= COMPLETION;
        return false;
    }
    inflight = false;

    struct bulk_trial surfaces = {0};
    read_bulk_surfaces(&surfaces, (Y_TOP * WIDTH + X + 8) / 2, (Y_BOTTOM * WIDTH + X + 8) / 2, clear_depth);
    r->color_hash = surfaces.color_hash;
    r->depth_hash = surfaces.depth_hash;
    memcpy(r->color, surfaces.color, sizeof r->color);
    memcpy(r->depth, surfaces.depth, sizeof r->depth);
    memcpy(r->guard, surfaces.guard, sizeof r->guard);
    r->failed |= surfaces.failed;
    if (r->color_hash != 0x438d4965 || r->depth_hash != 0x16f0eec5)
        r->failed |= DRAW;
    return true;
}

__attribute__((cold)) void accu_rdp_nop_lookahead(struct accu_result *result)
{
    lookahead_count = 0;
    if (!idle(result))
        return;
    static __typeof__(*lookahead_trials) layout[LOOKAHEAD_TRIALS] ACCU_TRACE_LAYOUT;
    lookahead_trials = accu_trace_work(&layout, sizeof layout);
    if (!prepare(result))
        return;
    uint32_t failed = 0;
    uint32_t schedule[2] = {0};
    for (unsigned i = 0; i < LOOKAHEAD_TRIALS; ++i) {
        const unsigned arm = i < LOOKAHEAD_ARMS ? i : LOOKAHEAD_TRIALS - 1 - i;
        struct lookahead_trial *const r = &lookahead_trials[lookahead_count++];
        *r = (struct lookahead_trial){.moved = arm % NOP_PLACEMENTS, .bulk = arm >= NOP_PLACEMENTS};
        const bool complete = measure_lookahead(r);
        if (r->moved == 0 && i < LOOKAHEAD_ARMS)
            schedule[r->bulk] = r->schedule;
        if (r->schedule != schedule[r->bulk])
            r->failed |= SCHEDULE;
        failed |= r->failed;
        if (r->failed)
            failed |= 1u << (8 + arm);
        if (!complete)
            break;
    }
    accu_exact(result, failed, 0);
}

__attribute__((cold)) static void emit_lookahead_delta(struct text_chunk *chunk, rdp_text_line emit, unsigned i,
                                 const struct lookahead_trial *r, const struct lookahead_trial *base)
{
    const struct bracket r_events[] = {r->accepted, r->payload, r->fetched, r->dp};
    const struct bracket b_events[] = {base->accepted, base->payload, base->fetched, base->dp};
    static const char *const names[] = {"accept", "payload", "current", "dp"};
    for (unsigned j = 0; j < sizeof r_events / sizeof *r_events; ++j) {
        const int32_t lo = (int32_t)(r_events[j].lo - r->final.write.hi) -
                           (int32_t)(b_events[j].hi - base->final.write.lo);
        const int32_t hi = (int32_t)(r_events[j].hi - r->final.write.lo) -
                           (int32_t)(b_events[j].lo - base->final.write.hi);
        emit(chunk, "ACCU64/1 RDPLOOKDELTA %u %s %+ld %+ld\n", i, names[j], lo, hi);
    }
}

__attribute__((cold)) static void emit_lookahead(struct text_chunk *chunk, rdp_text_line emit)
{
    for (unsigned i = 0; i < lookahead_count; ++i) {
        const struct lookahead_trial *const r = &lookahead_trials[i];
        emit(chunk, "ACCU64/1 RDPLOOK %u %u %u %02lx %06lx %06lx %06lx %08lx %lu %02lx\n",
             i, r->bulk, r->moved, r->failed, r->from, r->end, r->packet,
             r->schedule, r->backlogged, r->ack);
        emit(chunk, "ACCU64/1 RDPLOOKEDGE %u %lu %lu %lu %lu %lu %lu %lu %lu %lu %lu %lu\n",
             i, r->final.target, r->final.write.lo, r->final.write.hi, r->accepted.lo, r->accepted.hi,
             r->payload.lo, r->payload.hi, r->fetched.lo, r->fetched.hi, r->dp.lo, r->dp.hi);
        emit(chunk, "ACCU64/1 RDPLOOKPIXELS %u %08lx %08lx %08lx %08lx %08lx %08lx %08lx %08lx\n",
             i, r->color_hash, r->depth_hash, r->color[0], r->color[1], r->depth[0], r->depth[1],
             r->guard[0], r->guard[1]);
        emit_sample(chunk, emit, "RDPLOOK", i, 0, 0, &r->final.before);
        emit_sample(chunk, emit, "RDPLOOK", i, 0, 1, &r->final.after);
        if (r->accepted.hi)
            emit_sample(chunk, emit, "RDPLOOK", i, 0, 2, &r->acceptance);
        if (r->terminal.ticks.hi)
            emit_sample(chunk, emit, "RDPLOOK", i, 0, 3, &r->terminal);
        const unsigned family = r->bulk * NOP_PLACEMENTS;
        const unsigned base = i < LOOKAHEAD_ARMS ? family : LOOKAHEAD_TRIALS - 1 - family;
        if (r->moved && base < lookahead_count && r->dp.hi && lookahead_trials[base].dp.hi)
            emit_lookahead_delta(chunk, emit, i, r, &lookahead_trials[base]);
    }
}

enum {
    DRAINED_TRIALS = 6, SETTLE_RASTER = 16384, FROZEN_OFFER_DELAY = 1024,
    FROZEN_HOLD = 8192, OLD_END_MISSING = 128,
};

struct depth_sample {
    struct bracket ticks;
    uint32_t word;
};

struct drained_trial {
    struct short_trial stream;
    struct bracket old_fetch, successor_retry;
    uint32_t retry_current;
    struct sample old_end, held;
    struct status_write freeze, thaw;
    struct depth_sample before_depth, held_depth;
};
static struct drained_trial drained_trials[DRAINED_TRIALS]
    __attribute__((section(".gnu.linkonce.b.accu64_drained_trials")));
static unsigned drained_count;

__attribute__((cold)) static bool park_drained_vi(void)
{
    static const unsigned indexes[] = {0, 3, 6, 7, 8, 9, 10};
    uint32_t saved[sizeof indexes / sizeof *indexes];
    for (unsigned i = 0; i < sizeof indexes / sizeof *indexes; ++i)
        saved[i] = vi[indexes[i]];
    vi[0] = 0;
    vi[3] = 1023;
    vi[6] = 0x20d;
    vi[7] = 0xc15;
    vi[8] = 0x0c150c15;
    const bool parked = accu_vi_start_scanout(0x13016, 0, 0x03ff0000);
    accu_vi_stop_scanout();
    for (unsigned i = 1; i < sizeof indexes / sizeof *indexes; ++i)
        vi[indexes[i]] = saved[i];
    vi[0] = saved[0];
    dma_barrier();
    return parked;
}

__attribute__((cold)) static void sample_late_depth(struct depth_sample *s, uint32_t start)
{
    volatile const uint32_t *z = UncachedAddr(area(DEPTH));
    const unsigned pixel = (Y_TOP + DRAW_ROWS - 2) * WIDTH + X + 2;
    s->ticks.lo = TICKS_READ() - start;
    s->word = z[pixel / 2];
    s->ticks.hi = TICKS_READ() - start;
}

__attribute__((cold)) static bool wait_for_old_end(struct drained_trial *t, const struct offer *old, uint32_t start)
{
    t->old_fetch.lo = old->write.lo;
    const uint32_t end = old->end;
    do {
        const uint32_t lo = TICKS_READ() - start;
        if (dpc[DPC_CURRENT] != end) {
            t->old_fetch.lo = lo;
            continue;
        }
        t->old_end = observe(start);
        if (t->old_end.end == end && t->old_end.current == end &&
            !(t->old_end.status & (START_VALID | END_VALID | DMA_BUSY | FREEZE)) &&
            !(t->old_end.mi & MI_DP)) {
            t->old_fetch.hi = t->old_end.ticks.hi;
            return true;
        }
    } while (TICKS_READ() - start < END_LIMIT);
    return false;
}

__attribute__((cold)) static bool measure_drained_freeze(struct drained_trial *t, struct trial *r, bool settled)
{
    r->arm = settled;
    if (!prime()) {
        r->failed = SETUP;
        return false;
    }

    uint32_t ends[OFFERS];
    build_list(ends, false, ORIGINAL);
    r->from = bus(area(COMMANDS));
    uint32_t *fullsync = area(COMMANDS) + (ends[1] - r->from) / 4;
    uint32_t *next = fullsync;
    command(&next, 0xe9000000, 0);
    data_cache_hit_writeback(fullsync, 8);
    r->end = bus(next);
    r->sp = *sp_status;
    r->vi = vi[0];
    r->ai_len = ai[1];
    r->ai_status = ai[3];

    r->offers[0] = (struct offer){.end = ends[0]};
    r->offers[1] = (struct offer){.target = OFFER_STEP, .end = ends[1]};
    dpc[DPC_START] = r->from;
    dma_barrier();
    inflight = true;
    const uint32_t start = TICKS_READ();
    offer_end(&r->offers[0], start);
    offer_end(&r->offers[1], start);
    r->count = 2;
    if (!wait_for_old_end(t, &r->offers[1], start)) {
        r->failed = OLD_END_MISSING;
        return false;
    }
    if (settled)
        wait_until(start, t->old_fetch.hi + SETTLE_RASTER);
    sample_late_depth(&t->before_depth, start);
    t->freeze.before = observe(start);
    t->freeze.ticks.lo = TICKS_READ() - start;
    dpc[DPC_STATUS] = SET_FREEZE;
    dma_barrier();
    t->freeze.ticks.hi = TICKS_READ() - start;
    t->freeze.after = observe(start);

    /* Continue the accepted range by one qword. Only its END changes. */
    struct offer *successor = &r->offers[2];
    *successor = (struct offer){.target = t->freeze.ticks.hi + FROZEN_OFFER_DELAY, .end = r->end};
    offer_end(successor, start);
    /* CURRENT can be read before the fetch completes and STATUS after it. */
    if (successor->after.current == ends[1] && !(successor->after.status & DMA_BUSY)) {
        t->successor_retry.lo = TICKS_READ() - start;
        t->retry_current = dpc[DPC_CURRENT];
        t->successor_retry.hi = TICKS_READ() - start;
    }
    r->count = FIRST_OFFERS;
    wait_until(start, successor->write.hi + FROZEN_HOLD / 2);
    t->held = observe(start);
    sample_late_depth(&t->held_depth, start);
    write_status(&t->thaw, start, successor->write.hi + FROZEN_HOLD, CLEAR_FREEZE);
    finish(r, start);

    if (t->freeze.before.current != ends[1] || t->freeze.before.end != ends[1] ||
        t->freeze.after.current != ends[1] || t->freeze.after.end != ends[1] ||
        (t->freeze.before.status & FREEZE) || !(t->freeze.after.status & FREEZE) ||
        ((t->freeze.before.mi | t->freeze.after.mi) & MI_DP))
        r->failed |= REGISTER_STATE;
    const struct sample *const hold[] = {&successor->after, &t->held, &t->thaw.before};
    for (unsigned i = 0; i < sizeof hold / sizeof *hold; ++i) {
        const struct sample *s = hold[i];
        /* The held and pre-thaw reads must show the new cursor. */
        const bool initial_fetch = i == 0 && s->current == ends[1] &&
                                   ((s->status & DMA_BUSY) || t->retry_current == r->end);
        if (s->end != r->end || (s->current != r->end && !initial_fetch) ||
            !(s->status & FREEZE) || (s->mi & MI_DP))
            r->failed |= SUCCESSOR_STATE;
    }
    /* The immediate and settled arms keep different READY states
     * while the single fetched FullSync remains held. */
    const uint32_t held_status = settled ? 0x0e2 : 0x062;
    if ((t->held.status & (DPC_BUSY | FREEZE | 0xa0u)) != held_status)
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

__attribute__((cold)) void accu_rdp_drained_freeze(struct accu_result *result)
{
    drained_count = 0;
    if (!idle(result))
        return;
    if (!prepare(result))
        return;
    if (!park_drained_vi()) {
        accu_exact(result, SETUP, 0);
        return;
    }
    uint32_t failed = 0;
    for (unsigned i = 0; i < DRAINED_TRIALS; ++i) {
        const bool settled = (i + i / 2) & 1;
        struct drained_trial *t = &drained_trials[drained_count++];
        *t = (struct drained_trial){0};
        struct trial r = {0};
        const bool complete = measure_drained_freeze(t, &r, settled);
        if (complete && i &&
            (r.color_hash != drained_trials[0].stream.color_hash ||
             r.depth_hash != drained_trials[0].stream.depth_hash))
            r.failed |= DRAW;
        memcpy(&t->stream, &r, sizeof t->stream);
        failed |= r.failed << (settled ? 8 : 0);
        if (!complete)
            break;
    }
    accu_exact(result, failed, 0);
}

__attribute__((cold)) static void emit_drained_freeze(struct text_chunk *chunk, rdp_text_line emit)
{
    for (unsigned i = 0; i < drained_count; ++i) {
        const struct drained_trial *t = &drained_trials[i];
        struct trial r;
        memcpy(&r, &t->stream, sizeof t->stream);
        emit_trial(RDP_DRAINED_FREEZE_ID, i, &r, "RDPDRAIN", chunk, emit);
        emit(chunk, "ACCU64/1 RDPDRAINOLD %u %u %u\n", i, t->old_fetch.lo, t->old_fetch.hi);
        if (t->old_end.ticks.hi)
            emit_sample(chunk, emit, "RDPDRAIN", i, 1, 6, &t->old_end);
        if (t->successor_retry.hi)
            emit(chunk, "ACCU64/1 RDPDRAINRETRY %u %lu %lu %06lx\n",
                 i, t->successor_retry.lo, t->successor_retry.hi, t->retry_current);
        const struct status_write *const writes[] = {&t->freeze, &t->thaw};
        for (unsigned j = 0; j < sizeof writes / sizeof *writes; ++j) {
            const struct status_write *w = writes[j];
            if (!w->ticks.hi)
                continue;
            emit(chunk, "ACCU64/1 RDPDRAINSTATUS %u %u %02x %u %u\n",
                 i, j, j ? CLEAR_FREEZE : SET_FREEZE, w->ticks.lo, w->ticks.hi);
            emit_sample(chunk, emit, "RDPDRAIN", i, j, 3, &w->before);
            emit_sample(chunk, emit, "RDPDRAIN", i, j, 4, &w->after);
        }
        if (t->held.ticks.hi) {
            emit_sample(chunk, emit, "RDPDRAIN", i, 0, 5, &t->held);
            emit(chunk, "ACCU64/1 RDPDRAINDEPTH %u %u %u %08x %u %u %08x\n", i,
                 t->before_depth.ticks.lo, t->before_depth.ticks.hi, t->before_depth.word,
                 t->held_depth.ticks.lo, t->held_depth.ticks.hi, t->held_depth.word);
        }
    }
}

enum {
    SHADE_READ = 1, SHADE_FORCE = 2, SHADE_EMPTY = 4, SHADE_ARMS = 5, SHADE_TRIALS = 2 * SHADE_ARMS,
    SHADE_NARROW_ARMS = 4,
    SHADE_DRAWS = 8, SHADE_WIDTH = 192, SHADE_NARROW_WIDTH = 96, SHADE_ROWS = 80, SHADE_WORDS = 24,
    SHADE_TIMING = 128, SHADE_EARLY = 256, SHADE_FETCH_TIMING = 512,
    SHADE_OFFERS = FIRST_OFFERS, SHADE_BASE_MODE = BLEND_MODE & ~(0x30 | BLEND_IMAGE_READ | BLEND_FORCE_BLEND),
};
struct shade_trial {
    struct short_trial stream;
    struct bracket accepted;
    uint32_t seed_readback;
};
static struct shade_trial shade_blend_trials[SHADE_TRIALS]
    __attribute__((section(".gnu.linkonce.b.accu64_shade_blend")));
static unsigned shade_blend_count;
static struct shade_trial *shade_narrow_trials;
static unsigned shade_narrow_count;

struct shade_carryover_case {
    uint32_t input, predecessor, upper;
};
enum { SHADE_SEED_RED, SHADE_SEED_BLUE, SHADE_SEED_COUNT };
static const struct shade_carryover_case shade_carryover_cases[SHADE_SEED_COUNT] = {
    [SHADE_SEED_RED] = {0xf801f801, 0x7b818381, 0x83817b81},
    [SHADE_SEED_BLUE] = {0x003f003f, 0x039f03a1, 0x03a1039f},
};
enum { SHADE_SEED_ROWS = 8, SHADE_SEED_WORDS = WIDTH * SHADE_SEED_ROWS / 2 };

/* Load the blender's memory-color state from a separate image. The
 * measured draw uses the ordinary, independently primed color surface. */
static bool seed_shade_memory(uint32_t seed, uint32_t *readback)
{
    uint32_t *const scratch = area(TEXTURE);
    _Static_assert(TEXTURE + SHADE_SEED_WORDS * sizeof *scratch <= DEPTH,
                   "The seed image fits in texture scratch");
    for (unsigned i = 0; i < SHADE_SEED_WORDS; ++i)
        scratch[i] = seed;
    data_cache_hit_writeback(scratch, SHADE_SEED_WORDS * sizeof *scratch);

    uint32_t *const base = area(COMMANDS);
    uint32_t *p = base;
    const uint64_t combiner = RDPQ_COMBINER_SHADE;
    command(&p, 0xe7000000, 0);
    command(&p, 0xff100000 | (WIDTH - 1), bus(scratch));
    command(&p, 0xed000000, (WIDTH * 4 << 12) | (SHADE_SEED_ROWS * 4));
    command(&p, 0xfc000000 | ((combiner >> 32) & 0xffffff), (uint32_t)combiner);
    command(&p, 0xef882c3f, SHADE_BASE_MODE | BLEND_FORCE_BLEND | BLEND_IMAGE_READ);
    const uint32_t triangle[SHADE_WORDS] = {
        [0] = 0x0c800000 | 16, [1] = 16 << 16,
        [2] = 8 << 16, [4] = 8 << 16, [6] = 24 << 16,
        [8] = 0x000000df, [9] = 0x00000080,
    };
    memcpy(p, triangle, sizeof triangle);
    p += SHADE_WORDS;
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
    *readback = ((volatile const uint32_t *)UncachedAddr(scratch))[WIDTH / 2 + 8];
    return dpc[DPC_CURRENT] == bus(p) && !(*mi_interrupt & MI_DP) &&
           !(dpc[DPC_STATUS] & DPC_BUSY);
}

__attribute__((cold)) static void build_shade_blend(struct trial *r, unsigned covered_width)
{
    uint32_t *const base = area(COMMANDS);
    uint32_t *p = base;
    const unsigned mode = r->arm == SHADE_EMPTY ? SHADE_READ | SHADE_FORCE : r->arm;
    const uint32_t other = SHADE_BASE_MODE |
                           (mode & SHADE_READ ? BLEND_IMAGE_READ : 0) |
                           (mode & SHADE_FORCE ? BLEND_FORCE_BLEND : 0);
    const uint64_t combiner = RDPQ_COMBINER_SHADE;
    command(&p, 0xe7000000, 0);
    command(&p, 0xff100000 | (WIDTH - 1), bus(area(COLOR)));
    command(&p, 0xfe000000, bus(area(DEPTH)));
    command(&p, 0xed000000, (WIDTH * 4 << 12) | (HEIGHT * 4));
    command(&p, 0xfc000000 | ((combiner >> 32) & 0xffffff), (uint32_t)combiner);
    command(&p, 0xef882c3f, other);
    r->from = bus(base);
    r->offers[0].end = bus(p);

    const unsigned width = r->arm == SHADE_EMPTY ? 0 : covered_width;
    const unsigned y_end = (Y_TOP + SHADE_ROWS) * 4;
    for (unsigned i = 0; i < SHADE_DRAWS; ++i) {
        const uint32_t triangle[SHADE_WORDS] = {
            [0] = 0x0c800000 | y_end,
            [1] = (y_end << 16) | (Y_TOP * 4),
            [2] = X << 16, [4] = X << 16, [6] = (X + width) << 16,
            [7] = 0u - (width << 16) / SHADE_ROWS,
            [8] = i & 1 ? 0x000000df : 0x00dd0000,
            [9] = 0x00000080, /* Half alpha, alternating red and green. */
        };
        memcpy(p, triangle, sizeof triangle);
        p += SHADE_WORDS;
        if (i == SHADE_DRAWS / 2 - 1)
            r->offers[1].end = bus(p);
    }
    command(&p, 0xe9000000, 0);
    r->offers[2].end = r->end = bus(p);
    data_cache_hit_writeback(base, (p - base) * sizeof *p);
    _Static_assert(X + SHADE_WIDTH < WIDTH && Y_TOP + SHADE_ROWS < HEIGHT &&
                   7 * 8 + SHADE_DRAWS * SHADE_WORDS * 4 <= TEXTURE - COMMANDS,
                   "The shade-only list and surfaces fit the common RDRAM workspace");
}

__attribute__((cold)) static struct bracket shade_accept(const struct offer *o, uint32_t start)
{
    struct bracket b = {o->write.lo, 0};
    if (o->after.end == o->end && !(o->after.status & (START_VALID | END_VALID))) {
        b.hi = o->after.ticks.hi;
        return b;
    }
    do {
        const uint32_t lo = TICKS_READ() - start;
        if (dpc[DPC_END] == o->end && !(dpc[DPC_STATUS] & (START_VALID | END_VALID))) {
            b.hi = TICKS_READ() - start;
            break;
        }
        b.lo = lo;
    } while (b.lo < END_LIMIT);
    return b;
}

__attribute__((cold)) static void check_shade_blend(struct trial *r, bool wide,
                                                   const struct shade_carryover_case *seed)
{
    volatile const uint32_t *const color = UncachedAddr(area(COLOR));
    volatile const uint32_t *const depth = UncachedAddr(area(DEPTH));
    static const unsigned inside[] = {
        (Y_TOP * WIDTH + X + 16) / 2,
        ((Y_TOP + SHADE_ROWS / 2) * WIDTH + X + 12) / 2,
    };
    static const struct { uint32_t hash, upper, lower; } wide_colors[] = {
        {0x2aeb15c5, 0x07010701, 0x07010701},
        {0xdafb2ce5, 0x07010701, 0x07010701},
        {0}, /* Force-only uses the explicit seed's color witness. */
        {0x808ac9c5, 0x54c34481, 0x54c34481},
        {0x9e4901c5, 0x22232223, 0x22232223},
    }, narrow_colors[] = {
        {0x23025625, 0x07010701, 0x07010701},
        {0x07674ad5, 0x07010701, 0x07010701},
        {0}, /* Force-only uses the explicit seed's color witness. */
        {0x9121db75, 0x54c34481, 0x54c34481},
    };
    for (unsigned i = 0; i < 2; ++i) {
        r->color[i] = color[inside[i]];
        r->depth[i] = depth[inside[i]];
    }
    r->color_hash = surface_hash(color);
    r->depth_hash = surface_hash(depth);
    const unsigned arm = r->arm;
    const uint32_t hash = wide ? wide_colors[arm].hash : narrow_colors[arm].hash;
    const uint32_t upper = wide ? wide_colors[arm].upper : narrow_colors[arm].upper;
    const uint32_t lower = wide ? wide_colors[arm].lower : narrow_colors[arm].lower;
    /* The upper pair tracks the seed. Later pixels can vary within that seed. */
    const bool color_matches = arm == SHADE_FORCE ? r->color[0] == seed->upper
                                                  : r->color_hash == hash && r->color[0] == upper && r->color[1] == lower;
    if (!color_matches || r->depth_hash != 0x80a09dc5 ||
        r->depth[0] != clear_depth || r->depth[1] != clear_depth)
        r->failed |= DRAW;
    r->guard[0] = color[SURFACE_WORDS];
    r->guard[1] = depth[SURFACE_WORDS];
    if (r->guard[0] != guard || r->guard[1] != guard ||
        color[0] != clear_color || color[SURFACE_WORDS - 1] != clear_color)
        r->failed |= GUARDS;
}

__attribute__((cold)) static bool measure_shade_blend(struct trial *r, struct bracket *accepted, unsigned width,
                                                     const struct shade_carryover_case *seed, uint32_t *readback)
{
    if (!prime() || (seed && (!seed_shade_memory(seed->input, readback) || *readback != seed->predecessor))) {
        r->failed = SETUP;
        return false;
    }
    r->sp = *sp_status;
    r->vi = vi[0];
    r->ai_len = ai[1];
    r->ai_status = ai[3];
    build_shade_blend(r, width);
    dpc[DPC_START] = r->from;
    dma_barrier();
    inflight = true;
    const uint32_t start = TICKS_READ();
    for (unsigned i = 0; i < SHADE_OFFERS; ++i) {
        struct offer *const o = &r->offers[i];
        o->target = i * OFFER_STEP;
        offer_end(o, start);
        ++r->count;
        if (i && (o->write.lo < o->target || o->write.hi > o->target + 128))
            r->failed |= SCHEDULE;
        if ((o->before.mi & MI_DP) || (i + 1 < SHADE_OFFERS && (o->after.mi & MI_DP)) ||
            (o->after.status & FREEZE) || o->after.end != o->end)
            r->failed |= REGISTER_STATE;
        if (i && o->before.current < r->offers[i - 1].end)
            ++r->backlogged;
    }
    *accepted = shade_accept(&r->offers[SHADE_OFFERS - 1], start);
    finish(r, start);
    if (!accepted->hi || !r->fetched.hi || !r->dp.hi || r->terminal.end != r->end || r->terminal.current != r->end ||
        (r->terminal.status & (DPC_BUSY | FREEZE)) || !(r->terminal.mi & MI_DP) || (r->ack & MI_DP)) {
        r->failed |= COMPLETION;
        return false;
    }
    inflight = false;
    static const uint32_t wide_window[SHADE_ARMS][2][2] = {
        {{23000, 26000}, {42000, 46000}},
        {{56500, 61500}, {96000, 101000}},
        {{23000, 26000}, {42000, 46000}},
        {{56500, 61500}, {96000, 101000}},
        {{1200, 2300}, {5700, 7300}},
    }, narrow_window[2][2][2] = {
        {{9200, 10600}, {19500, 21800}},
        {{28000, 30600}, {50000, 52800}},
    };
    const bool wide = width == SHADE_WIDTH;
    const uint32_t (*window)[2] = wide ? wide_window[r->arm] : narrow_window[!!(r->arm & SHADE_READ)];
    const struct bracket write = r->offers[SHADE_OFFERS - 1].write;
    const struct bracket edges[] = {r->fetched, r->dp};
    for (unsigned i = 0; i < sizeof edges / sizeof *edges; ++i) {
        if ((!accu_timing_at_least(edges[i].lo, write.hi + window[i][0]) ||
             !accu_timing_at_most(edges[i].hi, write.lo + window[i][1])))
            r->failed |= wide || i ? SHADE_TIMING : SHADE_FETCH_TIMING;
    }
    if (!wide) {
        const struct offer *const second = &r->offers[1];
        const struct sample *const early = &second->after;
        if (early->current < r->offers[0].end || early->current > r->from + 0x80 ||
            !(early->status & DMA_BUSY) || early->ticks.hi > second->write.lo + 128)
            r->failed |= SHADE_EARLY;
    }
    check_shade_blend(r, wide, seed);
    return true;
}

__attribute__((cold)) static void shade_blend_case(struct accu_result *result, struct shade_trial *trials,
                                                    unsigned *count, unsigned width, unsigned arms)
{
    *count = 0;
    if (!idle(result) || !prepare(result))
        return;
    uint32_t failed = 0;
    for (unsigned i = 0; i < 2 * arms; ++i) {
        const unsigned arm = i < arms ? i : 2 * arms - 1 - i;
        struct shade_trial *const out = &trials[(*count)++];
        *out = (struct shade_trial){0};
        struct trial r = {.arm = arm};
        const bool wide = width == SHADE_WIDTH;
        /* Keep the input fixed across each set of mode contrasts. */
        const unsigned seed_index = !wide && i < arms ? SHADE_SEED_RED : SHADE_SEED_BLUE;
        const struct shade_carryover_case *const seed =
            !wide || arm == SHADE_FORCE ? &shade_carryover_cases[seed_index] : NULL;
        const bool complete = measure_shade_blend(&r, &out->accepted, width, seed, &out->seed_readback);
        memcpy(&out->stream, &r, sizeof out->stream);
        if (width == SHADE_WIDTH) {
            if (r.failed & ~(SHADE_TIMING | SHADE_FETCH_TIMING))
                failed |= 1u << arm;
        } else {
            static const uint32_t checks[] = {
                SETUP | SCHEDULE | REGISTER_STATE | COMPLETION | GUARDS, DRAW, SHADE_EARLY, 0, 0,
            };
            for (unsigned j = 0; j < sizeof checks / sizeof *checks; ++j)
                if (r.failed & checks[j])
                    failed |= 1u << (j * SHADE_NARROW_ARMS + arm);
        }
        if (!complete)
            break;
    }
    data_cache_hit_writeback(trials, 2 * arms * sizeof *trials);
    accu_exact(result, failed, 0);
}

enum { SHADE_CARRYOVER_TRIALS = 2 * SHADE_SEED_COUNT };
static struct {
    uint32_t seed, readback;
    struct shade_trial trial;
} shade_carryover_trials[SHADE_CARRYOVER_TRIALS];
static unsigned shade_carryover_count;

__attribute__((cold)) static void shade_carryover(struct accu_result *result)
{
    shade_carryover_count = 0;
    if (!idle(result) || !prepare(result))
        return;
    uint32_t failed = 0;
    for (unsigned i = 0; i < SHADE_CARRYOVER_TRIALS; ++i) {
        const unsigned arm = i < SHADE_SEED_COUNT ? i : SHADE_CARRYOVER_TRIALS - 1 - i;
        const struct shade_carryover_case *const seed = &shade_carryover_cases[arm];
        struct shade_trial *const out = &shade_carryover_trials[i].trial;
        struct trial r = {.arm = SHADE_FORCE};
        *out = (struct shade_trial){0};
        shade_carryover_trials[i].seed = seed->input;
        shade_carryover_trials[i].readback = 0;
        ++shade_carryover_count;
        const bool complete = measure_shade_blend(&r, &out->accepted, SHADE_WIDTH, seed,
                                                    &shade_carryover_trials[i].readback);
        memcpy(&out->stream, &r, sizeof out->stream);
        failed |= !!(r.failed & ~(SHADE_TIMING | SHADE_FETCH_TIMING)) << i;
        if (!complete)
            break;
    }
    accu_exact(result, failed, 0);
}

__attribute__((cold)) static void emit_shade_carryover(struct text_chunk *chunk, rdp_text_line emit)
{
    for (unsigned i = 0; i < shade_carryover_count; ++i) {
        const struct shade_trial *const t = &shade_carryover_trials[i].trial;
        struct trial stream;
        memcpy(&stream, &t->stream, sizeof t->stream);
        emit(chunk, "ACCU64/1 RDPSHADESEED %u %08x %08x\n",
             i, shade_carryover_trials[i].seed, shade_carryover_trials[i].readback);
        emit_trial(RDP_SHADE_CARRYOVER_ID, i, &stream, "RDPSHADEMEM", chunk, emit);
    }
}

__attribute__((cold)) void accu_rdp_shade_blend(struct accu_result *result)
{
    shade_blend_case(result, shade_blend_trials, &shade_blend_count, SHADE_WIDTH, SHADE_ARMS);
}

__attribute__((cold)) void accu_rdp_shade_narrow(struct accu_result *result)
{
    static __typeof__(*shade_narrow_trials) layout[2 * SHADE_NARROW_ARMS] ACCU_TRACE_LAYOUT;
    shade_narrow_trials = accu_trace_work(&layout, sizeof layout);
    shade_blend_case(result, shade_narrow_trials, &shade_narrow_count, SHADE_NARROW_WIDTH, SHADE_NARROW_ARMS);
}

__attribute__((cold)) static void emit_shade_blend(unsigned id, struct text_chunk *chunk, rdp_text_line emit)
{
    const bool wide = id == RDP_SHADE_BLEND_ID;
    const char *const kind = wide ? "RDPSHADE" : "RDPSHADE96";
    const struct shade_trial *const trials = wide ? shade_blend_trials : shade_narrow_trials;
    const unsigned count = wide ? shade_blend_count : shade_narrow_count;
    const unsigned arms = wide ? SHADE_ARMS : SHADE_NARROW_ARMS;
    for (unsigned i = 0; i < count; ++i) {
        const struct shade_trial *const t = &trials[i];
        struct trial r;
        memcpy(&r, &t->stream, sizeof t->stream);
        emit_trial(id, i, &r, kind, chunk, emit);
        emit(chunk, "ACCU64/1 %sACCEPT %u %u %u\n", kind, i, t->accepted.lo, t->accepted.hi);
        if (!wide) {
            const unsigned seed_index = i < arms ? SHADE_SEED_RED : SHADE_SEED_BLUE;
            emit(chunk, "ACCU64/1 RDPSHADE96SEED %u %08x %08x\n", i,
                 shade_carryover_cases[seed_index].input, t->seed_readback);
        }
    }
    static const unsigned contrasts[][2] = {
        {1, 0}, {3, 2}, {2, 0}, {3, 1}, {3, SHADE_EMPTY},
    };
    for (unsigned pass = 0; (pass + 1) * arms <= count; ++pass) {
        for (unsigned i = 0; i < (wide ? sizeof contrasts / sizeof *contrasts : SHADE_NARROW_ARMS); ++i) {
            const unsigned a = contrasts[i][0], b = contrasts[i][1];
            const struct short_trial *const x = &trials[pass ? 2 * arms - 1 - a : a].stream;
            const struct short_trial *const y = &trials[pass ? 2 * arms - 1 - b : b].stream;
            if (x->dp.hi && y->dp.hi) {
                const struct bracket ox = x->offers[SHADE_OFFERS - 1].write, oy = y->offers[SHADE_OFFERS - 1].write;
                emit(chunk, "ACCU64/1 %sDELTA %u %u %u %d %d %d %d\n", kind, pass, a, b,
                     (int32_t)(x->fetched.lo - ox.hi - y->fetched.hi + oy.lo),
                     (int32_t)(x->fetched.hi - ox.lo - y->fetched.lo + oy.hi),
                     (int32_t)(x->dp.lo - ox.hi - y->dp.hi + oy.lo),
                     (int32_t)(x->dp.hi - ox.lo - y->dp.lo + oy.hi));
            }
        }
    }
}

enum { ISSUE_BULK, ISSUE_SHADOW, ISSUE_PACED, ISSUE_REGISTER, ISSUE_SPARSE, ISSUE_ARMS };
enum {
    ISSUE_TRIALS = 2 * ISSUE_ARMS, ISSUE_FIRST_DUE = 2048, ISSUE_FIRST_GAP = 1024,
    ISSUE_STEP = 384, ISSUE_LEAD = 256, ISSUE_FIRST_LEAD = 1024,
    ISSUE_PROLOGUE = 5 * 8, ISSUE_STRIDE = 3 * 8,
    ISSUE_LIST_BYTES = (6 + GROUPS * (5 + GROUP_DRAWS * TRIANGLE_WORDS / 2)) * 8,
    ISSUE_LAST = (ISSUE_LIST_BYTES - ISSUE_PROLOGUE + ISSUE_STRIDE - 1) / ISSUE_STRIDE,
};
enum { ISSUE_FETCH_TIMING = 256, ISSUE_DP_TIMING = 512 };
struct issue_entry { uint32_t target, end; };
struct issue_trial {
    struct trial stream;
    uint32_t start, table, proof, lookups, issues, late, writes, polls;
};
static struct issue_trial *issue_trials;
static unsigned issue_count;
enum {
    ISSUE_ACTIVE = TEXTURE + 0x2000, ISSUE_TABLE = ISSUE_ACTIVE + 0x1000,
    ISSUE_STACK = ISSUE_ACTIVE + 0xc00, ISSUE_STACK_BYTES = 0x400,
    ISSUE_TABLE_BYTES = (ISSUE_LAST + 1) * sizeof(struct issue_entry), ISSUE_CACHE_BYTES = 0x2000,
};
_Static_assert(ISSUE_ACTIVE >= TEXTURE + 2 * TEX_BANK_WORDS * sizeof(uint32_t) &&
               ISSUE_ACTIVE + sizeof(struct issue_trial) <= ISSUE_STACK &&
               ISSUE_STACK + ISSUE_STACK_BYTES <= ISSUE_TABLE &&
               ISSUE_TABLE + ISSUE_TABLE_BYTES <= DEPTH,
               "The END issue trace and schedule fit between texture data and depth");
_Static_assert((ACCU_SCRATCH_BASE + ACCU_opaque_workspace_OFFSET + ISSUE_ACTIVE) % ISSUE_CACHE_BYTES == 0 &&
               ISSUE_TABLE + ISSUE_TABLE_BYTES <= ISSUE_ACTIVE + ISSUE_CACHE_BYTES,
               "The cached END issue trace and schedule use disjoint D-cache indices");

static inline __attribute__((always_inline)) void note_issue_edge(struct bracket *edge, struct bracket sample, bool seen)
{
    if (!edge->hi) {
        if (seen)
            edge->hi = sample.hi;
        else
            edge->lo = sample.lo;
    }
}

static inline __attribute__((always_inline)) void note_issue_sample(struct trial *r, const struct sample *s)
{
    note_issue_edge(&r->fetched, s->ticks, s->current == r->end);
    note_issue_edge(&r->dp, s->ticks, s->mi & MI_DP);
}

static inline __attribute__((always_inline)) void wait_issue_sample(struct issue_trial *t, uint32_t start, uint32_t target)
{
    if (t->stream.arm == ISSUE_BULK && !t->stream.dp.hi) {
        uint32_t before, polls = 0, latest = t->stream.dp.lo;
        while ((before = TICKS_READ() - start) < target) {
            ++polls;
            if (*mi_interrupt & MI_DP) {
                t->stream.dp.hi = TICKS_READ() - start;
                break;
            }
            latest = before;
        }
        t->stream.dp.lo = latest;
        t->polls += polls;
    }
    wait_for_count(start, target);
}

/* Shared issue loop. Bulk arms visit only the sampling slots, so they do
 * not traverse the cached schedule. Register shadow visits every slot
 * but computes the same entries by induction. Inline the waits and samples
 * so helper placement cannot evict part of the active loop. */
__attribute__((noinline, used, aligned(32))) static void run_issue_schedule(void)
{
    struct issue_trial *const t = (void *)area(ISSUE_ACTIVE);
    const volatile struct issue_entry *const table = (void *)area(ISSUE_TABLE);
    struct trial *const r = &t->stream;
    const unsigned arm = r->arm;
    const uint32_t start = t->start;
    const bool bulk = arm == ISSUE_BULK || arm == ISSUE_SPARSE;
    const bool cached = arm == ISSUE_SHADOW || arm == ISSUE_PACED;
    uint32_t lookup_ticks = 0, issue_ticks = 0, late = 0, proof = 0, writes = 0;
    uint32_t target = ISSUE_FIRST_DUE, end = r->from + ISSUE_PROLOGUE;
    for (unsigned slot = 0; slot <= ISSUE_LAST;) {
        const bool landmark = slot <= 1 || slot == ISSUE_LAST || slot % 64 == 0;
        const uint32_t lo = TICKS_READ() - start;
        uint32_t issued_end = end;
        uint32_t due = target;
        if (cached) {
            due = table[slot].target;
            issued_end = table[slot].end;
        } else if (slot == ISSUE_LAST) {
            issued_end = r->end;
        }
        lookup_ticks += TICKS_READ() - start - lo;
        proof += due ^ issued_end;

        struct offer *o = NULL;
        if (landmark) {
            if (slot)
                wait_issue_sample(t, start, due - ISSUE_LEAD);
            else
                wait_for_count(start, due - ISSUE_FIRST_LEAD);
            o = &r->offers[r->count++];
            o->target = due;
            o->end = issued_end;
            o->before = sample_dpc(start);
            note_issue_sample(r, &o->before);
        }
        if (slot)
            wait_issue_sample(t, start, due);
        else
            wait_for_count(start, due);
        const uint32_t before = TICKS_READ() - start;
        if (arm == ISSUE_PACED || slot == 0) {
            dpc[DPC_END] = arm == ISSUE_PACED ? issued_end : r->end;
            ++writes;
        }
        dma_barrier();
        const uint32_t after = TICKS_READ() - start;
        issue_ticks += after - before;
        if (after - due > late)
            late = after - due;

        if (o) {
            o->write = (struct bracket){before, after};
            o->after = sample_dpc(start);
            note_issue_sample(r, &o->after);
        }
        unsigned step = 1;
        if (bulk && slot && slot < ISSUE_LAST) {
            step = 64 - slot % 64;
            if (step > ISSUE_LAST - slot)
                step = ISSUE_LAST - slot;
        }
        target += slot ? step * ISSUE_STEP : ISSUE_FIRST_GAP;
        slot += step;
        end += step * ISSUE_STRIDE;
    }
    t->proof = proof;
    t->lookups = lookup_ticks;
    t->issues = issue_ticks;
    t->late = late;
    t->writes = writes;
}

/* Enter on the fixture's stack before any of the schedule's spills. Its
 * live cache indices lie between the active record and the offer table. */
extern void accu_issue_stack(void *stack_top);

__asm__(
    ".pushsection .text.accu64.after_scopes.final.60.issue_stack,\"ax\"\n"
    ".set push\n"
    ".set noreorder\n"
    ".balign 16\n"
    ".globl accu_issue_stack\n"
    ".ent accu_issue_stack\n"
    "accu_issue_stack:\n"
    "move $t0,$sp\n"
    "addiu $sp,$a0,-32\n"
    "sd $t0,16($sp)\n"
    "sd $ra,24($sp)\n"
    "jal run_issue_schedule\n"
    " nop\n"
    "ld $ra,24($sp)\n"
    "ld $sp,16($sp)\n"
    "jr $ra\n"
    " nop\n"
    ".end accu_issue_stack\n"
    ".set pop\n"
    ".popsection\n"
);

static void settle_issue(struct issue_trial *t)
{
    struct trial *const r = &t->stream;
    while ((!r->fetched.hi || !r->dp.hi) && TICKS_READ() - t->start < END_LIMIT) {
        if (!r->fetched.hi) {
            const uint32_t before = TICKS_READ() - t->start;
            if (dpc[DPC_CURRENT] == r->end)
                r->fetched.hi = TICKS_READ() - t->start;
            else
                r->fetched.lo = before;
        }
        if (!r->dp.hi) {
            const uint32_t before = TICKS_READ() - t->start;
            if (*mi_interrupt & MI_DP)
                r->dp.hi = TICKS_READ() - t->start;
            else
                r->dp.lo = before;
        }
    }
    r->terminal = observe(t->start);
    if (r->dp.hi) {
        *mi_mode = CLEAR_DP;
        dma_barrier();
    }
    r->ack = *mi_interrupt;
}

static void check_issue_samples(struct trial *r)
{
    uint32_t previous_end = 0, previous_current = 0;
    for (unsigned i = 0; i < r->count; ++i) {
        const struct offer *o = &r->offers[i];
        const struct sample *samples[] = {&o->before, &o->after};
        for (unsigned j = 0; j < 2; ++j) {
            const struct sample *s = samples[j];
            if (!i && !j)
                continue; /* START valid before the first END can retain an old cursor. */
            const uint32_t upper_end = r->arm == ISSUE_PACED ? o->end : r->end;
            if ((s->status & FREEZE) || s->end < previous_end || s->end > upper_end ||
                s->current < r->from || s->current < previous_current || s->current > s->end ||
                (s->current & 7u) ||
                ((s->mi & MI_DP) && s->end != r->end))
                r->failed |= REGISTER_STATE;
            previous_end = s->end;
            previous_current = s->current;
        }
    }
}

static bool measure_end_issue(struct issue_trial *t, struct issue_entry *table)
{
    struct trial *const r = &t->stream;
    if (!prime()) {
        r->failed = SETUP;
        return false;
    }
    uint32_t ends[OFFERS];
    build_list(ends, false, ORIGINAL);
    r->from = bus(area(COMMANDS));
    r->end = ends[OFFERS - 1];
    r->sp = *sp_status;
    r->vi = vi[0];
    r->ai_len = ai[1];
    r->ai_status = ai[3];
    if (ends[0] - r->from != ISSUE_PROLOGUE || r->end - r->from != ISSUE_LIST_BYTES ||
        (r->sp & 0xfu) != 1 || (r->vi & 3u) || r->ai_len || (r->ai_status & 0x80000000u)) {
        r->failed = SETUP;
        return false;
    }
    uint32_t full_proof = 0, sparse_proof = 0;
    for (unsigned i = 0; i <= ISSUE_LAST; ++i) {
        const uint32_t end = i == ISSUE_LAST ? r->end : r->from + ISSUE_PROLOGUE + i * ISSUE_STRIDE;
        const uint32_t due = i ? ISSUE_FIRST_DUE + ISSUE_FIRST_GAP + (i - 1) * ISSUE_STEP : ISSUE_FIRST_DUE;
        table[i] = (struct issue_entry){due, end};
        const uint32_t token = table[i].target ^ table[i].end;
        full_proof += token;
        if (i <= 1 || i == ISSUE_LAST || i % 64 == 0)
            sparse_proof += token;
    }
    t->table = (uintptr_t)table;
    dpc[DPC_START] = r->from;
    dma_barrier();
    inflight = true;
    t->start = TICKS_READ();
    accu_issue_stack(area(ISSUE_STACK + ISSUE_STACK_BYTES));
    settle_issue(t);

    const bool bulk = r->arm == ISSUE_BULK || r->arm == ISSUE_SPARSE;
    if (t->writes != (r->arm == ISSUE_PACED ? ISSUE_LAST + 1 : 1) ||
        t->proof != (bulk ? sparse_proof : full_proof) ||
        t->late > ISSUE_STEP || (r->arm == ISSUE_BULK && !t->polls))
        r->failed |= SCHEDULE;
    check_issue_samples(r);
    const struct sample *s = &r->terminal;
    if (!r->fetched.hi || !r->dp.hi || s->end != r->end || s->current != r->end ||
        (s->status & (DPC_BUSY | FREEZE)) || !(s->mi & MI_DP) || (r->ack & MI_DP)) {
        r->failed |= COMPLETION;
        return false;
    }
    inflight = false;
    check_surfaces(r, false);
    if (r->color_hash != 0x438d4965 || r->depth_hash != 0x16f0eec5)
        r->failed |= DRAW;

    /* Allow variation in retirement independently of the functional checks. */
    const struct bracket first = r->offers[0].write;
    const bool paced = r->arm == ISSUE_PACED;
    if ((!accu_timing_at_least(r->fetched.lo, first.hi + (paced ? 236000 : 233000)) ||
         !accu_timing_at_most(r->fetched.hi, first.lo + (paced ? 249000 : 241000))))
        r->failed |= ISSUE_FETCH_TIMING;
    if ((!accu_timing_at_least(r->dp.lo, first.hi + (paced ? 243000 : 240000)) ||
         !accu_timing_at_most(r->dp.hi, first.lo + (paced ? 257000 : 249000))))
        r->failed |= ISSUE_DP_TIMING;
    return true;
}

__attribute__((cold)) static void end_issue(struct accu_result *result)
{
    issue_count = 0;
    if (!idle(result))
        return;
    static __typeof__(*issue_trials) layout[ISSUE_TRIALS] ACCU_TRACE_LAYOUT;
    issue_trials = accu_trace_work(&layout, sizeof layout);
    if (!prepare(result))
        return;

    /* Keep the timed trace and cached schedule off the runner's stack. */
    struct issue_entry *const table = (void *)area(ISSUE_TABLE);
    struct issue_trial *const active = (void *)area(ISSUE_ACTIVE);
    uint32_t failed = 0;
    for (unsigned i = 0; i < ISSUE_TRIALS; ++i) {
        const unsigned arm = i < ISSUE_ARMS ? i : ISSUE_TRIALS - 1 - i;
        *active = (struct issue_trial){.stream.arm = arm};
        const bool complete = measure_end_issue(active, table);
        issue_trials[issue_count++] = *active;
        const struct trial *const r = &active->stream;
        if (r->failed & ~(ISSUE_FETCH_TIMING | ISSUE_DP_TIMING))
            failed |= 1u << arm;
        if (r->failed & ISSUE_FETCH_TIMING)
            failed |= 1u << (ISSUE_ARMS + arm);
        if (r->failed & ISSUE_DP_TIMING)
            failed |= 1u << (2 * ISSUE_ARMS + arm);
        if (!complete)
            break;
    }
    accu_exact_scored(result, failed, ~((1u << ISSUE_ARMS) - 1));
}

__attribute__((cold)) static void emit_end_issue(struct text_chunk *chunk, rdp_text_line emit)
{
    for (unsigned i = 0; i < issue_count; ++i) {
        const struct issue_trial *const t = &issue_trials[i];
        emit_trial(RDP_END_ISSUE_ID, i, &t->stream, "RDPISSUE", chunk, emit);
        emit(chunk, "ACCU64/1 RDPISSUECPU %u %08x %08x %08x %u %u %u %u %u\n",
             i, t->start, t->table, t->proof, t->lookups, t->issues, t->late, t->writes, t->polls);
    }
    static const unsigned pairs[][2] = {
        {ISSUE_SHADOW, ISSUE_BULK}, {ISSUE_PACED, ISSUE_SHADOW},
        {ISSUE_SHADOW, ISSUE_REGISTER}, {ISSUE_SPARSE, ISSUE_BULK},
    };
    for (unsigned pass = 0; pass < issue_count / ISSUE_ARMS; ++pass) {
        for (unsigned i = 0; i < sizeof pairs / sizeof *pairs; ++i) {
            const unsigned a = pairs[i][0], b = pairs[i][1];
            const struct issue_trial *const x = &issue_trials[pass ? ISSUE_TRIALS - 1 - a : a];
            const struct issue_trial *const y = &issue_trials[pass ? ISSUE_TRIALS - 1 - b : b];
            if (!x->stream.fetched.hi || !y->stream.fetched.hi || !x->stream.dp.hi || !y->stream.dp.hi)
                continue;
            emit(chunk, "ACCU64/1 RDPISSUEDELTA %u %u %u %d %d %d %d %d %d\n", pass, a, b,
                 (int32_t)x->stream.fetched.lo - (int32_t)y->stream.fetched.hi,
                 (int32_t)x->stream.fetched.hi - (int32_t)y->stream.fetched.lo,
                 (int32_t)x->stream.dp.lo - (int32_t)y->stream.dp.hi,
                 (int32_t)x->stream.dp.hi - (int32_t)y->stream.dp.lo,
                 (int32_t)x->lookups - (int32_t)y->lookups, (int32_t)x->issues - (int32_t)y->issues);
        }
    }
}

enum {
    SHORT_SP_GROUPS = 8, SHORT_SP_OFFERS = 64, SHORT_SP_SAMPLES = 3,
    SHORT_SP_TRIALS = 8, SHORT_SP_ROUNDS = 1024, SHORT_SP_FIRST = 2048, SHORT_SP_STEP = 1024,
    SHORT_SP_PROLOGUE = 40, SHORT_SP_STRIDE = 96, SHORT_SP_INTERRUPT = 1,
    SHORT_SP_HALTED = SP_STATUS_HALTED | SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL,
    SHORT_SP_SOURCE = 0x19000, SHORT_SP_OTHER = 0x19800, SHORT_SP_WORDS = RSP_STARTUP_BYTES / 4,
    SHORT_SP_PRE_OFFER = 896, SHORT_SP_JITTER = 128, SHORT_SP_PAYLOAD = 128,
    SHORT_SP_DELAY_MIN = 100000, SHORT_SP_DELAY_MAX = 125000,
};
struct short_sp_run {
    struct trial draw;
    struct bracket writes[SHORT_SP_OFFERS];
    uint32_t target[SHORT_SP_OFFERS];
    uint32_t remaining[SHORT_SP_SAMPLES], status[SHORT_SP_SAMPLES];
    uint32_t sp_pc, sp_mi, sp_mem, sp_dram;
};
static struct short_sp_run *short_sp_runs;
static unsigned short_sp_count;
static volatile uint32_t *const short_sp_regs = (void *)0xa4040000;
static volatile uint32_t *const short_sp_dmem = (void *)0xa4000000;
static volatile uint32_t *const short_sp_pc = (void *)0xa4080000;

static void restore_short_sp(void)
{
    accu_overlap_sp_restore();
    restore_extensions();
}

static void stage_short_sp(bool writes, unsigned first, unsigned second, unsigned rounds)
{
    volatile uint32_t *const imem = (void *)(0xa4001000 + RSP_STARTUP_IMEM);
    imem[accu_short_sp_second - accu_short_sp_begin] = *accu_short_sp_second | (writes ? 0x800u : 0);
    volatile uint32_t *const source = UncachedAddr(area(first));
    volatile uint32_t *const other = UncachedAddr(area(second));
    for (unsigned i = 0; i <= SHORT_SP_WORDS; ++i) {
        source[i] = guard ^ i;
        other[i] = ~source[i];
    }
    short_sp_dmem[RSP_STARTUP_INPUT / 4] = bus(area(first));
    short_sp_dmem[RSP_STARTUP_INPUT / 4 + 1] = bus(area(second));
    short_sp_dmem[RSP_STARTUP_SUM / 4] = rounds;
    short_sp_dmem[RSP_STARTUP_DATA / 4 + SHORT_SP_WORDS] = guard;
    *short_sp_pc = RSP_STARTUP_IMEM;
    *sp_status = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE |
                 SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    dma_barrier();
}

static void short_sp_sample(struct short_sp_run *run, unsigned i)
{
    run->remaining[i] = short_sp_dmem[RSP_STARTUP_SUM / 4];
    run->status[i] = *sp_status;
}

static bool short_sp_payload(const struct short_sp_run *run, bool writes)
{
    volatile const uint32_t *const source = UncachedAddr(area(SHORT_SP_SOURCE));
    volatile const uint32_t *const other = UncachedAddr(area(SHORT_SP_OTHER));
    if (run->remaining[2] || (run->status[2] & 15u) != 3 || !(run->sp_mi & SHORT_SP_INTERRUPT) ||
        run->sp_mem != RSP_STARTUP_DATA + RSP_STARTUP_BYTES ||
        run->sp_dram != bus(area(SHORT_SP_OTHER)) + RSP_STARTUP_BYTES ||
        short_sp_dmem[RSP_STARTUP_DATA / 4 + SHORT_SP_WORDS] != guard || other[SHORT_SP_WORDS] != ~(guard ^ SHORT_SP_WORDS))
        return false;
    for (unsigned i = 0; i <= SHORT_SP_WORDS; ++i) {
        if (source[i] != (guard ^ i))
            return false;
        if (i < SHORT_SP_WORDS) {
            const uint32_t data = writes ? source[i] : ~source[i];
            if (other[i] != data || short_sp_dmem[RSP_STARTUP_DATA / 4 + i] != data)
                return false;
        }
    }
    return true;
}

static void offer_short_sp(struct short_sp_run *run, uint32_t start)
{
    struct trial *const r = &run->draw;
    for (unsigned i = 0; i < SHORT_SP_OFFERS; ++i) {
        const uint32_t due = run->target[i];
        const uint32_t end = i == SHORT_SP_OFFERS - 1 ? r->end : r->from + SHORT_SP_PROLOGUE + SHORT_SP_STRIDE * i;
        const bool anchor = !i || i == SHORT_SP_OFFERS / 2 || i == SHORT_SP_OFFERS - 1;
        struct offer *sample = NULL;
        if (anchor) {
            /* Leave time for the status reads while SP DMA contends for RDRAM. */
            wait_until(start, due - SHORT_SP_PRE_OFFER);
            sample = &r->offers[r->count++];
            sample->target = due;
            sample->end = end;
            sample->before = observe(start);
        }
        wait_until(start, due);
        const uint32_t lo = TICKS_READ() - start;
        dpc[DPC_END] = end;
        dma_barrier();
        const uint32_t hi = TICKS_READ() - start;
        run->writes[i] = (struct bracket){lo, hi};
        if (lo - due > SHORT_SP_JITTER)
            r->failed |= SCHEDULE;
        if (sample) {
            sample->write = run->writes[i];
            sample->after = observe(start);
            if (sample->after.end != end || sample->after.current < r->from ||
                sample->after.current > end || (sample->after.mi & MI_DP && end != r->end))
                r->failed |= REGISTER_STATE;
        }
        if (!i || i == SHORT_SP_OFFERS - 1)
            short_sp_sample(run, !!i);
    }
}

static bool measure_short_sp(struct short_sp_run *run, const struct short_sp_run *active, unsigned pair)
{
    struct trial *const r = &run->draw;
    const bool writes = pair == 1 || pair == 2;
    r->arm = 2 * pair + !!active;
    if (!prime()) {
        r->failed = SETUP;
        return false;
    }
    uint32_t ends[OFFERS];
    build_group_list(ends, false, ORIGINAL, SHORT_SP_GROUPS, pair >= 2);
    r->from = bus(area(COMMANDS));
    r->end = ends[SHORT_SP_GROUPS + 1];
    r->sp = *sp_status;
    r->vi = vi[0];
    r->ai_len = ai[1];
    r->ai_status = ai[3];
    for (unsigned i = 0; i < SHORT_SP_OFFERS; ++i)
        run->target[i] = active ? active->writes[i].lo : SHORT_SP_FIRST + SHORT_SP_STEP * i;
    stage_short_sp(writes, SHORT_SP_SOURCE, SHORT_SP_OTHER, SHORT_SP_ROUNDS);
    dpc[DPC_START] = r->from;
    dma_barrier();
    inflight = true;
    const uint32_t start = TICKS_READ();
    *sp_status = active ? SP_WSTATUS_SET_HALT : SP_WSTATUS_CLEAR_HALT;
    dma_barrier();
    offer_short_sp(run, start);
    finish(r, start);

    const struct sample *s = &r->terminal;
    const bool complete = r->fetched.hi && r->dp.hi && s->end == r->end && s->current == r->end &&
        !(s->status & (DPC_BUSY | FREEZE)) && (s->mi & MI_DP) && !(r->ack & MI_DP);
    if (!complete)
        r->failed |= COMPLETION;
    inflight = !complete;
    if (!active)
        while ((*sp_status & SHORT_SP_HALTED) != SP_STATUS_HALTED &&
               TICKS_READ() - start < END_LIMIT) {}
    short_sp_sample(run, 2);
    run->sp_pc = *short_sp_pc;
    run->sp_mi = *mi_interrupt;
    run->sp_mem = short_sp_regs[0];
    run->sp_dram = short_sp_regs[1];
    if (active) {
        for (unsigned i = 0; i < SHORT_SP_SAMPLES; ++i)
            if ((run->status[i] & 15u) != 1 || run->remaining[i] != SHORT_SP_ROUNDS || (run->sp_mi & SHORT_SP_INTERRUPT))
                r->failed |= SHORT_SP_PAYLOAD;
    } else {
        if (!run->remaining[1] || run->remaining[1] >= run->remaining[0] ||
            (run->status[0] & 3u) || (run->status[1] & 3u) || !short_sp_payload(run, writes))
            r->failed |= SHORT_SP_PAYLOAD;
        *sp_status = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
        dma_barrier();
        if (*mi_interrupt & SHORT_SP_INTERRUPT)
            r->failed |= SHORT_SP_PAYLOAD;
    }
    if (complete) {
        check_surfaces(r, false);
        if (r->color_hash != 0x438d4965 || r->depth_hash != 0x16f0eec5)
            r->failed |= DRAW;
    }
    return complete && (run->status[2] & SHORT_SP_HALTED) == SP_STATUS_HALTED;
}

__attribute__((noinline)) static struct bracket short_sp_edge(const struct short_sp_run *run, unsigned edge, bool relative)
{
    struct bracket ticks = edge ? run->draw.dp : run->draw.fetched;
    if (relative) {
        const struct bracket last = run->writes[SHORT_SP_OFFERS - 1];
        ticks.lo -= last.hi;
        ticks.hi -= last.lo;
    }
    return ticks;
}

__attribute__((cold)) static void short_sp_matched_end(struct accu_result *result)
{
    short_sp_count = 0;
    if (!idle(result))
        return;
    static __typeof__(*short_sp_runs) layout[SHORT_SP_TRIALS] ACCU_TRACE_LAYOUT;
    short_sp_runs = accu_trace_work(&layout, sizeof layout);
    if (!prepare(result) || !accu_overlap_sp_claim(result))
        return;
    accu_on_cleanup(restore_short_sp);
    if (!accu_rsp_dma_work_prepare(accu_short_sp_begin, accu_short_sp_end - accu_short_sp_begin)) {
        accu_skip(result, 3);
        return;
    }
    uint32_t failure = 0;
    for (unsigned i = 0; i < SHORT_SP_TRIALS; ++i) {
        struct short_sp_run *const run = &short_sp_runs[short_sp_count++];
        *run = (struct short_sp_run){0};
        const bool complete = measure_short_sp(run, i % 2 ? run - 1 : NULL, i / 2);
        if (run->draw.failed)
            failure |= 1u << i;
        if (!complete)
            break;
        if (i % 2) {
            for (unsigned edge = 0; edge < 2; ++edge) {
                const struct bracket active = short_sp_edge(run - 1, edge, true);
                const struct bracket idle = short_sp_edge(run, edge, true);
                if ((!accu_timing_at_least((int32_t)(active.lo - idle.hi), SHORT_SP_DELAY_MIN) ||
                     !accu_timing_at_most((int32_t)(active.hi - idle.lo), SHORT_SP_DELAY_MAX)))
                    failure |= 1u << (SHORT_SP_TRIALS + edge * (SHORT_SP_TRIALS / 2) + i / 2);
            }
        }
    }
    accu_exact_scored(result, failure, ~((1u << SHORT_SP_TRIALS) - 1));
}

__attribute__((cold)) static void emit_short_sp(struct text_chunk *chunk, rdp_text_line emit)
{
    for (unsigned i = 0; i < short_sp_count; ++i) {
        const struct short_sp_run *const run = &short_sp_runs[i];
        const struct trial *const r = &run->draw;
        emit_trial(RDP_SHORT_SP_ID, i, r, "RDPSHORT", chunk, emit);
        emit(chunk, "ACCU64/1 RDPSHORTSP %u %u %u %u %03x %03x %03x %03x %02x %04x %06x\n",
             i, run->remaining[0], run->remaining[1], run->remaining[2], run->status[0], run->status[1],
             run->status[2], run->sp_pc, run->sp_mi, run->sp_mem, run->sp_dram);
        for (unsigned j = 0; j < SHORT_SP_OFFERS && run->writes[j].hi; ++j)
            emit(chunk, "ACCU64/1 RDPSHORTWRITE %u %u %u %u %u %+d\n", i, j, run->target[j],
                 run->writes[j].lo, run->writes[j].hi, (int32_t)(run->writes[j].lo - run->target[j]));
        static const char *const edges[] = {"current", "dp", "end-current", "end-dp"};
        if (i % 2 && r->fetched.hi && r->dp.hi && run[-1].draw.fetched.hi && run[-1].draw.dp.hi) {
            for (unsigned e = 0; e < 4; ++e) {
                const struct bracket x = short_sp_edge(run - 1, e & 1, e >= 2);
                const struct bracket y = short_sp_edge(run, e & 1, e >= 2);
                emit(chunk, "ACCU64/1 RDPSHORTDELTA %u %s %+d %+d\n", i / 2, edges[e],
                     (int32_t)x.lo - (int32_t)y.hi, (int32_t)x.hi - (int32_t)y.lo);
            }
        }
    }
}


enum { DMA512_ARMS = RSP_DMA_512_COUNT_ROWS, DMA512_VISITS = 2, DMA512_CHECKPOINT = 2048,
       DMA512_IRQ = 1, DMA512_BUSY = 2, DMA512_PROGRESS = 4, DMA512_DATA = 8,
       DMA512_TIMING = 16 };
struct dma512_run {
    struct bracket release[2], busy, clear, checkpoint, irq;
    uint32_t first, second, progress, active_status, active_mem, active_dram;
    uint32_t status, pending, ack, pc, mem, dram, rd_len, wr_len, rounds, failed;
};
struct dma512_trace {
    struct dma512_run runs[DMA512_VISITS][DMA512_ARMS];
    unsigned count;
    uint32_t env[4];
};
/* Default SP512 observation rows reuse one measured cohort across rows. */
static struct dma512_trace dma512_report ACCU_TRACE_STATE;
static struct dma512_trace dma512_cadence_layout ACCU_TRACE_LAYOUT;
static struct dma512_trace *dma512_cadence_report;
static bool dma512_batch_enabled, dma512_cached;
static struct accu_result dma512_verdict, dma512_timing;

static struct dma512_trace *dma512_trace(void)
{
    return accu_refresh_cadence_total ? dma512_cadence_report : &dma512_report;
}

void accu_rsp_dma512_batch(bool enabled)
{
    dma512_batch_enabled = enabled;
    dma512_cached = false;
}

static void launch_dma512(struct bracket *b, uint32_t start)
{
    b->lo = TICKS_READ() - start;
    *sp_status = SP_WSTATUS_CLEAR_HALT;
    dma_barrier();
    b->hi = TICKS_READ() - start;
}

static bool dma512_ip2(void)
{
    uint32_t cause;
    __asm__ volatile("mfc0 %0,$13" : "=r"(cause) :: "memory");
    return cause & 0x400;
}

static void sample_dma512_busy(struct dma512_run *run, uint32_t start)
{
    uint32_t last = run->release[0].lo;
    do {
        const uint32_t before = TICKS_READ() - start;
        const bool busy = short_sp_regs[6];
        const uint32_t after = TICKS_READ() - start;
        if (busy && !run->busy.hi)
            run->busy = (struct bracket){last, after};
        if (!busy && run->busy.hi) {
            run->clear = (struct bracket){last, after};
            return;
        }
        last = before;
    } while (!dma512_ip2() && last < 8192);
}

static bool measure_dma512(struct dma512_run *r, unsigned arm)
{
    static const unsigned placements[] = {0x100, 0x400, 0x700};
    const bool dma = arm != 0, write = arm && !(arm & 1);
    const unsigned first = SHORT_SP_SOURCE + placements[arm ? (arm - 1) / 2 : 0];
    const unsigned second = first + 0x800;
    r->first = bus(area(first));
    r->second = bus(area(second));
    volatile uint32_t *const code = (void *)(0xa4001000 + RSP_STARTUP_IMEM);
    const unsigned first_op = accu_short_sp_first - accu_short_sp_begin;
    const unsigned second_op = accu_short_sp_second - accu_short_sp_begin;
    const unsigned data = RSP_STARTUP_DATA / 4, progress = RSP_STARTUP_SUM / 4;
    volatile uint32_t *const a = UncachedAddr(area(first)), *const b = UncachedAddr(area(second));

    /* One isolated descriptor provides a BUSY aperture without changing
       the body or MMIO sampling of the timed two-descriptor rounds. */
    for (unsigned pass = 0; pass < 2; ++pass) {
        stage_short_sp(write, first, second, pass ? SHORT_SP_ROUNDS : 1);
        code[first_op] = dma ? *accu_short_sp_first | (!pass && write ? 0x800u : 0) : 0;
        if (!pass || !dma)
            code[second_op] = 0;
        for (unsigned i = 0; i < SHORT_SP_WORDS; ++i)
            short_sp_dmem[data + i] = guard + i;
        short_sp_dmem[data - 1] = guard;
        a[-1] = b[-1] = guard;
        dma_barrier();

        if (dma512_ip2()) {
            r->failed |= DMA512_IRQ;
            return false;
        }
        const uint32_t start = TICKS_READ();
        launch_dma512(&r->release[pass], start);
        if (!pass) {
            sample_dma512_busy(r, start);
        } else {
            wait_until(start, DMA512_CHECKPOINT);
            r->checkpoint.lo = TICKS_READ() - start;
            r->progress = short_sp_dmem[progress];
            r->active_status = *sp_status;
            r->active_mem = short_sp_regs[0];
            r->active_dram = short_sp_regs[1];
            r->checkpoint.hi = TICKS_READ() - start;
        }

        struct bracket event = {r->release[pass].lo, 0};
        do {
            const uint32_t before = TICKS_READ() - start;
            if (dma512_ip2())
                event.hi = TICKS_READ() - start;
            else
                event.lo = before;
        } while (!event.hi && event.lo < END_LIMIT);
        r->pending = *mi_interrupt;
        r->status = *sp_status;
        *sp_status = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
        dma_barrier();
        r->ack = *mi_interrupt;
        if (pass)
            r->irq = event;
        if (!event.hi || !(r->pending & SHORT_SP_INTERRUPT) ||
            (r->ack & SHORT_SP_INTERRUPT) || dma512_ip2() || (r->status & 15u) != 3) {
            r->failed |= DMA512_IRQ;
            return false;
        }
        if (!pass && (dma ? (!r->busy.hi || !r->clear.hi) : r->busy.hi))
            r->failed |= DMA512_BUSY;
    }
    r->pc = *short_sp_pc;
    r->mem = short_sp_regs[0];
    r->dram = short_sp_regs[1];
    r->rd_len = short_sp_regs[2];
    r->wr_len = short_sp_regs[3];
    r->rounds = SHORT_SP_ROUNDS - short_sp_dmem[progress];
    if (r->rounds != SHORT_SP_ROUNDS || r->progress > SHORT_SP_ROUNDS ||
        (r->active_status & 3u) || r->pc != RSP_STARTUP_IMEM + 4 * (accu_short_sp_end - accu_short_sp_begin))
        r->failed |= DMA512_PROGRESS;
    if (dma && (r->mem != RSP_STARTUP_DATA + RSP_STARTUP_BYTES ||
        r->dram != r->second + RSP_STARTUP_BYTES || r->rd_len != 0xff8 || r->wr_len != 0xff8))
        r->failed |= DMA512_DATA;
    if (a[-1] != guard || b[-1] != guard || short_sp_dmem[data - 1] != guard ||
        short_sp_dmem[data + SHORT_SP_WORDS] != guard ||
        a[SHORT_SP_WORDS] != (guard ^ SHORT_SP_WORDS) || b[SHORT_SP_WORDS] != ~(guard ^ SHORT_SP_WORDS))
        r->failed |= DMA512_DATA;
    for (unsigned i = 0; i < SHORT_SP_WORDS; ++i) {
        const uint32_t expected = guard ^ i;
        const uint32_t last = write ? expected : ~expected;
        if (a[i] != expected || b[i] != (write ? expected : ~expected) ||
            short_sp_dmem[data + i] != (dma ? last : guard + i))
            r->failed |= DMA512_DATA;
    }
    return true;
}

static void score_dma512(struct dma512_run *r, unsigned arm)
{
    /* The two-page split has its own anchors in each direction. */
    static const uint32_t center[DMA512_ARMS] = {
        16940, 163200, 156500, 163200, 156500, 167200, 165000,
    };
    const unsigned margin = arm ? 512 : 128;
    if ((!accu_timing_at_least(r->irq.lo, center[arm] - margin + r->release[1].hi) ||
         !accu_timing_at_most(r->irq.hi, center[arm] + margin + r->release[1].lo)))
        r->failed |= DMA512_TIMING;
    const unsigned completed = SHORT_SP_ROUNDS - r->progress;
    if (arm ? (completed < 10 || completed > 16) : (completed < 112 || completed > 136))
        r->failed |= DMA512_PROGRESS;
}

static void score_dma512_pairs(const struct dma512_trace *trace)
{
    static const struct {
        uint8_t later, earlier;
        int16_t lower, upper;
    } pairs[] = {
        {5, 3, 3800, 4150}, /* Read/read, split minus in-page B. */
        {6, 4, 8200, 8700}, /* Read/write, split minus in-page B. */
        {2, 1, -7000, -6450},
        {4, 3, -7000, -6450},
    };
    for (unsigned v = 0; v < DMA512_VISITS; ++v)
        for (unsigned i = 0; i < sizeof pairs / sizeof *pairs; ++i) {
            const struct dma512_run *const a = &trace->runs[v][pairs[i].later];
            const struct dma512_run *const b = &trace->runs[v][pairs[i].earlier];
            const int32_t lo = (a->irq.lo - a->release[1].hi) - (b->irq.hi - b->release[1].lo);
            const int32_t hi = (a->irq.hi - a->release[1].lo) - (b->irq.lo - b->release[1].hi);
            (void)accu_timing_overlaps(lo, hi, pairs[i].lower, pairs[i].upper);
        }
}

static struct refresh_vi_horizontal dma512_horizontal;

static void restore_dma512(void)
{
    restore_short_sp();
    refresh_vi_restore_horizontal(&dma512_horizontal);
}

__attribute__((cold, noinline)) static void collect_dma512(struct accu_result *result)
{
    if (accu_refresh_cadence_total)
        dma512_cadence_report = accu_trace_work(&dma512_cadence_layout, sizeof dma512_cadence_layout);
    struct dma512_trace *const trace = dma512_trace();
    trace->count = 0;
    if (!idle(result))
        return;
    trace->env[0] = dpc[DPC_STATUS];
    trace->env[1] = vi[0];
    trace->env[2] = ai[1];
    trace->env[3] = ai[3];
    if (!prepare(result) || !accu_overlap_sp_claim(result))
        return;
    accu_on_cleanup(restore_dma512);
    refresh_vi_match_ntsc(&dma512_horizontal, accu_refresh_cadence_total);
    if (accu_refresh_cadence_total)
        accu_refresh_cadence_witness();
    if (!accu_rsp_dma_work_prepare(accu_short_sp_begin, accu_short_sp_end - accu_short_sp_begin)) {
        accu_skip(result, 3);
        return;
    }
    /* Leave the CPU's exception delivery masked. Publish SP in Cause.IP2. */
    *(volatile uint32_t *)0xa430000c = 2;
    dma_barrier();
    memset(trace->runs, 0, sizeof trace->runs);
    uint32_t failed = 0;
    for (unsigned visit = 0; visit < DMA512_VISITS; ++visit) {
        trace->count = visit + 1;
        for (unsigned i = 0; i < DMA512_ARMS; ++i) {
            const unsigned arm = visit ? DMA512_ARMS - i - 1 : i;
            struct dma512_run *const r = &trace->runs[visit][arm];
            const bool complete = measure_dma512(r, arm);
            if (complete)
                score_dma512(r, arm);
            failed |= !!(r->failed & ~DMA512_TIMING) << arm;
            failed |= !!(r->failed & DMA512_TIMING) << (DMA512_ARMS + arm);
            if (!complete)
                goto done;
        }
    }
done:
    accu_exact_scored(result, failed, ~((1u << DMA512_ARMS) - 1));
    if (result->kind == ACCU_EQUAL && get_tv_type() == TV_NTSC)
        score_dma512_pairs(trace);
}

__attribute__((section(".text.accu64.after_timing.short_dma_512")))
static void short_dma_512(struct accu_result *result)
{
    if (dma512_cached) {
        *result = dma512_verdict;
        accu_timing_restore(dma512_timing);
        return;
    }
    collect_dma512(result);
    if (dma512_batch_enabled) {
        dma512_verdict = *result;
        dma512_timing = accu_timing_checkpoint();
        dma512_cached = true;
    }
}

static void dma512_count_arm(struct accu_result *result, unsigned arm)
{
    if (dma512_cached) {
        *result = dma512_verdict;
    } else {
        /* Keep these result rows outside the timing-sensitive RDP overlay.
         * Resolve #1038 for a standalone run or an observation that runs
         * first in a shuffled batch. */
        extern const struct accu_test accu_catalog_accu_rdp_end_issue_tests[];
        const struct accu_test *test = accu_catalog_accu_rdp_end_issue_tests;
        while (test->id && test->id != RSP_DMA_512_ID)
            ++test;
        accu_test_fn run = accu_overlay_test(test);
        if (!run) {
            accu_skip(result, ACCU_SKIP_OVERLAY);
            return;
        }
        run(result);
    }
    uint32_t lower = UINT32_MAX, upper = 0;
    for (unsigned visit = 0; visit < dma512_report.count; ++visit) {
        const struct dma512_run *const r = &dma512_report.runs[visit][arm];
        if (!r->irq.hi)
            continue;
        const uint32_t lo = r->irq.lo >= r->release[1].hi ? r->irq.lo - r->release[1].hi : 0;
        const uint32_t hi = r->irq.hi - r->release[1].lo;
        if (lo < lower)
            lower = lo;
        if (hi > upper)
            upper = hi;
    }
    if (upper)
        accu_observe_interval(result, lower, upper);
    else if (result->kind != ACCU_SKIPPED)
        accu_skip(result, 1); /* This arm has no observed completion edge. */
}

#define DMA512_COUNT_CASES(X) \
    X(0, "nop") \
    X(1, "rr-a") \
    X(2, "rw-a") \
    X(3, "rr-b") \
    X(4, "rw-b") \
    X(5, "rr-split") \
    X(6, "rw-split")
#define DMA512_COUNT_FN(arm, label) \
    static void dma512_count_##arm(struct accu_result *r) { dma512_count_arm(r, arm); }
DMA512_COUNT_CASES(DMA512_COUNT_FN)
#undef DMA512_COUNT_FN

void accu_rdp_end_extensions_report(unsigned, const struct accu_result *, struct text_chunk *, accu_text_line);
void accu_rdp_report(unsigned, const struct accu_result *, struct text_chunk *, accu_text_line);

static const struct accu_parameter_range ranges_1156[] = {
    {0x1, 0x7, 1, "Queue mode"},
    {MEDIUM_MIXED_SCOPE, MEDIUM_MIXED_SCOPE, 1, "Mixed SP read/write"},
    {MATCHED_PLACEMENT_SCOPE, MATCHED_PLACEMENT_SCOPE, 1, "Color/depth placement"},
    {SPARSE_WRITER_SCOPE, SPARSE_WRITER_SCOPE, 1, "Sparse SP writer"},
};

static const struct accu_parameters parameters_1156 = {
    .ranges = ranges_1156,
    .range_count = sizeof ranges_1156 / sizeof *ranges_1156
};

static const struct accu_parameter_range ranges_1163[] = {
    {0x1, 0x3, 1, "Terminal owner"},
    {PRIMER_SCOPE, PRIMER_SCOPE, 1, "Tapered draw primer"},
};

static const struct accu_parameters parameters_1163 = {
    .ranges = ranges_1163,
    .range_count = sizeof ranges_1163 / sizeof *ranges_1163
};

static const struct accu_catalog_setting setting_1157 = {"RDP late SP mode", "RDP_LATE_SP", (uint32_t *)&accu_rdp_fetch_mode, 2};

static uint32_t accu_rdp_owner_enabled = 1;

static const struct accu_catalog_setting setting_1163 = {"Terminal ownership", "RDP_TERMINAL_OWNER", (uint32_t *)&accu_rdp_owner_enabled, 1};

const struct accu_test_service service_1038 = {
    .order = 13, .batch = accu_rsp_dma512_batch
};

extern const struct accu_trace_action accu_refresh_cadence_action;

static const struct accu_trace_action retained_1157 = {.name="last", .label="Last", .kind=ACCU_TRACE_RETAINED};

const struct accu_test_meta accu_meta_1038 = {
    .service = &service_1038,
    .trace = &accu_refresh_cadence_action
};

const struct accu_test_meta accu_meta_1156 = {
    .parameters = &parameters_1156
};

const struct accu_test_meta accu_meta_1157 = {
    .catalog = &setting_1157,
    .catalog_modes = 1,
    .trace = &retained_1157
};

const struct accu_test_meta accu_meta_1162 = {
    .catalog = &setting_1157,
    .catalog_modes = 6
};

const struct accu_test_meta accu_meta_1163 = {
    .parameters = &parameters_1163,
    .catalog = &setting_1163,
    .catalog_modes = 2
};

ACCU_TEST_TABLE(accu_dma512_count_tests) = {
    {RSP_DMA_512_COUNT_FIRST + 0, "sp512." "nop" ".count", dma512_count_0, 1, .emit = accu_rdp_end_extensions_report, .flags = ACCU_TEST_QUIET},
    {RSP_DMA_512_COUNT_FIRST + 1, "sp512." "rr-a" ".count", dma512_count_1, 1, .emit = accu_rdp_end_extensions_report, .flags = ACCU_TEST_QUIET},
    {RSP_DMA_512_COUNT_FIRST + 2, "sp512." "rw-a" ".count", dma512_count_2, 1, .emit = accu_rdp_end_extensions_report, .flags = ACCU_TEST_QUIET},
    {RSP_DMA_512_COUNT_FIRST + 3, "sp512." "rr-b" ".count", dma512_count_3, 1, .emit = accu_rdp_end_extensions_report, .flags = ACCU_TEST_QUIET},
    {RSP_DMA_512_COUNT_FIRST + 4, "sp512." "rw-b" ".count", dma512_count_4, 1, .emit = accu_rdp_end_extensions_report, .flags = ACCU_TEST_QUIET},
    {RSP_DMA_512_COUNT_FIRST + 5, "sp512." "rr-split" ".count", dma512_count_5, 1, .emit = accu_rdp_end_extensions_report, .flags = ACCU_TEST_QUIET},
    {RSP_DMA_512_COUNT_FIRST + 6, "sp512." "rw-split" ".count", dma512_count_6, 1, .emit = accu_rdp_end_extensions_report, .flags = ACCU_TEST_QUIET},
    {0},
};

__attribute__((cold)) static void emit_short_dma(struct text_chunk *chunk, rdp_text_line emit)
{
    const struct dma512_trace *const trace = dma512_trace();
    if (!trace)
        return;
    if (trace->count)
        emit(chunk, "ACCU64/1 SP512ENV %03x %08x %u %08x\n",
             trace->env[0], trace->env[1], trace->env[2], trace->env[3]);
    for (unsigned v = 0; v < trace->count; ++v) {
        const struct dma512_run *const row = trace->runs[v];
        for (unsigned a = 0; a < DMA512_ARMS; ++a) {
            const struct dma512_run *const r = &row[a];
            if (!r->first)
                continue;
            emit(chunk, "ACCU64/1 SP512 %u %u %u %06x %06x %u %u %u %u %u %u %u %u %02x\n",
                 RSP_DMA_512_ID, v, a, r->first, r->second, r->release[0].lo, r->release[0].hi,
                 r->busy.lo, r->busy.hi, r->clear.lo, r->clear.hi, r->irq.lo, r->irq.hi, r->failed);
            emit(chunk, "ACCU64/1 SP512PROGRESS %u %u %u %u %u %u %u %03x %04x %06x\n",
                 v, a, r->release[1].lo, r->release[1].hi, r->checkpoint.lo, r->checkpoint.hi,
                 SHORT_SP_ROUNDS - r->progress, r->active_status, r->active_mem, r->active_dram);
            emit(chunk, "ACCU64/1 SP512END %u %u %u %03x %02x %02x %03x %04x %06x %08x %08x\n",
                 v, a, r->rounds, r->status, r->pending, r->ack, r->pc, r->mem, r->dram, r->rd_len, r->wr_len);
            if (!a || !r->irq.hi)
                continue;
            const unsigned controls[] = {0, a & 1 ? 0 : a - 1, a > 4 ? a - 2 : 0};
            for (unsigned contrast = 0; contrast < 3; ++contrast) {
                const unsigned control = controls[contrast];
                if ((contrast && !control) || !row[control].irq.hi)
                    continue;
                emit(chunk, "ACCU64/1 SP512DELTA %u %u %u %+d %+d\n", v, a, control,
                     (int32_t)(r->irq.lo - row[control].irq.hi),
                     (int32_t)(r->irq.hi - row[control].irq.lo));
            }
        }
    }
}

enum { RESTART_ARMS = 2, RESTART_VISITS = 2, RESTART_X = 8, RESTART_Y = 8,
       RESTART_DRAW = 1, RESTART_LATCH = 2, RESTART_COMPLETE = 4,
       RESTART_DP_TIMING = 8, RESTART_DP_MIN = 88, RESTART_DP_MAX = 224 };
struct restart_pass {
    uint32_t from, end, start_latch, paint[2], guard, ack, failed;
    struct bracket offer, fetched, dp;
    struct sample latch, accepted, settled;
};
static struct restart_pass (*restart_runs)[2];
static unsigned restart_count;

static uint32_t build_restart_list(uint32_t *base, unsigned marker)
{
    uint32_t *p = base;
    const unsigned x = RESTART_X + marker * 16, y = RESTART_Y;
    command(&p, 0xe7000000, 0);
    command(&p, 0xed000000, (WIDTH * 4 << 12) | HEIGHT * 4);
    command(&p, 0xef300000, 0);
    command(&p, 0xff100000 | (WIDTH - 1), bus(area(COLOR)));
    command(&p, 0xf7000000, paint[marker]);
    command(&p, 0xf6000000 | ((x + 3) * 4 << 12) | ((y + 3) * 4), (x * 4 << 12) | (y * 4));
    if (!marker)
        for (unsigned n = 0; n < 32; ++n)
            command(&p, 0, 0);
    command(&p, 0xe9000000, 0);
    data_cache_hit_writeback(base, (p - base) * sizeof *p);
    return bus(p);
}

static bool measure_restart(struct restart_pass *r, uint32_t *base, unsigned marker)
{
    const uint32_t old_end = dpc[DPC_END], old_current = dpc[DPC_CURRENT];
    r->from = bus(base);
    r->end = build_restart_list(base, marker);
    const uint32_t start = TICKS_READ();
    dpc[DPC_START] = r->from;
    dma_barrier();
    r->start_latch = dpc[DPC_START];
    r->latch = observe(start);
    if (r->start_latch != r->from || r->latch.end != old_end ||
        r->latch.current != old_current || !(r->latch.status & START_VALID) || (r->latch.mi & MI_DP))
        r->failed |= RESTART_LATCH;

    inflight = true;
    r->offer.lo = TICKS_READ() - start;
    dpc[DPC_END] = r->end;
    dma_barrier();
    r->offer.hi = TICKS_READ() - start;

    /* Keep acceptance and completion in one polling interval. Copying the
     * joint sample out first can consume the rest of a short FullSync. */
    struct sample accepted;
    accepted.ticks.lo = TICKS_READ() - start;
    accepted.end = dpc[DPC_END];
    accepted.current = dpc[DPC_CURRENT];
    accepted.status = dpc[DPC_STATUS];
    const uint32_t mi_lo = TICKS_READ() - start;
    accepted.mi = *mi_interrupt;
    accepted.ticks.hi = TICKS_READ() - start;
    struct bracket dp = {r->offer.lo, 0}, fetched = {r->offer.lo, 0};
    if (accepted.mi & MI_DP)
        dp.hi = accepted.ticks.hi;
    else
        dp.lo = mi_lo;
    if (accepted.current == r->end)
        fetched.hi = accepted.ticks.hi;
    else
        fetched.lo = accepted.ticks.lo;
    do {
        if (!dp.hi) {
            const uint32_t before = TICKS_READ() - start;
            if (*mi_interrupt & MI_DP)
                dp.hi = TICKS_READ() - start;
            else
                dp.lo = before;
        }
        if (!fetched.hi) {
            const uint32_t before = TICKS_READ() - start;
            if (dpc[DPC_CURRENT] == r->end)
                fetched.hi = TICKS_READ() - start;
            else
                fetched.lo = before;
        }
    } while ((!fetched.hi || !dp.hi) && TICKS_READ() - start < END_LIMIT);
    r->accepted = accepted;
    r->fetched = fetched;
    r->dp = dp;
    r->settled = observe(start);
    *mi_mode = CLEAR_DP;
    dma_barrier();
    r->ack = *mi_interrupt;
    if (!r->fetched.hi || !r->dp.hi || r->settled.end != r->end || r->settled.current != r->end ||
        (r->settled.status & (DPC_BUSY | FREEZE)) || !(r->settled.mi & MI_DP) || (r->ack & MI_DP)) {
        r->failed |= RESTART_COMPLETE;
        return false;
    }
    inflight = false;
    volatile const uint32_t *const color = UncachedAddr(area(COLOR));
    for (unsigned i = 0; i < 2; ++i) {
        r->paint[i] = color[(RESTART_Y * WIDTH + RESTART_X + i * 16) / 2];
        if (r->paint[i] != (i <= marker ? paint[i] : clear_color))
            r->failed |= RESTART_DRAW;
    }
    r->guard = color[SURFACE_WORDS];
    if (r->guard != guard || color[0] != clear_color)
        r->failed |= RESTART_DRAW;
    return true;
}

__attribute__((cold)) static void ring_restart(struct accu_result *result)
{
    restart_count = 0;
    if (!idle(result))
        return;
    static __typeof__(*restart_runs) layout[RESTART_ARMS * RESTART_VISITS] ACCU_TRACE_LAYOUT;
    restart_runs = accu_trace_work(&layout, sizeof layout);
    if (!prepare(result))
        return;
    uint32_t failed = 0;
    for (unsigned i = 0; i < RESTART_ARMS * RESTART_VISITS; ++i) {
        struct restart_pass *const r = restart_runs[restart_count++];
        memset(r, 0, sizeof *r * 2);
        uint32_t *const prior = area(COMMANDS + ((i == 1 || i == 2) ? 0x800 : 0));
        if (!prime() || !measure_restart(&r[0], prior, 0) ||
            !measure_restart(&r[1], area(COMMANDS), 1)) {
            failed |= 1u << i;
            break;
        }
        if (r[0].failed || r[1].failed)
            failed |= 1u << i;
        /* Compare the full signed bracket to the successor timing band.
           The earlier range's FullSync is an independent control. */
        const int32_t dp_lo = (int32_t)(r[1].dp.lo - r[1].offer.hi);
        const int32_t dp_hi = (int32_t)(r[1].dp.hi - r[1].offer.lo);
        if (!accu_timing_in_range(dp_lo, RESTART_DP_MIN, RESTART_DP_MAX) ||
            !accu_timing_in_range(dp_hi, RESTART_DP_MIN, RESTART_DP_MAX)) {
            r[1].failed |= RESTART_DP_TIMING;
            failed |= 1u << (RESTART_ARMS * RESTART_VISITS + i);
        }
    }
    accu_exact_scored(result, failed, ~((1u << (RESTART_ARMS * RESTART_VISITS)) - 1));
}

__attribute__((cold)) static void emit_ring_restart(struct text_chunk *chunk, rdp_text_line emit)
{
    for (unsigned i = 0; i < restart_count; ++i)
        for (unsigned j = 0; j < 2; ++j) {
            const struct restart_pass *const r = &restart_runs[i][j];
            if (!r->from)
                continue;
            emit(chunk, "ACCU64/1 RDPRING %u %u %u %06x %06x %06x %u %u %u %u %u %u %02x %02x\n",
                 RDP_RING_RESTART_ID, i, j, r->from, r->end, r->start_latch, r->offer.lo, r->offer.hi,
                 r->fetched.lo, r->fetched.hi, r->dp.lo, r->dp.hi, r->ack, r->failed);
            if (r->dp.hi && r->fetched.hi)
                emit(chunk, "ACCU64/1 RDPRINGDELTA %u %u %u %+d %+d %+d %+d\n",
                     RDP_RING_RESTART_ID, i, j,
                     (int32_t)(r->dp.lo - r->offer.hi), (int32_t)(r->dp.hi - r->offer.lo),
                     (int32_t)(r->dp.lo - r->fetched.hi), (int32_t)(r->dp.hi - r->fetched.lo));
            emit_sample(chunk, emit, "RDPRING", i, j, 0, &r->latch);
            emit_sample(chunk, emit, "RDPRING", i, j, 1, &r->accepted);
            emit_sample(chunk, emit, "RDPRING", i, j, 2, &r->settled);
            emit(chunk, "ACCU64/1 RDPRINGPIX %u %u %08x %08x %08x\n", i, j, r->paint[0], r->paint[1], r->guard);
        }
}


enum { VIS512_IDLE, VIS512_READ, VIS512_WRITE, VIS512_SEAM_READ, VIS512_SEAM_WRITE, VIS512_ARMS };
enum { VIS512_PHASES = 5, VIS512_VISITS = 2, VIS512_TRIALS = VIS512_PHASES * VIS512_ARMS };
enum { VIS512_IRQ = 1, VIS512_CURSOR = 2, VIS512_PAYLOAD = 4, VIS512_BUSY = 8,
       VIS512_WAIT_TIMING = 16, VIS512_IRQ_TIMING = 32 };
static const unsigned visibility_delays[VIS512_PHASES] = {1, 17, 21, 24, 47};

struct visibility_run {
    struct prefix_irq_window irq;
    uint32_t source, first_busy, second_busy, waits, rsp_mem, rsp_dram;
    uint32_t status, pending, ack, pc, mem, dram, rd_len, wr_len, hash[2], failed;
};

static struct visibility_run (*visibility_runs)[VIS512_PHASES][VIS512_ARMS];
static unsigned visibility_count;

static void stage_visibility512(volatile uint32_t *ram, volatile uint32_t *local,
                                uint32_t source, unsigned arm, unsigned phase)
{
    volatile uint32_t *const code = (void *)(0xa4001000 + RSP_STARTUP_IMEM);
    const uint32_t offer = *accu_rsp_visibility_offer | ((arm & 1) ? 0 : 0x800u);
    code[accu_rsp_visibility_offer - accu_rsp_visibility_begin] = arm ? offer : 0;
    short_sp_dmem[RSP_STARTUP_INPUT / 4] = source;
    short_sp_dmem[RSP_STARTUP_INPUT / 4 + 1] = visibility_delays[phase];
    for (unsigned i = 0; i < SHORT_SP_WORDS; ++i) {
        const uint32_t word = guard ^ i;
        ram[i] = word;
        local[i] = ~word;
    }
    ram[-1] = short_sp_dmem[RSP_STARTUP_DATA / 4 - 1] = clear_color;
    ram[SHORT_SP_WORDS] = local[SHORT_SP_WORDS] = clear_depth;
    volatile uint32_t *const output = short_sp_dmem + RSP_VISIBILITY_OUTPUT / 4;
    for (unsigned i = 0; i < 5; ++i)
        output[i] = UINT32_MAX;
    *short_sp_pc = RSP_STARTUP_IMEM;
    *sp_status = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    dma_barrier();
}

static bool measure_visibility512(struct visibility_run *r, unsigned arm, unsigned phase, unsigned words)
{
    const bool outgoing = arm && !(arm & 1);
    const unsigned source = SHORT_SP_SOURCE + (arm >= VIS512_SEAM_READ ? 0x700 : 0x400);
    volatile uint32_t *const ram = UncachedAddr(area(source));
    volatile uint32_t *const local = short_sp_dmem + RSP_STARTUP_DATA / 4;
    volatile const uint32_t *const output = short_sp_dmem + RSP_VISIBILITY_OUTPUT / 4;
    r->source = bus(area(source));
    stage_visibility512(ram, local, r->source, arm, phase);
    if (dma512_ip2()) {
        r->failed |= VIS512_IRQ;
        return false;
    }
    accu_rsp_prefix_cause(&r->irq, TICKS_FROM_MS(4));
    r->pending = *mi_interrupt;
    r->status = *sp_status;
    r->pc = *short_sp_pc;
    r->mem = short_sp_regs[0];
    r->dram = short_sp_regs[1];
    r->rd_len = short_sp_regs[2];
    r->wr_len = short_sp_regs[3];
    *sp_status = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    dma_barrier();
    r->ack = *mi_interrupt;
    if (!r->irq.hi || !(r->pending & SHORT_SP_INTERRUPT) || (r->ack & SHORT_SP_INTERRUPT) ||
        dma512_ip2() || (r->status & 0x4fu) != 0x43u || r->pc != RSP_STARTUP_IMEM + 4 * words) {
        r->failed |= VIS512_IRQ;
        return false;
    }
    r->first_busy = output[0];
    r->second_busy = output[1];
    r->waits = output[2];
    r->rsp_mem = output[3];
    r->rsp_dram = output[4];
    if (r->first_busy > 1 || r->second_busy > 1 ||
        (!arm && (r->first_busy || r->second_busy || r->waits)))
        r->failed |= VIS512_BUSY;
    if (arm && (r->mem != RSP_STARTUP_DATA + RSP_STARTUP_BYTES ||
                r->dram != r->source + RSP_STARTUP_BYTES ||
                r->rd_len != 0xff8 || r->wr_len != 0xff8 ||
                r->mem != r->rsp_mem || r->dram != r->rsp_dram))
        r->failed |= VIS512_CURSOR;

    r->hash[0] = r->hash[1] = 2166136261u;
    for (unsigned i = 0; i < SHORT_SP_WORDS; ++i) {
        const uint32_t word = guard ^ i;
        const uint32_t current_ram = ram[i], current_local = local[i];
        if (current_ram != (outgoing ? ~word : word) || current_local != (arm && !outgoing ? word : ~word))
            r->failed |= VIS512_PAYLOAD;
        r->hash[0] = (r->hash[0] ^ current_ram) * 16777619u;
        r->hash[1] = (r->hash[1] ^ current_local) * 16777619u;
    }
    if (ram[-1] != clear_color || short_sp_dmem[RSP_STARTUP_DATA / 4 - 1] != clear_color ||
        ram[SHORT_SP_WORDS] != clear_depth || local[SHORT_SP_WORDS] != clear_depth)
        r->failed |= VIS512_PAYLOAD;
    return true;
}

static void score_visibility512(struct visibility_run *r, unsigned phase, unsigned arm)
{
    static const uint8_t early_min_waits[VIS512_ARMS] = {0, 11, 10, 13, 11};
    static const uint8_t irq_center[VIS512_PHASES][VIS512_ARMS] = {
        {34, 98, 90, 106, 94}, {82, 98, 90, 106, 94}, {94, 98, 98, 106, 98},
        {102, 106, 106, 106, 106}, {174, 174, 174, 174, 174},
    };
    const bool late = phase == VIS512_PHASES - 1;
    /* Incoherent busy samples are a fixture/state failure, independently
       of the calibrated wait count and completion latency. */
    if (arm && ((!r->first_busy && r->second_busy) || (!r->second_busy && r->waits) ||
                (!phase && (!r->first_busy || !r->second_busy)) || (late && (r->first_busy || r->second_busy))))
        r->failed |= VIS512_BUSY;
    if (arm && late)
        (void)accu_timing_in_range(r->waits, 0, 0);
    /* One descriptor can only go from busy to clear. Keep per-phase
       wait counts in the trace since cold runs see variable service. */
    if ((arm &&
         ((!r->first_busy && r->second_busy) || (!r->second_busy && r->waits) ||
          (!phase && (!r->first_busy || !r->second_busy || !accu_timing_at_least(r->waits, early_min_waits[arm]))) ||
          (late && (r->first_busy || r->second_busy || r->waits)))))
        r->failed |= VIS512_WAIT_TIMING;
    const int32_t center = irq_center[phase][arm];
    int32_t irq_hi = arm && !late ? 152 : center + 20;
    /* A seam read still busy at both samples can take another CPU poll. */
    if (!late && arm == VIS512_SEAM_READ && r->first_busy && r->second_busy && r->waits)
        irq_hi = 154;
    const int32_t irq_lo = (int32_t)(r->irq.lo - r->irq.release);
    if ((!accu_timing_at_least(irq_lo, center - 20) || !accu_timing_at_most((int32_t)r->irq.hi, irq_hi)))
        r->failed |= VIS512_IRQ_TIMING;
}

__attribute__((cold)) static void dma_visibility512(struct accu_result *result)
{
    accu_timing_relative();
    visibility_count = 0;
    if (!idle(result))
        return;
    static __typeof__(*visibility_runs) layout[VIS512_VISITS] ACCU_TRACE_LAYOUT;
    visibility_runs = accu_trace_work(&layout, sizeof layout);
    if (!prepare(result) || !accu_overlap_sp_claim(result))
        return;
    accu_on_cleanup(restore_short_sp);
    const unsigned words = accu_rsp_visibility_end - accu_rsp_visibility_begin;
    if (!accu_rsp_dma_work_prepare(accu_rsp_visibility_begin, words)) {
        accu_skip(result, 3);
        return;
    }
    *(volatile uint32_t *)0xa430000c = 2;
    dma_barrier();
    memset(visibility_runs, 0, VIS512_VISITS * sizeof *visibility_runs);
    uint32_t failed = 0;
    for (unsigned visit = 0; visit < VIS512_VISITS; ++visit) {
        visibility_count = visit + 1;
        for (unsigned i = 0; i < VIS512_TRIALS; ++i) {
            const unsigned j = visit ? VIS512_TRIALS - i - 1 : i;
            const unsigned phase = j / VIS512_ARMS, arm = j % VIS512_ARMS;
            struct visibility_run *const r = &visibility_runs[visit][phase][arm];
            const bool complete = measure_visibility512(r, arm, phase, words);
            if (complete)
                score_visibility512(r, phase, arm);
            failed |= !!(r->failed & ~(VIS512_WAIT_TIMING | VIS512_IRQ_TIMING)) << arm;
            failed |= !!(r->failed & VIS512_WAIT_TIMING) << (VIS512_ARMS + arm);
            failed |= !!(r->failed & VIS512_IRQ_TIMING) << (2 * VIS512_ARMS + arm);
            if (!complete)
                goto done;
        }
    }
done:
    accu_exact_scored(result, failed, ~((1u << VIS512_ARMS) - 1));
}

__attribute__((cold)) static void emit_dma_visibility(struct text_chunk *chunk, rdp_text_line emit)
{
    for (unsigned v = 0; v < visibility_count; ++v)
        for (unsigned p = 0; p < VIS512_PHASES; ++p)
            for (unsigned a = 0; a < VIS512_ARMS; ++a) {
                const struct visibility_run *const r = &visibility_runs[v][p][a];
                if (!r->source)
                    continue;
                emit(chunk, "ACCU64/1 SP512VIS %u %u %u %u %u %06x %u %u %u %08x %02x\n",
                     RSP_DMA_512_VIS_ID, v, p, a, visibility_delays[p], r->source,
                     r->irq.release, r->irq.lo, r->irq.hi, r->irq.cause, r->failed);
                emit(chunk, "ACCU64/1 SP512VISRSP %u %u %u %u %u %u %04x %06x\n",
                     v, p, a, r->first_busy, r->second_busy, r->waits, r->rsp_mem, r->rsp_dram);
                emit(chunk, "ACCU64/1 SP512VISEND %u %u %u %03x %02x %02x %03x %04x %06x %08x %08x %08x %08x\n",
                     v, p, a, r->status, r->pending, r->ack, r->pc, r->mem, r->dram,
                     r->rd_len, r->wr_len, r->hash[0], r->hash[1]);
                if (!a || !r->irq.hi)
                    continue;
                const unsigned control = a >= VIS512_SEAM_READ ? a - 2 : VIS512_IDLE;
                const unsigned comparisons[] = {control, a - 1};
                for (unsigned k = 0; k < (a & 1 ? 1u : 2u); ++k) {
                    const unsigned c = comparisons[k];
                    const struct visibility_run *const b = &visibility_runs[v][p][c];
                    if (b->irq.hi)
                        emit(chunk, "ACCU64/1 SP512VISDELTA %u %u %u %u %+d %+d %+d\n",
                             v, p, a, c, (int32_t)(r->irq.lo - r->irq.release - b->irq.hi),
                             (int32_t)(r->irq.hi - b->irq.lo + b->irq.release),
                             (int32_t)(r->waits - b->waits));
                }
            }
}

enum { ROW_READ, ROW_SEAM, ROW_WRITE_176, ROW_WRITE_8, ROW_ARMS };
enum { ROW_FIRST, ROW_FINAL, ROW_AT_DP, ROW_DRAIN, ROW_PROGRESS };
extern const uint32_t accu_rdp_short_row_anchor[ACCU_MATCHED_FETCH_CODE_BYTES / sizeof(uint32_t)];
typedef void short_row_anchor_fn(uint32_t start, uint32_t age, uint32_t end, struct bracket *);
_Static_assert(offsetof(struct offer, before) == offsetof(struct offer, write) + 8 &&
               offsetof(struct offer, after) == offsetof(struct offer, write) + 32 &&
               sizeof(struct sample) == 24, "Short-row assembly sample layout");
enum {
    ROW_PAIRS = 4 * ROW_ARMS, ROW_ROUNDS = 8192,
    ROW_PHASE = 192, ROW_VISIBLE_H = 0x006c02ec, ROW_VI_CONTROL = 0x13016,
    ROW_V_START = 0x002501ff, ROW_MATCH_SLACK = 48, ROW_ACTIVE_JITTER = SHORT_SP_STEP / 4,
};
static const unsigned row_bytes[ROW_ARMS] = {RDP_MAPPED_READ_BYTES, RDP_MAPPED_READ_BYTES, 176, 8};

struct row_progress {
    struct bracket ticks;
    uint32_t remaining, status, mem, dram[2];
};
struct short_row_run {
    struct trial draw;
    struct bracket writes[SHORT_SP_OFFERS], release;
    struct row_progress progress[ROW_PROGRESS];
    uint32_t source, origin, horizontal, beam[2], pc, raw_sp, ack_sp, len[2], comparison;
};
static struct short_row_run (*row_runs)[2];
static unsigned row_count;
static uint32_t row_saved_vi[14];

static void restore_short_rows(void)
{
    accu_vi_stop_scanout();
    for (unsigned i = 1; i < 14; ++i)
        if (i != 4)
            vi[i] = row_saved_vi[i];
    vi[0] = row_saved_vi[0];
    dma_barrier();
    restore_short_sp();
}

static bool short_row_wait_line(unsigned line)
{
    const uint32_t start = TICKS_READ();
    do {
        if ((vi[4] & 0x3feu) == line)
            return true;
    } while (TICKS_READ() - start < TICKS_FROM_MS(40));
    return false;
}

static bool short_row_video(uint32_t origin, bool visible)
{
    const uint32_t mode[] = {
        ROW_VI_CONTROL, origin, 320, 1023, 0, 0x03e52239, 0x20d, 0xc15, 0x0c150c15,
        visible ? ROW_VISIBLE_H : 0, ROW_V_START, 0x000e0204, 0x200, 0x400,
    };
    accu_vi_stop_scanout();
    for (unsigned i = 1; i < 14; ++i)
        if (i != 4)
            vi[i] = mode[i];
    return accu_vi_start_scanout(mode[0], mode[9], mode[10]);
}

static void stage_short_row(unsigned arm, uint32_t source, volatile uint32_t *ram)
{
    volatile uint32_t *const imem = (void *)(0xa4001000 + RSP_STARTUP_IMEM);
    volatile uint32_t *const local = short_sp_dmem + RSP_STARTUP_DATA / 4;
    imem[accu_short_row_offer - accu_short_row_begin] = *accu_short_row_offer | (arm >= ROW_WRITE_176 ? 0x800u : 0);
    for (unsigned i = 0; i < SHORT_SP_WORDS; ++i) {
        ram[i] = guard ^ (i * 0x10001);
        local[i] = ~ram[i];
    }
    ram[-1] = local[-1] = clear_color;
    ram[SHORT_SP_WORDS] = local[SHORT_SP_WORDS] = clear_depth;
    short_sp_dmem[RSP_STARTUP_INPUT / 4] = source;
    short_sp_dmem[RSP_STARTUP_INPUT / 4 + 1] = row_bytes[arm] - 1;
    short_sp_dmem[RSP_STARTUP_SUM / 4] = ROW_ROUNDS;
    *short_sp_pc = RSP_STARTUP_IMEM;
    *sp_status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE |
                 SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    dma_barrier();
}

static void sample_short_row(struct row_progress *p, uint32_t start)
{
    p->ticks.lo = TICKS_READ() - start;
    p->remaining = short_sp_dmem[RSP_STARTUP_SUM / 4];
    p->status = *sp_status;
    p->dram[0] = short_sp_regs[1];
    p->mem = short_sp_regs[0];
    p->dram[1] = short_sp_regs[1];
    p->ticks.hi = TICKS_READ() - start;
}

static void short_row_offers(struct short_row_run *run, const struct short_row_run *learned, uint32_t start)
{
    struct trial *const r = &run->draw;
    for (unsigned i = 0; i < SHORT_SP_OFFERS; ++i) {
        const uint32_t target = learned ? learned->writes[i].lo : SHORT_SP_FIRST + SHORT_SP_STEP * i;
        const uint32_t end = i == SHORT_SP_OFFERS - 1 ? r->end : r->from + SHORT_SP_PROLOGUE + SHORT_SP_STRIDE * i;
        struct bracket *const write = &run->writes[i];
        const bool anchor = !i || i == SHORT_SP_OFFERS / 2 || i == SHORT_SP_OFFERS - 1;
        if (anchor) {
            struct offer *const o = &r->offers[r->count++];
            o->target = target;
            o->end = end;
            short_row_anchor_fn *const offer = (void *)ACCU_SCRATCH(matched_fetch_code);
            offer(start, target, end, &o->write);
            *write = o->write;
            if (o->after.end != end || o->after.current < r->from || o->after.current > end ||
                (o->before.mi & MI_DP) || (i != SHORT_SP_OFFERS - 1 && (o->after.mi & MI_DP)) ||
                ((o->before.status | o->after.status) & FREEZE))
                r->failed |= REGISTER_STATE;
        } else {
            wait_until(start, target);
            write->lo = TICKS_READ() - start;
            dpc[DPC_END] = end;
            dma_barrier();
            write->hi = TICKS_READ() - start;
        }
        /* Allow observed late active offers. The replay is matched to their actual Count. */
        if (write->lo - target > (learned ? ROW_MATCH_SLACK : ROW_ACTIVE_JITTER))
            r->failed |= SCHEDULE;
        if (!i || i == SHORT_SP_OFFERS - 1)
            sample_short_row(&run->progress[!!i], start);
    }
}

static bool short_row_payload(volatile const uint32_t *ram, unsigned arm, bool running)
{
    volatile const uint32_t *const local = short_sp_dmem + RSP_STARTUP_DATA / 4;
    if (ram[-1] != clear_color || local[-1] != clear_color ||
        ram[SHORT_SP_WORDS] != clear_depth || local[SHORT_SP_WORDS] != clear_depth)
        return false;
    for (unsigned i = 0; i < SHORT_SP_WORDS; ++i) {
        const uint32_t word = guard ^ (i * 0x10001);
        const bool transferred = running && i < row_bytes[arm] / 4;
        if (ram[i] != (transferred && arm >= ROW_WRITE_176 ? ~word : word) ||
            local[i] != (transferred && arm < ROW_WRITE_176 ? word : ~word))
            return false;
    }
    return true;
}

static bool measure_short_row(struct short_row_run *run, const struct short_row_run *learned,
                              unsigned arm, bool reverse)
{
    struct trial *const r = &run->draw;
    r->arm = 2 * arm + !!learned;
    if (!prime()) {
        r->failed |= SETUP;
        return false;
    }
    uint32_t ends[OFFERS];
    build_group_list(ends, false, ORIGINAL, SHORT_SP_GROUPS, reverse);
    r->from = bus(area(COMMANDS));
    r->end = ends[SHORT_SP_GROUPS + 1];
    const unsigned src = SHORT_SP_SOURCE + (arm == ROW_SEAM ? 0x700 : 0x400);
    volatile uint32_t *const ram = UncachedAddr(area(src));
    run->source = bus(area(src));
    stage_short_row(arm, run->source, ram);

    r->sp = *sp_status;
    r->vi = vi[0];
    r->ai_len = ai[1];
    r->ai_status = ai[3];
    run->origin = vi[1];
    run->horizontal = vi[9];
    if (!short_row_wait_line(ROW_PHASE - 2) || !short_row_wait_line(ROW_PHASE)) {
        r->failed |= SETUP;
        return false;
    }
    dpc[DPC_START] = r->from;
    dma_barrier();
    inflight = true;
    const uint32_t start = TICKS_READ();
    run->beam[0] = vi[4];
    run->release.lo = TICKS_READ() - start;
    *sp_status = learned ? SP_WSTATUS_SET_HALT : SP_WSTATUS_CLEAR_HALT;
    dma_barrier();
    run->release.hi = TICKS_READ() - start;
    short_row_offers(run, learned, start);
    finish(r, start);
    run->beam[1] = vi[4];
    sample_short_row(&run->progress[ROW_AT_DP], start);

    const struct sample *const s = &r->terminal;
    const bool complete = r->fetched.hi && r->dp.hi && s->end == r->end && s->current == r->end &&
        !(s->status & (DPC_BUSY | FREEZE)) && (s->mi & MI_DP) && !(r->ack & MI_DP);
    if (!complete)
        r->failed |= COMPLETION;
    inflight = !complete;

    if (!learned)
        while ((*sp_status & SHORT_SP_HALTED) != SP_STATUS_HALTED && TICKS_READ() - start < END_LIMIT) {}
    sample_short_row(&run->progress[ROW_DRAIN], start);
    const struct row_progress *const done = &run->progress[ROW_DRAIN];
    run->pc = *short_sp_pc;
    run->raw_sp = *mi_interrupt;
    run->len[0] = short_sp_regs[2];
    run->len[1] = short_sp_regs[3];
    *sp_status = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    dma_barrier();
    run->ack_sp = *mi_interrupt;

    if ((run->beam[0] & 0x3feu) != ROW_PHASE || r->ai_len || (r->ai_status & 0x80000000u))
        r->failed |= SETUP;
    if (!short_row_payload(ram, arm, !learned) || (run->ack_sp & SHORT_SP_INTERRUPT))
        r->failed |= SHORT_SP_PAYLOAD;
    if (learned) {
        for (unsigned i = 0; i < ROW_PROGRESS; ++i)
            if ((run->progress[i].status & 15u) != 1 || run->progress[i].remaining != ROW_ROUNDS ||
                (run->raw_sp & SHORT_SP_INTERRUPT))
                r->failed |= SHORT_SP_PAYLOAD;
    } else if ((run->progress[ROW_FIRST].status | run->progress[ROW_FINAL].status |
                run->progress[ROW_AT_DP].status) & 3u ||
               run->progress[ROW_FIRST].remaining > ROW_ROUNDS || !run->progress[ROW_AT_DP].remaining ||
               run->progress[ROW_FINAL].remaining >= run->progress[ROW_FIRST].remaining ||
               run->progress[ROW_AT_DP].remaining >= run->progress[ROW_FINAL].remaining ||
               done->remaining || (done->status & 15u) != 3 || !(run->raw_sp & SHORT_SP_INTERRUPT) ||
               run->pc != RSP_STARTUP_IMEM + 4 * (accu_short_row_end - accu_short_row_begin) ||
               done->mem != RSP_STARTUP_DATA + row_bytes[arm] ||
               done->dram[0] != run->source + row_bytes[arm] || done->dram[1] != done->dram[0] ||
               run->len[0] != 0xff8 || run->len[1] != 0xff8) {
        r->failed |= SHORT_SP_PAYLOAD;
    }
    if (complete) {
        check_surfaces(r, false);
        if (r->color_hash != 0x438d4965 || r->depth_hash != 0x16f0eec5)
            r->failed |= DRAW;
    }
    return complete && (done->status & SHORT_SP_HALTED) == SP_STATUS_HALTED;
}

static struct bracket short_row_edge(const struct short_row_run *run, unsigned edge)
{
    struct bracket result = edge ? run->draw.dp : run->draw.fetched;
    const struct bracket final = run->writes[SHORT_SP_OFFERS - 1];
    result.lo -= final.hi;
    result.hi -= final.lo;
    return result;
}

enum { ROW_CURSOR_SCORE = 1, ROW_CURRENT_SCORE = 2, ROW_DP_SCORE = 4 };

static uint32_t score_short_row(const struct short_row_run pair[2], bool visible, unsigned arm)
{
    static const int32_t cursor_center[2][ROW_ARMS] = {
        {-1704, -1704, -1464, -560}, {-1464, -1744, -1464, -680},
    };
    static const int32_t time_center[2][2][ROW_ARMS] = {
        {{147000, 166000, 121000, 35000}, {157000, 177000, 128000, 37000}},
        {{228000, 245000, 189000, 49000}, {243000, 261000, 201000, 52000}},
    };
    const uint32_t a = pair[0].draw.offers[2].after.current;
    const uint32_t b = pair[1].draw.offers[2].after.current;
    const int32_t cursor = (int32_t)(a - b) - cursor_center[visible][arm];
    uint32_t score = (!accu_timing_in_range(cursor, -480, 480)) ? ROW_CURSOR_SCORE : 0;
    for (unsigned edge = 0; edge < 2; ++edge) {
        const struct bracket active = short_row_edge(pair, edge), idle = short_row_edge(pair + 1, edge);
        const int32_t center = time_center[visible][edge][arm], slack = center / 10;
        if ((!accu_timing_at_least((int32_t)(active.lo - idle.hi), center - slack) ||
             !accu_timing_at_most((int32_t)(active.hi - idle.lo), center + slack)))
            score |= edge ? ROW_DP_SCORE : ROW_CURRENT_SCORE;
    }
    return score;
}

__attribute__((cold, noipa)) static void short_rows_matched_end(struct accu_result *result)
{
    accu_timing_relative();
    row_count = 0;
    if (!idle(result))
        return;
    static __typeof__(*row_runs) layout[ROW_PAIRS] ACCU_TRACE_LAYOUT;
    row_runs = accu_trace_work(&layout, sizeof layout);
    if (!prepare(result) || !accu_overlap_sp_claim(result))
        return;
    for (unsigned i = 0; i < 14; ++i)
        row_saved_vi[i] = vi[i];
    accu_on_cleanup(restore_short_rows);
    accu_install_code(ACCU_SCRATCH(matched_fetch_code), accu_rdp_short_row_anchor,
                      sizeof accu_rdp_short_row_anchor);
    if (!accu_rsp_dma_work_prepare(accu_short_row_begin, accu_short_row_end - accu_short_row_begin)) {
        accu_skip(result, 3);
        return;
    }
    struct dmem_bw_video video;
    accu_dmem_bw_video(&video, true, false);
    uint32_t failure = 0;
    for (unsigned i = 0; i < ROW_PAIRS; ++i) {
        const unsigned mode = i / ROW_ARMS;
        const bool visible = mode == 1 || mode == 2;
        if ((i == 0 || i == ROW_ARMS || i == 3 * ROW_ARMS) && !short_row_video(video.scanout, visible)) {
            failure |= 1u << i;
            break;
        }
        const unsigned arm = mode < 2 ? i % ROW_ARMS : ROW_ARMS - 1 - i % ROW_ARMS;
        struct short_row_run *const pair = row_runs[i];
        memset(pair, 0, sizeof *row_runs);
        ++row_count;
        for (unsigned j = 0; j < 2; ++j) {
            const bool complete = measure_short_row(&pair[j], j ? pair : NULL, arm, mode >= 2);
            if (pair[j].draw.failed)
                failure |= 1u << i;
            if (!complete)
                goto done;
        }
    }
    /* Grade only after the complete sweep. Reporting code and its resident
       accumulator must not evict the next pair's live offer/polling path. */
    for (unsigned i = 0; i < ROW_PAIRS; ++i) {
        const unsigned mode = i / ROW_ARMS;
        const bool visible = mode == 1 || mode == 2;
        const unsigned arm = mode < 2 ? i % ROW_ARMS : ROW_ARMS - 1 - i % ROW_ARMS;
        struct short_row_run *const pair = row_runs[i];
        const uint32_t score = score_short_row(pair, visible, arm);
        pair[0].comparison = score;
        for (unsigned bit = 0; bit < 3; ++bit)
            if (score & (1u << bit))
                failure |= 1u << (ROW_PAIRS + bit * ROW_ARMS + arm);
    }
done:
    accu_exact_scored(result, failure, ~((1u << ROW_PAIRS) - 1));
}

__attribute__((cold)) static void emit_short_rows(struct text_chunk *chunk, rdp_text_line emit)
{
    for (unsigned i = 0; i < row_count; ++i) {
        const struct short_row_run *const pair = row_runs[i];
        for (unsigned j = 0; j < 2 && pair[j].draw.from; ++j) {
            const struct short_row_run *const r = &pair[j];
            const unsigned index = 2 * i + j;
            emit_trial(RDP_SHORT_ROWS_ID, index, &r->draw, "RDPROW", chunk, emit);
            emit(chunk, "ACCU64/1 RDPROWENV %u %u %06x %06x %08x %03x %03x %u %u %03x %02x %02x %08x %08x\n",
                 index, row_bytes[r->draw.arm / 2], r->source, r->origin, r->horizontal, r->beam[0], r->beam[1],
                 r->release.lo, r->release.hi, r->pc, r->raw_sp, r->ack_sp, r->len[0], r->len[1]);
            for (unsigned k = 0; k < ROW_PROGRESS; ++k) {
                const struct row_progress *const s = &r->progress[k];
                emit(chunk, "ACCU64/1 RDPROWSP %u %u %u %u %u %03x %04x %06x %06x\n",
                     index, k, s->ticks.lo, s->ticks.hi, s->remaining, s->status, s->mem, s->dram[0], s->dram[1]);
            }
            for (unsigned k = 0; k < SHORT_SP_OFFERS && r->writes[k].hi; ++k) {
                const uint32_t target = j ? pair[0].writes[k].lo : SHORT_SP_FIRST + SHORT_SP_STEP * k;
                emit(chunk, "ACCU64/1 RDPROWWRITE %u %u %u %u %u %+d\n",
                     index, k, target, r->writes[k].lo, r->writes[k].hi, (int32_t)(r->writes[k].lo - target));
            }
        }
        if (!pair[0].draw.dp.hi || !pair[1].draw.dp.hi)
            continue;
        emit(chunk, "ACCU64/1 RDPROWSCORE %u %x\n", i, pair[0].comparison);
        for (unsigned k = 0; k < SHORT_SP_SAMPLES; ++k) {
            const struct offer *const a = &pair[0].draw.offers[k], *const b = &pair[1].draw.offers[k];
            emit(chunk, "ACCU64/1 RDPROWCURSOR %u %u %+d %+d\n", i, k,
                 (int32_t)(a->before.current - b->before.current), (int32_t)(a->after.current - b->after.current));
        }
        for (unsigned edge = 0; edge < 2; ++edge) {
            const struct bracket active = short_row_edge(pair, edge), idle = short_row_edge(pair + 1, edge);
            emit(chunk, "ACCU64/1 RDPROWDELTA %u %s %+d %+d\n", i, edge ? "end-dp" : "end-current",
                 (int32_t)(active.lo - idle.hi), (int32_t)(active.hi - idle.lo));
        }
    }
}

enum { DMEM_NO_DMA, DMEM_SINGLE_DMA, DMEM_CHAIN_DMA, DMEM_READ_ARMS };
enum {
    DMEM_READ_VISITS = 4, DMEM_READ_PHASES = 2, DMEM_READ_SUCCESSORS = 256,
    DMEM_READ_PRIMARY = 2048, DMEM_READ_SECOND = SHORT_SP_SOURCE + 0x1000,
    DMEM_READ_DATA = 1, DMEM_READ_IRQ = 2, DMEM_READ_PROGRESS = 4,
    DMEM_READ_WAIT = 8, DMEM_READ_BUSY = 16,
};
static const uint32_t dmem_read_checkpoints[DMEM_READ_PHASES] = {128, 2048};

struct dmem_busy_sample {
    struct bracket ticks;
    uint32_t status;
};
struct dmem_read_run {
    struct bracket release, read, irq;
    struct dmem_busy_sample before, after;
    uint32_t remaining, returned_ip2, first, second, status, raw, ack, pc, mem, dram, len[2], failed;
};
static struct dmem_read_run (*dmem_read_runs)[DMEM_READ_PHASES][DMEM_READ_ARMS];
static unsigned dmem_read_visits;

static void stage_dmem_read(unsigned arm, volatile uint32_t *first, volatile uint32_t *second)
{
    volatile uint32_t *const local = short_sp_dmem + RSP_STARTUP_DATA / 4;
    volatile uint32_t *const imem = (void *)(0xa4001000 + RSP_STARTUP_IMEM);
    imem[accu_dmem_read_offer - accu_dmem_read_begin] = arm ? *accu_dmem_read_offer : 0;
    for (unsigned i = 0; i < DMEM_READ_PRIMARY / 4; ++i) {
        first[i] = guard ^ (i * 0x10001u);
        local[i] = ~first[i];
    }
    for (unsigned i = 0; i < SHORT_SP_WORDS; ++i)
        second[i] = paint[1] ^ (i * 0x10001u);
    first[-1] = second[-1] = local[-1] = clear_color;
    first[DMEM_READ_PRIMARY / 4] = second[SHORT_SP_WORDS] = local[DMEM_READ_PRIMARY / 4] = clear_depth;
    short_sp_dmem[RSP_STARTUP_INPUT / 4] = bus(area(SHORT_SP_SOURCE));
    short_sp_dmem[RSP_STARTUP_INPUT / 4 + 1] = bus(area(DMEM_READ_SECOND));
    short_sp_dmem[RSP_STARTUP_SUM / 4] = arm == DMEM_CHAIN_DMA ? DMEM_READ_SUCCESSORS : 0;
    *short_sp_pc = RSP_STARTUP_IMEM;
    *sp_status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE |
                 SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    dma_barrier();
}

static bool check_dmem_read_payload(unsigned arm, volatile const uint32_t *first, volatile const uint32_t *second)
{
    volatile const uint32_t *const local = short_sp_dmem + RSP_STARTUP_DATA / 4;
    if (first[-1] != clear_color || second[-1] != clear_color || local[-1] != clear_color ||
        first[DMEM_READ_PRIMARY / 4] != clear_depth || second[SHORT_SP_WORDS] != clear_depth ||
        local[DMEM_READ_PRIMARY / 4] != clear_depth)
        return false;
    for (unsigned i = 0; i < DMEM_READ_PRIMARY / 4; ++i) {
        const uint32_t initial = guard ^ (i * 0x10001u);
        uint32_t expected = arm ? initial : ~initial;
        if (i < SHORT_SP_WORDS) {
            const uint32_t successor = paint[1] ^ (i * 0x10001u);
            if (second[i] != successor)
                return false;
            if (arm == DMEM_CHAIN_DMA)
                expected = successor;
        }
        if (first[i] != initial || local[i] != expected)
            return false;
    }
    return true;
}

static void sample_dmem_read(struct dmem_read_run *r, uint32_t start)
{
    volatile const uint32_t *const word = short_sp_dmem + RSP_STARTUP_SUM / 4;
    uint32_t pre_open, pre_status, pre_close, open, data, close, cause;
    uint32_t post_open, post_status, post_close;

    /* Keep the three samples in registers. Writing the pre-status record
     * here would let a cache allocation or victim writeback reach the
     * measured DMEM read. Keep the old warm spacing and line boundary. */
    __asm__ volatile(
        ".balign 32\n\t"
        "nop; nop; nop\n\t"
        "mfc0 %[pre_open],$9\n\t"
        "lw %[pre_status],0(%[status])\n\t"
        "mfc0 %[pre_close],$9\n\t"
        ".rept 18; nop; .endr\n\t"
        "mfc0 %[open],$9\n\t"
        "lw %[data],0(%[word])\n\t"
        "or %[data],%[data],$0\n\t"
        "mfc0 %[close],$9\n\t"
        "nop; nop; nop\n\t"
        "mfc0 %[cause],$13\n\t"
        ".rept 11; nop; .endr\n\t"
        "mfc0 %[post_open],$9\n\t"
        "lw %[post_status],0(%[status])\n\t"
        "mfc0 %[post_close],$9"
        : [pre_open] "=&r"(pre_open), [pre_status] "=&r"(pre_status), [pre_close] "=&r"(pre_close),
          [open] "=&r"(open), [data] "=&r"(data), [close] "=&r"(close), [cause] "=&r"(cause),
          [post_open] "=&r"(post_open), [post_status] "=&r"(post_status), [post_close] "=&r"(post_close)
        : [status] "r"(sp_status), [word] "r"(word)
        : "memory");
    r->before = (struct dmem_busy_sample){{pre_open - start, pre_close - start}, pre_status};
    r->read = (struct bracket){open - start, close - start};
    r->after = (struct dmem_busy_sample){{post_open - start, post_close - start}, post_status};
    r->remaining = data;
    r->returned_ip2 = (cause & 0x400u) != 0;
}

static bool measure_dmem_read(struct dmem_read_run *r, unsigned arm, unsigned phase)
{
    volatile uint32_t *const first = UncachedAddr(area(SHORT_SP_SOURCE));
    volatile uint32_t *const second = UncachedAddr(area(DMEM_READ_SECOND));
    r->first = bus(area(SHORT_SP_SOURCE));
    r->second = bus(area(DMEM_READ_SECOND));
    stage_dmem_read(arm, first, second);
    if (dma512_ip2()) {
        r->failed |= DMEM_READ_IRQ;
        return false;
    }

    const uint32_t start = TICKS_READ();
    launch_dma512(&r->release, start);
    wait_until(start, dmem_read_checkpoints[phase]);
    sample_dmem_read(r, start);

    r->irq.lo = r->read.hi;
    do {
        const uint32_t before = TICKS_READ() - start;
        if (dma512_ip2())
            r->irq.hi = TICKS_READ() - start;
        else
            r->irq.lo = before;
    } while (!r->irq.hi && r->irq.lo < END_LIMIT);
    /* If the load returned with IP2 asserted, its post-read bracket
       no longer supplies a lower bound for the BREAK edge. */
    if (r->returned_ip2)
        r->irq.lo = r->release.lo;

    r->raw = *mi_interrupt;
    r->status = *sp_status;
    r->pc = *short_sp_pc;
    r->mem = short_sp_regs[0];
    r->dram = short_sp_regs[1];
    r->len[0] = short_sp_regs[2];
    r->len[1] = short_sp_regs[3];
    *sp_status = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    dma_barrier();
    r->ack = *mi_interrupt;
    if (!r->irq.hi || !(r->raw & SHORT_SP_INTERRUPT) || (r->ack & SHORT_SP_INTERRUPT) || dma512_ip2() ||
        (r->status & 15u) != 3 || r->pc != RSP_STARTUP_IMEM + 4 * (accu_dmem_read_end - accu_dmem_read_begin)) {
        r->failed |= DMEM_READ_IRQ;
        return false;
    }

    if (r->returned_ip2 || (r->after.status & 3u) ||
        (arm == DMEM_CHAIN_DMA ? !r->remaining || r->remaining >= DMEM_READ_SUCCESSORS : r->remaining != 0) ||
        short_sp_dmem[RSP_STARTUP_SUM / 4])
        r->failed |= DMEM_READ_PROGRESS;
    if (arm) {
        const unsigned length = arm == DMEM_SINGLE_DMA ? DMEM_READ_PRIMARY : RSP_STARTUP_BYTES;
        const uint32_t source = arm == DMEM_SINGLE_DMA ? r->first : r->second;
        if (r->mem != RSP_STARTUP_DATA + length || r->dram != source + length ||
            r->len[0] != 0xff8 || r->len[1] != 0xff8)
            r->failed |= DMEM_READ_DATA;
    }
    if (!check_dmem_read_payload(arm, first, second))
        r->failed |= DMEM_READ_DATA;
    return true;
}

static void score_dmem_read(struct dmem_read_run *r, unsigned arm, unsigned phase)
{
    const uint32_t busy = SP_STATUS_DMA_BUSY, full = SP_STATUS_DMA_FULL;
    const uint32_t before = r->before.status & (busy | full);
    const uint32_t after = r->after.status & (busy | full);
    const bool active = arm == DMEM_CHAIN_DMA || (arm == DMEM_SINGLE_DMA && !phase);
    const uint32_t elapsed = r->read.hi - r->read.lo;
    /* Active probes include real DMEM wait and the CPU sampling cost.
     * The early no-DMA control reached 38 Count on a cold direct boot
     * while the RSP was running and BUSY and FULL stayed clear. */
    const uint32_t minimum = active ? (phase ? 24 : 64) : 8;
    const uint32_t maximum = active ? (phase ? 160 : 256) : 40;
    if (!accu_timing_in_range(elapsed, minimum, maximum))
        r->failed |= DMEM_READ_WAIT;
    if (arm == DMEM_CHAIN_DMA) {
        if (!(before & after & busy) || !((before | after) & full))
            r->failed |= DMEM_READ_BUSY;
    } else if (before != (active ? busy : 0) || after) {
        r->failed |= DMEM_READ_BUSY;
    }
}

__attribute__((cold, noipa)) static void dmem_read_during_dma(struct accu_result *result)
{
    dmem_read_visits = 0;
    if (!idle(result))
        return;
    static __typeof__(*dmem_read_runs) layout[DMEM_READ_VISITS] ACCU_TRACE_LAYOUT;
    dmem_read_runs = accu_trace_work(&layout, sizeof layout);
    if (!prepare(result) || !accu_overlap_sp_claim(result))
        return;
    accu_on_cleanup(restore_short_sp);
    if (!accu_rsp_dma_work_prepare(accu_dmem_read_begin, accu_dmem_read_end - accu_dmem_read_begin)) {
        accu_skip(result, 3);
        return;
    }
    *(volatile uint32_t *)0xa430000c = 2;
    dma_barrier();
    memset(dmem_read_runs, 0, DMEM_READ_VISITS * sizeof *dmem_read_runs);
    uint32_t failure = 0;
    for (unsigned v = 0; v < DMEM_READ_VISITS; ++v) {
        dmem_read_visits = v + 1;
        for (unsigned i = 0; i < DMEM_READ_PHASES * DMEM_READ_ARMS; ++i) {
            const unsigned j = v & 1 ? DMEM_READ_PHASES * DMEM_READ_ARMS - i - 1 : i;
            const unsigned phase = j / DMEM_READ_ARMS, arm = j % DMEM_READ_ARMS;
            struct dmem_read_run *const r = &dmem_read_runs[v][phase][arm];
            if (!measure_dmem_read(r, arm, phase)) {
                failure |= r->failed << (arm * 8);
                goto done;
            }
            score_dmem_read(r, arm, phase);
            failure |= r->failed << (arm * 8);
        }
    }
done:
    accu_exact_scored(result, failure, DMEM_READ_WAIT * UINT32_C(0x01010101));
}

__attribute__((cold)) static void emit_dmem_read(struct text_chunk *chunk, rdp_text_line emit)
{
    for (unsigned v = 0; v < dmem_read_visits; ++v)
        for (unsigned p = 0; p < DMEM_READ_PHASES; ++p)
            for (unsigned a = 0; a < DMEM_READ_ARMS; ++a) {
                const struct dmem_read_run *const r = &dmem_read_runs[v][p][a];
                if (!r->first)
                    continue;
                emit(chunk, "ACCU64/1 SPDMEMREAD %u %u %u %u %u %u %u %u %u %u %u %02x\n",
                     RSP_DMEM_READ_ID, v, p, a, dmem_read_checkpoints[p], r->release.lo, r->release.hi,
                     r->read.lo, r->read.hi, r->remaining, r->returned_ip2, r->failed);
                emit(chunk, "ACCU64/1 SPDMEMSTATE %u %u %u %u %u %03x %u %u %03x %u %u %03x %02x %02x\n",
                     v, p, a, r->before.ticks.lo, r->before.ticks.hi, r->before.status, r->after.ticks.lo,
                     r->after.ticks.hi, r->after.status, r->irq.lo, r->irq.hi, r->status, r->raw, r->ack);
                emit(chunk, "ACCU64/1 SPDMEMEND %u %u %u %06x %06x %03x %04x %06x %08x %08x\n",
                     v, p, a, r->first, r->second, r->pc, r->mem, r->dram, r->len[0], r->len[1]);
                for (unsigned b = 0; b < a && r->read.hi; ++b) {
                    const struct dmem_read_run *const control = &dmem_read_runs[v][p][b];
                    if (control->read.hi) {
                        const int32_t delta = (int32_t)((r->read.hi - r->read.lo) -
                                                       (control->read.hi - control->read.lo));
                        emit(chunk, "ACCU64/1 SPDMEMDELTA %u %u %u %u %+d\n", v, p, a, b, delta);
                    }
                }
            }
}

enum { FETCH_DRAW, FETCH_NOP, FETCH_WORKLOADS };
enum {
    FETCH_LEARNED = 4,
    FETCH_Z_OFF_ACTIVE, FETCH_Z_OFF_SHAM,
    FETCH_RUNS, FETCH_VISITS = 2, FETCH_COHORTS = 2 * FETCH_VISITS,
};
enum { FETCH_FIRST, FETCH_MID, FETCH_LAST, FETCH_AT_DP, FETCH_DRAIN, FETCH_SP_SAMPLES };
enum {
    FETCH_BURST = RDP_MAPPED_NOP_BYTES, FETCH_OFFERS = 1 + SHORT_SP_GROUPS, FETCH_STEP = 8192,
    FETCH_MATCH_SLACK = 128, FETCH_OPENING_SAMPLES = RDP_FETCH_OPENING_SAMPLES,
};

enum {
    FETCH_PAIR_STATE = 1u << 8, FETCH_OPENING_SCORE = 1u << 9,
    FETCH_CURSOR_SCORE = 1u << 10, FETCH_CURRENT_SCORE = 1u << 11,
    FETCH_DP_SCORE = 1u << 12, FETCH_TAIL_SCORE = 1u << 13,
    FETCH_LATE_RELEASE_SCORE = 1u << 14, FETCH_Z_SCORE = 1u << 15,
};

struct fetch_dma_run {
    struct trial stream;
    struct bracket release;
    uint32_t cursor_hi[FETCH_OFFERS], opening_hi[FETCH_OPENING_SAMPLES];
    struct sample opening[FETCH_OPENING_SAMPLES];
    struct row_progress sp[FETCH_SP_SAMPLES];
    uint32_t source, origin, horizontal, beam[2], command_hash, pc, raw_sp, ack_sp, len[2];
};
typedef struct fetch_dma_run fetch_trials[FETCH_COHORTS * FETCH_RUNS];
#define fetch_work (*(fetch_trials *)ACCU_SCRATCH(matched_fetch_work))
_Static_assert(sizeof fetch_work <= ACCU_matched_fetch_work_BYTES, "Matched fetch trace capacity");
static struct fetch_dma_run (*fetch_runs)[FETCH_RUNS];
static unsigned fetch_cohorts;
static unsigned fetch_cursor_retries;
_Static_assert(FETCH_COHORTS * (FETCH_LEARNED + 1) + 2 * FETCH_VISITS <= FETCH_COHORTS * FETCH_RUNS,
               "Visible cursor repeats fit the inactive fetch scratch rows");

static struct fetch_dma_run *fetch_cursor_retry(unsigned visit)
{
    return fetch_work + FETCH_COHORTS * (FETCH_LEARNED + 1) + 2 * (visit - FETCH_VISITS);
}

enum rdp_fetch_mode accu_rdp_fetch_mode;
static enum rdp_fetch_mode recorded_fetch_mode;

struct late_sp_release {
    uint32_t epoch;
    struct bracket before, after;
    uint32_t mi_before, mi_after;
    struct row_progress held;
    uint32_t released;
};
static struct late_sp_release retirement_release[FETCH_COHORTS][4];
#define release_work (*(__typeof__(retirement_release) *)ACCU_SCRATCH(matched_fetch_release))
_Static_assert(sizeof release_work <= ACCU_matched_fetch_release_BYTES, "Matched fetch release trace capacity");

static unsigned fetch_run_count(enum rdp_fetch_mode mode)
{
    return mode == RDP_FETCH_LATE_SP_Z ? FETCH_RUNS : FETCH_LEARNED + 1;
}

static bool fetch_without_depth_write(void)
{
    /* The third qword in the authored draw prologue is SetOtherModes. */
    uint32_t *const modes = area(COMMANDS) + FETCH_BURST / 4 + 4;
    if (modes[0] != 0xef882c3fu || modes[1] != 0x00552078u)
        return false;
    modes[1] &= ~0x20u; /* Keep Z_COMPARE and all image-read state. */
    data_cache_hit_writeback(modes, 2 * sizeof *modes);
    return true;
}

static struct late_sp_release *fetch_release(enum rdp_fetch_mode mode, struct late_sp_release *release, unsigned arm)
{
    if (mode == RDP_FETCH_DEFAULT)
        return NULL;
    if (arm < 2)
        return &release[arm];
    if (arm >= FETCH_Z_OFF_ACTIVE)
        return &release[2 + arm - FETCH_Z_OFF_ACTIVE];
    return NULL;
}

static void build_fetch_dma_list(uint32_t ends[OFFERS], bool nops, bool reverse)
{
    build_group_list(ends, false, ORIGINAL, SHORT_SP_GROUPS, reverse);
    uint32_t *const base = area(COMMANDS);
    const uint32_t bytes = ends[SHORT_SP_GROUPS + 1] - bus(base);
    /* Leave the opening PipeSync and only FullSync in both lists. */
    memmove(base + 2 + FETCH_BURST / 4, base + 2, bytes - 8);
    memset(base + 2, 0, nops ? FETCH_BURST + bytes - 16 : FETCH_BURST);
    for (unsigned i = 0; i <= SHORT_SP_GROUPS + 1; ++i)
        ends[i] += FETCH_BURST;
    data_cache_hit_writeback(base, bytes + FETCH_BURST);

    _Static_assert(FETCH_BURST + 48 + SHORT_SP_GROUPS *
                       (5 * 8 + GROUP_DRAWS * TRIANGLE_WORDS * 4) <= TEXTURE - COMMANDS,
                   "Matched command lists must fit before the texture");
}

static inline void fetch_dma_cursor(struct sample *s, uint32_t *cursor_hi, uint32_t start)
{
    s->ticks.lo = TICKS_READ() - start;
    s->current = dpc[DPC_CURRENT];
    *cursor_hi = TICKS_READ() - start;
    s->end = dpc[DPC_END];
    s->status = dpc[DPC_STATUS];
    s->mi = *mi_interrupt;
    s->ticks.hi = TICKS_READ() - start;
}

static struct sample fetch_stamp_sample(const struct rdp_fetch_stamp *stamp)
{
    return (struct sample){{stamp->lo, stamp->hi}, stamp->end, stamp->current, stamp->status, stamp->mi};
}

static void finish_fetch_dma(struct trial *r, uint32_t start, uint32_t end,
                             uint32_t write_lo, const struct sample *after, uint32_t cursor_hi)
{
    struct bracket fetched = after->current == end
        ? (struct bracket){write_lo, cursor_hi} : (struct bracket){after->ticks.lo, 0};
    struct bracket dp = after->mi & MI_DP
        ? (struct bracket){write_lo, after->ticks.hi} : (struct bracket){after->ticks.lo, 0};
    do {
        if (!fetched.hi) {
            const uint32_t before = TICKS_READ() - start;
            if (dpc[DPC_CURRENT] == end)
                fetched.hi = TICKS_READ() - start;
            else
                fetched.lo = before;
        }
        if (!dp.hi) {
            const uint32_t before = TICKS_READ() - start;
            if (*mi_interrupt & MI_DP)
                dp.hi = TICKS_READ() - start;
            else
                dp.lo = before;
        }
    } while ((!fetched.hi || !dp.hi) && TICKS_READ() - start < END_LIMIT);
    r->fetched = fetched;
    r->dp = dp;
    r->terminal = observe(start);
    if (dp.hi) {
        *mi_mode = CLEAR_DP;
        dma_barrier();
    }
    r->ack = *mi_interrupt;
}

_Static_assert(sizeof(struct row_progress) == sizeof(((struct rdp_fetch_offer *)0)->sp_progress) &&
               offsetof(struct row_progress, remaining) == 8 &&
               offsetof(struct row_progress, status) == 12 &&
               offsetof(struct row_progress, mem) == 16 &&
               offsetof(struct row_progress, dram) == 20,
               "RDP final-offer SP progress layout");

static void fetch_dma_offers(struct fetch_dma_run *run, const struct fetch_dma_run *learned,
                             const uint32_t ends[OFFERS], uint32_t start, bool finish_on_end)
{
    struct trial *const r = &run->stream;
    const bool copied_completion = recorded_fetch_mode == RDP_FETCH_DEFAULT;
    for (unsigned i = 0; i < FETCH_OFFERS; ++i) {
        const bool last = i == FETCH_OFFERS - 1;
        struct offer *const o = &r->offers[r->count++];
        const uint32_t target = learned ? learned->stream.offers[i].write.lo : SHORT_SP_FIRST + i * FETCH_STEP;
        const uint32_t end = i ? ends[i + last] : r->from + 8 + FETCH_BURST;
        if (!i || i == FETCH_OFFERS / 2 || (last && !copied_completion)) {
            /* Active SP reads can overrun an END deadline if they share
             * the DPC pre-offer sampling window. The matched first offer
             * also warms the installed sampler after this SP snapshot. */
            const uint32_t lead = !i && finish_on_end ? 3 * PRE_OFFER : 2 * PRE_OFFER;
            wait_until(start, target - lead);
            sample_short_row(&run->sp[!i ? FETCH_FIRST : last ? FETCH_LAST : FETCH_MID], start);
        }
        uint32_t write_lo, write_hi, cursor_hi;
        struct sample before, after;
        if (!i) {
            rdp_fetch_opening_fn *const opening = (void *)ACCU_SCRATCH(matched_fetch_code);
            struct rdp_fetch_opening *const result = (void *)ACCU_SCRATCH(matched_fetch_sample);
            opening(start, target, end, result);
            write_lo = result->write_lo;
            write_hi = result->write_hi;
            before = fetch_stamp_sample(&result->stamp[0]);
            after = fetch_stamp_sample(&result->stamp[1]);
            cursor_hi = result->stamp[1].cursor_hi;
            for (unsigned k = 0; k < FETCH_OPENING_SAMPLES; ++k) {
                const struct rdp_fetch_stamp *const stamp = &result->stamp[k + 2];
                struct sample *const s = &run->opening[k];
                *s = fetch_stamp_sample(stamp);
                run->opening_hi[k] = stamp->cursor_hi;
                if (s->end != end || s->current < after.current ||
                    s->current > end || (s->mi & MI_DP) || (s->status & FREEZE))
                    r->failed |= REGISTER_STATE;
            }
        } else if (last && copied_completion) {
            rdp_fetch_offer_fn *const offer = (void *)ACCU_SCRATCH(matched_fetch_offer_code);
            struct rdp_fetch_offer *const result = (void *)ACCU_SCRATCH(matched_fetch_sample);
            offer(start, target, end, result);
            write_lo = result->write_lo;
            write_hi = result->write_hi;
            before = fetch_stamp_sample(&result->before);
            after = fetch_stamp_sample(&result->after);
            cursor_hi = result->after.cursor_hi;
            r->fetched = (struct bracket){result->fetched_lo, result->fetched_hi};
            r->dp = (struct bracket){result->dp_lo, result->dp_hi};
            r->terminal = fetch_stamp_sample(&result->terminal);
            r->ack = result->ack;
        } else {
            wait_until(start, target - PRE_OFFER);
            before = observe(start);
            /* Keep trace stores out of the interval immediately before END. */
            wait_until(start, target);
            write_lo = TICKS_READ() - start;
            dpc[DPC_END] = end;
            dma_barrier();
            write_hi = TICKS_READ() - start;
            fetch_dma_cursor(&after, &cursor_hi, start);
        }

        if (!copied_completion && last && finish_on_end)
            finish_fetch_dma(r, start, end, write_lo, &after, cursor_hi);

        o->target = target;
        o->end = end;
        o->write = (struct bracket){write_lo, write_hi};
        o->before = before;
        o->after = after;
        run->cursor_hi[i] = cursor_hi;

        if (o->write.lo - o->target > (learned ? FETCH_MATCH_SLACK : ROW_ACTIVE_JITTER))
            r->failed |= SCHEDULE;
        if (o->after.end != o->end || o->after.current < r->from || o->after.current > o->end ||
            (o->before.mi & MI_DP) || (!last && (o->after.mi & MI_DP)) ||
            ((o->before.status | o->after.status) & FREEZE))
            r->failed |= REGISTER_STATE;
        r->backlogged += o->after.current < o->end;
    }
}

static bool release_after_fetch(struct fetch_dma_run *run, struct late_sp_release *release,
                                uint32_t start, bool requested)
{
    struct trial *const r = &run->stream;
    r->fetched.lo = r->dp.lo = r->offers[r->count - 1].write.lo;
    do {
        const uint32_t now = TICKS_READ() - start;
        if (dpc[DPC_CURRENT] == r->end) {
            r->fetched.hi = TICKS_READ() - start;
            break;
        }
        r->fetched.lo = now;
    } while (TICKS_READ() - start < END_LIMIT);

    release->epoch = start;
    sample_short_row(&release->held, start);
    release->before.lo = TICKS_READ() - start;
    release->mi_before = *mi_interrupt;
    release->before.hi = TICKS_READ() - start;
    const bool running = requested && r->fetched.hi && !(release->mi_before & MI_DP);
    run->release.lo = TICKS_READ() - start;
    *sp_status = running ? SP_WSTATUS_CLEAR_HALT : SP_WSTATUS_SET_HALT;
    dma_barrier();
    run->release.hi = TICKS_READ() - start;
    release->after.lo = TICKS_READ() - start;
    release->mi_after = *mi_interrupt;
    release->after.hi = TICKS_READ() - start;
    release->released = running;

    if (release->mi_before & MI_DP) {
        r->dp.hi = release->before.hi;
    } else if (release->mi_after & MI_DP) {
        r->dp = (struct bracket){release->before.lo, release->after.hi};
    } else {
        r->dp.lo = release->after.lo;
        while (TICKS_READ() - start < END_LIMIT) {
            const uint32_t now = TICKS_READ() - start;
            if (*mi_interrupt & MI_DP) {
                r->dp.hi = TICKS_READ() - start;
                break;
            }
            r->dp.lo = now;
        }
    }
    r->terminal = observe(start);
    if (r->dp.hi) {
        *mi_mode = CLEAR_DP;
        dma_barrier();
    }
    r->ack = *mi_interrupt;
    if ((release->held.status & 15u) != 1 || release->held.remaining != ROW_ROUNDS)
        r->failed |= SHORT_SP_PAYLOAD;
    return running;
}

static bool finish_fetch_dma_sp(struct fetch_dma_run *run, volatile const uint32_t *ram,
                                uint32_t start, bool running, bool late)
{
    if (running)
        while ((*sp_status & SHORT_SP_HALTED) != SP_STATUS_HALTED && TICKS_READ() - start < END_LIMIT) {}
    sample_short_row(&run->sp[FETCH_DRAIN], start);
    const struct row_progress *const done = &run->sp[FETCH_DRAIN];
    run->pc = *short_sp_pc;
    run->raw_sp = *mi_interrupt;
    run->len[0] = short_sp_regs[2];
    run->len[1] = short_sp_regs[3];
    *sp_status = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    dma_barrier();
    run->ack_sp = *mi_interrupt;

    if (recorded_fetch_mode == RDP_FETCH_DEFAULT) {
        const struct rdp_fetch_offer *const offer = (void *)ACCU_SCRATCH(matched_fetch_sample);
        memcpy(&run->sp[FETCH_LAST], offer->sp_progress, sizeof run->sp[FETCH_LAST]);
    }

    bool valid = short_row_payload(ram, ROW_READ, running) && !(run->ack_sp & SHORT_SP_INTERRUPT);
    for (unsigned i = 0; i < FETCH_DRAIN; ++i)
        valid &= running && !late ? !(run->sp[i].status & 3u) && run->sp[i].remaining <= ROW_ROUNDS
                 : running && i == FETCH_AT_DP ? run->sp[i].remaining <= ROW_ROUNDS
                 : (run->sp[i].status & 15u) == 1 && run->sp[i].remaining == ROW_ROUNDS;
    if (running)
        valid &= (late || (run->sp[FETCH_FIRST].remaining > run->sp[FETCH_MID].remaining &&
                 run->sp[FETCH_MID].remaining > run->sp[FETCH_LAST].remaining &&
                 run->sp[FETCH_LAST].remaining >= run->sp[FETCH_AT_DP].remaining &&
                 run->sp[FETCH_AT_DP].remaining)) && !done->remaining &&
                 (done->status & 15u) == 3 && (run->raw_sp & SHORT_SP_INTERRUPT) &&
                 run->pc == RSP_STARTUP_IMEM + 4 * (accu_short_row_end - accu_short_row_begin) &&
                 done->mem == RSP_STARTUP_DATA + row_bytes[ROW_READ] &&
                 done->dram[0] == run->source + row_bytes[ROW_READ] && done->dram[1] == done->dram[0] &&
                 run->len[0] == 0xff8 && run->len[1] == 0xff8;
    else
        valid &= done->remaining == ROW_ROUNDS && (done->status & 15u) == 1 &&
                 !(run->raw_sp & SHORT_SP_INTERRUPT);
    if (!valid)
        run->stream.failed |= SHORT_SP_PAYLOAD;
    return (done->status & SHORT_SP_HALTED) == SP_STATUS_HALTED;
}

/* Preserve the qualified instruction layout within the fetch block. */
__attribute__((aligned(128)))
static bool measure_fetch_dma(struct fetch_dma_run *run, const struct fetch_dma_run *learned,
                              unsigned arm, bool reverse, struct late_sp_release *late)
{
    struct trial *const r = &run->stream;
    r->arm = arm;
    if (!prime()) {
        r->failed |= SETUP;
        return false;
    }
    const bool nops = arm / 2 == FETCH_NOP;
    const bool z_off = arm >= FETCH_Z_OFF_ACTIVE;
    const bool running = z_off ? arm == FETCH_Z_OFF_ACTIVE : !(arm & 1);
    const uint32_t start_sp = running && !late ? SP_WSTATUS_CLEAR_HALT : SP_WSTATUS_SET_HALT;
    uint32_t ends[OFFERS];
    build_fetch_dma_list(ends, nops, reverse);
    if (z_off && !fetch_without_depth_write()) {
        r->failed |= SETUP;
        return false;
    }
    r->from = bus(area(COMMANDS));
    r->end = ends[SHORT_SP_GROUPS + 1];
    run->command_hash = 2166136261u;
    for (const uint32_t *p = area(COMMANDS); bus(p) < r->end; ++p)
        run->command_hash = (run->command_hash ^ *p) * 16777619u;
    volatile uint32_t *const ram = UncachedAddr(area(RDP_MAPPED_SOURCE));
    run->source = bus(area(RDP_MAPPED_SOURCE));
    stage_short_row(ROW_READ, run->source, ram);

    r->sp = *sp_status;
    r->vi = vi[0];
    r->ai_len = ai[1];
    r->ai_status = ai[3];
    run->origin = vi[1];
    run->horizontal = vi[9];
    if (!short_row_wait_line(ROW_PHASE - 2) || !short_row_wait_line(ROW_PHASE)) {
        r->failed |= SETUP;
        return false;
    }
    dpc[DPC_START] = r->from;
    dma_barrier();
    inflight = true;
    const uint32_t start = TICKS_READ();
    run->beam[0] = vi[4];
    run->release.lo = TICKS_READ() - start;
    *sp_status = start_sp;
    dma_barrier();
    run->release.hi = TICKS_READ() - start;
    fetch_dma_offers(run, learned, ends, start, !late);
    bool released = running;
    if (late)
        released = release_after_fetch(run, late, start, running);
    run->beam[1] = vi[4];
    sample_short_row(&run->sp[FETCH_AT_DP], start);
    const struct sample *const s = &r->terminal;
    const bool complete = r->fetched.hi && r->dp.hi && s->end == r->end && s->current == r->end &&
        !(s->status & (DPC_BUSY | FREEZE)) && (s->mi & MI_DP) && !(r->ack & MI_DP);
    if (!complete)
        r->failed |= COMPLETION;
    inflight = !complete;
    const bool halted = finish_fetch_dma_sp(run, ram, start, released, late != NULL);
    if ((run->beam[0] & 0x3feu) != ROW_PHASE || r->ai_len || (r->ai_status & 0x80000000u))
        r->failed |= SETUP;
    if (complete) {
        const bool update_z = !nops && !z_off;
        check_surface_mode(r, nops, update_z);
        if (r->color_hash != (nops ? 0x9e4901c5u : 0x438d4965u) ||
            r->depth_hash != (update_z ? 0x16f0eec5u : 0x80a09dc5u))
            r->failed |= DRAW;
    }
    return complete && halted;
}

static uint32_t score_fetch_dma(enum rdp_fetch_mode mode);

static inline __attribute__((always_inline)) bool final_fetch_cursor_in_band(const struct sample *a,
                                                                          const struct sample *b,
                                                                          bool visible)
{
    const int32_t center = visible ? -1648 : -1488;
    const int32_t gap = (int32_t)(a->current - b->current);
    return gap >= center - 128 && gap <= center + 128;
}

_Static_assert(FETCH_OFFERS + 2 <= OFFERS, "Space for the first draw pair's final END");

__attribute__((cold, noinline, section(".text.accu64.after_timing.retry_fetch_cursor")))
static uint32_t retry_fetch_first_draw_pair(uint32_t origin)
{
    for (unsigned visit = 0; visit < FETCH_COHORTS; ++visit) {
        const bool visible = visit >= FETCH_VISITS, reverse = visit % FETCH_VISITS;
        struct fetch_dma_run *const runs = fetch_work + visit * fetch_run_count(RDP_FETCH_DEFAULT);
        struct fetch_dma_run *const learned = &runs[FETCH_LEARNED];
        struct offer *const a = &runs[0].stream.offers[FETCH_OFFERS - 1];
        struct offer *const b = &runs[1].stream.offers[FETCH_OFFERS - 1];
        if (final_fetch_cursor_in_band(&a->after, &b->after, visible))
            continue;

        /* At a command step the final END observer can arrive in a
         paired aperture that contains both cursor values. Replay at the
         same learned deadlines and keep the missed bracket as evidence. */
        const uint32_t active_step = a->after.current - a->before.current;
        const uint32_t idle_step = b->after.current - b->before.current;
        if (!final_fetch_cursor_in_band(&a->before, &b->before, visible) ||
            ((active_step == 0) == (idle_step == 0)) || active_step > TRIANGLE_WORDS * 4 || idle_step > TRIANGLE_WORDS * 4 ||
            a->after.ticks.lo > runs[1].cursor_hi[FETCH_OFFERS - 1] ||
            b->after.ticks.lo > runs[0].cursor_hi[FETCH_OFFERS - 1])
            return FETCH_CURSOR_SCORE;
        if (!short_row_video(origin, visible))
            return SETUP;

        for (unsigned i = 0; i < 2; ++i) {
            const unsigned arm = reverse ? 1 - i : i;
            struct fetch_dma_run *const r = &runs[arm];
            struct offer *const first = &learned->stream.offers[FETCH_OFFERS + arm];
            *first = r->stream.offers[FETCH_OFFERS - 1];
            first->after.ticks.hi = r->cursor_hi[FETCH_OFFERS - 1];
            memset(r, 0, sizeof *r);
            const bool completed = measure_fetch_dma(r, learned, arm, reverse, NULL);
            if (r->stream.failed || !completed)
                return r->stream.failed | (completed ? 0 : COMPLETION);
        }
    }
    return score_fetch_dma(RDP_FETCH_DEFAULT);
}

__attribute__((cold, section(".text.accu64.after_timing.retain_fetch_dma")))
static void retain_fetch_dma(struct accu_result *result)
{
    (void)result;
    const unsigned count = fetch_run_count(recorded_fetch_mode);
    for (unsigned i = 0; i < fetch_cohorts; ++i)
        memcpy(fetch_runs[i], fetch_work + i * count, count * sizeof *fetch_work);
    for (unsigned i = FETCH_VISITS; i < FETCH_COHORTS; ++i)
        if (fetch_cursor_retries & (1u << i))
            memcpy(&fetch_runs[i][FETCH_Z_OFF_ACTIVE], fetch_cursor_retry(i), 2 * sizeof *fetch_work);
    if (recorded_fetch_mode != RDP_FETCH_DEFAULT) {
        memcpy(retirement_release, release_work, fetch_cohorts * sizeof *retirement_release);
        data_cache_hit_writeback(fetch_runs, fetch_cohorts * sizeof *fetch_runs);
        data_cache_hit_writeback(retirement_release, sizeof retirement_release);
        data_cache_hit_writeback(&fetch_runs, sizeof fetch_runs);
    }
}

__attribute__((cold)) static void matched_fetch_dma(struct accu_result *result)
{
    accu_timing_relative();
    const enum rdp_fetch_mode mode = accu_rdp_fetch_mode;
    recorded_fetch_mode = mode;
    fetch_cohorts = fetch_cursor_retries = 0;
    if (!idle(result))
        return;
    static __typeof__(*fetch_runs) layout[FETCH_COHORTS] ACCU_TRACE_LAYOUT;
    fetch_runs = accu_trace_work(&layout, sizeof layout);
    if (!prepare(result) || !accu_overlap_sp_claim(result))
        return;
    for (unsigned i = 0; i < 14; ++i)
        row_saved_vi[i] = vi[i];
    accu_on_cleanup(restore_short_rows);
    accu_after_cleanup(retain_fetch_dma);
    if (!accu_rsp_dma_work_prepare(accu_short_row_begin, accu_short_row_end - accu_short_row_begin)) {
        accu_skip(result, 3);
        return;
    }
    accu_install_code(ACCU_SCRATCH(matched_fetch_code), accu_rdp_fetch_opening, sizeof accu_rdp_fetch_opening);
    if (mode == RDP_FETCH_DEFAULT)
        accu_install_code(ACCU_SCRATCH(matched_fetch_offer_code), accu_rdp_fetch_offer, sizeof accu_rdp_fetch_offer);

    struct dmem_bw_video video;
    accu_dmem_bw_video(&video, true, false);
    const unsigned run_count = fetch_run_count(mode);
    uint32_t failed = 0;
    for (unsigned i = 0; i < FETCH_COHORTS; ++i) {
        const bool visible = i >= FETCH_VISITS, reverse = i % FETCH_VISITS;
        if (!reverse && !short_row_video(video.scanout, visible)) {
            failed |= SETUP;
            break;
        }
        struct fetch_dma_run *const runs = fetch_work + i * run_count;
        memset(runs, 0, run_count * sizeof *runs);
        ++fetch_cohorts;
        if (mode != RDP_FETCH_DEFAULT)
            memset(release_work[i], 0, sizeof release_work[i]);
        bool complete = measure_fetch_dma(&runs[FETCH_LEARNED], NULL, FETCH_LEARNED, reverse, NULL);
        failed |= runs[FETCH_LEARNED].stream.failed;
        if (!complete)
            break;
        /* Replay the learned END write times in every measured arm. */
        static const unsigned order[] = {0, 1, 2, 3, FETCH_Z_OFF_ACTIVE, FETCH_Z_OFF_SHAM};
        const unsigned arms = run_count - 1;
        for (unsigned j = 0; j < arms; ++j) {
            const unsigned arm = order[reverse ? arms - 1 - j : j];
            complete = measure_fetch_dma(&runs[arm], &runs[FETCH_LEARNED], arm, reverse,
                                         fetch_release(mode, release_work[i], arm));
            failed |= runs[arm].stream.failed;
            if (!complete)
                goto done;
        }
    }
done:
    if (!failed) {
        const struct accu_result timing = accu_timing_checkpoint();
        failed = score_fetch_dma(mode);
        if (mode == RDP_FETCH_DEFAULT && failed == FETCH_CURSOR_SCORE) {
            accu_timing_restore(timing);
            failed = retry_fetch_first_draw_pair(video.scanout);
        }
    }
    accu_exact_scored(result, failed,
                      FETCH_OPENING_SCORE | FETCH_CURSOR_SCORE | FETCH_CURRENT_SCORE | FETCH_DP_SCORE |
                          FETCH_TAIL_SCORE | FETCH_Z_SCORE);
}

static struct opaque_interval fetch_dma_elapsed(const struct trial *r, struct bracket edge)
{
    const struct bracket write = r->offers[FETCH_OFFERS - 1].write;
    return (struct opaque_interval){(int32_t)(edge.lo - write.hi), (int32_t)(edge.hi - write.lo)};
}

static struct opaque_interval fetch_dma_tail(const struct trial *r)
{
    return (struct opaque_interval){(int32_t)(r->dp.lo - r->fetched.hi),
                                    (int32_t)(r->dp.hi - r->fetched.lo)};
}

__attribute__((cold, noinline, section(".text.accu64.after_timing.emit_fetch_dma_run")))
static void emit_fetch_dma_run(unsigned id, unsigned index, const char *tag, const struct fetch_dma_run *r,
                               const struct late_sp_release *late, struct text_chunk *chunk, rdp_text_line emit)
{
    emit_trial(id, index, &r->stream, tag, chunk, emit);
    if (late) {
        const struct row_progress *const held = &late->held;
        emit(chunk, "ACCU64/1 RDPLATESP %u %u %u %u %02x %u %u %02x %u %u %u %u %03x\n",
             index, late->epoch, late->before.lo, late->before.hi, late->mi_before,
             late->after.lo, late->after.hi, late->mi_after, late->released,
             held->ticks.lo, held->ticks.hi, held->remaining, held->status);
    }
    emit(chunk, "ACCU64/1 %sENV %u %06x %06x %08x %03x %03x %u %u %08x %03x %02x %02x %08x %08x\n", tag,
         index, r->source, r->origin, r->horizontal, r->beam[0], r->beam[1],
         r->release.lo, r->release.hi, r->command_hash, r->pc, r->raw_sp, r->ack_sp, r->len[0], r->len[1]);
    for (unsigned k = 0; k < FETCH_SP_SAMPLES; ++k) {
        const struct row_progress *const s = &r->sp[k];
        emit(chunk, "ACCU64/1 %sSP %u %u %u %u %u %03x %04x %06x %06x\n", tag,
             index, k, s->ticks.lo, s->ticks.hi, s->remaining, s->status, s->mem, s->dram[0], s->dram[1]);
    }
    for (unsigned k = 0; k < FETCH_OPENING_SAMPLES; ++k) {
        const struct sample *const s = &r->opening[k];
        emit(chunk, "ACCU64/1 %sOPEN %u %u %u %u %u %06x %06x %03x %02x\n", tag,
             index, k, s->ticks.lo, r->opening_hi[k], s->ticks.hi,
             s->end, s->current, s->status, s->mi);
    }
    for (unsigned k = 0; k < r->stream.count; ++k)
        emit(chunk, "ACCU64/1 %sAP %u %u %u %u\n", tag,
             index, k, r->stream.offers[k].after.ticks.lo, r->cursor_hi[k]);
}

__attribute__((cold)) static void emit_fetch_dma(unsigned id, struct text_chunk *chunk, rdp_text_line emit)
{
    const enum rdp_fetch_mode mode = recorded_fetch_mode;
    const bool late_sp = mode != RDP_FETCH_DEFAULT;
    if (mode != accu_rdp_fetch_mode || id != (late_sp ? RDP_LATE_SP_ID : RDP_FETCH_DMA_ID))
        return;
    const char *tag = late_sp ? "RDPLATESPFETCH" : "RDPDMAFETCH";
    const unsigned run_count = fetch_run_count(mode);
    for (unsigned c = 0; c < fetch_cohorts; ++c) {
        const struct fetch_dma_run *const runs = fetch_runs[c];
        if (!late_sp)
            for (unsigned arm = 0; arm < 2; ++arm) {
                const struct offer *const first = &runs[FETCH_LEARNED].stream.offers[FETCH_OFFERS + arm];
                if (first->target)
                    emit(chunk, "ACCU64/1 RDPDMAFETCHRETRY %u %u %u %u %u %u %u %06x %u %u %06x\n",
                         c, arm, first->target, first->write.lo, first->write.hi,
                         first->before.ticks.lo, first->before.ticks.hi, first->before.current,
                         first->after.ticks.lo, first->after.ticks.hi, first->after.current);
            }
        for (unsigned arm = 0; arm < run_count; ++arm) {
            const struct fetch_dma_run *const r = &runs[arm];
            if (!r->stream.from)
                continue;
            const unsigned index = c * run_count + arm;
            emit_fetch_dma_run(id, index, tag, r, fetch_release(mode, retirement_release[c], arm), chunk, emit);
        }
        for (unsigned w = 0; w < FETCH_WORKLOADS; ++w) {
            const struct trial *const a = &runs[2 * w].stream, *const b = &runs[2 * w + 1].stream;
            if (!a->fetched.hi || !a->dp.hi || !b->fetched.hi || !b->dp.hi)
                continue;
            for (unsigned k = 0; k < FETCH_OFFERS; ++k) {
                const struct offer *const x = &a->offers[k], *const y = &b->offers[k];
                emit(chunk, "ACCU64/1 %sCURSOR %u %u %u %+d %+d\n", tag, c, w, k,
                     (int32_t)(x->before.current - y->before.current),
                     (int32_t)(x->after.current - y->after.current));
            }
            const struct opaque_interval fetch = opaque_difference(fetch_dma_elapsed(a, a->fetched),
                                                                   fetch_dma_elapsed(b, b->fetched));
            const struct opaque_interval dp = opaque_difference(fetch_dma_elapsed(a, a->dp),
                                                                fetch_dma_elapsed(b, b->dp));
            const struct opaque_interval tail = opaque_difference(fetch_dma_tail(a), fetch_dma_tail(b));
            emit(chunk, "ACCU64/1 %sDELTA %u %u %+d %+d %+d %+d %+d %+d\n", tag,
                 c, w, fetch.lo, fetch.hi, dp.lo, dp.hi, tail.lo, tail.hi);
        }
    }
    for (unsigned c = FETCH_VISITS; c < FETCH_COHORTS; ++c)
        if (fetch_cursor_retries & (1u << c))
            for (unsigned arm = 0; arm < 2; ++arm)
                emit_fetch_dma_run(id, c * 2 + arm, "RDPFETCHRETRY",
                                   &fetch_runs[c][FETCH_Z_OFF_ACTIVE + arm], NULL, chunk, emit);
}

__attribute__((cold, section(".text.accu64.after_timing.fetch_trace")))
void accu_rdp_fetch_trace_emit(unsigned id, struct text_chunk *chunk, rdp_vi_text_line emit)
{
    if (id != RDP_FETCH_DMA_ID || recorded_fetch_mode != RDP_FETCH_DEFAULT)
        return;

    const unsigned last = FETCH_OFFERS - 1;
    for (unsigned visit = 0; visit < fetch_cohorts; ++visit) {
        for (unsigned arm = 0; arm <= FETCH_LEARNED; ++arm) {
            const struct fetch_dma_run *const run = &fetch_runs[visit][arm];
            const struct trial *const stream = &run->stream;
            if (stream->count > last && run->cursor_hi[last]) {
                const struct offer *const offer = &stream->offers[last];
                emit(chunk, "ACCU64/1 RDPDMAFETCHLAST %u %u %u %06x %08x %03x %03x "
                     "%u %u %u %06x %06x %06x %06x %u %u %03x %02x %08x\n",
                     id, visit, arm, run->source, run->horizontal, run->beam[0], run->beam[1],
                     offer->target, offer->write.lo, offer->write.hi, offer->end, offer->after.end,
                     offer->before.current, offer->after.current, offer->after.ticks.lo,
                     run->cursor_hi[last], offer->after.status, offer->after.mi, stream->failed);
            }
            if (stream->from)
                emit(chunk, "ACCU64/1 RDPDMAFETCHCOMPLETE %u %u %u %u %u %u %u %u %06x %03x %02x %08x\n",
                     id, visit, arm, stream->count, stream->fetched.lo, stream->fetched.hi,
                     stream->dp.lo, stream->dp.hi, stream->terminal.current,
                     stream->terminal.status, stream->terminal.mi, stream->failed);
        }
    }
}

static bool fetch_late_eligible(const struct fetch_dma_run *active,
                                const struct fetch_dma_run *sham,
                                const struct late_sp_release *release,
                                const struct late_sp_release *held)
{
    return release->released && !held->released &&
           !((release->mi_before | release->mi_after | held->mi_before | held->mi_after) & MI_DP) &&
           active->sp[FETCH_AT_DP].remaining < ROW_ROUNDS &&
           active->sp[FETCH_AT_DP].ticks.lo >= active->stream.dp.hi &&
           sham->sp[FETCH_AT_DP].ticks.lo >= sham->stream.dp.hi;
}

/* Preserve the original bands on both the first and phase-repeated pair. */
static inline __attribute__((always_inline))
uint32_t score_fetch_pair(const struct fetch_dma_run *a, const struct fetch_dma_run *b,
                          bool visible, unsigned arm)
{
    static const struct opaque_interval opening[2][FETCH_OPENING_SAMPLES] = {
        {{-800, -550}, {-1050, -800}}, {{-850, -450}, {-1250, -950}},
    };
    static const struct opaque_interval timing[2][FETCH_WORKLOADS][3] = {
        {{{140000, 155000}, {150000, 167000}, {8500, 12000}},
         {{250, 650}, {250, 650}, {-250, 250}}},
        {{{205000, 235000}, {220000, 249000}, {12000, 18000}},
         {{425, 875}, {425, 850}, {-250, 250}}},
    };
    uint32_t failed = 0;
    for (unsigned i = 0; i < FETCH_OPENING_SAMPLES; ++i) {
        const int32_t gap = (int32_t)(a->opening[i].current - b->opening[i].current);
        if (opaque_outside((struct opaque_interval){gap, gap}, opening[visible][i].lo, opening[visible][i].hi))
            failed |= FETCH_OPENING_SCORE;
    }
    const struct trial *const x = &a->stream, *const y = &b->stream;
    const struct opaque_interval actual[] = {
        opaque_difference(fetch_dma_elapsed(x, x->fetched), fetch_dma_elapsed(y, y->fetched)),
        opaque_difference(fetch_dma_elapsed(x, x->dp), fetch_dma_elapsed(y, y->dp)),
        opaque_difference(fetch_dma_tail(x), fetch_dma_tail(y)),
    };
    for (unsigned i = 0; i < sizeof actual / sizeof *actual; ++i)
        if (opaque_outside(actual[i], timing[visible][arm][i].lo, timing[visible][arm][i].hi))
            failed |= FETCH_CURRENT_SCORE << i;
    return failed;
}

static inline __attribute__((always_inline)) bool fetch_cursor_in_band(const struct fetch_dma_run *pair, bool visible)
{
    const unsigned last = FETCH_OFFERS - 1;
    const int32_t gap = (int32_t)(pair[0].stream.offers[last].after.current -
                                  pair[1].stream.offers[last].after.current);
    const int32_t center = visible ? -1648 : -1488;
    return center - 128 <= gap && gap <= center + 128;
}

static inline __attribute__((always_inline)) bool fetch_cursor_overlap(const struct fetch_dma_run *pair)
{
    const unsigned last = FETCH_OFFERS - 1;
    const struct offer *const a = &pair[0].stream.offers[last], *const b = &pair[1].stream.offers[last];
    const uint32_t a_lo = a->after.ticks.lo - a->write.hi, a_hi = pair[0].cursor_hi[last] - a->write.lo;
    const uint32_t b_lo = b->after.ticks.lo - b->write.hi, b_hi = pair[1].cursor_hi[last] - b->write.lo;
    return a_lo <= b_hi && b_lo <= a_hi;
}

static inline __attribute__((always_inline)) bool fetch_cursor_edge(const struct fetch_dma_run *runs)
{
    const unsigned last = FETCH_OFFERS - 1;
    const struct offer *const a = &runs[0].stream.offers[last];
    const struct offer *const b = &runs[1].stream.offers[last];
    const uint32_t prior = runs[0].stream.offers[last - 1].after.current;
    const uint32_t idle_step = b->after.current - b->before.current;
    /* The previous active cut precedes the 160-byte step. The halted arm
       can advance by 80 or 160 bytes before its later cut. */
    return fetch_cursor_overlap(runs) &&
           (int32_t)(prior - b->after.current) == -1648 &&
           prior <= a->before.current && a->before.current <= a->after.current &&
           a->after.current - prior == 160 &&
           (idle_step == 0 || idle_step == 80 || idle_step == 160);
}

__attribute__((cold, noinline, section(".text.accu64.after_timing.retry_fetch_cursor")))
static uint32_t retry_fetch_cursor(unsigned visit, const struct fetch_dma_run *runs)
{
    struct fetch_dma_run *const pair = fetch_cursor_retry(visit);
    const struct fetch_dma_run *const learned = &runs[FETCH_LEARNED];
    const bool reverse = visit % FETCH_VISITS;
    fetch_cursor_retries |= 1u << visit;
    memset(pair, 0, 2 * sizeof *pair);
    uint32_t failed = 0;
    for (unsigned i = 0; i < 2; ++i) {
        const unsigned arm = i ^ reverse;
        const bool complete = measure_fetch_dma(&pair[arm], learned, arm, reverse, NULL);
        const struct fetch_dma_run *const r = &pair[arm];
        failed |= r->stream.failed;
        if (!complete)
            return failed | COMPLETION | FETCH_CURSOR_SCORE;
        if (r->stream.from != learned->stream.from || r->stream.end != learned->stream.end ||
            r->source != learned->source || r->origin != learned->origin ||
            r->horizontal != ROW_VISIBLE_H || r->stream.vi != ROW_VI_CONTROL ||
            r->command_hash != learned->command_hash)
            failed |= FETCH_PAIR_STATE;
    }
    return failed | score_fetch_pair(pair, pair + 1, true, FETCH_DRAW) |
           (fetch_cursor_overlap(pair) && fetch_cursor_in_band(pair, true) ? 0 : FETCH_CURSOR_SCORE);
}

__attribute__((cold, noinline, section(".text.accu64.after_timing.score_fetch_dma")))
static uint32_t score_fetch_dma(enum rdp_fetch_mode mode)
{
    if (fetch_cohorts != FETCH_COHORTS)
        return COMPLETION;
    uint32_t failed = 0;
    bool matched_z = false;
    const unsigned run_count = fetch_run_count(mode);
    for (unsigned visit = 0; visit < FETCH_COHORTS; ++visit) {
        const bool visible = visit >= FETCH_VISITS;
        const struct fetch_dma_run *const runs = fetch_work + visit * run_count;
        const struct fetch_dma_run *const learned = &runs[FETCH_LEARNED];
        for (unsigned i = 0; i < run_count; ++i) {
            const struct fetch_dma_run *const run = &runs[i];
            if (run->stream.count != FETCH_OFFERS || !run->stream.fetched.hi || !run->stream.dp.hi)
                return failed | COMPLETION;
            if (run->stream.from != learned->stream.from || run->stream.end != learned->stream.end ||
                run->source != learned->source || run->origin != learned->origin ||
                run->horizontal != (visible ? ROW_VISIBLE_H : 0) || run->stream.vi != ROW_VI_CONTROL)
                failed |= FETCH_PAIR_STATE;
        }
        if (runs[0].command_hash != learned->command_hash ||
            runs[1].command_hash != learned->command_hash ||
            runs[2].command_hash != runs[3].command_hash ||
            runs[2].command_hash == learned->command_hash)
            failed |= FETCH_PAIR_STATE;

        if (mode == RDP_FETCH_DEFAULT) {
            const uint32_t draw_fail = score_fetch_pair(&runs[0], &runs[1], visible, FETCH_DRAW);
            failed |= draw_fail | score_fetch_pair(&runs[2], &runs[3], visible, FETCH_NOP);
            /* The retake replaces only the draw cursor. The independently
               scored NOP pair still contributes its original verdict. */
            if (!fetch_cursor_in_band(runs, visible))
                failed |= visible && !draw_fail && fetch_cursor_edge(runs) ?
                          retry_fetch_cursor(visit, runs) : FETCH_CURSOR_SCORE;
            const struct fetch_dma_run *const selected =
                fetch_cursor_retries & (1u << visit) ? fetch_cursor_retry(visit) : runs;
            const unsigned last = FETCH_OFFERS - 1;
            const int32_t cursor_gap = (int32_t)(selected[0].stream.offers[last].after.current -
                                                 selected[1].stream.offers[last].after.current);
            const int32_t cursor_center = visible ? -1648 : -1488;
            accu_timing_in_range(cursor_gap, cursor_center - 128, cursor_center + 128);
            for (unsigned i = 2; i < FETCH_LEARNED; ++i)
                if (runs[i].opening[0].current <= runs[i].stream.from ||
                    runs[i].opening[0].current >= runs[i].stream.offers[0].end)
                    failed |= FETCH_OPENING_SCORE;
            continue;
        }
        const struct opaque_interval draw_tail =
            opaque_difference(fetch_dma_tail(&runs[0].stream), fetch_dma_tail(&runs[1].stream));
        const struct opaque_interval nop_tail =
            opaque_difference(fetch_dma_tail(&runs[2].stream), fetch_dma_tail(&runs[3].stream));
        const struct late_sp_release *const release = release_work[visit];
        const bool draw_eligible = fetch_late_eligible(runs, runs + 1, release, release + 1);
        if (!draw_eligible)
            failed |= FETCH_LATE_RELEASE_SCORE;
        const int visible_min = mode == RDP_FETCH_LATE_SP_Z ? 13250 : 13750;
        if (opaque_outside(draw_tail, visible ? visible_min : 9250, visible ? 16000 : 10000) ||
            opaque_outside(nop_tail, -600, 600) || nop_tail.lo > 0 || nop_tail.hi < 0)
            failed |= FETCH_TAIL_SCORE;
        if (mode != RDP_FETCH_LATE_SP_Z)
            continue;
        const struct fetch_dma_run *const active = &runs[FETCH_Z_OFF_ACTIVE];
        const struct fetch_dma_run *const sham = &runs[FETCH_Z_OFF_SHAM];
        if (active->command_hash != sham->command_hash ||
            active->command_hash == learned->command_hash || active->command_hash == runs[2].command_hash)
            failed |= FETCH_PAIR_STATE;
        bool cursors_match = true;
        for (unsigned i = 0; i < FETCH_OFFERS; ++i) {
            const struct offer *const a = &runs[0].stream.offers[i], *const b = &runs[1].stream.offers[i];
            const struct offer *const c = &active->stream.offers[i], *const d = &sham->stream.offers[i];
            cursors_match &= a->before.current == b->before.current && a->after.current == b->after.current &&
                             c->before.current == d->before.current && c->after.current == d->after.current;
        }
        if (!visible && cursors_match && draw_eligible && fetch_late_eligible(active, sham, release + 2, release + 3)) {
            matched_z = true;
            const struct opaque_interval off =
                opaque_difference(fetch_dma_tail(&active->stream), fetch_dma_tail(&sham->stream));
            if (opaque_outside(opaque_difference(draw_tail, off), 2400, 3500))
                failed |= FETCH_Z_SCORE;
        }
    }
    if (mode == RDP_FETCH_LATE_SP_Z && !matched_z)
        failed |= FETCH_Z_SCORE;
    return failed;
}

enum {
    OWNER_EARLY, OWNER_COMPLETED, OWNER_ARMS,
    OWNER_COMMANDS = COMMANDS + 0x3000, OWNER_MARKER = COMMANDS + 0x3800,
    OWNER_WORDS = 16, OWNER_SENTINEL = 0x11231123, OWNER_PAINT = 0x913f913f,
    OWNER_WATCH = 4096, OWNER_FETCH_FAIL = 128, OWNER_PAINT_FAIL = 256,
    OWNER_COMPLETED_AGE = 256, OWNER_COMPLETED_SLACK = 64,
    OWNER_PIPE_BUSY = 0x20, OWNER_FLAGS = DPC_BUSY | OWNER_PIPE_BUSY | FREEZE | 1,
};
enum { OWNER_OFFER, OWNER_ADVANCE, OWNER_END, OWNER_OLD_DP, OWNER_ACK, OWNER_NEW_DP, OWNER_SAMPLES };

struct owner_sample {
    struct bracket count;
    uint32_t mi_before, current, status, mi_after;
};
struct owner_paint_sample {
    struct owner_sample state;
    uint32_t pixel;
};
struct owner_run {
    uint32_t epoch, old_start, old_end, next_start, next_end, vi_control, horizontal, beam;
    uint32_t command_hash, accepted_start, accepted_end, offer_mi, second_mi, old_ack, new_ack;
    uint32_t before_sync_pixel, final_color, final_depth, marker_first, marker_last, marker_bad, guards[2];
    uint32_t failed;
    struct bracket offers[FETCH_OFFERS], old_fetch, offered, old_dp, second_offer, new_dp;
    struct owner_sample samples[OWNER_SAMPLES];
    struct owner_paint_sample first_paint, last_paint;
};
static struct owner_run owner_runs[FETCH_COHORTS][OWNER_ARMS];
static unsigned owner_visits;
static uint32_t owner_saved_vi[14];

static void restore_owner(void)
{
    accu_vi_stop_scanout();
    for (unsigned i = 1; i < 14; ++i)
        if (i != 4)
            vi[i] = owner_saved_vi[i];
    vi[0] = owner_saved_vi[0];
    dma_barrier();
    restore_extensions();
}

static volatile uint32_t *owner_marker(void)
{
    return UncachedAddr(area(OWNER_MARKER));
}

static void build_owner_successor(void)
{
    volatile uint32_t *const pixels = owner_marker();
    pixels[-1] = OWNER_SENTINEL;
    for (unsigned i = 0; i <= OWNER_WORDS; ++i)
        pixels[i] = OWNER_SENTINEL;
    uint32_t *const commands = area(OWNER_COMMANDS);
    uint32_t *p = commands;
    command(&p, 0xe7000000, 0);
    command(&p, 0xff10003f, bus(area(OWNER_MARKER)));
    command(&p, 0xef300000, 0);
    command(&p, 0xf7000000, OWNER_PAINT);
    command(&p, 0xf607c000, 0); /* First 32 RGBA16 pixels of a private 64-pixel row. */
    command(&p, 0xe9000000, 0); /* Offered only after acknowledging the old FullSync. */
    data_cache_hit_writeback(commands, (p - commands) * sizeof *commands);
    dma_barrier();
}

static struct owner_sample sample_owner(uint32_t epoch)
{
    struct owner_sample s;
    s.count.lo = TICKS_READ() - epoch;
    s.mi_before = *mi_interrupt;
    s.current = dpc[DPC_CURRENT];
    s.status = dpc[DPC_STATUS];
    s.mi_after = *mi_interrupt;
    s.count.hi = TICKS_READ() - epoch;
    return s;
}

static struct owner_paint_sample sample_owner_paint(uint32_t epoch, volatile const uint32_t *marker)
{
    struct owner_paint_sample sample;
    sample.state.count.lo = TICKS_READ() - epoch;
    sample.state.mi_before = *mi_interrupt;
    sample.state.current = dpc[DPC_CURRENT];
    sample.state.status = dpc[DPC_STATUS];
    sample.pixel = *marker;
    sample.state.mi_after = *mi_interrupt;
    sample.state.count.hi = TICKS_READ() - epoch;
    return sample;
}

static bool owner_pending(struct owner_sample s)
{
    return (s.mi_before | s.mi_after) & MI_DP;
}

static bool owner_cursor(uint32_t target, uint32_t epoch, struct bracket *edge)
{
    do {
        const uint32_t before = TICKS_READ() - epoch;
        if (dpc[DPC_CURRENT] == target) {
            edge->hi = TICKS_READ() - epoch;
            return true;
        }
        edge->lo = before;
    } while (TICKS_READ() - epoch < END_LIMIT);
    return false;
}

static bool owner_wait_dp(struct owner_run *r, bool old, bool watch_fetch)
{
    struct bracket *const edge = old ? &r->old_dp : &r->new_dp;
    do {
        const struct owner_sample s = sample_owner(r->epoch);
        if (owner_pending(s)) {
            r->samples[old ? OWNER_OLD_DP : OWNER_NEW_DP] = s;
            edge->hi = s.count.hi;
            if (!(s.mi_before & MI_DP))
                edge->lo = s.count.lo;
            return true;
        }
        edge->lo = s.count.lo;
        if (watch_fetch && s.current > r->next_start && s.current <= r->next_end) {
            if (!r->samples[OWNER_ADVANCE].count.hi)
                r->samples[OWNER_ADVANCE] = s;
            if (s.current == r->next_end && !r->samples[OWNER_END].count.hi)
                r->samples[OWNER_END] = s;
        }
    } while (TICKS_READ() - r->epoch < END_LIMIT);
    return false;
}

static void watch_owner_paint(struct owner_run *r, bool completed)
{
    const volatile uint32_t *const marker = owner_marker();
    struct owner_paint_sample sample = sample_owner_paint(r->epoch, marker);
    r->first_paint = sample;
    r->samples[OWNER_ACK] = sample.state;
    do {
        r->last_paint = sample;
        if (sample.state.current != r->next_end || owner_pending(sample.state) ||
            !!(sample.state.status & COMMAND_BUSY) == completed ||
            sample.pixel != (completed ? OWNER_PAINT : OWNER_SENTINEL)) {
            r->failed |= OWNER_PAINT_FAIL;
            break;
        }
        if (completed || sample.state.count.hi - r->first_paint.state.count.lo >= OWNER_WATCH)
            break;
        sample = sample_owner_paint(r->epoch, marker);
    } while (true);
    r->before_sync_pixel = sample.pixel;
}

static bool observe_owner(struct owner_run *r, bool completed)
{
    struct owner_sample *const offered = &r->samples[OWNER_OFFER];
    if (!owner_cursor(r->old_end, r->epoch, &r->old_fetch))
        return false;
    if (completed && !owner_wait_dp(r, true, false))
        return false;

    r->offered.lo = TICKS_READ() - r->epoch;
    r->offer_mi = *mi_interrupt;
    dpc[DPC_START] = r->next_start;
    dpc[DPC_END] = r->next_end;
    offered->mi_before = *mi_interrupt;
    r->offered.hi = TICKS_READ() - r->epoch;
    offered->count.lo = r->offered.hi;
    offered->current = dpc[DPC_CURRENT];
    offered->status = dpc[DPC_STATUS];
    r->accepted_start = dpc[DPC_START];
    r->accepted_end = dpc[DPC_END];
    offered->mi_after = *mi_interrupt;
    offered->count.hi = TICKS_READ() - r->epoch;

    if (r->accepted_start != r->next_start || r->accepted_end != r->next_end)
        r->failed |= SUCCESSOR_STATE;

    if (completed) {
        /* The first snapshot can catch the last word still being fetched.
         * Score the terminal cursor at a fixed age with old DP still held. */
        const uint32_t mask = START_VALID | END_VALID | DMA_BUSY | FREEZE | 1;
        wait_for_count(r->epoch, r->offered.hi + OWNER_COMPLETED_AGE);
        const struct owner_sample settled = sample_owner(r->epoch);
        r->samples[OWNER_END] = settled;
        if (!(r->offer_mi & offered->mi_before & offered->mi_after & settled.mi_before & settled.mi_after & MI_DP) ||
            offered->current < r->next_start || offered->current > r->next_end ||
            ((offered->status | settled.status) & mask) || settled.current != r->next_end ||
            settled.count.lo - r->offered.hi - OWNER_COMPLETED_AGE > OWNER_COMPLETED_SLACK)
            r->failed |= SUCCESSOR_STATE;
    } else {
        if (((r->offer_mi | offered->mi_before | offered->mi_after) & MI_DP) ||
            offered->current != r->next_start || (offered->status & OWNER_FLAGS) != 0x160)
            r->failed |= SUCCESSOR_STATE;
        if (!owner_wait_dp(r, true, true))
            return false;
        if (!r->samples[OWNER_END].count.hi)
            r->failed |= OWNER_FETCH_FAIL;
    }
    *mi_mode = CLEAR_DP;
    dma_barrier();
    r->old_ack = *mi_interrupt;
    if (r->old_ack & MI_DP)
        return false;

    watch_owner_paint(r, completed);
    struct bracket successor = {0};
    if (r->last_paint.state.current != r->next_end && !owner_cursor(r->next_end, r->epoch, &successor))
        return false;

    r->second_offer.lo = TICKS_READ() - r->epoch;
    r->second_mi = *mi_interrupt;
    if (r->second_mi & MI_DP)
        return false;
    dpc[DPC_END] = r->next_end + 8;
    dma_barrier();
    r->second_offer.hi = TICKS_READ() - r->epoch;
    r->new_dp.lo = r->second_offer.lo;
    if (!owner_wait_dp(r, false, false))
        return false;
    *mi_mode = CLEAR_DP;
    dma_barrier();
    r->new_ack = *mi_interrupt;
    return !(r->new_ack & MI_DP) && dpc[DPC_CURRENT] == r->next_end + 8 &&
           !(dpc[DPC_STATUS] & (DPC_BUSY | FREEZE));
}

static bool measure_terminal_owner(struct owner_run *r, bool completed, bool reverse)
{
    if (!prime()) {
        r->failed |= SETUP;
        return false;
    }
    uint32_t ends[OFFERS];
    build_fetch_dma_list(ends, false, reverse);
    build_owner_successor();
    r->old_start = bus(area(COMMANDS));
    r->old_end = ends[SHORT_SP_GROUPS + 1];
    r->next_start = bus(area(OWNER_COMMANDS));
    r->next_end = r->next_start + 40;
    r->command_hash = 2166136261u;
    for (const uint32_t *p = area(COMMANDS); bus(p) < r->old_end; ++p)
        r->command_hash = (r->command_hash ^ *p) * 16777619u;

    r->vi_control = vi[0];
    r->horizontal = vi[9];
    if (!short_row_wait_line(ROW_PHASE - 2) || !short_row_wait_line(ROW_PHASE)) {
        r->failed |= SETUP;
        return false;
    }
    dpc[DPC_START] = r->old_start;
    dma_barrier();
    inflight = true;
    r->epoch = TICKS_READ();
    r->beam = vi[4];
    if ((r->beam & 0x3feu) != ROW_PHASE)
        r->failed |= SETUP;
    for (unsigned i = 0; i < FETCH_OFFERS; ++i) {
        struct offer o = {
            .target = SHORT_SP_FIRST + i * FETCH_STEP,
            .end = i ? ends[i + (i + 1 == FETCH_OFFERS)] : r->old_start + 8 + FETCH_BURST,
        };
        offer_end(&o, r->epoch);
        r->offers[i] = o.write;
        if (o.write.lo - o.target > FETCH_MATCH_SLACK)
            r->failed |= SCHEDULE;
        if (o.after.end != o.end || (o.after.status & FREEZE) ||
            ((o.before.mi | (i + 1 == FETCH_OFFERS ? 0 : o.after.mi)) & MI_DP))
            r->failed |= REGISTER_STATE;
    }

    r->old_fetch.lo = r->old_dp.lo = r->offers[FETCH_OFFERS - 1].lo;
    if (!observe_owner(r, completed)) {
        r->failed |= COMPLETION;
        return false;
    }
    inflight = false;
    r->final_color = surface_hash(UncachedAddr(area(COLOR)));
    r->final_depth = surface_hash(UncachedAddr(area(DEPTH)));
    const volatile uint32_t *const pixels = owner_marker();
    r->marker_first = pixels[0];
    r->marker_last = pixels[OWNER_WORDS - 1];
    r->guards[0] = pixels[-1];
    r->guards[1] = pixels[OWNER_WORDS];
    for (unsigned i = 0; i < OWNER_WORDS; ++i)
        r->marker_bad += pixels[i] != OWNER_PAINT;
    if (r->final_color != 0x438d4965 || r->final_depth != 0x16f0eec5 || r->marker_bad)
        r->failed |= DRAW;
    if (r->guards[0] != OWNER_SENTINEL || r->guards[1] != OWNER_SENTINEL ||
        ((volatile const uint32_t *)UncachedAddr(area(COLOR)))[SURFACE_WORDS] != guard ||
        ((volatile const uint32_t *)UncachedAddr(area(DEPTH)))[SURFACE_WORDS] != guard)
        r->failed |= GUARDS;
    return true;
}

__attribute__((cold)) static void terminal_owner(struct accu_result *result)
{
    memset(owner_runs, 0, sizeof owner_runs);
    owner_visits = 0;
    if (!idle(result) || !prepare(result))
        return;
    for (unsigned i = 0; i < 14; ++i)
        owner_saved_vi[i] = vi[i];
    accu_on_cleanup(restore_owner);

    struct dmem_bw_video video;
    accu_dmem_bw_video(&video, true, false);
    uint32_t failed = 0;
    for (unsigned visit = 0; visit < FETCH_COHORTS; ++visit) {
        const bool visible = visit >= FETCH_VISITS, reverse = visit & 1;
        if (!reverse && !short_row_video(video.scanout, visible)) {
            failed |= SETUP;
            break;
        }
        ++owner_visits;
        for (unsigned pass = 0; pass < OWNER_ARMS; ++pass) {
            const unsigned arm = pass ^ reverse;
            struct owner_run *const r = &owner_runs[visit][arm];
            const bool complete = measure_terminal_owner(r, arm == OWNER_COMPLETED, reverse);
            failed |= r->failed;
            if (!complete)
                goto done;
        }
    }
done:
    data_cache_hit_writeback(owner_runs, sizeof owner_runs);
    data_cache_hit_writeback(&owner_visits, sizeof owner_visits);
    accu_exact(result, failed, 0);
}

__attribute__((cold)) static void emit_terminal_owner(struct text_chunk *chunk, rdp_text_line emit)
{
    for (unsigned visit = 0; visit < owner_visits; ++visit) {
        for (unsigned arm = 0; arm < OWNER_ARMS; ++arm) {
            const struct owner_run *const r = &owner_runs[visit][arm];
            if (!r->old_start)
                continue;
            const unsigned index = visit * OWNER_ARMS + arm;
            emit(chunk, "ACCU64/1 RDPOWNER %u %u %08x %06x %06x %06x %06x %08x %08x %08x %03x %06x %06x %02x %02x %02x %02x\n",
                 index, r->failed, r->epoch, r->old_start, r->old_end, r->next_start, r->next_end, r->command_hash,
                 r->vi_control, r->horizontal, r->beam, r->accepted_start, r->accepted_end,
                 r->offer_mi, r->second_mi, r->old_ack, r->new_ack);
            emit(chunk, "ACCU64/1 RDPOWNEREDGE %u %u %u %u %u %u %u %u %u %u %u\n",
                 index, r->old_fetch.lo, r->old_fetch.hi, r->offered.lo, r->offered.hi, r->old_dp.lo, r->old_dp.hi,
                 r->second_offer.lo, r->second_offer.hi, r->new_dp.lo, r->new_dp.hi);
            for (unsigned i = 0; i < FETCH_OFFERS; ++i)
                emit(chunk, "ACCU64/1 RDPOWNEREND %u %u %u %u\n", index, i, r->offers[i].lo, r->offers[i].hi);
            for (unsigned i = 0; i < OWNER_SAMPLES; ++i) {
                const struct owner_sample *const s = &r->samples[i];
                emit(chunk, "ACCU64/1 RDPOWNERSTATE %u %u %u %u %02x %06x %03x %02x\n",
                     index, i, s->count.lo, s->count.hi, s->mi_before, s->current, s->status, s->mi_after);
            }
            const struct owner_paint_sample *const samples[] = {&r->first_paint, &r->last_paint};
            for (unsigned i = 0; i < 2; ++i) {
                const struct owner_paint_sample *const sample = samples[i];
                const struct owner_sample *const s = &sample->state;
                emit(chunk, "ACCU64/1 RDPOWNERHOLD %u %u %u %u %02x %06x %03x %02x %08x\n",
                     index, i, s->count.lo, s->count.hi, s->mi_before, s->current, s->status, s->mi_after,
                     sample->pixel);
            }
            emit(chunk, "ACCU64/1 RDPOWNERPIXEL %u %08x %08x %08x %08x %08x %u %08x %08x\n",
                 index, r->before_sync_pixel, r->final_color, r->final_depth, r->marker_first, r->marker_last,
                 r->marker_bad, r->guards[0], r->guards[1]);
        }
    }
}

#include "rdp_owner_end.inc"

__attribute__((section(".text.accu64.after_scopes.final.3.medium_profile"), noipa))
#include "rdp_matched_placement.inc"
#include "rdp_sparse_writer.inc"

static void short_rows_profile(struct accu_result *result)
{
    const unsigned scope = accu_test_argument();
    if (scope == MEDIUM_ROW_SCOPE || scope == MEDIUM_CONTINUATION_SCOPE || scope == MEDIUM_PAIR_SCOPE) {
        row_count = 0;
        accu_rdp_medium_row(result, scope);
    } else {
        short_rows_matched_end(result);
    }
}

__attribute__((section(".text.accu64.after_scopes.final.24.medium_queue_select"), noipa))
static void short_rows_queue_dispatch(struct accu_result *result)
{
    const unsigned scope = accu_test_argument();
    if (scope == MEDIUM_QUEUE_SCOPE || scope == MEDIUM_QUEUE_TAIL_SCOPE) {
        row_count = 0;
        accu_rdp_medium_queue(result, scope);
    } else {
        short_rows_profile(result);
    }
}

__attribute__((section(".text.accu64.after_scopes.final.28.medium_third_select"), noipa))
static void short_rows_dispatch(struct accu_result *result)
{
    const unsigned scope = accu_test_argument();
    if (scope == SPARSE_WRITER_SCOPE) {
        row_count = 0;
        sparse_writer_scope(result);
    } else if (scope == MATCHED_PLACEMENT_SCOPE) {
        row_count = 0;
        matched_placement_scope(result);
    } else if (scope == MEDIUM_MIXED_SCOPE) {
        row_count = 0;
        accu_rdp_medium_mixed(result);
    } else if (scope == MEDIUM_QUEUE_LATCH_SCOPE) {
        row_count = 0;
        accu_rdp_medium_latch(result);
    } else if (scope == MEDIUM_QUEUE_THIRD_SCOPE) {
        row_count = 0;
        accu_rdp_medium_third(result);
    } else {
        short_rows_queue_dispatch(result);
    }
}

__attribute__((section(".text.accu64.after_scopes.final.50.dmem_grant_dispatch"), noipa))
static void dmem_read_dispatch(struct accu_result *result)
{
    if (accu_test_argument() == RSP_DMEM_GRANT_SCOPE) {
        dmem_read_visits = 0;
        accu_dmem_grant_sweep(result);
    } else {
        dmem_read_during_dma(result);
    }
}

static const struct accu_parameter_range ranges_1040[] = {
    {RSP_DMEM_GRANT_SCOPE, RSP_DMEM_GRANT_SCOPE, 1, "Local DMEM grant"},
};
static const struct accu_parameters parameters_1040 = {.ranges=ranges_1040, .range_count=1};
const struct accu_test_meta accu_meta_1040 = {.parameters=&parameters_1040};

ACCU_TEST_TABLE(accu_rdp_end_issue_tests) = {
    {RDP_TERMINAL_OWNER_ID, "rdp.pre-irq-terminal-ownership", terminal_owner_profile,
     .emit = accu_rdp_end_extensions_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1163},
    {RDP_END_ISSUE_ID, "rdp.end-offer-issue-timing", end_issue, .emit = accu_rdp_end_extensions_report, .flags = ACCU_TEST_QUIET},
    {RDP_SHORT_SP_ID, "rdp.short-sp-matched-end", short_sp_matched_end, .emit = accu_rdp_end_extensions_report, .flags = ACCU_TEST_QUIET},
    {RSP_DMA_512_ID, "rsp.dma.serial-512", short_dma_512, .emit = accu_rdp_end_extensions_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_CADENCE_TRACE, .meta = &accu_meta_1038},
    {RDP_RING_RESTART_ID, "rdp.drained-ring-restart", ring_restart, .emit = accu_rdp_end_extensions_report, .flags = ACCU_TEST_QUIET},
    {RSP_DMA_512_VIS_ID, "rsp.dma.rsp-busy-512 [ppm]", dma_visibility512, .emit = accu_rdp_end_extensions_report, .flags = ACCU_TEST_QUIET},
    {RDP_SHORT_ROWS_ID, "rdp.short-row-matched-end [ppm]", short_rows_dispatch, .emit = accu_rdp_end_extensions_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW, .meta = &accu_meta_1156},
    {MEDIUM_PREOFFER_ID, "rsp.dma.medium-preoffer-cursor", accu_rdp_medium_preoffer, .flags = ACCU_TEST_QUIET},
    {RDP_FETCH_DMA_ID, "rdp.dma-fetch-matched-end [ppm]", matched_fetch_dma, .emit = accu_rdp_end_extensions_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW | ACCU_TEST_RETAINED_TRACE, .meta = &accu_meta_1157},
    {RDP_LATE_SP_ID, "rdp.late-sp-retirement [ppm]", matched_fetch_dma, .emit = accu_rdp_end_extensions_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW, .meta = &accu_meta_1162},
    {RSP_DMEM_READ_ID, "rsp.dma.cpu-dmem-read-during-queue", dmem_read_dispatch,
     .emit = accu_rdp_end_extensions_report, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1040},
    {RDP_OPAQUE_CROSS_PLACEMENT_ID, "rdp.opaque-triangle-boundary-placement", accu_rdp_opaque_cross_placement,
     .emit = accu_rdp_report, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
    {RDP_SHADE_CARRYOVER_ID, "rdp.force-blend-memory-color", shade_carryover, .emit = accu_rdp_end_extensions_report, .flags = ACCU_TEST_QUIET},
    {0},
};

void accu_rdp_end_extensions_report(unsigned id, const struct accu_result *r, struct text_chunk *chunk, accu_text_line line)
{
    if (r->kind == ACCU_SKIPPED || r->kind == ACCU_PENDING)
        return;
    /* Retain the compact default-fetch trace used by optical Last/A-B views
       before the full USB diagnostics can fill an optical text packet. */
    if (id == RDP_FETCH_DMA_ID)
        accu_rdp_fetch_trace_emit(id, chunk, line);
    accu_rdp_end_extensions_emit(id, chunk, line);
}
