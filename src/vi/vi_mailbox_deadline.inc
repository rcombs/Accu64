#define FIXTURE_BUFFER(name) ACCU_PROBE_BUFFER(name)
#define FIXTURE_CLEAR(name) ACCU_PROBE_CLEAR_BUFFERS(name)

#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include <rdk.h>
#include <stdint.h>

enum {
    VISITS = 3, SLOTS = 3, FIELDS = 3,
    WIDTH = 320, ROWS = 64, WALK_LINES = 2048, STEPS = 8192, CHUNK = 64,
    MI_SP = 1, MI_VI = 8, MI_DP = 0x20, VI_CONTROL = 0x13016,
};
enum { START, END, CURRENT, STATUS };
enum {
    BAD_SETUP = 1, BAD_TIMEOUT = 2, BAD_WORK = 4, BAD_DRAW = 8,
    BAD_MAILBOX = 16, BAD_PUBLICATION = 32, BAD_CURSOR = 64, BAD_IRQ = 128,
    BAD_TIMING = 256,
};
#define GUARD UINT32_C(0xa75819de)
#define COLOR UINT32_C(0x6be16be1)

#if defined(ACCU64_VI_PUBLICATION) || defined(ACCU64_VI_PREPOSTED)
#define ACCU64_HELD_GRAPHICS
#endif

#ifdef ACCU64_VI_DPC_PROGRESS
enum {
    MAGIC = 0x56445031, GRAPHICS_ARMS = 4, DRAW_SLOTS = 32,
    SHORT_PAD = 32, LONG_PAD = 4096, LIST_SETUP = 5, LIST_TAIL = 2,
    CURSOR_STEP = 512, MI_MASK_VI_DP = 0x880,
};
#define DRAW_COLOR UINT32_C(0xd20bd20b)
static const uint32_t work_offsets[SLOTS] = {420000, 420000, 420000};
static const uint32_t gfx_offsets[SLOTS] = {740000, 754000, 768000};
#elif defined(ACCU64_VI_PREPOSTED)
enum { MAGIC = 0x564d5131 };
static const uint32_t work_offsets[SLOTS] = {545000, 577000, 608000};
static const uint32_t gfx_offsets[SLOTS] = {240000, 240000, 240000};
static const uint32_t post_offsets[SLOTS] = {0, 775000, 789000};
#elif defined(ACCU64_VI_PUBLICATION)
enum { MAGIC = 0x564d5031, EARLY_HELD = 1 };
static const uint32_t work_offsets[SLOTS] = {420000, 440000, 460000};
/* The early pair uses the same producer at the same release deadline. */
static const uint32_t gfx_offsets[SLOTS] = {749000, 749000, 779000};
static const uint32_t held_post_offsets[SLOTS] = {788000, 794000, 800000};
#else
enum { MAGIC = 0x564d4431 };
static const uint32_t work_offsets[SLOTS] = {510000, 577000, 660000};
static const uint32_t gfx_offsets[SLOTS] = {749000, 770000, 776000};
#endif
#ifndef ACCU64_VI_DPC_PROGRESS
enum { GRAPHICS_ARMS = SLOTS };
#endif
static volatile uint32_t *const vi = (void *)0xa4400000u, *const dp = (void *)0xa4100000u;
static volatile uint32_t *const ai = (void *)0xa4500000u, *const mi_mode = (void *)0xa4300000u;
static volatile const uint32_t *const mi = (void *)0xa4300008u, *const pi = (void *)0xa4600010u;
static volatile const uint32_t *const si = (void *)0xa4800018u;
static volatile uint32_t *const sp = (void *)0xa4040010u, *const pc = (void *)0xa4080000u;
static volatile uint32_t *const dmem = (void *)0xa4000000u, *const imem = (void *)0xa4001000u;
extern const uint32_t mailbox_producer[], mailbox_producer_end[];

static _Alignas(8192) uint32_t walk[WALK_LINES][4] FIXTURE_BUFFER(PROBE_WORKSPACE);
static _Alignas(64) uint32_t image[WIDTH * ROWS / 2 + 16] FIXTURE_BUFFER(PROBE_WORKSPACE);
#ifdef ACCU64_VI_DPC_PROGRESS
static _Alignas(2048) uint64_t commands[LIST_SETUP + DRAW_SLOTS + LONG_PAD + LIST_TAIL] FIXTURE_BUFFER(PROBE_WORKSPACE);
#else
static _Alignas(16) uint32_t commands[14] FIXTURE_BUFFER(PROBE_WORKSPACE);
#endif

struct bracket { uint32_t lo, hi; };
struct irq {
    struct bracket raw;
    uint32_t mi, after_ack, status, cursor, end;
    struct bracket handler;
};
struct field {
    struct bracket raw, handler;
    uint32_t mi, after_ack, beam, before, after, posted, dropped;
};
#ifdef ACCU64_VI_DPC_PROGRESS
struct dpc_observation {
    struct bracket count;
    uint32_t mi_before, start, end, current, status, mi_after, beam;
};
struct cursor_observation {
    struct bracket count;
    uint32_t current;
};
#endif
struct trial {
    uint32_t failed, cpu_slot, gfx_slot, launch_beam, anchor;
    uint32_t work_ticks, steps, checksum, index, graphics_ready;
    struct bracket work, release, enter, received_dp, first, second;
    uint32_t taken[2], pixels[3], guard_errors;
    struct irq sp, dp;
    struct field fields[FIELDS];
#ifdef ACCU64_HELD_GRAPHICS
    struct bracket graphics_post;
    uint32_t second_waiting, second_owner, second_graphics_depth, second_dp_acked;
#elif defined(ACCU64_VI_DPC_PROGRESS)
    uint32_t offer_end, mi_mask, second_waiting, second_owner, second_graphics_depth;
    struct dpc_observation before_release, second_vi_dpc;
    struct cursor_observation last_unfetched, terminal;
#endif
#ifdef ACCU64_VI_PREPOSTED
    struct bracket launch, vi_post[FIELDS];
    uint32_t launch_previous, second_steps;
#endif
};
struct vi_mailbox_deadline_report {
    uint32_t magic, version, ready, failed, tv, complete;
    uint32_t walk, start, end, checksum, steps, visits, width, rows;
    uint32_t work_offsets[SLOTS], gfx_offsets[SLOTS];
#ifdef ACCU64_VI_PREPOSTED
    uint32_t post_offsets[SLOTS];
#endif
    struct trial trials[VISITS][SLOTS][GRAPHICS_ARMS];
};
#define report (*(struct vi_mailbox_deadline_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");
#ifdef ACCU64_VI_DPC_PROGRESS
_Static_assert(sizeof(struct trial) == 432 && sizeof report == 15632, "USB DPC progress report layout");
#elif defined(ACCU64_VI_PREPOSTED)
_Static_assert(sizeof(struct trial) == 380 && sizeof report == 10352, "USB preposted report layout");
#elif defined(ACCU64_VI_PUBLICATION)
_Static_assert(sizeof(struct trial) == 340 && sizeof report == 9260, "USB publication report layout");
#else
_Static_assert(sizeof(struct trial) == 316 && sizeof report == 8612, "USB report layout");
#endif

struct observer {
    uint32_t epoch, previous, vi_token, field_count;
    bool dp_token;
#ifdef ACCU64_HELD_GRAPHICS
    bool graphics_owner;
#elif defined(ACCU64_VI_DPC_PROGRESS)
    uint32_t next_cursor;
#endif
};

static void barrier(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static uint32_t now(const struct observer *o)
{
    return TICKS_READ() - o->epoch;
}

static bool wait_line(unsigned line)
{
    const uint32_t begin = TICKS_READ();
    do {
        if ((vi[4] & 0x3fe) == line)
            return true;
    } while (TICKS_READ() - begin < TICKS_FROM_MS(40));
    return false;
}

static bool quiet(void)
{
    if ((*sp & 0xf) != 1 || (dp[STATUS] & 0x742) || ((*pi | *si) & 3) ||
        ai[1] || (ai[3] & 0x80000000u))
        return false;
    /* Let a disabled zero-byte launch descriptor drain with silent AI. */
    ai[4] = 0x5f0;
    ai[2] = 1;
    const uint32_t start = TICKS_READ();
    while (ai[3] & 0xc0000000u) {
        if (TICKS_READ() - start >= TICKS_FROM_MS(10)) {
            ai[2] = 0;
            return false;
        }
    }
    ai[2] = 0;
    ai[3] = 0;
    return ai[1] == 0;
}

static void prepare(void)
{
    report.walk = PhysicalAddr(walk);
    report.start = PhysicalAddr(commands);
    report.end = report.start + sizeof commands;
    for (unsigned i = 0; i < WALK_LINES; ++i) {
        walk[i][0] = (i + 65) & (WALK_LINES - 1);
        walk[i][1] = (i ^ 0x5a3) * 17 + 3;
        report.checksum += walk[i][1] * (STEPS / WALK_LINES);
    }
#ifndef ACCU64_VI_DPC_PROGRESS
    const uint32_t list[] = {
        0xe7000000, 0,
        0xff100000 | (WIDTH - 1), PhysicalAddr(image + 8),
        0xed000000, (WIDTH * 4 << 12) | ROWS * 4,
        0xef300000, 0,
        0xf7000000, COLOR,
        0xf6000000 | ((WIDTH - 3) * 4 << 12) | ((ROWS - 1) * 4), 0,
        0xe9000000, 0,
    };

    memcpy(commands, list, sizeof commands);
    data_cache_hit_writeback(commands, sizeof commands);
#endif
    for (unsigned i = 0; i < (uintptr_t)(mailbox_producer_end - mailbox_producer); ++i)
        imem[i] = mailbox_producer[i];
    dmem[0] = report.start;
#ifndef ACCU64_VI_DPC_PROGRESS
    dmem[1] = report.end;
#endif
    dp[STATUS] = 0x15;
    barrier();
}

#ifdef ACCU64_VI_DPC_PROGRESS
static uint64_t command(uint32_t hi, uint32_t lo)
{
    return (uint64_t)hi << 32 | lo;
}

static void prepare_range(struct trial *r)
{
    const bool draw = r->gfx_slot & 1;
    const unsigned padding = (r->gfx_slot & 2) ? LONG_PAD : SHORT_PAD;
    unsigned n = 0;
    commands[n++] = command(0xe7000000, 0); /* PipeSync */
    commands[n++] = command(0xff100000 | (WIDTH - 1), PhysicalAddr(image + 8));
    commands[n++] = command(0xed000000, (WIDTH * 4 << 12) | ROWS * 4);
    commands[n++] = command(0xef300000, 0); /* Fill cycle, no Z or memory read */
    commands[n++] = command(0xf7000000, DRAW_COLOR);
    for (unsigned i = 0; i < DRAW_SLOTS; ++i)
        commands[n++] = draw ? command(0xf6000000 | (316 * 4 << 12) | 62 * 4, 0) : 0;
    /* The same final marker and FullSync follow the independently sized tail. */
    for (unsigned i = 0; i < padding; ++i)
        commands[n++] = 0;
    commands[n++] = command(0xf6000000 | (4 << 12) | 63 * 4, 63 * 4);
    commands[n++] = command(0xe9000000, 0);
    data_cache_hit_writeback(commands, n * sizeof *commands);
    r->offer_end = report.start + n * sizeof *commands;
    dmem[1] = r->offer_end;
}

static struct dpc_observation dpc_state(const struct observer *o)
{
    struct dpc_observation r;
    r.count.lo = now(o);
    r.mi_before = *mi;
    r.start = dp[START];
    r.end = dp[END];
    r.current = dp[CURRENT];
    r.status = dp[STATUS];
    r.mi_after = *mi;
    r.beam = vi[4];
    r.count.hi = now(o);
    return r;
}

static void observe_cursor(struct trial *r, struct observer *o)
{
    if (!r->sp.raw.hi || r->terminal.count.hi)
        return;
    const uint32_t tick = now(o);
    if (tick < o->next_cursor)
        return;
    struct cursor_observation cursor = {.count.lo = tick};
    cursor.current = dp[CURRENT];
    cursor.count.hi = now(o);
    o->next_cursor = tick + CURSOR_STEP;

    if (cursor.current == r->offer_end)
        r->terminal = cursor;
    else
        r->last_unfetched = cursor;
}
#endif

#ifdef ACCU64_HELD_GRAPHICS
static void publish_graphics(struct trial *r, struct observer *o)
{
    if (!o->graphics_owner || !r->dp.handler.hi || !r->sp.handler.hi)
        return;
    const uint32_t tick = now(o);
#ifdef ACCU64_VI_PREPOSTED
    if (tick - r->anchor < post_offsets[r->gfx_slot])
        return;
#else
    if (r->gfx_slot == EARLY_HELD && tick - r->anchor < held_post_offsets[r->cpu_slot])
        return;
#endif
    r->graphics_post.lo = tick;
    o->dp_token = true;
    o->graphics_owner = false;
    r->graphics_post.hi = now(o);
}
#endif

static void observe(struct trial *r, struct observer *o)
{
    const uint32_t lower = now(o);
    const uint32_t raw_mi = *mi;
    const struct bracket raw = {o->previous, now(o)};
    o->previous = lower;
#ifdef ACCU64_VI_DPC_PROGRESS
    if ((raw_mi & MI_VI) && o->field_count == 1) {
        r->second_vi_dpc = dpc_state(o);
        r->second_graphics_depth = o->dp_token;
        r->second_waiting = r->enter.hi && !r->received_dp.hi && !o->dp_token;
        r->second_owner = r->release.hi && !r->dp.handler.hi;
    }
#endif
    if ((raw_mi & MI_SP) && !r->sp.raw.hi) {
        r->sp.raw = raw;
        r->sp.mi = raw_mi;
        r->sp.handler.lo = now(o);
        r->sp.status = *sp;
        r->sp.cursor = *pc;
        r->sp.end = dp[END];
        *sp = SP_WSTATUS_CLEAR_INTR;
        barrier();
        r->sp.after_ack = *mi;
        r->sp.handler.hi = now(o);
    }

    if ((raw_mi & MI_DP) && !r->dp.raw.hi) {
        r->dp.raw = raw;
        r->dp.mi = raw_mi;
        r->dp.handler.lo = now(o);
        r->dp.status = dp[STATUS];
        r->dp.cursor = dp[CURRENT];
        r->dp.end = dp[END];
        *mi_mode = 0x800;
        barrier();
        r->dp.after_ack = *mi;
#ifndef ACCU64_HELD_GRAPHICS
        o->dp_token = true;
#endif
        r->dp.handler.hi = now(o);
    }
#ifdef ACCU64_HELD_GRAPHICS
    publish_graphics(r, o);
#endif
    if ((raw_mi & MI_VI) && o->field_count < FIELDS) {
        struct field *const event = &r->fields[o->field_count++];
        event->raw = raw;
        event->mi = raw_mi;
        event->handler.lo = now(o);
        event->beam = vi[4];
        event->before = o->vi_token;
#ifdef ACCU64_HELD_GRAPHICS
        if (o->field_count == 2) {
            r->second_graphics_depth = o->dp_token;
            r->second_waiting = r->enter.hi && !r->received_dp.hi && !o->dp_token;
            r->second_owner = o->graphics_owner;
            r->second_dp_acked = r->dp.handler.hi && !(r->dp.after_ack & MI_DP);
#ifdef ACCU64_VI_PREPOSTED
            r->second_steps = r->steps;
#endif
        }
#endif
        vi[4] = 0;
        barrier();
        event->after_ack = *mi;
#ifdef ACCU64_VI_PREPOSTED
        struct bracket *post = &r->vi_post[o->field_count - 1];
        post->lo = now(o);
#endif
        if (o->vi_token)
            event->dropped = o->field_count;
        else
            o->vi_token = event->posted = o->field_count;
        event->after = o->vi_token;
#ifdef ACCU64_VI_PREPOSTED
        post->hi = now(o);
#endif
        event->handler.hi = now(o);
    }
#ifdef ACCU64_VI_DPC_PROGRESS
    observe_cursor(r, o);
#endif
}

static void idle(const struct observer *o)
{
    const uint32_t start = now(o);
    while (now(o) - start < 128) {}
}

static void release_rsp(struct trial *r, const struct observer *o)
{
    r->release.lo = now(o);
    *sp = SP_WSTATUS_CLEAR_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_SSTEP |
          SP_WSTATUS_SET_INTR_BREAK | SP_WSTATUS_CLEAR_SIG2;
    barrier();
    r->release.hi = now(o);
}

__attribute__((noinline)) static void work_chunk(struct trial *r, const struct observer *o)
{
    const uint32_t before = now(o);
    if (!r->steps)
        r->work.lo = before;
    unsigned at = r->index;
    uint32_t sum = r->checksum;
    const volatile uint32_t (*const nodes)[4] = walk;
    for (unsigned i = 0; i < CHUNK; ++i) {
        sum += nodes[at][1];
        at = nodes[at][0];
    }

    const uint32_t after = now(o);
    r->work_ticks += after - before;
    r->work.hi = after;
    r->index = at;
    r->checksum = sum;
    r->steps += CHUNK;
}

static void take_vi(struct observer *o, struct bracket *time, uint32_t *token)
{
    time->lo = now(o);
    *token = o->vi_token;
    o->vi_token = 0;
    time->hi = now(o);
}

#ifdef ACCU64_VI_PREPOSTED
static bool align_launch(struct trial *r, struct observer *o)
{
    if (!wait_line(190))
        return false;
    o->epoch = TICKS_READ();
    uint32_t previous = vi[4], last = 0;
    while (now(o) < TICKS_FROM_MS(40)) {
        const uint32_t start = now(o);

        const uint32_t beam = vi[4];
        if ((previous & 0x3fe) == 190 && (beam & 0x3fe) == 192) {
            r->launch.lo = last;
            r->launch.hi = now(o);
            r->launch_previous = previous;
            r->launch_beam = beam;
            vi[4] = 0;
            barrier();
            o->previous = now(o);
            return true;
        }
        previous = beam;
        last = start;
    }
    return false;
}
#endif

/* Keep observing interrupts while the CPU walks memory and graphics work runs. A
 * raw retrace and the consumer taking a VI token are different events. Several
 * retraces can occur while the consumer is busy. */
static bool trial(struct trial *r)
{
    enum { IMAGE_WORDS = WIDTH * ROWS / 2 };
    volatile uint32_t *const f = UncachedAddr(image);
    for (unsigned i = 0; i < 8; ++i)
        f[i] = f[8 + IMAGE_WORDS + i] = GUARD;
    f[8] = f[8 + (ROWS - 1) * (WIDTH / 2)] = 0;
    f[8 + IMAGE_WORDS - 1] = GUARD;
    data_cache_hit_writeback_invalidate(walk, sizeof walk);
#ifdef ACCU64_VI_DPC_PROGRESS
    prepare_range(r);
    r->mi_mask = *(volatile const uint32_t *)0xa430000cu;
#endif
    *pc = 0;
    *sp = SP_WSTATUS_CLEAR_INTR;
    barrier();
#ifdef ACCU64_VI_PREPOSTED
    struct observer o = {0};

    if (!align_launch(r, &o))
        return false;
#else
    if (!wait_line(190) || !wait_line(192))
        return false;
    vi[4] = 0;
    barrier();
    struct observer o = {.epoch = TICKS_READ()};
    r->launch_beam = vi[4];
#endif
    const uint32_t timeout = TICKS_FROM_MS(70);

    while (!o.vi_token && now(&o) < timeout) {
        observe(r, &o);
        idle(&o);
    }
    if (!o.vi_token)
        return false;

    /* The first observed VI request defines time zero for scheduling the
     * competing work. Leave its token pending until the consumer is ready. */
    r->anchor = r->fields[0].raw.hi;

#ifdef ACCU64_VI_DPC_PROGRESS
    const uint32_t release_at = gfx_offsets[r->cpu_slot];
#else
    const uint32_t release_at = gfx_offsets[r->gfx_slot];
#endif
    while (!(r->enter.hi && o.dp_token && r->sp.raw.hi) && now(&o) < timeout) {
        const uint32_t tick = now(&o) - r->anchor;
        if (!r->release.hi && tick >= release_at) {
#ifdef ACCU64_HELD_GRAPHICS
            o.graphics_owner = true;
#elif defined(ACCU64_VI_DPC_PROGRESS)
            r->before_release = dpc_state(&o);
#endif
            release_rsp(r, &o);
        }

        if (r->steps < STEPS && tick >= work_offsets[r->cpu_slot]) {
            work_chunk(r, &o);
            if (r->steps == STEPS) {
                r->enter.lo = now(&o);
                r->graphics_ready = o.dp_token;
                r->enter.hi = now(&o);
            }
        } else {
            idle(&o);
        }
        observe(r, &o);
    }

    if (!(r->enter.hi && o.dp_token && r->sp.raw.hi))
        return false;

    /* Drain DP first. The first VI token is whatever the mailbox holds at this
     * point. Emptying it forces the next take to wait for another publication. */
    r->received_dp.lo = now(&o);
    o.dp_token = false;
    r->received_dp.hi = now(&o);
    take_vi(&o, &r->first, &r->taken[0]);
    while (!o.vi_token && now(&o) < timeout) {
        observe(r, &o);
        idle(&o);
    }
    if (!o.vi_token)
        return false;
    take_vi(&o, &r->second, &r->taken[1]);

    /* Check the CPU walk and the draw independently of message order. A skipped
     * workload can make a late consumer appear to meet its deadline. */
    r->pixels[0] = f[8];
    r->pixels[1] = f[8 + (ROWS - 1) * (WIDTH / 2)];
    r->pixels[2] = f[8 + IMAGE_WORDS - 1];
    for (unsigned i = 0; i < 8; ++i)
        r->guard_errors += f[i] != GUARD || f[8 + IMAGE_WORDS + i] != GUARD;
    if (r->checksum != report.checksum || r->index || r->steps != STEPS)
        r->failed |= BAD_WORK;
#ifdef ACCU64_VI_DPC_PROGRESS
    const uint32_t first = (r->gfx_slot & 1) ? DRAW_COLOR : 0;

    if (r->guard_errors || r->pixels[0] != first || r->pixels[1] != DRAW_COLOR || r->pixels[2] != GUARD ||
        r->dp.cursor != r->offer_end || r->dp.end != r->offer_end || (r->dp.status & 0x742) ||
        (r->dp.after_ack & MI_DP) || (r->sp.status & 0x24f) != 0x243 || r->sp.cursor != 28 ||
        (r->sp.after_ack & MI_SP))
#else
    if (r->guard_errors || r->pixels[0] != COLOR || r->pixels[1] != COLOR || r->pixels[2] != GUARD ||
        r->dp.cursor != report.end || r->dp.end != report.end || (r->dp.status & 0x742) ||
        (r->dp.after_ack & MI_DP) || (r->sp.status & 0x24f) != 0x243 || r->sp.cursor != 28 ||
        (r->sp.after_ack & MI_SP))
#endif
        r->failed |= BAD_DRAW;
    return true;
}

static bool ordered(struct bracket a, struct bracket b)
{
    return a.lo && a.lo <= a.hi && a.hi <= b.lo && b.lo <= b.hi;
}

__attribute__((cold, noinline)) static unsigned score_trial(const struct trial *r)
{
    unsigned failed = 0;
    const struct field *const first = &r->fields[0], *const second = &r->fields[1];
#ifdef ACCU64_HELD_GRAPHICS
    const struct bracket post = r->graphics_post;
#else
    const struct bracket post = r->dp.handler;
#endif
#ifdef ACCU64_VI_DPC_PROGRESS
    const uint32_t end = r->offer_end, release_at = gfx_offsets[r->cpu_slot];
#else
    const uint32_t end = report.end, release_at = gfx_offsets[r->gfx_slot];
#endif
    const uint32_t work_at = work_offsets[r->cpu_slot];

    if (!r->work_ticks)
        failed |= BAD_WORK;
    if ((r->launch_beam & 0x3fe) != 192 || r->anchor != first->raw.hi)
        failed |= BAD_SETUP;
    if ((!accu_timing_at_least(r->work.lo - r->anchor, work_at) ||
         !accu_timing_at_most(r->work.lo - r->anchor, work_at + 4096) ||
         !accu_timing_at_least(r->release.lo - r->anchor, release_at) ||
         !accu_timing_at_most(r->release.lo - r->anchor, release_at + 4096) || !r->work_ticks ||
         !accu_timing_at_most(r->work_ticks, r->work.hi - r->work.lo)))
        failed |= BAD_TIMING;

    if (!(r->sp.mi & MI_SP) || !(r->dp.mi & MI_DP) || r->sp.end != end ||
        !ordered(r->sp.raw, r->sp.handler) || !ordered(r->dp.raw, r->dp.handler))
        failed |= BAD_IRQ;
    if (r->graphics_ready != (post.hi <= r->enter.lo) ||
        !ordered(r->work, r->enter) || !ordered(r->enter, r->received_dp) ||
        !ordered(post, r->received_dp) || !ordered(r->received_dp, r->first) ||
        !ordered(r->first, r->second))
        failed |= BAD_PUBLICATION;

    const bool late = second->handler.hi && second->handler.hi <= r->first.lo;
    for (unsigned i = 0; i < FIELDS; ++i) {
        const struct field *const f = &r->fields[i];
        const unsigned before = i == 1 && late ? 1 : 0;
        const unsigned posted = before || (i == 2 && !late) ? 0 : i + 1;
        if (f->before != before || f->posted != posted || f->after != (before ? before : posted) ||
            f->dropped != (before ? i + 1 : 0) || (!posted && !before && f->raw.hi))
            failed |= BAD_MAILBOX;
        if ((posted || before) && (!(f->mi & MI_VI) || (f->after_ack & MI_VI) || !ordered(f->raw, f->handler)))
            failed |= BAD_IRQ;

        if ((i && f->raw.hi &&
             (!accu_timing_at_least(f->raw.lo - r->fields[i - 1].raw.hi, 777000) ||
              !accu_timing_at_most(f->raw.hi - r->fields[i - 1].raw.lo, 790000))))
            failed |= BAD_TIMING;
    }
    const unsigned token = late ? 3 : 2;
    if (r->taken[0] != 1 || r->taken[1] != token || !ordered(first->handler, r->first) ||
        !ordered(r->fields[token - 1].handler, r->second) || (!late && !ordered(r->first, second->handler)))
        failed |= BAD_MAILBOX;

#ifdef ACCU64_VI_PUBLICATION
    const unsigned arm = r->gfx_slot;
    if (!ordered(r->dp.handler, post) || !ordered(r->sp.handler, post) ||
        !ordered(r->release, second->raw) || r->second_graphics_depth || r->second_dp_acked != (arm < 2))
        failed |= BAD_PUBLICATION;
    if (!arm) {
        if (late || r->second_waiting || r->second_owner || !ordered(r->first, second->raw))
            failed |= BAD_PUBLICATION;
    } else {
        if (!late || !r->second_waiting || !r->second_owner || !ordered(r->enter, second->handler) ||
            !ordered(second->handler, post))
            failed |= BAD_PUBLICATION;

        if (arm == EARLY_HELD) {
            const uint32_t target = held_post_offsets[r->cpu_slot];
            if (!ordered(r->dp.raw, second->raw) || !ordered(r->dp.handler, second->handler) ||
                (second->mi & MI_DP) || post.lo - r->anchor < target || post.lo - r->anchor > target + 1024)
                failed |= BAD_PUBLICATION;
        } else if (!ordered(second->handler, r->dp.raw)) {
            failed |= BAD_PUBLICATION;
        }
    }
#elif defined(ACCU64_VI_PREPOSTED)
    if ((r->launch_previous & 0x3fe) != 190)
        failed |= BAD_SETUP;

    if (!accu_timing_at_most(r->launch.lo, r->launch.hi) || !accu_timing_at_most(r->launch.hi, (first->raw.lo) - 1))
        failed |= BAD_TIMING;
    for (unsigned i = 0; i < FIELDS; ++i) {
        const struct field *const f = &r->fields[i];
        const struct bracket vi_post = r->vi_post[i];
        if (f->raw.hi ? vi_post.lo < f->handler.lo || vi_post.hi < vi_post.lo || vi_post.hi > f->handler.hi
                      : vi_post.lo || vi_post.hi)
            failed |= BAD_PUBLICATION;
    }

    const bool published = ordered(post, second->handler);
    const bool consumed = ordered(r->received_dp, second->handler);
    const bool waiting = ordered(r->enter, second->handler) && !published;
    if (!ordered(r->dp.handler, r->work) || !ordered(r->dp.handler, post) || !ordered(r->sp.handler, post) ||
        post.lo - r->anchor < post_offsets[r->gfx_slot] || (second->mi & MI_DP) ||
        r->second_owner != !published || r->second_graphics_depth != (published && !consumed) ||
        r->second_waiting != waiting || !r->second_dp_acked || r->second_steps > STEPS ||
        r->second_steps % CHUNK || (r->second_steps == STEPS) != ordered(r->work, second->handler))
        failed |= BAD_PUBLICATION;

    if (!r->gfx_slot ? !r->graphics_ready || !ordered(post, r->work) :
        r->gfx_slot == 1 ? !ordered(post, r->vi_post[1]) : !ordered(r->vi_post[1], post))
        failed |= BAD_PUBLICATION;
#elif defined(ACCU64_VI_DPC_PROGRESS)
    const struct dpc_observation *const before = &r->before_release, *const cut = &r->second_vi_dpc;
    if ((r->mi_mask & (MI_DP | MI_VI)) != (MI_DP | MI_VI) || !ordered(before->count, r->release) ||
        (before->status & 0x702) || ((before->mi_before | before->mi_after) & MI_DP) ||
        !ordered(second->raw, cut->count) || !ordered(cut->count, second->handler) ||
        !(cut->mi_before & MI_VI) || !(cut->mi_after & MI_VI) ||
        ((cut->mi_before & MI_DP) && !(cut->mi_after & MI_DP)) ||
        r->terminal.current != r->offer_end ||
        !ordered(r->sp.raw, r->terminal.count) ||
        (r->last_unfetched.count.hi && !ordered(r->last_unfetched.count, r->terminal.count)))
        failed |= BAD_CURSOR;
#endif
    return failed;
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    FIXTURE_CLEAR(PROBE_WORKSPACE);

    memset(&report, 0, sizeof report);
    static const uint32_t mode[] = {
        VI_CONTROL, 0, WIDTH, 2, 0, 0x03e52239, 525, 3093, 0x0c150c15, 0, 0x002501ff, 0x000e0204, 0x200, 0x400,
    };
    report.magic = MAGIC;
    report.version = 1;
    report.tv = get_tv_type();
    report.steps = STEPS;
    report.visits = VISITS;
    report.width = WIDTH;
    report.rows = ROWS;

    memcpy(report.work_offsets, work_offsets, sizeof work_offsets);
    memcpy(report.gfx_offsets, gfx_offsets, sizeof gfx_offsets);
#ifdef ACCU64_VI_PREPOSTED
    memcpy(report.post_offsets, post_offsets, sizeof post_offsets);
#endif
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (report.tv != TV_NTSC || !quiet()) {
        report.failed = BAD_SETUP;
    } else {
        prepare();
#ifdef ACCU64_VI_DPC_PROGRESS
        *(volatile uint32_t *)0xa430000cu = MI_MASK_VI_DP;
#endif
        vi[0] = 0;

        for (unsigned i = 1; i < sizeof mode / sizeof *mode; ++i)
            if (i != 4)
                vi[i] = mode[i];
        vi[1] = PhysicalAddr(image + 8);
        vi[0] = mode[0];
        barrier();
        if (!wait_line(2) || !wait_line(0) || !wait_line(2))
            report.failed = BAD_SETUP;
        for (unsigned v = 0; v < VISITS && !report.failed; ++v) {
            for (unsigned k = 0; k < SLOTS * GRAPHICS_ARMS && !report.failed; ++k) {
                const unsigned slot = v & 1 ? SLOTS * GRAPHICS_ARMS - 1 - k : k;
                const unsigned cpu = slot / GRAPHICS_ARMS, gfx = slot % GRAPHICS_ARMS;
                struct trial *const r = &report.trials[v][cpu][gfx];
                r->cpu_slot = cpu;
                r->gfx_slot = gfx;
                if (trial(r))
                    ++report.complete;
                else
                    r->failed |= BAD_TIMEOUT;
                report.failed |= r->failed;
            }
        }
    }
    vi[4] = 0;
    *sp = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_INTR_BREAK;
    *mi_mode = 0x800;
    barrier();

    if (!report.failed)
        for (unsigned v = 0; v < VISITS; ++v) {
            for (unsigned cpu = 0; cpu < SLOTS; ++cpu)
                for (unsigned gfx = 0; gfx < GRAPHICS_ARMS; ++gfx) {
                    struct trial *const r = &report.trials[v][cpu][gfx];
                    r->failed |= score_trial(r);
                    report.failed |= r->failed;
                }
#ifdef ACCU64_VI_PREPOSTED
            if (report.trials[v][0][0].taken[1] != 2 || report.trials[v][SLOTS - 1][0].taken[1] != 3 ||
                report.trials[v][0][1].taken[1] != 2 || report.trials[v][0][2].taken[1] != 3)
                report.failed |= BAD_PUBLICATION;
#endif
        }

    data_cache_hit_writeback(&report, sizeof report);
    report.ready = 1;
    data_cache_hit_writeback(&report, 16);
    data_cache_hit_writeback(&report, sizeof report);
    accu_probe_capture(PROBE_ID, &report, sizeof report);
    accu_exact_scored(result, report.failed, BAD_TIMING);
}
