#define FIXTURE_BUFFER(name) ACCU_PROBE_BUFFER(name)
#define FIXTURE_CLEAR(name) ACCU_PROBE_CLEAR_BUFFERS(name)

#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include <rdk.h>
#include <stdint.h>

#include "../../tests/rdp_paint_tail/layout.h"

enum {
    MAGIC = 0x52505431, VISITS = 4, MODES = 3, WIDTH = 320, HEIGHT = 256,
    OLD_X = 8, OLD_Y = 8, OLD_WIDTH = 304, OLD_ROWS = 208,
    NEXT_X = 24, NEXT_Y = 232, NEXT_WIDTH = 24, NEXT_ROWS = 8,
    NOPS = 8, TRI_WORDS = 44, OLD_WORDS = 2 + TRI_WORDS + NOPS * 2, NEXT_WORDS = TRI_WORDS + 2,
    GREY = 0x2223, RED = 0xf801, BLUE = 0x003f, FAR_Z = 0xfffc, GUARD = 0x716d,
    FREEZE = 2, START_VALID = 0x400, END_VALID = 0x200, DMA_BUSY = 0x100,
    CMD_BUSY = 0x40, PENDING = START_VALID | END_VALID, DPC_BUSY = PENDING | DMA_BUSY | CMD_BUSY,
    MI_DP = 0x20, MI_SP = 1, LIMIT = 2000000, PAINT_SEEK = 4096,
};
enum { LIVE_WRAP, DRAINED_WRAP, LIVE_END_ONLY };
enum { DPC_START, DPC_END, DPC_CURRENT, DPC_STATUS };
enum { OLD_FETCH, OLD_PAINT, OLD_DP, OLD_DRAINED, PRE_RELEASE, OFFERED, PENDING_BOTH,
       ADMISSION, NEXT_PIXEL, RAW_DP, TERMINAL, EVENTS };
enum { BAD_DEVICE = 1, BAD_PRIME = 2, NO_OLD_FETCH = 4, NO_OLD_DP = 8,
       NO_SUCCESSOR = 16, NO_SP = 32 };

static volatile uint32_t *const dp = (void *)0xa4100000u, *const mi_mode = (void *)0xa4300000u;
static volatile uint32_t *const sp = (void *)0xa4040010u, *const pc = (void *)0xa4080000u;
static volatile uint32_t *const imem = (void *)0xa4001000u, *const dmem = (void *)0xa4000000u;
static volatile uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const mi = (void *)0xa4300008u, *const pi = (void *)0xa4600010u;
static volatile const uint32_t *const si = (void *)0xa4800018u;
extern const uint32_t producer[], producer_end[], write_start[], after_break[];

static _Alignas(2048) struct {
    uint32_t lower[512], upper[512], prime[512];
    uint16_t color[WIDTH * HEIGHT + 32], depth[WIDTH * HEIGHT + 32];
} arena FIXTURE_BUFFER(PROBE_WORKSPACE);

struct bracket { uint32_t lo, hi; };
struct owner { uint32_t start, end, current, status; };
struct snapshot {
    struct bracket count;
    struct owner dp;
    uint32_t sp, mi, first, last, next;
};
struct event { uint32_t lo; struct snapshot seen; };
struct trial {
    uint32_t failed, old_end, next_start, next_end;
    struct bracket old_end_write, release, offer;
    uint32_t old_ack, sp_ack, dp_ack, pc, tag, color_errors, depth_guards, color_hash;
    uint32_t final_pixels[4];
    struct owner rsp[3];
    struct event event[EVENTS];
};
_Static_assert(sizeof(struct event) == 48 && sizeof(struct trial) == 664, "Trial layout");

struct rdp_paint_tail_report {
    uint32_t magic, version, ready, failed, completed, attempted, tv, high, low, frame, depth,
             entry_sp, entry_dp, entry_mi, entry_ai, entry_ai_len, entry_pi, entry_si,
             old_words, next_words;
    struct trial trial[VISITS][MODES];
};
#define report (*(struct rdp_paint_tail_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");
_Static_assert(sizeof report == 8048, "USB packet layout");

static uint32_t bus(const void *p)
{
    return PhysicalAddr(p);
}

static void sync_bus(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static volatile uint16_t *pixel(unsigned x, unsigned y)
{
    return UncachedAddr(arena.color + 16 + y * WIDTH + x);
}

static void ack_dp(void)
{
    *mi_mode = 0x800;
    sync_bus();
}

static bool wait_prime(uint32_t end)
{
    const uint32_t started = TICKS_READ();
    do {
        if (*mi & MI_DP) {
            ack_dp();
            return !(*mi & MI_DP) && dp[DPC_CURRENT] == end && !(dp[DPC_STATUS] & (DPC_BUSY | FREEZE));
        }
    } while (TICKS_READ() - started < LIMIT);
    return false;
}

static bool prime(void)
{
    const unsigned frame = bus(arena.color + 16), depth = bus(arena.depth + 16);
    const uint32_t scissor = (WIDTH * 4 << 12) | HEIGHT * 4;
    const uint32_t extent = ((WIDTH - 1) * 4 << 12) | (HEIGHT - 1) * 4;
    const uint64_t shade = RDPQ_COMBINER_SHADE;
    const uint32_t cmds[] = {
        0xe7000000, 0,
        0xed000000, scissor,
        0xef300000, 0,
        0xff100000 | (WIDTH - 1), depth,
        0xf7000000, (FAR_Z << 16) | FAR_Z,
        0xf6000000 | extent, 0,
        0xe7000000, 0,
        0xff100000 | (WIDTH - 1), frame,
        0xf7000000, (GREY << 16) | GREY,
        0xf6000000 | extent, 0,
        0xe7000000, 0,
        0xfe000000, depth,
        0xef882c3f, 0x00552078, /* Opaque one-cycle, image read and Z compare/update. */
        0xfc000000 | ((shade >> 32) & 0xffffff), (uint32_t)shade,
        0xe9000000, 0,
    };
    memcpy(arena.prime, cmds, sizeof cmds);
    data_cache_hit_writeback(arena.prime, sizeof cmds);
    for (unsigned i = 0; i < 16; ++i) {
        volatile uint16_t *const c = UncachedAddr(arena.color);
        volatile uint16_t *const z = UncachedAddr(arena.depth);
        c[i] = c[16 + WIDTH * HEIGHT + i] = GUARD;
        z[i] = z[16 + WIDTH * HEIGHT + i] = GUARD;
    }
    sync_bus();
    dp[DPC_START] = bus(arena.prime);
    sync_bus();

    const uint32_t end = bus(arena.prime) + sizeof cmds;
    dp[DPC_END] = end;
    sync_bus();
    return wait_prime(end) && *pixel(OLD_X + 4, OLD_Y) == GREY &&
           *pixel(OLD_X + OLD_WIDTH - 2, OLD_Y + OLD_ROWS - 1) == GREY &&
           *pixel(NEXT_X + 4, NEXT_Y + NEXT_ROWS - 1) == GREY;
}

static void opaque(uint32_t *out, unsigned x, unsigned y, unsigned width, unsigned rows, bool blue)
{
    const unsigned bottom = (y + rows) * 4;
    const uint32_t words[TRI_WORDS] = {
        [0] = 0x0f800000 | bottom, [1] = (bottom << 16) | (y * 4),
        [2] = (x + width) << 16, [4] = x << 16, [6] = (x + width) << 16,
        [8] = blue ? 0 : 0x00ff0000,
        [9] = blue ? 0x00ff00ff : 0x000000ff,
        [25] = 0x40000000,
        [40] = 0x40000000,
    };

    memcpy(out, words, sizeof words);
}

static void stage(struct trial *r, unsigned mode)
{
    arena.upper[0] = 0xe7000000; /* Lead the old range with PipeSync. */
    arena.upper[1] = 0;
    opaque(arena.upper + 2, OLD_X, OLD_Y, OLD_WIDTH, OLD_ROWS, false);
    memset(arena.upper + 2 + TRI_WORDS, 0, NOPS * 8);
    opaque(arena.lower, NEXT_X, NEXT_Y, NEXT_WIDTH, NEXT_ROWS, true);
    arena.lower[TRI_WORDS] = 0xe9000000;
    arena.lower[TRI_WORDS + 1] = 0;
    memcpy(arena.upper + OLD_WORDS, arena.lower, NEXT_WORDS * 4);

    r->old_end = report.high + OLD_WORDS * 4;
    if (mode == DRAINED_WRAP) {
        arena.upper[OLD_WORDS] = 0xe9000000;
        arena.upper[OLD_WORDS + 1] = 0;
        r->old_end += 8;
    }
    r->next_start = mode == LIVE_END_ONLY ? r->old_end : report.low;
    r->next_end = r->next_start + NEXT_WORDS * 4;
    data_cache_hit_writeback(arena.upper, (OLD_WORDS + NEXT_WORDS) * 4);

    data_cache_hit_writeback(arena.lower, NEXT_WORDS * 4);

    for (unsigned i = 0; i < producer_end - producer; ++i)
        imem[i] = mode == LIVE_END_ONLY && producer + i == write_start ? 0 : producer[i];
    dmem[IN_START / 4] = r->next_start;
    dmem[IN_END / 4] = r->next_end;
    for (unsigned i = OUT_BEFORE / 4; i <= OUT_TAG / 4; ++i)
        dmem[i] = 0;
    *pc = 0;
    *sp = SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_SIG0 |
          SP_WSTATUS_CLEAR_SIG1 | SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    sync_bus();
}

static struct snapshot sample(uint32_t epoch)
{
    struct snapshot s;
    s.count.lo = TICKS_READ() - epoch;
    s.sp = *sp;
    s.dp.current = dp[DPC_CURRENT];
    s.dp.status = dp[DPC_STATUS];
    s.dp.end = dp[DPC_END];
    s.dp.start = dp[DPC_START];
    s.first = *pixel(OLD_X + 4, OLD_Y);
    s.last = *pixel(OLD_X + OLD_WIDTH - 2, OLD_Y + OLD_ROWS - 1);
    s.next = *pixel(NEXT_X + 4, NEXT_Y + NEXT_ROWS - 1);
    s.mi = *mi;
    s.count.hi = TICKS_READ() - epoch;
    return s;
}

static void capture(struct event *event, const struct snapshot *s, uint32_t previous)
{
    if (!event->seen.count.hi)
        *event = (struct event){previous, *s};
}

static void capture_paint(struct trial *r, const struct snapshot *s, uint32_t previous)
{
    if (s->last == RED)
        capture(&r->event[OLD_PAINT], s, previous);
}

static bool observe_old(struct trial *r, uint32_t epoch, unsigned mode)
{
    uint32_t previous = 0;
    do {
        const struct snapshot s = sample(epoch);
        if (s.dp.current == r->old_end)
            capture(&r->event[OLD_FETCH], &s, previous);
        capture_paint(r, &s, previous);
        if (mode == DRAINED_WRAP) {
            if (s.mi & MI_DP) {
                capture(&r->event[OLD_DP], &s, previous);
                ack_dp();
                r->old_ack = *mi;
                const struct snapshot drained = sample(epoch);
                capture(&r->event[OLD_DRAINED], &drained, s.count.lo);
                return true;
            }
        } else if (r->event[OLD_FETCH].seen.count.hi &&
                   (s.first == RED || s.count.hi - r->event[OLD_FETCH].seen.count.hi >= PAINT_SEEK)) {
            return true;
        }
        previous = s.count.lo;
    } while (TICKS_READ() - epoch < LIMIT);
    r->failed = mode == DRAINED_WRAP ? NO_OLD_DP : NO_OLD_FETCH;
    return false;
}

static void verify_surface(struct trial *r)
{
    uint32_t hash = 2166136261u;
    for (unsigned y = 0; y < HEIGHT; ++y)
        for (unsigned x = 0; x < WIDTH; ++x) {
            const unsigned color = *pixel(x, y);
            const bool old = x >= OLD_X && x < OLD_X + OLD_WIDTH && y >= OLD_Y && y < OLD_Y + OLD_ROWS;
            const bool next = x >= NEXT_X && x < NEXT_X + NEXT_WIDTH && y >= NEXT_Y && y < NEXT_Y + NEXT_ROWS;
            r->color_errors += color != (old ? RED : next ? BLUE : GREY);
            hash = (hash ^ color) * 16777619u;
        }
    r->color_hash = hash;

    volatile const uint16_t *const c = UncachedAddr(arena.color);
    volatile const uint16_t *const z = UncachedAddr(arena.depth);
    for (unsigned i = 0; i < 16; ++i) {
        r->color_errors += c[i] != GUARD || c[16 + WIDTH * HEIGHT + i] != GUARD;
        r->depth_guards += z[i] != GUARD || z[16 + WIDTH * HEIGHT + i] != GUARD;
    }
    r->final_pixels[0] = *pixel(OLD_X + 4, OLD_Y);
    r->final_pixels[1] = *pixel(OLD_X + OLD_WIDTH - 2, OLD_Y + OLD_ROWS - 1);
    r->final_pixels[2] = *pixel(NEXT_X + 4, NEXT_Y + NEXT_ROWS - 1);
    r->final_pixels[3] = *pixel(4, 0);
}

/* A successor can become visible to the command processor before all pixels from
 * the previous draw reach RAM. Follow both paths through the tail. */
static bool observe_successor(struct trial *r, uint32_t epoch, unsigned mode)
{
    uint32_t previous = r->release.lo;
    uint32_t last_no_offer = r->release.lo;
    const bool linear = mode == LIVE_END_ONLY;
    do {
        const struct snapshot s = sample(epoch);
        if (!(s.sp & SP_STATUS_SIG0))
            last_no_offer = s.count.lo;

        if (s.sp & SP_STATUS_SIG1) {
            if (!r->offer.hi)
                r->offer = (struct bracket){last_no_offer, s.count.hi};
            capture(&r->event[OFFERED], &s, previous);
        }
        capture_paint(r, &s, previous);
        if (s.dp.current == r->old_end && (s.dp.status & PENDING) == PENDING)
            capture(&r->event[PENDING_BOTH], &s, previous);
        if (s.dp.current >= r->next_start + (linear ? 8 : 0) &&
            s.dp.current <= r->next_end && !(s.dp.status & PENDING) &&
            s.dp.end == r->next_end)
            capture(&r->event[ADMISSION], &s, previous);

        if (s.next == BLUE)
            capture(&r->event[NEXT_PIXEL], &s, previous);
        if (s.mi & MI_DP)
            capture(&r->event[RAW_DP], &s, previous);

        if ((s.sp & (SP_STATUS_HALTED | SP_STATUS_BROKE)) == (SP_STATUS_HALTED | SP_STATUS_BROKE) &&
            r->event[RAW_DP].seen.count.hi && !(s.dp.status & DPC_BUSY)) {
            capture(&r->event[TERMINAL], &s, previous);
            return true;
        }
        previous = s.count.lo;
    } while (TICKS_READ() - epoch < LIMIT);
    if (!r->event[TERMINAL].seen.count.hi)
        r->failed |= NO_SUCCESSOR;

    if (!(*sp & SP_STATUS_BROKE))
        r->failed |= NO_SP;
    const struct snapshot last = sample(epoch);
    capture(&r->event[TERMINAL], &last, previous);
    return false;
}

static bool measure(struct trial *r, unsigned mode)
{
    if (!prime()) {
        r->failed = BAD_PRIME;
        return false;
    }
    stage(r, mode);
    dp[DPC_START] = report.high;
    sync_bus();

    const uint32_t epoch = TICKS_READ();
    dp[DPC_END] = r->old_end;
    sync_bus();
    r->old_end_write = (struct bracket){0, TICKS_READ() - epoch};
    if (!observe_old(r, epoch, mode))
        return false;
    const struct snapshot before = sample(epoch);
    capture(&r->event[PRE_RELEASE], &before, before.count.lo);
    r->release.lo = TICKS_READ() - epoch;
    *sp = SP_WSTATUS_CLEAR_HALT;
    sync_bus();
    r->release.hi = TICKS_READ() - epoch;

    const bool complete = observe_successor(r, epoch, mode);

    if (*sp & SP_STATUS_HALTED) {
        r->pc = *pc;
        r->tag = dmem[OUT_TAG / 4];
        for (unsigned i = 0; i < 3; ++i) {
            const unsigned at = OUT_BEFORE / 4 + i * 4;
            r->rsp[i] = (struct owner){dmem[at], dmem[at + 1], dmem[at + 2], dmem[at + 3]};
        }
    }
    *sp = SP_WSTATUS_CLEAR_INTR;
    sync_bus();
    r->sp_ack = *mi;
    ack_dp();
    r->dp_ack = *mi;

    if (complete)
        verify_surface(r);
    return complete;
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
    report.high = bus(arena.upper);
    report.low = bus(arena.lower);
    report.frame = bus(arena.color + 16);
    report.depth = bus(arena.depth + 16);
    report.old_words = OLD_WORDS;
    report.next_words = NEXT_WORDS;

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    const uint32_t saved_vi = vi[0];
    vi[0] = 0;
    sync_bus();
    report.entry_sp = *sp;
    report.entry_dp = dp[DPC_STATUS];
    report.entry_mi = *mi;
    report.entry_ai = ai[3];
    report.entry_ai_len = ai[1];
    report.entry_pi = *pi;
    report.entry_si = *si;

    if ((report.entry_sp & 0xd) != 1 || report.entry_dp & (DPC_BUSY | FREEZE) ||
        report.entry_ai_len || report.entry_ai & 0x80000000u ||
        (report.entry_pi | report.entry_si) & 3 || producer_end - producer > 1024) {
        report.failed = BAD_DEVICE;
    } else {
        dp[DPC_STATUS] = 0x15; /* RDRAM, FREEZE clear, FLUSH clear. */
        ack_dp();
        for (unsigned visit = 0; visit < VISITS && !report.failed; ++visit)
            for (unsigned i = 0; i < MODES && !report.failed; ++i) {
                const unsigned mode = visit & 1 ? MODES - 1 - i : i;
                struct trial *const r = &report.trial[visit][mode];
                ++report.attempted;
                if (measure(r, mode))
                    ++report.completed;
                report.failed |= r->failed;
            }
        *sp = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
              SP_WSTATUS_CLEAR_INTR_BREAK | SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG1;
    }
    vi[0] = saved_vi;
    sync_bus();

    data_cache_hit_writeback(&report, sizeof report);
    report.ready = 1;
    data_cache_hit_writeback(&report, 16);
    data_cache_hit_writeback(&report, sizeof report);
    accu_probe_capture(PROBE_ID, &report, sizeof report);
    accu_exact(result, report.failed, 0);
}
