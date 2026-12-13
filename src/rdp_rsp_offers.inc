#define FIXTURE_BUFFER(name) ACCU_PROBE_BUFFER(name)
#define FIXTURE_CLEAR(name) ACCU_PROBE_CLEAR_BUFFERS(name)

#include "memory_map.h"
#include "probe_devices.h"
#include "probe_capture.h"
#include "probe_timing.h"
#include "rdram_fixtures.h"
#include "rdp_vi.h"

#include "../tests/rdp_rsp_offers/producer.h"

#include <libdragon.h>
#include <stdint.h>

enum {
    MAGIC = 0x524f4631, VISITS = 3, PHASES = 2, BINARY = 2,
    WIDTH = 256, HEIGHT = 128, GUARDS = 16, SCAN_WIDTH = 320, SCAN_HEIGHT = 240,
    VI_REGS = 14, DEVICES = 8, CONTROL = 0x13016, H_VISIBLE = 0x006c02ec,
    HALF_GROUPS = 8, LOBE_GROUPS = 2 * HALF_GROUPS, GROUP_WORDS = 54,
    OLD_WORDS = LOBE_GROUPS * GROUP_WORDS, NEXT_WORDS = LOBE_GROUPS * GROUP_WORDS + 2,
    BASE_MODE = 0x00552078, IMAGE_READ = 0x40, Z_COMPARE_UPDATE = 0x30,
    BG = 0x296b, Z_CLEAR = 0xfffc, Z_NEAR = 0, GUARD = 0x38e7, SURFACE_OFFSET = 0x400000,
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
    /* Relocate the whole standalone layout by 0x180000 within device 0. */
    uint8_t pad[0xc000];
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

static uint16_t depth_clear(void)
{
    return report.version >= ACCU_RDP_OFFERS_LONG && (report.version & 1) ? Z_NEAR : Z_CLEAR;
}

static void draw_lobe(uint32_t *list, bool successor, unsigned version)
{
    const bool narrow = version >= ACCU_RDP_OFFERS_NARROW;
    const bool longer = version >= ACCU_RDP_OFFERS_LONG;
    const unsigned x = successor ? (narrow ? 94 : 64) : (narrow ? 34 : 16);
    const unsigned y = successor ? 71 : 9;
    const unsigned width = successor ? (narrow ? 20 : 144) : (longer ? 14 : narrow ? 28 : 208);
    const unsigned height = successor ? 39 : (longer ? 104 : 52);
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
        draw_lobe(arena.upper, false, report.version);
        draw_lobe(arena.lower, true, report.version);
    }
    arena.lower[NEXT_WORDS - 2] = 0xe9000000;
    memcpy(arena.upper + OLD_WORDS, arena.lower, sizeof arena.lower);
    data_cache_hit_writeback(arena.upper, sizeof arena.upper);
    data_cache_hit_writeback(arena.lower, sizeof arena.lower);
    fence();
    r->upper_hash = hash(UncachedAddr(arena.upper), OLD_WORDS);
    r->lower_hash = hash(UncachedAddr(r->wrap ? arena.lower : arena.upper + OLD_WORDS), NEXT_WORDS);
}

static volatile uint16_t *color_words(void)
{
    return (volatile uint16_t *)(uintptr_t)(0xa0000000u | report.color) - GUARDS;
}

static bool prime(uint32_t mode, volatile uint16_t *z)
{
    const uint32_t extent = (((WIDTH - 1) * 4) << 12) | (HEIGHT - 1) * 4;
    const uint64_t shade = RDPQ_COMBINER_SHADE;
    const uint32_t clear = depth_clear();
    const uint32_t list[] = {
        0xe7000000, 0, 0xed000000, (WIDTH * 4 << 12) | HEIGHT * 4,
        0xef300000, 0, 0xff100000 | (WIDTH - 1), report.depth,
        0xf7000000, (clear << 16) | clear, 0xf6000000 | extent, 0,
        0xe7000000, 0, 0xff100000 | (WIDTH - 1), report.color,
        0xf7000000, (BG << 16) | BG, 0xf6000000 | extent, 0,
        0xe7000000, 0, 0xfe000000, report.depth, 0xef882c3f, mode,
        0xfc000000 | ((shade >> 32) & 0xffffff), (uint32_t)shade, 0xe9000000, 0,
    };
    volatile uint16_t *const c = color_words();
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

/* Keep the polling loop's register and stack layout independent of list
 * priming, surface placement and readback. */
__attribute__((noinline)) static bool observe_work(struct trial *r, uint32_t successor)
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

static void surfaces(struct trial *r, const volatile uint16_t *z)
{
    const volatile uint16_t *const c = color_words();
    const unsigned old = GUARDS + 22 * WIDTH + 40;
    const unsigned next = GUARDS + 86 * WIDTH + 102;
    r->old_color = c[old];
    r->next_color = c[next];
    r->background = c[GUARDS];
    r->old_z = z[old];
    r->next_z = z[next];
    r->background_z = z[GUARDS];
    r->color_hash = hash((const volatile uint32_t *)c, sizeof arena.color / 4);
    r->depth_hash = hash((const volatile uint32_t *)z, sizeof arena.depth / 4);
    for (unsigned i = 0; i < GUARDS; ++i) {
        const unsigned tail = GUARDS + WIDTH * HEIGHT + i;
        r->guards += (c[i] != GUARD) + (z[i] != GUARD) + (c[tail] != GUARD) + (z[tail] != GUARD);
    }
    if (r->guards || r->background != BG || r->background_z != depth_clear())
        r->errors |= BAD_DATA;
}

static void trial(struct trial *r, unsigned phase, bool visible, bool wrap, bool draw, volatile uint16_t *depth)
{
    /* The linear scanout profile uses the stored wrap axis for H_START. */
    const bool crossing = report.version == ACCU_RDP_OFFERS_LONG_SCANOUT;
    const bool window = crossing ? wrap : report.version == 1 && visible;
    wrap = wrap && !crossing;
    r->phase = phase;
    r->visible = visible;
    r->wrap = wrap;
    r->draw = draw;
    const uint32_t successor = wrap ? report.lower : report.upper + report.old_bytes;
    const bool shaded = report.version != 1;
    /* The packet's draw and visible axes encode Z and image-read in these modes. */
    const uint32_t mode = shaded
        ? BASE_MODE & ~((visible ? 0 : IMAGE_READ) | (draw ? 0 : Z_COMPARE_UPDATE))
        : BASE_MODE;
    lists(r, shaded || draw);
    /* Clear inherited scanout state through an empty field in each
       crossover arm before selecting the measured H_START. */
    bool video_ready;
    if (crossing) {
        const uint32_t horizontal = window ? H_VISIBLE : 0;
        video_ready = accu_vi_start_scanout(CONTROL, horizontal, 0x002501ff);
        r->h_start = vi[9];
        video_ready &= r->h_start == horizontal;
    } else {
        video_ready = video(r, window);
    }
    if (!video_ready || !prime(mode, depth)) {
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
        r->errors |= BAD_TIME | BAD_SETUP;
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
    surfaces(r, depth);
}

enum { CONSUMER_METRICS = 5, PRODUCER_METRICS = OFFER_COUNT + 1, METRICS = PRODUCER_METRICS + CONSUMER_METRICS };
/* Signed Count envelopes from the two direct-console RSP offer captures. */
static const struct signed_window absolute[PHASES][BINARY][BINARY][BINARY][METRICS] = {
    [0][0][0][0] = {{-153, 571}, {2819, 3309}, {6147, 6633}, {9219, 9708}, {12035, 12522}},
    [0][0][0][1] = {{-189, 551}, {2819, 3345}, {6147, 6673}, {9219, 9745}, {12035, 12558}},
    [0][0][1][0] = {{-153, 472}, {2820, 3309}, {6147, 6636}, {9220, 9707}, {12036, 12520}},
    [0][0][1][1] = {{-190, 553}, {2819, 3346}, {6147, 6674}, {9219, 9746}, {12035, 12559}},
    [0][1][0][0] = {{-154, 491}, {2819, 3307}, {6147, 6638}, {9219, 9708}, {12036, 12526}, {927665, 930124}, {949169, 951627}, {924845, 927307}, {946351, 948811}, {20401, 22604}},
    [0][1][0][1] = {{-190, 579}, {2819, 3346}, {6147, 6671}, {9219, 9745}, {12035, 12561}, {1044402, 1072464}, {1068977, 1097040}, {1041585, 1069615}, {1066160, 1094191}, {22448, 25678}},
    [0][1][1][0] = {{-153, 490}, {2820, 3306}, {6147, 6637}, {9219, 9708}, {12035, 12528}, {927665, 942414}, {949170, 963916}, {924850, 939597}, {946356, 961099}, {20400, 22606}},
    [0][1][1][1] = {{-190, 916}, {2703, 3586}, {5959, 6670}, {8999, 9743}, {12015, 12718}, {1044402, 1100579}, {1068976, 1125931}, {1041587, 1097571}, {1066162, 1122759}, {22450, 26702}},
    [1][0][0][0] = {{-153, 472}, {2819, 3309}, {6147, 6634}, {9219, 9708}, {12035, 12522}},
    [1][0][0][1] = {{-189, 552}, {2819, 3345}, {6148, 6673}, {9219, 9745}, {12035, 12558}},
    [1][0][1][0] = {{-154, 473}, {2819, 3310}, {6147, 6637}, {9220, 9708}, {12035, 12521}},
    [1][0][1][1] = {{-190, 552}, {2819, 3345}, {6147, 6674}, {9219, 9745}, {12035, 12558}},
    [1][1][0][0] = {{-153, 490}, {2820, 3308}, {6147, 6639}, {9219, 9711}, {12035, 12525}, {928686, 930132}, {950190, 951628}, {925873, 927316}, {947376, 948813}, {20397, 22606}},
    [1][1][0][1] = {{-190, 579}, {2819, 3343}, {6147, 6673}, {9219, 9744}, {12035, 12561}, {1044402, 1049936}, {1068978, 1074509}, {1041582, 1047120}, {1066158, 1071693}, {23472, 25677}},
    [1][1][1][0] = {{-153, 490}, {2820, 3514}, {5982, 6635}, {9219, 9710}, {12035, 12524}, {927667, 960843}, {949173, 982349}, {924847, 958026}, {946353, 979532}, {20403, 23625}},
    [1][1][1][1] = {{-190, 579}, {2819, 3346}, {6147, 6670}, {9219, 9744}, {12035, 12562}, {1044402, 1059149}, {1068977, 1083725}, {1041586, 1056332}, {1066161, 1080908}, {23471, 25677}},
};
static const struct signed_window scanout[PHASES][BINARY][CONSUMER_METRICS] = {
    [0][0] = {{115299, 144799}, {117350, 147869}, {115300, 144770}, {117350, 147840}, {-155, 5276}},
    [0][1] = {{101989, 172912}, {105062, 176760}, {101990, 172721}, {105063, 176403}, {-154, 6299}},
    [1][0] = {{114277, 121245}, {117351, 124315}, {114275, 121247}, {117349, 124315}, {866, 5279}},
    [1][1] = {{83559, 130457}, {86628, 133529}, {83560, 130461}, {86629, 133533}, {-150, 5274}},
};

static struct signed_window interval(const struct event *e, unsigned release)
{
    const unsigned lo = e->previous.count.lo > release ? e->previous.count.lo : release;
    return (struct signed_window){lo, e->first.count.hi};
}

static struct signed_window difference(struct signed_window a, struct signed_window b)
{
    if (!a.hi || !b.hi)
        return (struct signed_window){0, 0};
    return (struct signed_window){a.lo - b.hi, a.hi - b.lo};
}

static void intervals(const struct trial *r, struct signed_window out[METRICS])
{
    const struct signed_window release = {r->release.lo, r->release.hi};
    const struct signed_window final = interval(&r->offer[OFFER_COUNT - 1], release.lo);
    const struct signed_window breaks = interval(&r->event[BREAK_EDGE], release.lo);
    const struct signed_window terminal = interval(&r->event[TERMINAL], release.lo);
    const struct signed_window irq = interval(&r->event[DP_EDGE], release.lo);
    for (unsigned i = 0; i < OFFER_COUNT; ++i)
        out[i] = difference(interval(&r->offer[i], release.lo), release);
    out[OFFER_COUNT] = difference(breaks, release);
    out[PRODUCER_METRICS] = difference(terminal, final);
    out[PRODUCER_METRICS + 1] = difference(irq, final);
    out[PRODUCER_METRICS + 2] = difference(terminal, breaks);
    out[PRODUCER_METRICS + 3] = difference(irq, breaks);
    out[PRODUCER_METRICS + 4] = difference(irq, terminal);
}

static bool valid_backlog(const struct trial *r)
{
    const uint32_t old_end = report.upper + report.old_bytes;
    const uint32_t successor = r->wrap ? report.lower : old_end;
    const uint32_t end = r->expected[OFFER_COUNT - 1];
    bool pending = false;
    for (unsigned i = 2; i < OFFER_COUNT; ++i) {
        const struct state *s = &r->offer[i].first;
        pending |= (s->status & PENDING) == PENDING && s->current >= report.upper && s->current < old_end;
    }
    if (r->wrap && !pending)
        return false;
    for (unsigned i = 0; i < CUTS; ++i) {
        const struct state *s = &r->cuts[i];
        const bool within = r->wrap
            ? (s->current >= report.upper && s->current <= old_end) || (s->current >= successor && s->current < end)
            : s->current >= report.upper && s->current < end;
        if (!within || s->end != end || (s->mi & MI_DP))
            return false;
    }
    return true;
}

static bool valid_timing(unsigned line, unsigned draw, unsigned wrap)
{
    struct signed_window timed[BINARY][METRICS][VISITS], contrast[CONSUMER_METRICS][VISITS];
    for (unsigned v = 0; v < VISITS; ++v) {
        const struct trial *pair = report.rows[v][line][draw][wrap];
        struct signed_window a[METRICS], b[METRICS];
        if ((draw && (!valid_backlog(&pair[0]) || !valid_backlog(&pair[1]))))
            return false;
        intervals(&pair[0], a);
        intervals(&pair[1], b);
        for (unsigned i = 0; i < METRICS; ++i) {
            if (((draw || i < PRODUCER_METRICS) && ((!a[i].lo && !a[i].hi) || (!b[i].lo && !b[i].hi))))
                return false;
            timed[0][i][v] = a[i];
            timed[1][i][v] = b[i];
        }
        for (unsigned i = 0; i < CONSUMER_METRICS; ++i)
            contrast[i][v] = difference(b[PRODUCER_METRICS + i], a[PRODUCER_METRICS + i]);
    }
    for (unsigned i = 0; i < (draw ? METRICS : PRODUCER_METRICS); ++i)
        for (unsigned visible = 0; visible < BINARY; ++visible)
            if (!accu_score_median_overlaps(timed[visible][i], VISITS, absolute[line][draw][wrap][visible][i]))
                return false;
    if (draw)
        for (unsigned i = 0; i < CONSUMER_METRICS; ++i)
            if (!accu_score_median_overlaps(contrast[i], VISITS, scanout[line][wrap][i]))
                return false;
    return true;
}

#include "rdp_rsp_offers_modes.inc"

__attribute__((cold, noinline)) static bool valid_shaded_timing(unsigned line, unsigned wrap)
{
    static const unsigned consumer_metrics[SHADED_CONSUMER] = {
        PRODUCER_METRICS, PRODUCER_METRICS + 1, PRODUCER_METRICS + 4,
    };
    const struct shaded_timing *const reference = &shaded_timing[report.version - ACCU_RDP_OFFERS_WIDE];
    struct signed_window arm[SHADED_ARMS][METRICS][VISITS];
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        for (unsigned mode = 0; mode < SHADED_ARMS; ++mode) {
            const struct trial *const r = &report.rows[visit][line][mode / BINARY][wrap][mode % BINARY];
            struct signed_window timed[METRICS];
            intervals(r, timed);
            for (unsigned i = 0; i < METRICS; ++i) {
                if ((!timed[i].lo && !timed[i].hi))
                    return false;
                arm[mode][i][visit] = timed[i];
            }
        }
    }
    for (unsigned mode = 0; mode < SHADED_ARMS; ++mode) {
        for (unsigned i = 0; i < PRODUCER_METRICS; ++i)
            if (!accu_score_median_overlaps(arm[mode][i], VISITS, reference->producer[i]))
                return false;
        for (unsigned i = 0; i < SHADED_CONSUMER; ++i)
            if (!accu_score_median_overlaps(arm[mode][consumer_metrics[i]], VISITS, reference->consumer[wrap][mode][i]))
                return false;
    }
    for (unsigned i = 0; i < SHADED_CONSUMER; ++i) {
        struct signed_window effects[SHADED_EFFECTS][VISITS];
        const unsigned metric = consumer_metrics[i];
        for (unsigned v = 0; v < VISITS; ++v) {
            const struct signed_window off = arm[0][metric][v], read = arm[1][metric][v];
            const struct signed_window z = arm[2][metric][v], both = arm[3][metric][v];
            const struct signed_window read_off = difference(read, off), read_on = difference(both, z);
            effects[0][v] = read_off;
            effects[1][v] = read_on;
            effects[2][v] = difference(z, off);
            effects[3][v] = difference(both, read);
            effects[4][v] = (struct signed_window){read_on.lo - read_off.hi, read_on.hi - read_off.lo};
        }
        for (unsigned effect = 0; effect < SHADED_EFFECTS; ++effect)
            if (!accu_score_median_overlaps(effects[effect], VISITS, reference->effects[wrap][effect][i]))
                return false;
    }
    return true;
}

static bool intersects(struct signed_window a, struct signed_window b)
{
    return a.hi && b.hi && a.lo <= b.hi && b.lo <= a.hi;
}

__attribute__((cold, noinline)) static bool valid_shaded_scanout(unsigned line)
{
    for (unsigned z = 0; z < BINARY; ++z)
        for (unsigned read = 0; read < BINARY; ++read) {
            struct accu_result current[VISITS] = {0}, irq[VISITS] = {0};
            for (unsigned v = 0; v < VISITS; ++v) {
                const struct trial *const a = &report.rows[v][line][z][0][read];
                const struct trial *const b = &report.rows[v][line][z][1][read];
                const struct signed_window release_a = {a->release.lo,
                    a->release.hi + (a->line.hi - a->line.lo)};
                const struct signed_window release_b = {b->release.lo,
                    b->release.hi + (b->line.hi - b->line.lo)};
                const struct signed_window end_a = interval(&a->offer[OFFER_COUNT - 1], a->release.lo);
                const struct signed_window end_b = interval(&b->offer[OFFER_COUNT - 1], b->release.lo);
                if (!intersects(release_a, release_b) || !intersects(end_a, end_b))
                    continue;
                struct signed_window closed[METRICS], open[METRICS];
                intervals(a, closed);
                intervals(b, open);
                /* Keep each visit independent until the majority is selected.
                   One-sided checks export a signed Count miss against zero. */
                const struct accu_result previous = accu_timing_checkpoint();
                accu_timing_restore((struct accu_result){0});
                (void)accu_timing_at_least(difference(open[PRODUCER_METRICS], closed[PRODUCER_METRICS]).lo, 1);
                current[v] = accu_timing_checkpoint();
                accu_timing_restore((struct accu_result){0});
                (void)accu_timing_at_least(difference(open[PRODUCER_METRICS + 1], closed[PRODUCER_METRICS + 1]).lo, 1);
                irq[v] = accu_timing_checkpoint();
                accu_timing_restore(previous);
            }
            /* Pilot bands vary by mode and visit. Grade the direction
               of a majority of independently matched comparisons. */
            if (!accu_timing_require(current, VISITS, VISITS / 2 + 1) ||
                !accu_timing_require(irq, VISITS, VISITS / 2 + 1)) {
                unsigned matched = 0;
                for (unsigned v = 0; v < VISITS; ++v)
                    matched += current[v].kind == ACCU_TIMING;
                if (matched <= VISITS / 2)
                    report.setup |= BAD_BEAM;
                return false;
            }
        }
    return true;
}

static unsigned score(const struct trial *r, const struct trial *reference, bool window)
{
    unsigned failed = r->errors;
    if ((r->previous_line & 0x3fe) != r->phase - 2 || (r->new_line & 0x3fe) != r->phase ||
        r->line.hi != r->epoch || r->line.hi == r->line.lo || r->line.hi - r->line.lo >= 256 ||
        r->h_start != (window ? H_VISIBLE : 0))
        failed |= BAD_BEAM;
    if (r->release.lo < RELEASE || r->release.hi < r->release.lo || r->release.hi > 896 ||
        (r->pre.mi & (MI_SP | MI_DP)) || (r->pre.sp & 0xd) != 1 || (r->pre.status & (BUSY | 3)) ||
        r->settled.start != (r->wrap ? report.lower : report.upper) ||
        (r->settled.mi & (MI_SP | MI_DP)) != (MI_SP | MI_DP) || (r->settled.status & (BUSY | 3)))
        failed |= BAD_TIME | BAD_SETUP;
    for (unsigned i = 0; i < EVENTS; ++i)
        if (!r->event[i].first.count.hi)
            failed |= BAD_TIME | BAD_SETUP;
    for (unsigned i = 0; i < CUTS; ++i) {
        const struct bracket count = r->cuts[i].count;
        const unsigned slack = i == CUTS - 1 ? 1280 : 768;
        if (count.lo < checkpoints[i] || count.hi < count.lo || count.hi > checkpoints[i] + slack)
            failed |= BAD_TIME | BAD_SETUP;
    }
    if (report.version != 1) {
        static const struct { uint32_t upper, lower, color, depth; } expected[] = {
            {0xa088ab05, 0x89a7fd8d, 0x6a08d715, 0xf162b2b5},
            {0xfee0ab05, 0xc15ffd8d, 0x22c1283d, 0xc0efe53d},
            {0x1307a705, 0xc15ffd8d, 0x7668cc9d, 0xdd1b015d},
        };
        const unsigned geometry = report.version >= ACCU_RDP_OFFERS_LONG ? ACCU_RDP_OFFERS_LONG : report.version;
        const unsigned shape = geometry - ACCU_RDP_OFFERS_WIDE;
        const bool near = depth_clear() == Z_NEAR;
        /* Whole-surface hashes include the guard bands. */
        const uint32_t color = near && r->draw ? 0x5bd59bd5 : expected[shape].color;
        const uint32_t depth = r->draw ? expected[shape].depth : 0xf2fe5bd5;
        if (r->upper_hash != expected[shape].upper || r->lower_hash != expected[shape].lower ||
            r->color_hash != color || r->depth_hash != (near ? 0x7dbb5bd5 : depth))
            failed |= BAD_DATA;
    }
    if (r->background != BG || r->background_z != depth_clear() || r->guards ||
        r->upper_hash != reference->upper_hash || r->lower_hash != reference->lower_hash ||
        r->color_hash != reference->color_hash || r->depth_hash != reference->depth_hash ||
        r->old_color != reference->old_color || r->next_color != reference->next_color ||
        r->old_z != reference->old_z || r->next_z != reference->next_z)
        failed |= BAD_DATA;
    return failed;
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    const unsigned profile = accu_memory_map_argument();
    uint16_t *color = arena.color;
    uint16_t *depth = arena.depth;
    if (profile >= ACCU_RDP_OFFERS_LONG_COLOR && profile != ACCU_RDP_OFFERS_LONG_SCANOUT)
        color = accu_expansion_workspace(bus(arena.color) + SURFACE_OFFSET, sizeof arena.color);
    if ((profile >= ACCU_RDP_OFFERS_LONG_SPLIT && profile <= ACCU_RDP_OFFERS_LONG_SPLIT_NEAR) ||
        (profile >= ACCU_RDP_OFFERS_LONG_BOTH && profile != ACCU_RDP_OFFERS_LONG_SCANOUT))
        depth = accu_expansion_workspace(bus(arena.depth) + SURFACE_OFFSET, sizeof arena.depth);
    if (!color || !depth) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    volatile uint16_t *const depth_words = UncachedAddr(depth);
    FIXTURE_CLEAR(PROBE_WORKSPACE);
    memset(&report, 0, sizeof report);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    report.magic = MAGIC;
    report.version = profile ? profile : 1;
    report.tv = get_tv_type();
    report.ram = get_memory_size();
    report.stride = sizeof(struct trial);
    report.upper = bus(arena.upper);
    report.lower = bus(arena.lower);
    report.old_bytes = OLD_WORDS * sizeof(uint32_t);
    report.next_bytes = NEXT_WORDS * sizeof(uint32_t);
    report.color = bus(color + GUARDS);
    report.depth = bus(depth + GUARDS);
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
                trial(r, phases[line], visible, wrap, draw, depth_words);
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
    unsigned failed = report.setup;
    if (!failed) {
        for (unsigned visit = 0; visit < VISITS; ++visit)
            for (unsigned line = 0; line < PHASES; ++line)
                for (unsigned draw = 0; draw < BINARY; ++draw)
                    for (unsigned wrap = 0; wrap < BINARY; ++wrap)
                        for (unsigned visible = 0; visible < BINARY; ++visible) {
                            const bool window = profile == ACCU_RDP_OFFERS_LONG_SCANOUT ? wrap :
                                                report.version == 1 && visible;
                            failed |= score(&report.rows[visit][line][draw][wrap][visible],
                                            &report.rows[0][0][draw][0][0], window);
                        }
        if (!failed && profile == ACCU_RDP_OFFERS_LONG_SCANOUT) {
            for (unsigned line = 0; line < PHASES; ++line)
                if (!valid_shaded_scanout(line))
                    failed |= BAD_TIME;
        } else if (!failed) {
            for (unsigned line = 0; line < PHASES; ++line)
                for (unsigned wrap = 0; wrap < BINARY; ++wrap) {
                    if (report.version == 1) {
                        for (unsigned draw = 0; draw < BINARY; ++draw)
                            if (!valid_timing(line, draw, wrap))
                                failed |= BAD_TIME;
                    } else if (!valid_shaded_timing(line, wrap)) {
                        failed |= BAD_TIME;
                    }
                }
        }
    }
    failed |= report.setup;
    if (report.version != 1)
        report.setup = failed;
    report.ready = 1;
    data_cache_hit_writeback(&report, sizeof report);
    accu_probe_capture(PROBE_ID, &report, sizeof report);
    accu_exact_scored(result, failed, BAD_TIME);
}
