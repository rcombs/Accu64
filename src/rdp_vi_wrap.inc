#define FIXTURE_BUFFER(name) ACCU_PROBE_BUFFER(name)
#define FIXTURE_CLEAR(name) ACCU_PROBE_CLEAR_BUFFERS(name)

#include "probe_devices.h"
#include "probe_capture.h"
#include "probe_timing.h"
#include "rdram_fixtures.h"
#include "rdp_vi_wrap_layout.h"
#include "scratch_code.h"

#include <libdragon.h>
#include <stdint.h>

enum {
    MAGIC = 0x56575231, VISITS = 4, LAYOUTS = 2, VIDEOS = 2,
    WIDTH = 256, HEIGHT = 112, SCAN_WIDTH = 320, SCAN_HEIGHT = 240, GUARDS = 16,
    TILE_TEXELS = 64, DRAW_WORDS = 44, GROUPS = 4, DRAWS = 6,
    GROUP_WORDS = 10 + DRAWS * DRAW_WORDS,
    UPPER_WORDS = 10 + GROUPS * GROUP_WORDS, LOWER_WORDS = GROUPS * GROUP_WORDS + 2,
    VI_REGS = 14, LINE = WRAP_LINE, H_VISIBLE = 0x006c02ec, VI_CONTROL = 0x13016,
    V_VISIBLE = 0x002501ff, V_EMPTY = 0x03ff0000,
    PENDING = 0x600, FREEZE = 2, BUSY = 0x740, MI_DP = 0x20,
    LIMIT = WRAP_LIMIT, BG = 0x2a53, FAR_Z = 0xfffc, GUARD = 0x93a7,
};
enum { START, END, CURRENT, STATUS };
enum { OLD_START, OLD_END, NEW_START, NEW_END, WRITES };
enum { BEFORE_NEXT, AFTER_START, AFTER_NEXT, SETTLED, STATES };
enum { CLEAR, ENTER, TERMINAL, RAW_DP, EVENTS };
enum {
    SHORT, NOP, DRAW, TEX_WIDE, TEX_SHORT, TEX_Z_WIDE, TEX_Z_SHORT, FILL_WIDE, FILL_SHORT,
    WORKLOADS,
};
enum { LINEAR, WRAP };
static const uint32_t deadlines[WRITES] = {
    WRAP_START_AGE, WRAP_END_AGE, WRAP_NEXT_START_AGE, WRAP_NEXT_END_AGE,
};
static const uint16_t texel[2] = {0xf481, 0x047d};
static volatile uint32_t *const dp = (void *)0xa4100000, *const vi = (void *)0xa4400000;
static volatile uint32_t *const mi_mode = (void *)0xa4300000, *const ai = (void *)0xa4500000;
static volatile const uint32_t *const mi = (void *)0xa4300008, *const sp = (void *)0xa4040010;
static volatile const uint32_t *const si = (void *)0xa4800018, *const pi = (void *)0xa4600010;

static _Alignas(2048) struct {
    /* Relocate the whole standalone layout by 0x180000 within device 0. */
    uint8_t pad[0x12000];
    _Alignas(2048) uint32_t lower[LOWER_WORDS];
    _Alignas(2048) uint32_t upper[UPPER_WORDS + LOWER_WORDS];
    _Alignas(2048) uint16_t texture[2][TILE_TEXELS];
    _Alignas(2048) uint16_t color[WIDTH * HEIGHT + 2 * GUARDS];
    _Alignas(2048) uint16_t depth[WIDTH * HEIGHT + 2 * GUARDS];
    _Alignas(2048) uint16_t scan[SCAN_WIDTH * SCAN_HEIGHT];
    _Alignas(64) uint32_t prime[64];
} arena FIXTURE_BUFFER(PROBE_WORKSPACE);

struct bracket { uint32_t lo, hi; };
struct state {
    struct bracket time;
    uint32_t start, end, current, status, raw_mi, beam;
};
struct event { struct state before, after; };
struct trial {
    uint32_t sequence, errors, epoch, line_before, line_after, align_lo, h_start, mode_line;
    uint32_t upper_hash, lower_hash, texture_hash, color_hash, depth_hash, guards;
    uint32_t old_color, next_color, background, old_z, next_z, background_z, ack, sp_before, sp_after;
    struct bracket write[WRITES];
    struct state state[STATES];
    struct event event[EVENTS];
};

struct wrap_plan {
    uint32_t old_start, old_end, next_start, next_end, enter, timeout;
    struct state samples[2];
};

enum {
    ACCU_vwr_clock_code_OFFSET = 0x8000, ACCU_vwr_clock_code_BYTES = WRAP_LAUNCH_BYTES,
    ACCU_vwr_clock_plan_OFFSET = 0x8800, ACCU_vwr_clock_plan_BYTES = WRAP_PLAN_BYTES,
};
extern const uint32_t accu_rdp_vi_wrap_launch[WRAP_LAUNCH_BYTES / 4];
typedef unsigned (*wrap_launch_fn)(struct wrap_plan *, struct trial *);
ACCU_SCRATCH_CHECK(vwr_clock_code, WRAP_LAUNCH_BYTES, 32);
ACCU_SCRATCH_CHECK(vwr_clock_plan, sizeof(struct wrap_plan), 16);
ACCU_SCRATCH_BEFORE(vwr_clock_code, vwr_clock_plan);
_Static_assert(ACCU_vwr_clock_plan_OFFSET + ACCU_vwr_clock_plan_BYTES <= offsetof(__typeof__(arena), lower) &&
               offsetof(struct wrap_plan, old_start) == WRAP_PLAN_OLD_START &&
               offsetof(struct wrap_plan, old_end) == WRAP_PLAN_OLD_END &&
               offsetof(struct wrap_plan, next_start) == WRAP_PLAN_NEXT_START &&
               offsetof(struct wrap_plan, next_end) == WRAP_PLAN_NEXT_END &&
               offsetof(struct wrap_plan, enter) == WRAP_PLAN_ENTER &&
               offsetof(struct wrap_plan, timeout) == WRAP_PLAN_TIMEOUT &&
               offsetof(struct wrap_plan, samples) == WRAP_PLAN_SAMPLES,
               "VI wrap plan layout");
_Static_assert(offsetof(struct trial, epoch) == WRAP_EPOCH &&
               offsetof(struct trial, align_lo) == WRAP_EDGE_LO &&
               offsetof(struct trial, line_before) == WRAP_LINE_BEFORE &&
               offsetof(struct trial, line_after) == WRAP_LINE_AFTER &&
               offsetof(struct trial, sp_before) == WRAP_SP_BEFORE &&
               offsetof(struct trial, write[OLD_START]) == WRAP_START_CLOCK &&
               offsetof(struct trial, write[OLD_END]) == WRAP_END_CLOCK &&
               offsetof(struct trial, write[NEW_START]) == WRAP_NEXT_START_CLOCK &&
               offsetof(struct trial, write[NEW_END]) == WRAP_NEXT_END_CLOCK &&
               offsetof(struct trial, state[BEFORE_NEXT]) == WRAP_BEFORE_NEXT &&
               offsetof(struct trial, state[AFTER_START]) == WRAP_AFTER_START &&
               offsetof(struct trial, state[AFTER_NEXT]) == WRAP_AFTER_NEXT &&
               offsetof(struct trial, event) == WRAP_EVENTS &&
               sizeof(struct state) == WRAP_STATE_BYTES &&
               offsetof(struct state, start) == WRAP_STATE_START &&
               offsetof(struct state, end) == WRAP_STATE_END &&
               offsetof(struct state, current) == WRAP_STATE_CURRENT &&
               offsetof(struct state, status) == WRAP_STATE_STATUS &&
               offsetof(struct state, raw_mi) == WRAP_STATE_MI &&
               offsetof(struct state, beam) == WRAP_STATE_BEAM,
               "VI wrap state layout");

struct rdp_vi_wrap_report {
    uint32_t magic, version, ready, setup, tv, attempted, visits, trial_bytes;
    uint32_t upper, lower, upper_bytes, lower_bytes, framebuffer, depth, texture, scan;
    uint32_t vi[VI_REGS];
    struct trial trials[VISITS][WORKLOADS][LAYOUTS][VIDEOS];
};
#define report (*(struct rdp_vi_wrap_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");
_Static_assert(sizeof(struct trial) == WRAP_TRIAL_BYTES, "Trial packet layout");

static void sync_bus(void)
{
    __asm__ volatile("sync" ::: "memory");
}

/* Hold the event and write brackets at the same D-cache indices for
   all workload, layout and visit orders. The packet is archival only. */
enum { WRAP_LIVE_OFFSET = 0x20400 };
#define WRAP_LIVE (*(struct trial *)(ACCU_SCRATCH(probe_packet) + WRAP_LIVE_OFFSET))
_Static_assert(sizeof report <= WRAP_LIVE_OFFSET &&
               WRAP_LIVE_OFFSET + sizeof(struct trial) <= ACCU_probe_packet_BYTES,
               "Independent polling row after the VWR1 packet");
_Static_assert(((ACCU_PROBE_PACKET_OFFSET + WRAP_LIVE_OFFSET) & 0x1fff) + sizeof(struct trial) <=
               (ACCU_vwr_clock_plan_OFFSET & 0x1fff),
               "VWR1 plan and live row use disjoint D-cache indices");

static void wait_until(uint32_t epoch, uint32_t offset)
{
    while (TICKS_READ() - epoch < offset) {}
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
    return (*sp & 0xd) == 1 && !ai[1] && !(ai[3] & 0xc0000000) &&
           !((*pi | *si) & 3) && !(dp[STATUS] & (BUSY | FREEZE)) && !(*mi & (MI_DP | 1));
}

static bool prepare_ai(void)
{
    if (ai[1] || (ai[3] & 0x80000000))
        return false;
    ai[4] = 0x5f0;
    ai[2] = 1;
    const uint32_t begin = TICKS_READ();
    do {
        if (!ai[1] && !(ai[3] & 0xc0000000)) {
            ai[2] = 0;
            ai[3] = 0;
            sync_bus();
            return true;
        }
    } while (TICKS_READ() - begin < TICKS_FROM_MS(10));
    ai[2] = 0;
    return false;
}

static bool configure_video(void)
{
    const uint32_t mode[VI_REGS] = {
        VI_CONTROL, report.scan, SCAN_WIDTH, 1023, 0, 0x03e52239,
        525, 3093, 0x0c150c15, 0, V_VISIBLE, 0x000e0204, 512, 1024,
    };
    vi[0] = 0;
    for (unsigned n = 1; n < VI_REGS; ++n)
        if (n != 4)
            vi[n] = mode[n];
    vi[0] = VI_CONTROL;
    sync_bus();
    if (!wait_line(2) || !wait_line(0))
        return false;
    for (unsigned n = 0; n < VI_REGS; ++n)
        report.vi[n] = vi[n];
    return true;
}

static bool settle_video(struct trial *r, bool visible)
{
    if (!wait_line(522))
        return false;
    /* The closed horizontal gate can retain the preceding field's fetch
     * state. Drain an empty vertical field before setting either arm. */
    vi[9] = 0;
    vi[10] = V_EMPTY;
    sync_bus();
    if (!wait_line(0) || !wait_line(522))
        return false;
    r->mode_line = vi[4];
    vi[10] = V_VISIBLE;
    vi[9] = visible ? H_VISIBLE : 0;
    sync_bus();
    r->h_start = vi[9];
    return wait_line(0) && wait_line(522);
}

static bool align(struct trial *r)
{
    const uint32_t timeout = TICKS_FROM_MS(40);
    uint32_t last = TICKS_READ();
    const uint32_t begin = last;
    unsigned line = vi[4];
    do {
        const uint32_t at = TICKS_READ();
        const unsigned next = vi[4];
        if ((line & 0x3fe) == LINE - 2 && (next & 0x3fe) == LINE) {
            r->epoch = TICKS_READ();
            r->align_lo = last;
            r->line_before = line;
            r->line_after = next;
            return true;
        }
        last = at;
        line = next;
    } while (TICKS_READ() - begin < timeout);
    return false;
}

static void command(uint32_t **out, uint32_t hi, uint32_t lo)
{
    *(*out)++ = hi;
    *(*out)++ = lo;
}

static void primitive(uint32_t **out, unsigned workload, unsigned lobe, unsigned order)
{
    const bool narrow = workload == TEX_SHORT || workload == TEX_Z_SHORT || workload == FILL_SHORT;
    const unsigned x = lobe ? 138 : 14;
    const unsigned y = lobe ? 55 : 13;
    const unsigned width = (lobe ? 100 : 108) >> narrow;
    const unsigned rows = lobe ? 29 : 27;
    if (workload >= FILL_WIDE) {
        const uint32_t far = ((x + width - 1) << 14) | ((y + rows - 1) << 2);
        command(out, 0xf6000000 | far, (x << 14) | (y << 2));
        *out += DRAW_WORDS - 2; /* Match the ENDs and command bytes offered. */
        return;
    }

    const bool no_z_words = workload == TEX_WIDE || workload == TEX_SHORT;
    const unsigned bottom = (y + rows) << 2;
    const uint32_t words[DRAW_WORDS] = {
        [0] = (no_z_words ? 0x0e800000 : 0x0f800000) | bottom, [1] = (bottom << 16) | (y << 2),
        [2] = x << 16, [4] = x << 16, [6] = (x + width) << 16,
        [7] = 0u - (width << 16) / rows,
        [8] = 0x00ff00ff, [9] = 0x00ff00ff,
        [25] = 0x40000000, /* Constant S/T/W. Every group still reloads the tile. */
        /* 0E stops at word 39. Z-disabled 0F carries four zero words.
           The corresponding 0E slots are two qwords of NOP. */
        [40] = workload == DRAW ? (0x27000 - order * 0x240) << 13 : 0,
    };
    memcpy(*out, words, sizeof words);
    *out += DRAW_WORDS;
}

static void build_lists(unsigned workload)
{
    memset(arena.upper, 0, sizeof arena.upper);
    memset(arena.lower, 0, sizeof arena.lower);
    if (workload >= DRAW) {
        const bool fill = workload >= FILL_WIDE;
        const uint64_t combiner = RDPQ_COMBINER_TEX_SHADE;
        uint32_t *out = arena.upper;
        command(&out, 0xe7000000, 0);
        command(&out, 0xfc000000 | ((combiner >> 32) & 0xffffff), (uint32_t)combiner);
        command(&out, fill ? 0xef300000 : 0xef882c3f,
                workload == DRAW ? 0x00552078 : fill ? 0 : 0x005041c8);
        command(&out, 0xf5100400, 0x00080200);
        command(&out, 0xf2000000, (28 << 12) | 28);
        for (unsigned lobe = 0; lobe < 2; ++lobe) {
            if (lobe)
                out = arena.lower;
            for (unsigned g = 0; g < GROUPS; ++g) {
                command(&out, 0xe7000000, 0);
                if (fill) {
                    command(&out, 0xf7000000, ((uint32_t)texel[lobe] << 16) | texel[lobe]);
                    out += 6; /* NOPs in the texture setup slots. */
                } else {
                    command(&out, 0xfd100007, PhysicalAddr(arena.texture[lobe]));
                    command(&out, 0xf5100000, 7u << 24);
                    command(&out, 0xe6000000, 0);
                    command(&out, 0xf3000000, (7u << 24) | (63u << 12) | 1024);
                }
                for (unsigned n = 0; n < DRAWS; ++n)
                    primitive(&out, workload, lobe, g * DRAWS + n);
            }
        }
    }
    const unsigned upper_words = workload == SHORT ? 2 : UPPER_WORDS;
    const unsigned lower_words = workload == SHORT ? 2 : LOWER_WORDS;
    arena.lower[lower_words - 2] = 0xe9000000;
    memcpy(arena.upper + upper_words, arena.lower, lower_words * sizeof(uint32_t));
    data_cache_hit_writeback(arena.upper, sizeof arena.upper);
    data_cache_hit_writeback(arena.lower, sizeof arena.lower);
    sync_bus();
}

static uint32_t hash(const volatile uint16_t *data, unsigned halfwords)
{
    uint32_t h = 2166136261u;
    for (unsigned i = 0; i < halfwords; ++i)
        h = (h ^ data[i]) * 16777619u;
    return h;
}

static void ack_dp(void)
{
    *mi_mode = 0x800;
    sync_bus();
}

static bool prime(void)
{
    const uint32_t extent = (((WIDTH - 1) * 4) << 12) | (HEIGHT - 1) * 4;
    const uint32_t list[] = {
        0xe7000000, 0, 0xed000000, (WIDTH * 4 << 12) | HEIGHT * 4,
        0xef300000, 0, 0xff100000 | (WIDTH - 1), report.depth,
        0xf7000000, (FAR_Z << 16) | FAR_Z, 0xf6000000 | extent, 0,
        0xe7000000, 0, 0xff100000 | (WIDTH - 1), report.framebuffer,
        0xf7000000, (BG << 16) | BG, 0xf6000000 | extent, 0,
        0xe7000000, 0, 0xfe000000, report.depth, 0xe9000000, 0,
    };
    volatile uint16_t *const c = UncachedAddr(arena.color);
    volatile uint16_t *const z = UncachedAddr(arena.depth);
    for (unsigned i = 0; i < GUARDS; ++i) {
        c[i] = z[i] = GUARD;
        c[GUARDS + WIDTH * HEIGHT + i] = z[GUARDS + WIDTH * HEIGHT + i] = GUARD;
    }
    memcpy(arena.prime, list, sizeof list);
    data_cache_hit_writeback(arena.prime, sizeof list);
    sync_bus();
    dp[START] = PhysicalAddr(arena.prime);
    dp[END] = PhysicalAddr(arena.prime) + sizeof list;
    sync_bus();
    const uint32_t begin = TICKS_READ();
    do {
        if (*mi & MI_DP) {
            ack_dp();
            return quiet() && dp[CURRENT] == PhysicalAddr(arena.prime) + sizeof list;
        }
    } while (TICKS_READ() - begin < LIMIT);
    return false;
}

static struct state sample(uint32_t epoch)
{
    struct state s;
    s.time.lo = TICKS_READ() - epoch;
    s.current = dp[CURRENT];
    s.status = dp[STATUS];
    s.start = dp[START];
    s.end = dp[END];
    s.raw_mi = *mi;
    s.beam = vi[4];
    s.time.hi = TICKS_READ() - epoch;
    return s;
}

static void surfaces(struct trial *r)
{
    const volatile uint16_t *const c = UncachedAddr(arena.color);
    const volatile uint16_t *const z = UncachedAddr(arena.depth);
    const unsigned old = GUARDS + 20 * WIDTH + 24, next = GUARDS + 62 * WIDTH + 150;
    r->old_color = c[old];
    r->next_color = c[next];
    r->background = c[GUARDS];
    r->old_z = z[old];
    r->next_z = z[next];
    r->background_z = z[GUARDS];
    r->color_hash = hash(c + GUARDS, WIDTH * HEIGHT);
    r->depth_hash = hash(z + GUARDS, WIDTH * HEIGHT);
    for (unsigned i = 0; i < GUARDS; ++i) {
        const unsigned tail = GUARDS + WIDTH * HEIGHT + i;
        r->guards += (c[i] != GUARD) + (z[i] != GUARD) + (c[tail] != GUARD) + (z[tail] != GUARD);
    }
}

static void trial(struct trial *r, unsigned workload, bool wrap, bool visible)
{
    const unsigned upper_words = workload == SHORT ? 2 : UPPER_WORDS;
    const unsigned lower_words = workload == SHORT ? 2 : LOWER_WORDS;
    const uint32_t old_end = report.upper + upper_words * 4;
    const uint32_t successor = wrap ? report.lower : old_end;
    const uint32_t end = successor + lower_words * 4;
    const uint32_t *const next_words = wrap ? arena.lower : arena.upper + upper_words;
    build_lists(workload);
    r->upper_hash = hash(UncachedAddr(arena.upper), upper_words * 2);
    r->lower_hash = hash(UncachedAddr(next_words), lower_words * 2);
    r->texture_hash = hash(UncachedAddr(arena.texture), 2 * TILE_TEXELS);
    if (!settle_video(r, visible) || !prime()) {
        r->errors |= 1;
        return;
    }
    struct wrap_plan *const plan = (void *)ACCU_SCRATCH(vwr_clock_plan);
    *plan = (struct wrap_plan){
        .old_start = report.upper, .old_end = old_end, .next_start = wrap ? successor : 0,
        .next_end = end, .enter = successor + (wrap ? 0 : 8), .timeout = TICKS_FROM_MS(40),
    };
    unsigned errors = ((wrap_launch_fn)ACCU_SCRATCH(vwr_clock_code))(plan, r);
    if (errors) {
        r->errors |= errors;
        return;
    }
    ack_dp();
    r->ack = *mi;
    r->state[SETTLED] = sample(r->epoch);
    r->sp_after = *sp;
    if (!quiet())
        r->errors |= 4;
    surfaces(r);
}

enum { METRICS = EVENTS + 2 };
/* Visible minus blank Count envelopes from the two version 2 console captures. */
static const struct signed_window scanout[WORKLOADS][LAYOUTS][METRICS] = {
    [DRAW][LINEAR] = {{0, 0}, {22202, 37705}, {47290, 75336}, {49340, 75847}, {24180, 38276}, {-132, 2697}},
    [DRAW][WRAP] = {{22421, 23640}, {22421, 23640}, {47264, 48716}, {49561, 51015}, {23935, 25743}, {1403, 2953}},
    [TEX_WIDE][LINEAR] = {{0, 0}, {12726, 21321}, {25015, 41285}, {26041, 42568}, {11637, 20618}, {119, 2435}},
    [TEX_WIDE][WRAP] = {{12691, 13642}, {12691, 13642}, {24979, 25933}, {25758, 26953}, {11385, 13186}, {120, 1930}},
    [TEX_SHORT][LINEAR] = {{0, 0}, {8377, 9803}, {17075, 18250}, {17851, 18760}, {7795, 9354}, {-139, 1418}},
    [TEX_SHORT][WRAP] = {{5526, 9548}, {5526, 9548}, {10643, 18249}, {11162, 19017}, {4468, 9349}, {-135, 1419}},
    [TEX_Z_WIDE][LINEAR] = {{0, 0}, {11701, 13132}, {24504, 25926}, {25274, 26949}, {11893, 13706}, {121, 1669}},
    [TEX_Z_WIDE][WRAP] = {{11677, 13134}, {11677, 13134}, {24740, 25929}, {25764, 26951}, {11892, 13960}, {123, 1928}},
    [TEX_Z_SHORT][LINEAR] = {{0, 0}, {8121, 9291}, {17077, 18250}, {17593, 19014}, {8306, 9862}, {-137, 1418}},
    [TEX_Z_SHORT][WRAP] = {{4264, 9034}, {4520, 9034}, {9626, 18251}, {10151, 18763}, {4216, 9869}, {-137, 1414}},
    [FILL_WIDE][LINEAR] = {{0, 0}, {7608, 13130}, {14520, 24909}, {15034, 25414}, {6264, 12423}, {-398, 1414}},
    [FILL_WIDE][WRAP] = {{7573, 8265}, {7573, 8265}, {14741, 15693}, {15002, 15941}, {6516, 8082}, {-398, 908}},
    [FILL_SHORT][LINEAR] = {{0, 0}, {4277, 4945}, {8884, 9802}, {9400, 10056}, {3949, 5514}, {-390, 1163}},
    [FILL_SHORT][WRAP] = {{2711, 4939}, {2441, 4940}, {5524, 9802}, {5527, 10058}, {2168, 5513}, {-643, 1153}},
};

static struct signed_window difference(struct signed_window a, struct signed_window b)
{
    if ((!a.lo && !a.hi) || (!b.lo && !b.hi))
        return (struct signed_window){0, 0};
    return (struct signed_window){a.lo - b.hi, a.hi - b.lo};
}

static void intervals(const struct trial *r, unsigned work, bool wrap, struct signed_window out[METRICS])
{
    const uint32_t old_end = report.upper + (work == SHORT ? 8 : report.upper_bytes);
    const uint32_t successor = wrap ? report.lower : old_end;
    const uint32_t end = successor + (work == SHORT ? 8 : report.lower_bytes);
    const struct signed_window first_offer = {r->write[OLD_END].lo, r->write[OLD_END].hi};
    struct signed_window edge[EVENTS];
    for (unsigned i = 0; i < EVENTS; ++i) {
        const struct state *prev = &r->event[i].before;
        const bool already[] = {
            !(prev->status & PENDING),
            prev->current >= successor + (wrap ? 0 : 8) && prev->current <= end,
            prev->current == end,
            prev->raw_mi & MI_DP,
        };
        const unsigned lo = prev->time.lo > r->write[NEW_END].lo ? prev->time.lo : r->write[NEW_END].lo;
        edge[i] = already[i] || !r->event[i].after.time.hi ? (struct signed_window){0, 0}
            : (struct signed_window){lo, r->event[i].after.time.hi};
        out[i] = difference(edge[i], first_offer);
    }
    out[EVENTS] = difference(edge[TERMINAL], edge[ENTER]);
    out[EVENTS + 1] = difference(edge[RAW_DP], edge[TERMINAL]);
}

static bool valid_timing(unsigned work, unsigned layout)
{
    if (work == SHORT || work == NOP)
        return true;
    struct signed_window deltas[METRICS][VISITS];
    for (unsigned v = 0; v < VISITS; ++v) {
        const struct trial *pair = report.trials[v][work][layout];
        struct signed_window blank[METRICS], visible[METRICS];
        intervals(&pair[0], work, layout == WRAP, blank);
        intervals(&pair[1], work, layout == WRAP, visible);
        for (unsigned i = 0; i < METRICS; ++i)
            deltas[i][v] = difference(visible[i], blank[i]);
    }
    for (unsigned i = 0; i < METRICS; ++i) {
        const struct signed_window band = scanout[work][layout][i];
        if (!band.lo && !band.hi)
            continue;
        unsigned count = 0;
        for (unsigned v = 0; v < VISITS; ++v) {
            const struct signed_window delta = deltas[i][v];
            if (delta.lo || delta.hi)
                deltas[i][count++] = delta;
            else if (i != CLEAR)
                return false;
        }
        if (count && !accu_score_all_overlaps(deltas[i], count, band))
            return false;
    }
    return true;
}

static bool valid_trial(const struct trial *r, unsigned work, bool wrap, bool visible)
{
    const uint32_t old_end = report.upper + (work == SHORT ? 8 : report.upper_bytes);
    const uint32_t successor = wrap ? report.lower : old_end;
    const uint32_t end = successor + (work == SHORT ? 8 : report.lower_bytes);
    const struct state *before = &r->state[BEFORE_NEXT], *start = &r->state[AFTER_START];
    const struct state *cut = &r->state[AFTER_NEXT], *done = &r->state[SETTLED];
    const uint32_t launch = r->epoch - r->align_lo;
    if (r->errors || !launch || launch > 256 || r->h_start != (visible ? H_VISIBLE : 0) ||
        (r->mode_line & 0x3fe) != 522 || (r->line_before & 0x3fe) != LINE - 2 ||
        (r->line_after & 0x3fe) != LINE || before->end != old_end || before->start != report.upper ||
        cut->end != end || done->start != (wrap ? successor : report.upper) ||
        done->end != end || done->current != end || (done->status & (BUSY | FREEZE)) ||
        ((before->raw_mi | start->raw_mi | done->raw_mi | r->ack) & (MI_DP | 1)) ||
        ((before->status | start->status | cut->status) & FREEZE) ||
        (r->sp_before & 0xd) != 1 || (r->sp_after & 0xd) != 1 ||
        (work == SHORT && (before->current != old_end || (cut->status & PENDING))))
        return false;
    for (unsigned i = 0; i < WRITES; ++i)
        if (r->write[i].lo < deadlines[i] || r->write[i].hi < r->write[i].lo ||
            r->write[i].hi > deadlines[i] + 256)
            return false;
    for (unsigned i = 0; i < EVENTS; ++i)
        if (!r->event[i].after.time.hi)
            return false;
    if (wrap && work >= DRAW &&
        ((start->status & PENDING) != 0x400 || (cut->status & PENDING) != PENDING ||
         cut->start != successor || (cut->raw_mi & MI_DP) ||
         cut->current < report.upper || cut->current >= old_end))
        return false;
    if (r->guards || r->background != BG || r->background_z != FAR_Z)
        return false;
    if (work == SHORT || work == NOP) {
        if (r->old_color != BG || r->next_color != BG)
            return false;
    } else if (r->old_color == BG || r->next_color == BG || r->old_color == r->next_color) {
        return false;
    }
    if (work == DRAW) {
        if (r->old_z == FAR_Z || r->next_z == FAR_Z)
            return false;
    } else if (r->old_z != FAR_Z || r->next_z != FAR_Z ||
               r->depth_hash != report.trials[0][NOP][LINEAR][0].depth_hash) {
        return false;
    }
    const struct trial *reference = &report.trials[0][work][LINEAR][0];
    return r->upper_hash == reference->upper_hash && r->lower_hash == reference->lower_hash &&
           r->texture_hash == reference->texture_hash && r->color_hash == reference->color_hash &&
           r->depth_hash == reference->depth_hash && r->old_color == reference->old_color &&
           r->next_color == reference->next_color && r->old_z == reference->old_z &&
           r->next_z == reference->next_z;
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    FIXTURE_CLEAR(PROBE_WORKSPACE);
    memset(&report, 0, sizeof report);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    report.magic = MAGIC;
    report.version = 2;
    report.tv = get_tv_type();
    report.visits = VISITS;
    report.trial_bytes = sizeof(struct trial);
    report.upper = PhysicalAddr(arena.upper);
    report.lower = PhysicalAddr(arena.lower);
    report.upper_bytes = UPPER_WORDS * 4;
    report.lower_bytes = LOWER_WORDS * 4;
    report.framebuffer = PhysicalAddr(arena.color + GUARDS);
    report.depth = PhysicalAddr(arena.depth + GUARDS);
    report.texture = PhysicalAddr(arena.texture);
    report.scan = PhysicalAddr(arena.scan);
    for (unsigned n = 0; n < SCAN_WIDTH * SCAN_HEIGHT; ++n)
        arena.scan[n] = (n / SCAN_WIDTH & 8) ? 0x2109 : 0x8421;
    for (unsigned lobe = 0; lobe < 2; ++lobe) {
        for (unsigned n = 0; n < TILE_TEXELS; ++n)
            arena.texture[lobe][n] = n & 1 ? (texel[lobe] ^ 0x0840) : texel[lobe];
    }
    data_cache_hit_writeback(arena.scan, sizeof arena.scan);
    data_cache_hit_writeback(arena.texture, sizeof arena.texture);
    if (report.tv != TV_NTSC || !prepare_ai() || !quiet() || !configure_video()) {
        report.setup = 1;
    } else {
        accu_install_code(ACCU_SCRATCH(vwr_clock_code), accu_rdp_vi_wrap_launch, sizeof accu_rdp_vi_wrap_launch);
        WRAP_LIVE = (struct trial){0};
        trial(&WRAP_LIVE, DRAW, false, false);
        if (WRAP_LIVE.errors) {
            report.trials[0][DRAW][LINEAR][0] = WRAP_LIVE;
            report.setup = 3;
            goto export;
        }
        for (unsigned visit = 0; visit < VISITS; ++visit) {
            for (unsigned slot = 0; slot < WORKLOADS * LAYOUTS * VIDEOS; ++slot) {
                const unsigned index = (visit & 1) ? WORKLOADS * LAYOUTS * VIDEOS - 1 - slot : slot;
                const unsigned workload = index / 4, layout = (index >> 1) & 1, visible = index & 1;
                struct trial *const r = &WRAP_LIVE;
                *r = (struct trial){.sequence = ++report.attempted};
                trial(r, workload, layout == WRAP, visible);
                report.trials[visit][workload][layout][visible] = *r;
                if (r->errors) {
                    report.setup = 2;
                    goto export;
                }
            }
        }
    }
export:
    report.ready = 1;
    data_cache_hit_writeback(&report, sizeof report);
    accu_probe_capture(PROBE_ID, &report, sizeof report);
    unsigned timing_failed = 0;
    unsigned failed = report.setup;
    if (!failed) {
        for (unsigned p = 0; p < VISITS; ++p)
            for (unsigned work = 0; work < WORKLOADS; ++work)
                for (unsigned layout = 0; layout < LAYOUTS; ++layout)
                    for (unsigned visible = 0; visible < VIDEOS; ++visible)
                        if (!valid_trial(&report.trials[p][work][layout][visible], work, layout, visible))
                            ++failed;
        if (!failed)
            for (unsigned work = 0; work < WORKLOADS; ++work)
                for (unsigned layout = 0; layout < LAYOUTS; ++layout)
                    timing_failed |= !valid_timing(work, layout);
        for (unsigned shape = 0; shape < 2; ++shape) {
            const struct trial *a = &report.trials[0][TEX_WIDE + shape][LINEAR][0];
            const struct trial *b = &report.trials[0][TEX_Z_WIDE + shape][LINEAR][0];
            failed += a->color_hash != b->color_hash || a->depth_hash != b->depth_hash ||
                      a->old_color != b->old_color || a->next_color != b->next_color ||
                      a->old_z != b->old_z || a->next_z != b->next_z;
        }
    }
    accu_exact_scored(result, failed | (timing_failed ? 0x80000000u : 0), 0x80000000u);
}
