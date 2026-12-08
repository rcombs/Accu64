#define FIXTURE_BUFFER(name) ACCU_PROBE_BUFFER(name)
#define FIXTURE_CLEAR(name) ACCU_PROBE_CLEAR_BUFFERS(name)

#include "probe_devices.h"
#include "probe_capture.h"
#include "probe_timing.h"
#include "rdram_fixtures.h"

#include <libdragon.h>
#include <stdint.h>

enum {
    MAGIC = 0x52505731, VISITS = 4, MODES = 5,
    WIDTH = 256, HEIGHT = 192, OLD_X = 8, OLD_Y = 8, OLD_W = 232, OLD_H = 120,
    NEXT_X = 32, NEXT_Y = 144, NEXT_W = 88, NEXT_H = 32,
    TRI_WORDS = 28, PADDING = 128, GROUP_WORDS = 2 + TRI_WORDS + PADDING * 2,
    OLD_GROUPS = 12, NEXT_GROUPS = 5, OLD_WORDS = OLD_GROUPS * GROUP_WORDS,
    NEXT_WORDS = NEXT_GROUPS * GROUP_WORDS + 2, GUARDS = 16,
    GREY = 0x2223, RED = 0xf801, BLUE = 0x003f, FAR = 0xfffc, GUARD = 0x716d,
    MI_DP = 0x20, MI_SP = 1, PENDING = 0x600, DMA_BUSY = 0x100, BUSY = 0x740,
    FREEZE = 2, LIMIT = 2400000, STEP = 192, VI_REGS = 14,
};
enum { HELD_WRAP, HELD_LINEAR, DRAINED_WRAP, LIVE_WRAP, LIVE_LINEAR };
enum { START, END, CURRENT, STATUS };
enum { W_YIELD, W_FREEZE, W_OLD_START, W_OLD_END, W_RESUME, W_NEXT_START, W_NEXT_END, W_THAW, WRITES };
enum { ENTRY, PRE_OLD, POST_OLD, YIELDED, RESUMED, POST_START, POST_END, CUT, OPEN, SETTLED, POINTS };
enum { PENDING_CLEAR, ENTERED, FETCHED, IRQ, EVENTS };

static const unsigned deadlines[WRITES] = {1536, 384, 640, 896, 2432, 2816, 3072, 4096};
static volatile uint32_t *const dp = (void *)0xa4100000u, *const mi_mode = (void *)0xa4300000u;
static volatile uint32_t *const sp = (void *)0xa4040010u, *const pc = (void *)0xa4080000u;
static volatile uint32_t *const imem = (void *)0xa4001000u, *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const mi = (void *)0xa4300008u, *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const pi = (void *)0xa4600010u, *const si = (void *)0xa4800018u;

static _Alignas(2048) struct {
    /* Relocate the whole standalone layout by 0x180000 within device 0. */
    uint8_t pad[0x4800];
    _Alignas(2048) uint32_t lower[NEXT_WORDS];
    _Alignas(2048) uint32_t upper[OLD_WORDS + NEXT_WORDS];
    _Alignas(2048) uint32_t prime[64];
    _Alignas(64) uint16_t color[WIDTH * HEIGHT + GUARDS * 2];
    _Alignas(64) uint16_t depth[WIDTH * HEIGHT + GUARDS * 2];
} arena FIXTURE_BUFFER(PROBE_WORKSPACE);

struct bracket { uint32_t lo, hi; };
struct offer { struct bracket count; uint32_t address, value; };
struct state { struct bracket count; uint32_t start, end, current, status, mi, sp, beam; };
struct event { struct state last, first; };
struct trial {
    uint32_t mode, sequence, completed, sp_edges, sp_ack, dp_ack, old_hash, next_hash;
    uint32_t color_hash, depth_hash, color_errors, guards, old_end, next_start, next_end;
    uint32_t old_pixel, next_pixel, background;
    struct offer writes[WRITES];
    struct state state[POINTS];
    struct event event[EVENTS];
};
struct rdp_pending_wrap_report {
    uint32_t magic, version, ready, setup, tv, attempts, visits, modes;
    uint32_t old_start, lower, old_bytes, next_bytes, frame, depth, cleared_old, cleared_next;
    uint32_t entry_sp, entry_dp, entry_mi, entry_ai, entry_ai_len, entry_pi, entry_si, entry_vi;
    struct trial trial[VISITS][MODES];
};
#define report (*(struct rdp_pending_wrap_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");
_Static_assert(sizeof(struct state) == 36 && sizeof(struct trial) == 848, "USB trial layout");
_Static_assert(sizeof report == 17056, "USB packet layout");

enum { DCACHE_HALF = 0x1000, TRIAL_WORK_OFFSET = 0x4800 };
_Static_assert(ACCU_PROBE_PACKET_OFFSET % (2 * DCACHE_HALF) == 0 &&
               TRIAL_WORK_OFFSET % DCACHE_HALF == DCACHE_HALF / 2,
               "Trial work areas must be centered in their cache halves");
_Static_assert(sizeof report <= TRIAL_WORK_OFFSET &&
               TRIAL_WORK_OFFSET + DCACHE_HALF + sizeof(struct trial) <= ACCU_probe_packet_BYTES &&
               sizeof(struct trial) <= DCACHE_HALF / 4, "Trial work areas must fit after the packet");

static inline struct trial *trial_work(void)
{
    uintptr_t stack;
    __asm__ volatile("move %0,$sp" : "=r"(stack));
    /* The poll and its callees use less than 1 KiB below this stack
     * pointer. Use the middle of the opposite 4 KiB cache half. */
    const unsigned offset = TRIAL_WORK_OFFSET + ((stack & DCACHE_HALF) ? 0 : DCACHE_HALF);
    return (void *)(ACCU_SCRATCH(probe_packet) + offset);
}

static void sync_bus(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static void wait(uint32_t epoch, unsigned target)
{
    while (TICKS_READ() - epoch < target) {}
}

static uint32_t bus(const void *address)
{
    return PhysicalAddr(address);
}

static uint32_t hash(const volatile uint32_t *data, unsigned words)
{
    uint32_t result = 2166136261u;
    for (unsigned i = 0; i < words; ++i)
        result = (result ^ data[i]) * 16777619u;
    return result;
}

static void draw(uint32_t *out, unsigned x, unsigned y, unsigned width, unsigned rows,
                 bool blue, unsigned order)
{
    const unsigned bottom = (y + rows) * 4;
    const uint32_t words[TRI_WORDS] = {
        [0] = 0x0d800000 | bottom, [1] = (bottom << 16) | (y * 4),
        [2] = (x + width) << 16, [4] = x << 16, [6] = (x + width) << 16,
        [8] = blue ? 0 : 0x00ff0000,
        [9] = blue ? 0x00ff00ff : 0x000000ff,
        [24] = (0x5000 - order * 0x100u) << 16,
    };
    memcpy(out, words, sizeof words);
}

static void build(void)
{
    for (unsigned i = 0; i < OLD_GROUPS; ++i) {
        uint32_t *words = arena.upper + i * GROUP_WORDS;
        words[0] = 0xe7000000;
        draw(words + 2, OLD_X, OLD_Y, OLD_W, OLD_H, false, i);
    }
    for (unsigned i = 0; i < NEXT_GROUPS; ++i) {
        uint32_t *words = arena.lower + i * GROUP_WORDS;
        words[0] = 0xe7000000;
        draw(words + 2 + (i == NEXT_GROUPS - 1 ? PADDING * 2 : 0),
             NEXT_X, NEXT_Y, NEXT_W, NEXT_H, true, i);
    }
    arena.lower[NEXT_WORDS - 2] = 0xe9000000;
    memcpy(arena.upper + OLD_WORDS, arena.lower, sizeof arena.lower);
    data_cache_hit_writeback(arena.upper, sizeof arena.upper);
    data_cache_hit_writeback(arena.lower, sizeof arena.lower);
    report.cleared_old = hash(arena.upper, OLD_WORDS);
    report.cleared_next = hash(arena.lower, NEXT_WORDS);
}

static bool drain(uint32_t end)
{
    const uint32_t begin = TICKS_READ();
    do {
        if (*mi & MI_DP) {
            *mi_mode = 0x800;
            sync_bus();
            return !(*mi & MI_DP) && dp[CURRENT] == end && !(dp[STATUS] & (BUSY | FREEZE));
        }
    } while (TICKS_READ() - begin < LIMIT);
    return false;
}

static bool prime(void)
{
    const uint32_t extent = ((WIDTH - 1) * 4 << 12) | (HEIGHT - 1) * 4;
    const uint64_t shade = RDPQ_COMBINER_SHADE;
    const uint32_t commands[] = {
        0xe7000000, 0, 0xed000000, (WIDTH * 4 << 12) | HEIGHT * 4,
        0xef300000, 0, 0xff100000 | (WIDTH - 1), report.depth,
        0xf7000000, (FAR << 16) | FAR, 0xf6000000 | extent, 0,
        0xe7000000, 0, 0xff100000 | (WIDTH - 1), report.frame,
        0xf7000000, (GREY << 16) | GREY, 0xf6000000 | extent, 0,
        0xe7000000, 0, 0xfe000000, report.depth, 0xef882c3f, 0x00552078,
        0xfc000000 | ((shade >> 32) & 0xffffff), (uint32_t)shade, 0xe9000000, 0,
    };
    volatile uint16_t *const c = UncachedAddr(arena.color);
    volatile uint16_t *const z = UncachedAddr(arena.depth);
    for (unsigned i = 0; i < GUARDS; ++i) {
        c[i] = c[GUARDS + WIDTH * HEIGHT + i] = GUARD;
        z[i] = z[GUARDS + WIDTH * HEIGHT + i] = GUARD;
    }
    memcpy(arena.prime, commands, sizeof commands);
    data_cache_hit_writeback(arena.prime, sizeof commands);
    sync_bus();
    dp[START] = bus(arena.prime);
    dp[END] = bus(arena.prime) + sizeof commands;
    sync_bus();
    return drain(bus(arena.prime) + sizeof commands);
}

static struct state sample(uint32_t epoch)
{
    struct state s;
    s.count.lo = TICKS_READ() - epoch;
    s.current = dp[CURRENT];
    s.status = dp[STATUS];
    s.start = dp[START];
    s.end = dp[END];
    s.mi = *mi;
    s.sp = *sp;
    s.beam = vi[4];
    s.count.hi = TICKS_READ() - epoch;
    return s;
}

static void offer(struct trial *r, uint32_t epoch, unsigned slot, volatile uint32_t *reg, uint32_t value)
{
    wait(epoch, deadlines[slot]);
    const uint32_t lower = TICKS_READ() - epoch;
    if (reg)
        *reg = value;
    sync_bus();
    const uint32_t upper = TICKS_READ() - epoch;
    /* Record the offer after both timestamps so a trace store cannot
     * delay the scheduled write or extend its measured aperture. */
    __asm__ volatile("" ::: "memory");
    r->writes[slot] = (struct offer){{lower, upper}, (uintptr_t)reg, value};
}

/* Keep closely spaced samples in registers until the following offer.
 * Returning a struct from sample() writes it to the caller's stack. */
static __attribute__((noinline)) void sample_before_offer(struct trial *r, uint32_t epoch,
                                                          unsigned point, unsigned slot,
                                                          volatile uint32_t *reg, uint32_t value)
{
    const unsigned deadline = deadlines[slot];
    if (point == CUT)
        wait(epoch, deadline - 128);
    __asm__ volatile("" : : "r"(reg), "r"(value), "r"(deadline) : "memory");
    const uint32_t lower = TICKS_READ() - epoch;
    const uint32_t current = dp[CURRENT];
    const uint32_t status = dp[STATUS];
    const uint32_t start = dp[START];
    const uint32_t end = dp[END];
    const uint32_t pending = *mi;
    const uint32_t sp_status = *sp;
    const uint32_t beam = vi[4];
    const uint32_t upper = TICKS_READ() - epoch;
    wait(epoch, deadline);
    const uint32_t offer_lower = TICKS_READ() - epoch;
    *reg = value;
    sync_bus();
    const uint32_t offer_upper = TICKS_READ() - epoch;
    __asm__ volatile("" ::: "memory");

    r->state[point] = (struct state){{lower, upper}, start, end, current, status, pending, sp_status, beam};
    r->writes[slot] = (struct offer){{offer_lower, offer_upper}, (uintptr_t)reg, value};
}

static bool sp_break(struct trial *r)
{
    const uint32_t begin = TICKS_READ();
    do {
        if ((*mi & MI_SP) && (*sp & 3) == 3) {
            ++r->sp_edges;
            *sp = SP_WSTATUS_CLEAR_INTR;
            sync_bus();
            r->sp_ack |= *mi & MI_SP;
            return true;
        }
    } while (TICKS_READ() - begin < 1024);
    return false;
}

static bool watch(struct trial *r, uint32_t epoch, bool linear)
{
    struct state previous = r->state[CUT];
    for (unsigned target = deadlines[W_THAW]; target < LIMIT; target += STEP) {
        wait(epoch, target);
        const struct state s = sample(epoch);
        if (!r->state[OPEN].count.hi)
            r->state[OPEN] = s;
        const bool entered = !(s.status & PENDING) && s.end == r->next_end &&
            s.current >= r->next_start + (linear ? 8 : 0) && s.current <= r->next_end;
        const bool seen[EVENTS] = {
            !(s.status & PENDING), entered, entered && s.current == r->next_end, !!(s.mi & MI_DP),
        };
        for (unsigned i = 0; i < EVENTS; ++i)
            if (seen[i] && !r->event[i].first.count.hi)
                r->event[i] = (struct event){previous, s};
        if (r->event[IRQ].first.count.hi && entered && s.current == r->next_end && !(s.status & BUSY)) {
            r->state[SETTLED] = s;
            *mi_mode = 0x800;
            sync_bus();
            r->dp_ack = *mi;
            return true;
        }
        previous = s;
    }
    r->state[SETTLED] = previous;
    return false;
}

static void surfaces(struct trial *r)
{
    volatile const uint16_t *const c = UncachedAddr(arena.color);
    volatile const uint16_t *const z = UncachedAddr(arena.depth);
    const bool shallow = r->mode == DRAINED_WRAP;
    for (unsigned y = 0; y < HEIGHT; ++y)
        for (unsigned x = 0; x < WIDTH; ++x) {
            const bool old = !shallow && x >= OLD_X && x < OLD_X + OLD_W &&
                y >= OLD_Y && y < OLD_Y + OLD_H;
            const bool next = x >= NEXT_X && x < NEXT_X + NEXT_W && y >= NEXT_Y && y < NEXT_Y + NEXT_H;
            r->color_errors += c[GUARDS + y * WIDTH + x] != (old ? RED : next ? BLUE : GREY);
        }
    for (unsigned i = 0; i < GUARDS; ++i) {
        const unsigned end = GUARDS + WIDTH * HEIGHT + i;
        r->guards += c[i] != GUARD || c[end] != GUARD || z[i] != GUARD || z[end] != GUARD;
    }
    r->color_hash = hash(UncachedAddr(arena.color), sizeof arena.color / 4);
    r->depth_hash = hash(UncachedAddr(arena.depth), sizeof arena.depth / 4);
    r->old_pixel = c[GUARDS + OLD_Y * WIDTH + OLD_X];
    r->next_pixel = c[GUARDS + NEXT_Y * WIDTH + NEXT_X];
    r->background = c[GUARDS];
}

static void run(struct trial *r, unsigned mode)
{
    r->mode = mode;
    const bool linear = mode == HELD_LINEAR || mode == LIVE_LINEAR;
    const bool shallow = mode == DRAINED_WRAP;
    const bool held = mode != LIVE_WRAP && mode != LIVE_LINEAR;
    const unsigned bytes = shallow ? 0 : OLD_WORDS * 4;
    r->old_end = report.old_start + bytes;
    r->next_start = linear ? r->old_end : report.lower;
    r->next_end = r->next_start + NEXT_WORDS * 4;
    r->old_hash = hash(arena.upper, bytes / 4);
    r->next_hash = hash(linear ? arena.upper + OLD_WORDS : arena.lower, NEXT_WORDS);
    if (!prime())
        return;
    /* Matched producer visits yield and then finish. The CPU replays the
       captured offer schedule even on machines with a different RSP clock. */
    imem[0] = 0x34031000; /* Set SIG1. */
    imem[1] = 0x40832000;
    imem[2] = 0x0000000d;
    imem[3] = 0x34034000; /* Set SIG2. */
    imem[4] = 0x40832000;
    imem[5] = 0x0000000d;
    *pc = 0;
    *sp = SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_SET_INTR_BREAK |
          SP_WSTATUS_CLEAR_SIG1 | SP_WSTATUS_CLEAR_SIG2 | SP_WSTATUS_CLEAR_SSTEP;
    sync_bus();
    const uint32_t epoch = TICKS_READ();
    r->state[ENTRY] = sample(epoch);
    offer(r, epoch, W_FREEZE, dp + STATUS, held ? 8 : 0);
    offer(r, epoch, W_OLD_START, dp + START, report.old_start);
    sample_before_offer(r, epoch, PRE_OLD, W_OLD_END, dp + END, r->old_end);
    r->state[POST_OLD] = sample(epoch);
    offer(r, epoch, W_YIELD, sp, SP_WSTATUS_CLEAR_HALT);
    sp_break(r);
    r->state[YIELDED] = sample(epoch);
    offer(r, epoch, W_RESUME, sp, SP_WSTATUS_CLEAR_HALT | SP_WSTATUS_CLEAR_BROKE);
    sp_break(r);
    r->state[RESUMED] = sample(epoch);
    offer(r, epoch, W_NEXT_START, linear ? NULL : dp + START, linear ? 0 : r->next_start);
    sample_before_offer(r, epoch, POST_START, W_NEXT_END, dp + END, r->next_end);
    r->state[POST_END] = sample(epoch);
    sample_before_offer(r, epoch, CUT, W_THAW, dp + STATUS, held ? 4 : 0);
    r->completed = watch(r, epoch, linear);
    surfaces(r);
}

static bool quiet(void)
{
    vi[9] = 0;
    vi[10] = 0x03ff0000;
    vi[6] = 525;
    vi[7] = 3093;
    vi[8] = 0x0c150c15;
    vi[0] = 0x13016;
    sync_bus();
    const uint32_t begin = TICKS_READ();
    unsigned previous = vi[4] & 0x3fe, wraps = 0;
    do {
        const unsigned now = vi[4] & 0x3fe;
        if (previous > 512 && now < 8)
            ++wraps;
        previous = now;
    } while (wraps < 2 && TICKS_READ() - begin < 2500000);
    vi[0] = 0;
    sync_bus();
    return wraps == 2;
}

/* Two direct-console captures in the post-yield wrap qualification.
   Bounds cover the release-to-event intervals and the two retirement gaps. */
static const struct signed_window reference[MODES][EVENTS + 2] = {
    [HELD_WRAP] = {{1238585, 1239246}, {1238777, 1239246}, {1283512, 1283981},
                   {1294266, 1294924}, {44385, 45197}, {10481, 11215}},
    [HELD_LINEAR] = {{0, 0}, {1236856, 1237324}, {1281592, 1282062},
                     {1292536, 1293002}, {44463, 45198}, {10479, 11215}},
    [DRAINED_WRAP] = {{0, 0}, {0, 0}, {44728, 48846},
                      {55672, 60553}, {0, 0}, {10668, 11981}},
    [LIVE_WRAP] = {{1235502, 1236162}, {1235502, 1236162}, {1280421, 1281089},
                   {1291367, 1291842}, {44465, 45203}, {10475, 11215}},
    [LIVE_LINEAR] = {{0, 0}, {1233769, 1234242}, {1278505, 1279164},
                     {1289448, 1289919}, {44462, 45197}, {10479, 11214}},
};

static struct signed_window difference(struct bracket later, struct bracket earlier)
{
    return (struct signed_window){(int32_t)later.lo - (int32_t)earlier.hi,
                                  (int32_t)later.hi - (int32_t)earlier.lo};
}

static bool valid_cut(const struct trial *r)
{
    static const uint32_t status[MODES] = {0x762, 0x162, 0x162, 0x760, 0x160};
    const bool drained = r->mode == DRAINED_WRAP;
    const bool linear = r->mode == HELD_LINEAR || r->mode == LIVE_LINEAR;
    const struct state *cut = &r->state[CUT];
    const unsigned prefetch = r->mode >= LIVE_WRAP ? 320 : 240;
    return cut->start == (linear ? report.old_start : report.lower) &&
           cut->current == (drained ? report.lower : report.old_start) + prefetch &&
           (cut->status & ~8u) == status[r->mode] && !(cut->mi & (MI_SP | MI_DP)) &&
           !((cut->mi ^ r->state[ENTRY].mi) & ~(MI_SP | MI_DP)) && cut->sp == 0x343 && !cut->beam;
}

static bool valid_timing(unsigned mode)
{
    struct signed_window observed[EVENTS + 2][VISITS];
    for (unsigned v = 0; v < VISITS; ++v) {
        const struct trial *r = &report.trial[v][mode];
        struct bracket edge[EVENTS];
        for (unsigned i = 0; i < EVENTS; ++i) {
            edge[i] = (struct bracket){r->event[i].last.count.lo, r->event[i].first.count.hi};
            observed[i][v] = difference(edge[i], r->writes[W_THAW].count);
        }
        observed[EVENTS][v] = difference(edge[FETCHED], edge[ENTERED]);
        observed[EVENTS + 1][v] = difference(edge[IRQ], edge[FETCHED]);
    }
    for (unsigned i = 0; i < EVENTS + 2; ++i) {
        const struct signed_window band = reference[mode][i];
        if (band.hi && !accu_probe_median_overlaps(observed[i], VISITS, band))
            return false;
    }
    return true;
}

static bool valid_trial(const struct trial *r)
{
    const bool drained = r->mode == DRAINED_WRAP;
    if (!r->completed || r->sp_edges != 2 || r->sp_ack || (r->dp_ack & MI_DP) ||
        r->color_errors || r->guards || r->old_pixel != (drained ? GREY : RED) ||
        r->next_pixel != BLUE || r->background != GREY ||
        (r->state[YIELDED].sp & 0x34f) != 0x143 ||
        (r->state[RESUMED].sp & 0x34f) != 0x343 ||
        r->state[CUT].end != r->next_end ||
        r->state[CUT].count.hi > r->writes[W_THAW].count.hi ||
        r->state[SETTLED].current != r->next_end ||
        !(r->state[SETTLED].mi & MI_DP) || (r->state[SETTLED].status & (PENDING | FREEZE)) ||
        r->old_hash != (drained ? 2166136261u : report.cleared_old) ||
        r->next_hash != report.cleared_next)
        return false;
    for (unsigned i = 0; i < WRITES; ++i) {
        const struct bracket count = r->writes[i].count;
        if (count.lo < deadlines[i] || count.hi < count.lo || count.hi > deadlines[i] + 96)
            return false;
    }
    for (unsigned i = 0; i < EVENTS; ++i)
        if (!r->event[i].first.count.hi)
            return false;
    return valid_cut(r);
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
    report.magic = MAGIC;
    report.version = 1;
    report.tv = get_tv_type();
    report.visits = VISITS;
    report.modes = MODES;
    report.old_start = bus(arena.upper);
    report.lower = bus(arena.lower);
    report.old_bytes = OLD_WORDS * 4;
    report.next_bytes = NEXT_WORDS * 4;
    report.frame = bus(arena.color + GUARDS);
    report.depth = bus(arena.depth + GUARDS);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    uint32_t saved[VI_REGS];
    for (unsigned i = 0; i < VI_REGS; ++i)
        saved[i] = vi[i];
    report.entry_vi = saved[0];
    report.entry_sp = *sp;
    report.entry_dp = dp[STATUS];
    report.entry_mi = *mi;
    report.entry_ai = ai[3];
    report.entry_ai_len = ai[1];
    report.entry_pi = *pi;
    report.entry_si = *si;
    if (report.tv != TV_NTSC || (report.entry_sp & 0xd) != 1 || report.entry_dp & (BUSY | FREEZE) ||
        report.entry_ai_len || report.entry_ai & 0x80000000u || (report.entry_pi | report.entry_si) & 3) {
        report.setup = 1;
    } else if (!quiet()) {
        report.setup = 2;
    } else {
        dp[STATUS] = 0x15;
        *mi_mode = 0x800;
        build();
        struct trial *const work = trial_work();
        memset(work, 0, sizeof *work);
        run(work, DRAINED_WRAP);
        if (!work->completed)
            report.setup = 3;
        for (unsigned p = 0; p < VISITS && !report.setup; ++p)
            for (unsigned i = 0; i < MODES; ++i) {
                const unsigned mode = p & 1 ? MODES - i - 1 : i;
                memset(work, 0, sizeof *work);
                work->sequence = ++report.attempts;
                run(work, mode);
                report.trial[p][mode] = *work;
            }
    }
    vi[0] = 0;
    for (unsigned i = 1; i < VI_REGS; ++i)
        if (i != 4)
            vi[i] = saved[i];
    vi[4] = 0;
    vi[0] = saved[0];
    *sp = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_INTR_BREAK | SP_WSTATUS_SET_HALT |
          SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_SIG1 | SP_WSTATUS_CLEAR_SIG2;
    *mi_mode = 0x800;
    sync_bus();
    report.ready = 1;
    data_cache_hit_writeback(&report, sizeof report);
    data_cache_hit_writeback(&report, sizeof report);
    accu_probe_capture(PROBE_ID, &report, sizeof report);
    unsigned failed = report.setup;
    if (!failed) {
        for (unsigned p = 0; p < VISITS; ++p)
            for (unsigned mode = 0; mode < MODES; ++mode)
                if (!valid_trial(&report.trial[p][mode]))
                    ++failed;
        if (!failed)
            for (unsigned mode = 0; mode < MODES; ++mode)
                if (!valid_timing(mode))
                    ++failed;
    }
    accu_exact(result, failed, 0);
}
