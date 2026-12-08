#define FIXTURE_BUFFER(name) ACCU_PROBE_BUFFER(name)
#define FIXTURE_CLEAR(name) ACCU_PROBE_CLEAR_BUFFERS(name)

#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include "../tests/rdp_rsp_offers/producer.h"

#include <libdragon.h>
#include <stdint.h>

enum {
    MAGIC = 0x524f4631, VISITS = 3, PHASES = 2, BINARY = 2,
    WIDTH = 256, HEIGHT = 128, GUARDS = 16, SCAN_WIDTH = 320, SCAN_HEIGHT = 240,
    VI_REGS = 14, DEVICES = 8, CONTROL = 0x13016, H_VISIBLE = 0x006c02ec,
    HALF_GROUPS = 8, LOBE_GROUPS = 2 * HALF_GROUPS, GROUP_WORDS = 54,
    OLD_WORDS = LOBE_GROUPS * GROUP_WORDS, NEXT_WORDS = LOBE_GROUPS * GROUP_WORDS + 2,
    BG = 0x296b, Z_CLEAR = 0xfffc, GUARD = 0x38e7,
    MI_SP = 1, MI_DP = 0x20, PENDING = 0x600, BUSY = 0x740, FREEZE = 2,
    LIMIT = 1500000, STEP = 256, LATE_STEP = 1024, CUTS = 4, RELEASE = 640,
    BAD_SETUP = 1, BAD_BEAM = 2, BAD_TIME = 4, BAD_LOG = 8, BAD_ACK = 16, BAD_DATA = 32,
};
enum { START, END, CURRENT, STATUS };
enum { PROMOTION, BREAK_EDGE, TERMINAL, DP_EDGE, EVENTS };

static const unsigned phases[PHASES] = {114, 242};
static const unsigned checkpoints[CUTS] = {16384, 49152, 98304, 750000};
static volatile uint32_t *const dp = (void *)0xa4100000, *const vi = (void *)0xa4400000;
static volatile uint32_t *const mi_mode = (void *)0xa4300000, *const ai = (void *)0xa4500000;
static volatile uint32_t *const sp = (void *)0xa4040010, *const pc = (void *)0xa4080000;
static volatile uint32_t *const dmem = (void *)0xa4000000, *const imem = (void *)0xa4001000;
static volatile const uint32_t *const mi = (void *)0xa4300008;
static volatile const uint32_t *const pi = (void *)0xa4600010, *const si = (void *)0xa4800018;
extern const uint32_t producer_code[], producer_code_end[];

static _Alignas(2048) struct {
    _Alignas(2048) uint32_t lower[NEXT_WORDS];
    _Alignas(2048) uint32_t upper[OLD_WORDS + NEXT_WORDS];
    _Alignas(64) uint32_t prime[64];
    _Alignas(2048) uint16_t color[WIDTH * HEIGHT + 2 * GUARDS];
    _Alignas(2048) uint16_t depth[WIDTH * HEIGHT + 2 * GUARDS];
    _Alignas(2048) uint32_t scan[SCAN_WIDTH * SCAN_HEIGHT / 2];
} arena FIXTURE_BUFFER(PROBE_WORKSPACE);

struct bracket { uint32_t lo, hi; };
struct state { struct bracket count; uint32_t beam, start, end, current, status, sp, mi; };
struct event { struct state previous, first; };
struct trial {
    uint32_t sequence, errors, phase, visible, wrap, draw, epoch, h_start;
    uint32_t expected[OFFER_COUNT], log[OFFER_COUNT + 2];
    uint32_t color_hash, depth_hash, guards, old_color, next_color, background, old_z, next_z, background_z;
    uint32_t sp_ack, dp_ack, final_pc, upper_hash, lower_hash;
    struct bracket line, release;
    uint32_t previous_line, new_line;
    struct state pre, cuts[CUTS], settled;
    struct event offer[OFFER_COUNT], event[EVENTS];
};
struct rdp_rsp_offers_report {
    uint32_t magic, version, ready, setup, tv, ram, completed, stride;
    uint32_t upper, lower, old_bytes, next_bytes, color, depth, scan, text_words;
    uint32_t vi[VI_REGS], initial[DEVICES], final[DEVICES];
    struct trial rows[VISITS][PHASES][BINARY][BINARY][BINARY];
};
#define report (*(struct rdp_rsp_offers_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");
_Static_assert(sizeof(struct trial) == 944 && sizeof report == 45496, "USB packet layout");

static void fence(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static uint32_t bus(const void *address)
{
    return PhysicalAddr(address);
}

static void delay(uint32_t epoch, uint32_t ticks)
{
    while (TICKS_READ() - epoch < ticks) {}
}

static void devices(uint32_t out[DEVICES])
{
    out[0] = *sp;
    out[1] = dp[STATUS];
    out[2] = ai[1];
    out[3] = ai[3];
    out[4] = *pi;
    out[5] = *si;
    out[6] = *mi;
    out[7] = dp[CURRENT];
}

static bool quiet(const uint32_t dev[DEVICES])
{
    return (dev[0] & 0xd) == 1 && !(dev[1] & (BUSY | FREEZE | 1)) && !dev[2] &&
           !(dev[3] & 0xc0000000) && !((dev[4] | dev[5]) & 3) && !(dev[6] & 0x37);
}

static bool idle_audio(void)
{
    if (ai[1] || (ai[3] & 0x80000000))
        return false;
    ai[4] = 1520;
    ai[2] = 1;
    const uint32_t start = TICKS_READ();
    do {
        if (!ai[1] && !(ai[3] & 0xc0000000)) {
            ai[2] = 0;
            ai[3] = 0;
            fence();
            return true;
        }
    } while (TICKS_READ() - start < TICKS_FROM_MS(10));
    ai[2] = 0;
    return false;
}

static void program_video(const uint32_t regs[VI_REGS])
{
    vi[0] = 0;
    for (unsigned i = 1; i < VI_REGS; ++i)
        if (i != 4)
            vi[i] = regs[i];
    vi[0] = regs[0];
    fence();
}

static bool wait_line(unsigned line)
{
    const uint32_t start = TICKS_READ();
    do {
        if ((vi[4] & 0x3fe) == line)
            return true;
    } while (TICKS_READ() - start < TICKS_FROM_MS(40));
    return false;
}

static bool video(struct trial *r, bool visible)
{
    if (!wait_line(522))
        return false;
    vi[9] = visible ? H_VISIBLE : 0;
    fence();
    if (!wait_line(0) || !wait_line(522))
        return false;
    r->h_start = vi[9];
    return r->h_start == (visible ? H_VISIBLE : 0);
}

static bool align(struct trial *r)
{
    uint32_t old = vi[4];
    const uint32_t start = TICKS_READ();
    uint32_t previous = start;
    do {
        const uint32_t lo = TICKS_READ();
        const uint32_t line = vi[4];
        if ((old & 0x3fe) == r->phase - 2 && (line & 0x3fe) == r->phase) {
            uint32_t epoch;
            __asm__ volatile("mfc0 %0,$9; nop; nop" : "=r"(epoch) :: "memory");
            r->epoch = epoch;
            r->line = (struct bracket){previous, epoch};
            r->previous_line = old;
            r->new_line = line;
            return true;
        }
        old = line;
        previous = lo;
    } while (TICKS_READ() - start < TICKS_FROM_MS(40));
    return false;
}

static uint32_t hash(const volatile uint32_t *p, unsigned words)
{
    uint32_t h = 2166136261u;
    for (unsigned i = 0; i < words; ++i)
        h = (h ^ p[i]) * 16777619u;
    return h;
}

static void draw_lobe(uint32_t *list, bool successor)
{
    const unsigned x = successor ? 64 : 16;
    const unsigned y = successor ? 71 : 9;
    const unsigned width = successor ? 144 : 208;
    const unsigned height = successor ? 39 : 52;
    const unsigned bottom = (y + height) * 4;
    for (unsigned i = 0; i < LOBE_GROUPS; ++i) {
        const uint32_t commands[] = {
            [0] = 0xe7000000,
            [2] = 0x0d800000 | bottom, [3] = (bottom << 16) | (y << 2),
            [4] = (x + width) << 16, [6] = x << 16, [8] = (x + width) << 16,
            [10] = successor ? 0x000000c8 : 0x00f00000,
            [11] = successor ? 0x00ff00ff : 0x000000ff,
            [26] = (0x5900 - i * 0x100) << 16,
        };
        memcpy(list + i * GROUP_WORDS, commands, sizeof commands);
    }
}

static void lists(struct trial *r, bool draw)
{
    memset(arena.upper, 0, sizeof arena.upper);
    memset(arena.lower, 0, sizeof arena.lower);
    if (draw) {
        draw_lobe(arena.upper, false);
        draw_lobe(arena.lower, true);
    }
    arena.lower[NEXT_WORDS - 2] = 0xe9000000;
    memcpy(arena.upper + OLD_WORDS, arena.lower, sizeof arena.lower);
    data_cache_hit_writeback(arena.upper, sizeof arena.upper);
    data_cache_hit_writeback(arena.lower, sizeof arena.lower);
    fence();
    r->upper_hash = hash(UncachedAddr(arena.upper), OLD_WORDS);
    r->lower_hash = hash(UncachedAddr(r->wrap ? arena.lower : arena.upper + OLD_WORDS), NEXT_WORDS);
}

static bool prime(void)
{
    const uint32_t extent = (((WIDTH - 1) * 4) << 12) | (HEIGHT - 1) * 4;
    const uint64_t shade = RDPQ_COMBINER_SHADE;
    const uint32_t list[] = {
        0xe7000000, 0, 0xed000000, (WIDTH * 4 << 12) | HEIGHT * 4,
        0xef300000, 0, 0xff100000 | (WIDTH - 1), report.depth,
        0xf7000000, (Z_CLEAR << 16) | Z_CLEAR, 0xf6000000 | extent, 0,
        0xe7000000, 0, 0xff100000 | (WIDTH - 1), report.color,
        0xf7000000, (BG << 16) | BG, 0xf6000000 | extent, 0,
        0xe7000000, 0, 0xfe000000, report.depth, 0xef882c3f, 0x00552078,
        0xfc000000 | ((shade >> 32) & 0xffffff), (uint32_t)shade, 0xe9000000, 0,
    };
    volatile uint16_t *const c = UncachedAddr(arena.color);
    volatile uint16_t *const z = UncachedAddr(arena.depth);
    for (unsigned i = 0; i < GUARDS; ++i) {
        const unsigned tail = GUARDS + WIDTH * HEIGHT + i;
        c[i] = c[tail] = z[i] = z[tail] = GUARD;
    }
    memcpy(arena.prime, list, sizeof list);
    data_cache_hit_writeback(arena.prime, sizeof list);
    fence();
    const uint32_t end = bus(arena.prime) + sizeof list;
    dp[START] = bus(arena.prime);
    dp[END] = end;
    fence();
    const uint32_t start = TICKS_READ();
    do {
        if (*mi & MI_DP) {
            *mi_mode = 0x800;
            fence();
            return dp[CURRENT] == end && !(*mi & MI_DP) && !(dp[STATUS] & (BUSY | FREEZE));
        }
    } while (TICKS_READ() - start < LIMIT);
    return false;
}

static void load_producer(struct trial *r, uint32_t successor)
{
    const unsigned first = HALF_GROUPS * GROUP_WORDS * sizeof(uint32_t);
    for (unsigned i = 0; i < report.text_words; ++i)
        imem[i] = producer_code[i];
    dmem[START_ADDRESS / 4] = report.upper;
    dmem[WRAP_ADDRESS / 4] = r->wrap ? successor : 0;
    r->expected[0] = report.upper + first;
    r->expected[1] = report.upper + report.old_bytes;
    r->expected[2] = successor + first;
    r->expected[3] = successor + report.next_bytes;
    for (unsigned i = 0; i < OFFER_COUNT; ++i)
        dmem[END_ADDRESSES / 4 + i] = r->expected[i];
    for (unsigned i = 0; i < OFFER_COUNT + 2; ++i)
        dmem[OFFER_LOG / 4 + i] = 0;
    *pc = 0;
    *sp = SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_SET_INTR_BREAK |
          SP_WSTATUS_CLEAR_SSTEP;
    fence();
}

static struct state sample(uint32_t epoch)
{
    struct state s;
    s.count.lo = TICKS_READ() - epoch;
    s.current = dp[CURRENT];
    s.end = dp[END];
    s.start = dp[START];
    s.status = dp[STATUS];
    s.mi = *mi;
    s.sp = *sp;
    s.beam = vi[4];
    s.count.hi = TICKS_READ() - epoch;
    return s;
}

static void observed(struct event *e, bool predicate, const struct state *before, const struct state *now)
{
    if (!e->first.count.hi && predicate)
        *e = (struct event){*before, *now};
}

static bool observe_work(struct trial *r, uint32_t successor)
{
    const uint32_t end = r->expected[OFFER_COUNT - 1];
    struct state previous = r->pre;
    unsigned cut = 0;
    unsigned due = r->release.hi;
    while (due < LIMIT) {
        delay(r->epoch, due);
        const struct state s = sample(r->epoch);
        for (unsigned i = 0; i < OFFER_COUNT; ++i)
            observed(&r->offer[i], s.end == r->expected[i], &previous, &s);
        observed(&r->event[BREAK_EDGE], (s.mi & MI_SP) && (s.sp & 3) == 3, &previous, &s);
        observed(&r->event[DP_EDGE], s.mi & MI_DP, &previous, &s);
        const bool entered = s.current >= successor + (r->wrap ? 0 : 8) &&
                             s.current <= end && !(s.status & PENDING);
        observed(&r->event[PROMOTION], entered, &previous, &s);
        observed(&r->event[TERMINAL], s.end == end && s.current == end, &previous, &s);
        if (cut < CUTS && s.count.lo >= checkpoints[cut])
            r->cuts[cut++] = s;
        if (cut == CUTS && r->event[BREAK_EDGE].first.count.hi && r->event[DP_EDGE].first.count.hi &&
                s.current == end && s.end == end && !(s.status & (BUSY | FREEZE))) {
            r->settled = s;
            return true;
        }
        previous = s;
        due += cut >= CUTS - 1 ? LATE_STEP : STEP;
    }
    r->settled = previous;
    return false;
}

static void surfaces(struct trial *r)
{
    const volatile uint16_t *const c = UncachedAddr(arena.color);
    const volatile uint16_t *const z = UncachedAddr(arena.depth);
    const unsigned old = GUARDS + 22 * WIDTH + 40;
    const unsigned next = GUARDS + 86 * WIDTH + 102;
    r->old_color = c[old];
    r->next_color = c[next];
    r->background = c[GUARDS];
    r->old_z = z[old];
    r->next_z = z[next];
    r->background_z = z[GUARDS];
    r->color_hash = hash(UncachedAddr(arena.color), sizeof arena.color / 4);
    r->depth_hash = hash(UncachedAddr(arena.depth), sizeof arena.depth / 4);
    for (unsigned i = 0; i < GUARDS; ++i) {
        const unsigned tail = GUARDS + WIDTH * HEIGHT + i;
        r->guards += (c[i] != GUARD) + (z[i] != GUARD) + (c[tail] != GUARD) + (z[tail] != GUARD);
    }
    if (r->guards || r->background != BG || r->background_z != Z_CLEAR)
        r->errors |= BAD_DATA;
}

static void trial(struct trial *r, unsigned phase, bool visible, bool wrap, bool draw)
{
    r->phase = phase;
    r->visible = visible;
    r->wrap = wrap;
    r->draw = draw;
    const uint32_t successor = wrap ? report.lower : report.upper + report.old_bytes;
    lists(r, draw);
    if (!video(r, visible) || !prime()) {
        r->errors |= BAD_SETUP;
        return;
    }
    load_producer(r, successor);
    if (!align(r)) {
        r->errors |= BAD_BEAM;
        return;
    }
    r->pre = sample(r->epoch);
    delay(r->epoch, RELEASE);
    r->release.lo = TICKS_READ() - r->epoch;
    *sp = SP_WSTATUS_CLEAR_HALT;
    fence();
    r->release.hi = TICKS_READ() - r->epoch;
    if (!observe_work(r, successor)) {
        r->errors |= BAD_TIME;
        return;
    }
    for (unsigned i = 0; i < OFFER_COUNT + 2; ++i)
        r->log[i] = dmem[OFFER_LOG / 4 + i];
    r->final_pc = *pc;
    if (memcmp(r->log, r->expected, sizeof r->expected) ||
            r->log[OFFER_COUNT] != OFFER_COUNT * DELAY_ROUNDS * (DELAY_ROUNDS - 1) / 2 ||
            r->log[OFFER_COUNT + 1] != FINISH_TAG)
        r->errors |= BAD_LOG;
    *sp = SP_WSTATUS_CLEAR_INTR;
    fence();
    r->sp_ack = *mi;
    *mi_mode = 0x800;
    fence();
    r->dp_ack = *mi;
    if ((r->sp_ack & (MI_SP | MI_DP)) != MI_DP || (r->dp_ack & (MI_SP | MI_DP)))
        r->errors |= BAD_ACK;
    surfaces(r);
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
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    report.magic = MAGIC;
    report.version = 1;
    report.tv = get_tv_type();
    report.ram = get_memory_size();
    report.stride = sizeof(struct trial);
    report.upper = bus(arena.upper);
    report.lower = bus(arena.lower);
    report.old_bytes = OLD_WORDS * sizeof(uint32_t);
    report.next_bytes = NEXT_WORDS * sizeof(uint32_t);
    report.color = bus(arena.color + GUARDS);
    report.depth = bus(arena.depth + GUARDS);
    report.scan = bus(arena.scan);
    report.text_words = producer_code_end - producer_code;
    uint32_t saved[VI_REGS];
    for (unsigned i = 0; i < VI_REGS; ++i)
        saved[i] = vi[i];
    if (report.tv != TV_NTSC || !idle_audio() || report.text_words > 1024) {
        report.setup = BAD_SETUP;
    } else {
        dp[STATUS] = 1; /* Clear XBUS. */
        fence();
        devices(report.initial);
        if (!quiet(report.initial)) {
            report.setup = BAD_SETUP;
            goto finish;
        }
        uint32_t *const scan = UncachedAddr(arena.scan);
        for (unsigned i = 0; i < sizeof arena.scan / sizeof arena.scan[0]; ++i)
            scan[i] = (i / (SCAN_WIDTH / 2) & 16) ? 0x6329294bu : 0x20d93defu;
        const uint32_t mode[VI_REGS] = {
            CONTROL, report.scan, SCAN_WIDTH, 1023, 0, 0x03e52239,
            525, 3093, 0x0c150c15, 0, 0x002501ff, 0x000e0204, 512, 1024,
        };
        program_video(mode);
        if (!wait_line(0) || !wait_line(522)) {
            report.setup = BAD_BEAM;
            goto finish;
        }
        for (unsigned i = 0; i < VI_REGS; ++i)
            report.vi[i] = vi[i];
        for (unsigned visit = 0; visit < VISITS; ++visit) {
            for (unsigned j = 0; j < PHASES * 8; ++j) {
                const unsigned index = visit & 1 ? PHASES * 8 - 1 - j : j;
                const unsigned line = index >> 3, draw = (index >> 2) & 1;
                const unsigned wrap = (index >> 1) & 1, visible = index & 1;
                struct trial *const r = &report.rows[visit][line][draw][wrap][visible];
                r->sequence = report.completed + 1;
                trial(r, phases[line], visible, wrap, draw);
                if (r->errors) {
                    report.setup = r->errors;
                    goto finish;
                }
                ++report.completed;
            }
        }
        devices(report.final);
        if (!quiet(report.final))
            report.setup = BAD_SETUP;
    }
finish:
    if (report.setup) {
        *sp = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR;
        *mi_mode = 0x800;
        fence();
    }
    program_video(saved);
    report.ready = 1;
    data_cache_hit_writeback(&report, sizeof report);
    data_cache_hit_writeback(&report, sizeof report);
    accu_probe_capture(PROBE_ID, &report, sizeof report);
    accu_exact(result, report.setup, 0);
}
