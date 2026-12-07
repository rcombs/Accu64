#include <libdragon.h>
#include <stdint.h>
#include <usb.h>

enum {
    VISITS = 3, SLOTS = 3, FIELDS = 3,
    WIDTH = 320, ROWS = 64, WALK_LINES = 2048, STEPS = 8192, CHUNK = 64,
    MI_SP = 1, MI_VI = 8, MI_DP = 0x20, VI_CONTROL = 0x13016,
};
enum { START, END, CURRENT, STATUS };
enum { BAD_SETUP = 1, BAD_TIMEOUT = 2, BAD_WORK = 4, BAD_DRAW = 8 };
#define GUARD UINT32_C(0xa75819de)
#define COLOR UINT32_C(0x6be16be1)

#ifdef ACCU64_VI_PUBLICATION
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
static volatile uint32_t *const vi = (void *)0xa4400000u, *const dp = (void *)0xa4100000u;
static volatile uint32_t *const ai = (void *)0xa4500000u, *const mi_mode = (void *)0xa4300000u;
static volatile const uint32_t *const mi = (void *)0xa4300008u, *const pi = (void *)0xa4600010u;
static volatile const uint32_t *const si = (void *)0xa4800018u;
static volatile uint32_t *const sp = (void *)0xa4040010u, *const pc = (void *)0xa4080000u;
static volatile uint32_t *const dmem = (void *)0xa4000000u, *const imem = (void *)0xa4001000u;
extern const uint32_t mailbox_producer[], mailbox_producer_end[];

static _Alignas(8192) uint32_t walk[WALK_LINES][4];
static _Alignas(64) uint32_t image[WIDTH * ROWS / 2 + 16];
static _Alignas(16) uint32_t commands[14];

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
struct trial {
    uint32_t failed, cpu_slot, gfx_slot, launch_beam, anchor;
    uint32_t work_ticks, steps, checksum, index, graphics_ready;
    struct bracket work, release, enter, received_dp, first, second;
    uint32_t taken[2], pixels[3], guard_errors;
    struct irq sp, dp;
    struct field fields[FIELDS];
#ifdef ACCU64_VI_PUBLICATION
    struct bracket graphics_post;
    uint32_t second_waiting, second_owner, second_graphics_depth, second_dp_acked;
#endif
};
static _Alignas(16) struct {
    uint32_t magic, version, ready, failed, tv, complete;
    uint32_t walk, start, end, checksum, steps, visits, width, rows;
    uint32_t work_offsets[SLOTS], gfx_offsets[SLOTS];
    struct trial trials[VISITS][SLOTS][SLOTS];
} report;
#ifdef ACCU64_VI_PUBLICATION
_Static_assert(sizeof(struct trial) == 340 && sizeof report == 9260, "USB publication report layout");
#else
_Static_assert(sizeof(struct trial) == 316 && sizeof report == 8612, "USB report layout");
#endif

struct observer {
    uint32_t epoch, previous, vi_token, field_count;
    bool dp_token;
#ifdef ACCU64_VI_PUBLICATION
    bool graphics_owner;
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
    for (unsigned i = 0; i < (uintptr_t)(mailbox_producer_end - mailbox_producer); ++i)
        imem[i] = mailbox_producer[i];
    dmem[0] = report.start;
    dmem[1] = report.end;
    dp[STATUS] = 0x15;
    barrier();
}

#ifdef ACCU64_VI_PUBLICATION
static void publish_graphics(struct trial *r, struct observer *o)
{
    if (!o->graphics_owner || !r->dp.handler.hi || !r->sp.handler.hi)
        return;
    const uint32_t tick = now(o);
    if (r->gfx_slot == EARLY_HELD && tick - r->anchor < held_post_offsets[r->cpu_slot])
        return;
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
#ifndef ACCU64_VI_PUBLICATION
        o->dp_token = true;
#endif
        r->dp.handler.hi = now(o);
    }
#ifdef ACCU64_VI_PUBLICATION
    publish_graphics(r, o);
#endif
    if ((raw_mi & MI_VI) && o->field_count < FIELDS) {
        struct field *const event = &r->fields[o->field_count++];
        event->raw = raw;
        event->mi = raw_mi;
        event->handler.lo = now(o);
        event->beam = vi[4];
        event->before = o->vi_token;
#ifdef ACCU64_VI_PUBLICATION
        if (o->field_count == 2) {
            r->second_graphics_depth = o->dp_token;
            r->second_waiting = r->enter.hi && !r->received_dp.hi && !o->dp_token;
            r->second_owner = o->graphics_owner;
            r->second_dp_acked = r->dp.handler.hi && !(r->dp.after_ack & MI_DP);
        }
#endif
        vi[4] = 0;
        barrier();
        event->after_ack = *mi;
        if (o->vi_token)
            event->dropped = o->field_count;
        else
            o->vi_token = event->posted = o->field_count;
        event->after = o->vi_token;
        event->handler.hi = now(o);
    }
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

static bool trial(struct trial *r)
{
    enum { IMAGE_WORDS = WIDTH * ROWS / 2 };
    volatile uint32_t *const f = UncachedAddr(image);
    for (unsigned i = 0; i < 8; ++i)
        f[i] = f[8 + IMAGE_WORDS + i] = GUARD;
    f[8] = f[8 + (ROWS - 1) * (WIDTH / 2)] = 0;
    f[8 + IMAGE_WORDS - 1] = GUARD;
    data_cache_hit_writeback_invalidate(walk, sizeof walk);
    *pc = 0;
    *sp = SP_WSTATUS_CLEAR_INTR;
    barrier();
    if (!wait_line(190) || !wait_line(192))
        return false;
    vi[4] = 0;
    barrier();
    struct observer o = {.epoch = TICKS_READ()};
    r->launch_beam = vi[4];
    const uint32_t timeout = TICKS_FROM_MS(70);
    while (!o.vi_token && now(&o) < timeout) {
        observe(r, &o);
        idle(&o);
    }
    if (!o.vi_token)
        return false;
    r->anchor = r->fields[0].raw.hi;

    while (!(r->enter.hi && o.dp_token && r->sp.raw.hi) && now(&o) < timeout) {
        const uint32_t tick = now(&o) - r->anchor;
        if (!r->release.hi && tick >= gfx_offsets[r->gfx_slot]) {
#ifdef ACCU64_VI_PUBLICATION
            o.graphics_owner = true;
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

    r->pixels[0] = f[8];
    r->pixels[1] = f[8 + (ROWS - 1) * (WIDTH / 2)];
    r->pixels[2] = f[8 + IMAGE_WORDS - 1];
    for (unsigned i = 0; i < 8; ++i)
        r->guard_errors += f[i] != GUARD || f[8 + IMAGE_WORDS + i] != GUARD;
    if (r->checksum != report.checksum || r->index || r->steps != STEPS)
        r->failed |= BAD_WORK;
    if (r->guard_errors || r->pixels[0] != COLOR || r->pixels[1] != COLOR || r->pixels[2] != GUARD ||
        r->dp.cursor != report.end || r->dp.end != report.end || (r->dp.status & 0x742) ||
        (r->dp.after_ack & MI_DP) || (r->sp.status & 0x24f) != 0x243 || r->sp.cursor != 28 ||
        (r->sp.after_ack & MI_SP))
        r->failed |= BAD_DRAW;
    return true;
}

int main(void)
{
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
    disable_interrupts();
    if (report.tv != TV_NTSC || !quiet()) {
        report.failed = BAD_SETUP;
    } else {
        prepare();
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
            for (unsigned k = 0; k < SLOTS * SLOTS && !report.failed; ++k) {
                const unsigned slot = v & 1 ? SLOTS * SLOTS - 1 - k : k;
                const unsigned cpu = slot / SLOTS, gfx = slot % SLOTS;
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
    enable_interrupts();
    data_cache_hit_writeback(&report, sizeof report);
    report.ready = 1;
    data_cache_hit_writeback(&report, 16);
    if (usb_initialize())
        usb_write(DATATYPE_RAWBINARY, &report, sizeof report);
    for (;;) {}
}
