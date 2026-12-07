#include "layout.h"
#include <libdragon.h>
#include <stddef.h>
#include <usb.h>

enum {
    MAGIC = DCACHE_ZERO_MAGIC, VISITS = 4, MODES = 3, STATES = 2, GUARDS = 4,
    VI_REGS = 14, VI_CONTROL = 0x13016, H_VISIBLE = 0x006c02ec,
    BLANK = 0, VISIBLE, CLOSE,
    BAD_REGION = 1, BAD_DEVICE = 2, BAD_VIDEO = 4, BAD_EDGE = 8, BAD_DATA = 16,
};

static volatile uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const dp = (void *)0xa4100000u, *const sp = (void *)0xa4040010u;
static volatile const uint32_t *const mi = (void *)0xa4300008u, *const pi = (void *)0xa4600010u;
static volatile const uint32_t *const si = (void *)0xa4800018u;
static _Alignas(CACHE_BYTES) uint32_t victim[CACHE_BYTES / 4];
static _Alignas(CACHE_BYTES) struct {
    uint32_t pad[CACHE_BYTES / 4 - GUARDS];
    uint32_t before[GUARDS], data[STORE_BYTES / 4], after[GUARDS];
} memory;
static _Alignas(64) uint16_t framebuffer[320 * 240];

struct edge { uint32_t lo, hi, previous, current; };
struct work {
    struct edge launch;
    uint32_t start;
    struct edge crossing;
    uint32_t write_lo, write_hi, cursor, h_readback, line_after;
    uint32_t checkpoint[3], end, synced;
    uint32_t backing[3], drain_start, drain_end, drain_sync, victim_backing[2], next_h;
};
_Static_assert(offsetof(typeof(memory), data) == CACHE_BYTES, "Aligned cache-index geometry");
_Static_assert(sizeof(struct work) == WORK_BYTES &&
               offsetof(struct work, crossing) == CROSS_EDGE &&
               offsetof(struct work, checkpoint) == CHECKPOINTS &&
               offsetof(struct work, next_h) == NEXT_H, "Assembly report layout");

struct devices {
    uint32_t sp, dpc, start, end, current, clock, cmd_busy, pipe_busy, ai_len, ai_status, pi, si, mi;
};
struct trial {
    uint32_t failed, mode, dirty, mode_line, h_start, guards, fill_errors, victim_errors, h_end, vi_control;
    struct devices before, after;
    struct work work;
};
static _Alignas(16) struct {
    uint32_t magic, version, ready, failed, tv, complete, bytes, group, target, victim, screen, launch;
    uint32_t vi[VI_REGS];
    struct trial rows[VISITS][MODES][STATES];
} storage;
_Static_assert(sizeof(struct trial) == 256 && sizeof storage == 6248, "USB packet layout");

extern unsigned zero_vi_work(uint32_t *, uint32_t *, volatile struct work *, unsigned);

static void fence(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static void sample_devices(volatile struct devices *d)
{
    *d = (struct devices){
        *sp, dp[3], dp[0], dp[1], dp[2], dp[4], dp[5], dp[6], ai[1], ai[3], *pi, *si, *mi,
    };
}

static bool quiet(const volatile struct devices *d)
{
    return (d->sp & 0xd) == 1 && !(d->dpc & 0x742) && !d->ai_len &&
           !(d->ai_status & 0xc0000000u) && !((d->pi | d->si) & 3);
}

static bool drain_empty_ai(void)
{
    if (ai[1] || (ai[3] & 0x80000000u))
        return false;
    ai[4] = 1520;
    ai[2] = 1;
    const uint32_t begin = TICKS_READ();
    uint32_t idle = begin;
    do {
        uint32_t status = ai[3], len = ai[1], now = TICKS_READ();
        if (len || (status & 0xc0000000u))
            idle = now;
        else if (now - idle >= TICKS_FROM_MS(1)) {
            ai[2] = 0;
            ai[3] = 0;
            return true;
        }
    } while (TICKS_READ() - begin < TICKS_FROM_MS(10));
    ai[2] = 0;
    return false;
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

static bool configure_vi(volatile uint32_t trace[VI_REGS])
{
    const uint32_t registers[] = {
        VI_CONTROL, PhysicalAddr(framebuffer), 320, 1023, 0, 0x03e52239,
        525, 3093, 0x0c150c15, 0, 0x03ff0000, 0x000e0204, 512, 1024,
    };
    if ((vi[0] & 3) && vi[9] && !wait_line(2))
        return false;
    vi[0] = 0;
    for (unsigned i = 1; i < VI_REGS; ++i)
        if (i != 4)
            vi[i] = registers[i];
    vi[0] = VI_CONTROL;
    fence();
    if (!wait_line(2) || !wait_line(0))
        return false;
    vi[10] = 0x002501ff;
    fence();
    for (unsigned i = 0; i < VI_REGS; ++i)
        trace[i] = vi[i];
    return true;
}

static unsigned measure(volatile struct trial *r, unsigned mode, unsigned dirty)
{
    volatile uint32_t *const fill = UncachedAddr(memory.data), *const alias = UncachedAddr(victim);
    volatile uint32_t *const before = UncachedAddr(memory.before), *const after = UncachedAddr(memory.after);
    data_cache_hit_writeback_invalidate(memory.data, sizeof memory.data);
    data_cache_hit_writeback_invalidate(victim, sizeof victim);
    for (unsigned i = 0; i < STORE_BYTES / 4; ++i)
        fill[i] = OLD_FILL;
    for (unsigned i = 0; i < CACHE_BYTES / 4; ++i)
        alias[i] = OLD_VICTIM;
    for (unsigned i = 0; i < GUARDS; ++i) {
        before[i] = 0x523d6ac0u + i;
        after[i] = 0x4105f8b0u + i;
    }
    fence();
    r->mode = mode;
    r->dirty = dirty;
    r->work.next_h = mode == VISIBLE ? H_VISIBLE : 0;
    if (!wait_line(522))
        return BAD_VIDEO;
    r->mode_line = vi[4];
    vi[9] = mode == BLANK ? 0 : H_VISIBLE;
    fence();
    if (!wait_line(0) || !wait_line(522))
        return BAD_VIDEO;
    r->h_start = vi[9];
    r->vi_control = vi[0];
    if (r->h_start != (mode == BLANK ? 0 : H_VISIBLE) || r->vi_control != VI_CONTROL)
        return BAD_VIDEO;
    sample_devices(&r->before);
    if (!quiet(&r->before))
        return BAD_DEVICE;

    if (zero_vi_work(memory.data, victim, &r->work, dirty))
        return BAD_EDGE;
    r->h_end = vi[9];
    sample_devices(&r->after);
    unsigned failed = 0;
    if (!quiet(&r->after) || r->before.start != r->after.start ||
            r->before.end != r->after.end || r->before.current != r->after.current)
        failed |= BAD_DEVICE;
    if (!r->work.cursor)
        failed |= BAD_EDGE;
    if (r->h_end != r->work.next_h || r->work.h_readback != r->work.next_h)
        failed |= BAD_VIDEO;
    unsigned fill_errors = 0, victim_errors = 0, guards = 0;
    for (unsigned i = 0; i < STORE_BYTES / 4; ++i)
        fill_errors += fill[i] != 0;
    for (unsigned i = 0; i < CACHE_BYTES / 4; ++i)
        victim_errors += alias[i] != (i % (LINE_BYTES / 4) ? OLD_VICTIM : VICTIM_TAG);
    for (unsigned i = 0; i < GUARDS; ++i)
        guards += (before[i] != 0x523d6ac0u + i) + (after[i] != 0x4105f8b0u + i);
    r->fill_errors = fill_errors;
    r->victim_errors = victim_errors;
    r->guards = guards;
    const uint32_t expected_victim = dirty ? OLD_VICTIM : VICTIM_TAG;
    if (fill_errors || victim_errors || guards || r->work.backing[0] ||
            r->work.backing[1] != OLD_FILL || r->work.backing[2] != OLD_FILL ||
            r->work.victim_backing[0] != expected_victim || r->work.victim_backing[1] != expected_victim)
        failed |= BAD_DATA;
    return failed;
}

int main(void)
{
    data_cache_hit_writeback_invalidate(&storage, sizeof storage);
    volatile typeof(storage) *const r = UncachedAddr(&storage);
    r->magic = MAGIC;
    r->version = 1;
    r->tv = get_tv_type();
    r->bytes = STORE_BYTES;
    r->group = GROUP_BYTES;
    r->target = PhysicalAddr(memory.data);
    r->victim = PhysicalAddr(victim);
    r->screen = PhysicalAddr(framebuffer);
    r->launch = LAUNCH_LINE;
    if (r->tv == TV_NTSC) {
        disable_interrupts();
        uint32_t saved[VI_REGS];
        for (unsigned i = 0; i < VI_REGS; ++i)
            saved[i] = vi[i];
        volatile uint16_t *const scan = UncachedAddr(framebuffer);
        for (unsigned i = 0; i < 320 * 240; ++i)
            scan[i] = i / 320 & 16 ? 0x2151 : 0x39ad;
        fence();
        if (!drain_empty_ai())
            r->failed = BAD_DEVICE;
        else if (!configure_vi(r->vi))
            r->failed = BAD_VIDEO;
        else
            for (unsigned visit = 0; visit < VISITS && !r->failed; ++visit)
                for (unsigned m = 0; m < MODES && !r->failed; ++m)
                    for (unsigned d = 0; d < STATES && !r->failed; ++d) {
                        const unsigned mode = visit & 1 ? MODES - 1 - m : m;
                        const unsigned dirty = d ^ ((visit + mode) & 1);
                        volatile struct trial *const trial = &r->rows[visit][mode][dirty];
                        trial->failed = measure(trial, mode, dirty);
                        r->failed |= trial->failed;
                        r->complete += !trial->failed;
                    }
        if ((vi[0] & 3) && vi[9])
            (void)wait_line(2);
        vi[0] = 0;
        for (unsigned i = 1; i < VI_REGS; ++i)
            if (i != 4)
                vi[i] = saved[i];
        vi[0] = saved[0];
        fence();
        enable_interrupts();
    } else
        r->failed = BAD_REGION;
    r->ready = 1;
    fence();
    if (usb_initialize())
        usb_write(DATATYPE_RAWBINARY, &storage, sizeof storage);
    for (;;) {}
}
