#define FIXTURE_BUFFER(name) ACCU_PROBE_BUFFER(name)
#define FIXTURE_CLEAR(name) ACCU_PROBE_CLEAR_BUFFERS(name)

#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"
#ifdef ACCU64_PUBLICATION_CADENCE
#include "rdp_publication_cadence.h"
#endif

#include "../../tests/rdp_second_yield/producer.h"

#include <rdk.h>
#include <stdint.h>

enum {
    MAGIC = 0x47593231, VISITS = 2, ORIGINAL_ARMS = 7, PUBLICATION_MODES = 16, OFFERS = 4,
#ifdef ACCU64_EVENT_SCHEDULER
    VERSION = 8, ARMS = 6,
#elif defined(ACCU64_PUBLICATION_CADENCE)
    VERSION = 9, ARMS = 32,
#elif defined(ACCU64_TERMINAL_PUBLICATION)
    VERSION = 7, ARMS = 16,
#elif defined(ACCU64_TEXTURED_Z_MODE)
    VERSION = 6, ARMS = 3 * PUBLICATION_MODES,
#elif defined(ACCU64_TEXTURED_PLACEMENT)
    VERSION = 5, ARMS = ORIGINAL_ARMS + 4 * PUBLICATION_MODES,
#elif defined(ACCU64_VI_ORIGIN)
    VERSION = 4, ARMS = ORIGINAL_ARMS + 2 * PUBLICATION_MODES,
#else
    VERSION = 3, ARMS = ORIGINAL_ARMS + PUBLICATION_MODES,
#endif
    WIDTH = 256, HEIGHT = 128, GUARDS = 16, SCAN_WIDTH = 320, SCAN_HEIGHT = 240,
    HALF_GROUPS = 8, GROUPS = 2 * HALF_GROUPS, GROUP_WORDS = 54,
    OLD_WORDS = GROUPS * GROUP_WORDS, NEXT_WORDS = OLD_WORDS + 2,
    DRAIN_PREFIX = 40, DRAIN_GROUPS = 48, DRAIN_WORDS = DRAIN_GROUPS * GROUP_WORDS,
    SHORT_AUDIO = 512, LONG_AUDIO = 17408,
    BG = 0x296b, Z_CLEAR = 0xfffc, GUARD = 0x38e7,
    MI_SP = 1, MI_DP = 0x20, PENDING = 0x600, BUSY = 0x740, FREEZE = 2,
    H_VISIBLE = 0x006c02ec, LIMIT = 4200000, STEP = 384, LINE = 192,
    BAD_SETUP = 1, BAD_TIME = 2,
#ifdef ACCU64_TERMINAL_PUBLICATION
    TITLE_GROUPS = 176, SHORT_GROUPS = 32, SUCCESSOR_GROUPS = 64,
    TITLE_WORDS = TITLE_GROUPS * GROUP_WORDS,
    SUCCESSOR_WORDS = SUCCESSOR_GROUPS * GROUP_WORDS + 2,
    FINAL_ROW = 123, FINAL_COLUMN = 102, TAIL_STEP = 384, TAIL_LIMIT = 18000000,
    CUT_SLOP = 5000,
    BAD_BACKLOG = 4, BAD_PUBLICATION = 8, BAD_ORDER = 16, BAD_SURFACE = 32,
#else
    CUT_SLOP = 5000,
    BAD_SP = 4, BAD_OFFERS = 8, BAD_DP = 16, BAD_RENDER = 32,
    REPORT_READY = 1, REPORT_ROM_SCORED = 2,
#endif
};
enum { START, END, CURRENT, STATUS };
enum { LIVE_WRAP, LIVE_LINEAR, SHORT_WRAP, DRAW_AUDIO, DRAW_SHAM, NOP_AUDIO, NOP_SHAM };
enum { RELEASE1, REQUEST1, AUDIO1, RELEASE2, REQUEST2, AUDIO2, RELEASE3, CUTS };
enum { YIELD1, AUDIO_END1, YIELD2, AUDIO_END2, FINAL_SP, DP_EDGE, IRQS };
enum { OLD_TAIL, SUCCESSOR, TERMINAL, MILESTONES };
#ifdef ACCU64_TERMINAL_PUBLICATION
enum { MI_ONLY, CURSOR_ONLY, COLOR_ONLY, DEPTH_ONLY, OBSERVERS };
#endif
#ifdef ACCU64_PUBLICATION_CADENCE
enum { REGISTER_SHAM, PIXEL_READ, ROW_READ, REMOTE_READ, CADENCE_MODES };
enum { CADENCE_PERIODS = 2, CADENCE_EXTENT_ARMS = 2 * CADENCE_PERIODS * CADENCE_MODES };
enum { CADENCE_LIVE_OFFSET = 0x3b000, CADENCE_WORK_OFFSET = 0x3c000 };
enum { ROW_COLUMN = FINAL_COLUMN + 128, HALFWORD_TAG = 0x49a3, HALFWORD_NEIGHBOR = 0x6e51 };
struct cadence_trace {
    uint32_t mode, pixel, same_row, remote, first, period;
    uint32_t near_after, remote_after;
    struct cadence_reads reads;
    uint32_t stack, near_before;
    uint32_t late_lo, late_hi;
    uint32_t late_value;
};

#endif

#ifdef ACCU64_EVENT_SCHEDULER
enum { MI_VI = 8, FIRST_VI = 194, SECOND_VI = 210 };
static const unsigned slot_lines[] = {FIRST_VI, SECOND_VI};
enum { VI_DRAW, VI_NOP, BOTH_DRAW, BOTH_NOP, VI_SHORT, BOTH_SHORT };
static bool short_producer(unsigned arm) { return arm >= VI_SHORT; }
static bool nop_prefix(unsigned arm) { return (arm & 1) || short_producer(arm); }
static bool dp_gate(unsigned arm) { return arm == BOTH_DRAW || arm == BOTH_NOP || arm == BOTH_SHORT; }
#endif

static const unsigned due[CUTS] = {640, 2200, 8500, 14000, 29000, 58000, 65000};
static const unsigned drain_due[CUTS] = {640, 2200, 8500, 74000, 89000, 118000, 125000};
static const unsigned publish_due[CUTS] = {640, 2200, 8500, 220000, 235000, 264000, 271000};
/* The original drawn arm first saw CURRENT at START + 320. */
static const unsigned depth_offsets[] = {320 + 240, 320 + 480};
static volatile uint32_t *const dp = (void *)0xa4100000, *const vi = (void *)0xa4400000;
static volatile uint32_t *const mi_mode = (void *)0xa4300000, *const ai = (void *)0xa4500000;
static volatile uint32_t *const sp = (void *)0xa4040010, *const pc = (void *)0xa4080000;
static volatile uint32_t *const dmem = (void *)0xa4000000, *const imem = (void *)0xa4001000;
static volatile const uint32_t *const mi = (void *)0xa4300008;
static volatile const uint32_t *const pi = (void *)0xa4600010, *const si = (void *)0xa4800018;
extern const uint32_t producer[], producer_end[], audio_entry[], audio_return[];
extern const uint32_t yield_first[], yield_second[], graphics_return[];

struct yield_arena {
    _Alignas(2048) uint32_t lower[NEXT_WORDS];
    _Alignas(2048) uint32_t upper[DRAIN_WORDS + NEXT_WORDS];
    _Alignas(64) uint32_t prime[64];
    _Alignas(2048) uint16_t color[WIDTH * HEIGHT + 2 * GUARDS];
    _Alignas(2048) uint16_t depth[WIDTH * HEIGHT + 2 * GUARDS];
    _Alignas(2048) uint32_t scan[SCAN_WIDTH * SCAN_HEIGHT / 2];
#ifdef ACCU64_TERMINAL_PUBLICATION
    _Alignas(2048) uint32_t terminal_lower[SUCCESSOR_WORDS];
    _Alignas(2048) uint32_t terminal_upper[TITLE_WORDS + SUCCESSOR_WORDS];
#endif
};
#ifdef ACCU64_VI_ORIGIN
enum { ARENA_BASE = 0x448000, BANK_BASE = 0x580000 };
#define reciprocal_scan (*(uint32_t (*)[SCAN_WIDTH * SCAN_HEIGHT / 2])0x8066d800u)
#ifdef ACCU64_TEXTURED_PLACEMENT
#define texels (*(uint32_t (*)[4])0x8057f000u)
#endif
#else
enum { ARENA_BASE = 0x1d9000, BANK_BASE = 0x1b8000 };
#endif
#define arena (*(struct yield_arena *)(uintptr_t)(0x80000000u | ARENA_BASE))
struct surfaces_bank {
    _Alignas(2048) uint16_t color[WIDTH * HEIGHT + 2 * GUARDS];
    _Alignas(2048) uint16_t depth[WIDTH * HEIGHT + 2 * GUARDS];
};
#define low_bank (*(struct surfaces_bank *)(uintptr_t)(0x80000000u | BANK_BASE))
#define high_bank (*(struct surfaces_bank *)(uintptr_t)(0x80200000u + BANK_BASE))
#ifdef ACCU64_TERMINAL_PUBLICATION
#define UPPER arena.terminal_upper
#define LOWER arena.terminal_lower
#define HEAD_WORDS TITLE_WORDS
#define TAIL_WORDS SUCCESSOR_WORDS
#define LOWER_GROUPS SUCCESSOR_GROUPS
_Static_assert(offsetof(struct yield_arena, terminal_lower) == 0x4b000, "Original video and surface geometry");
_Static_assert(offsetof(struct yield_arena, terminal_upper) == 0x4e800, "Terminal command geometry");
#else
#define UPPER arena.upper
#define LOWER arena.lower
#define HEAD_WORDS OLD_WORDS
#define TAIL_WORDS NEXT_WORDS
#define LOWER_GROUPS GROUPS
_Static_assert(sizeof arena == 0x4b000, "Yield arena geometry");
#endif
#ifndef ACCU64_VI_ORIGIN
_Static_assert(BANK_BASE + sizeof low_bank <= ARENA_BASE &&
               ARENA_BASE + sizeof arena <= (ACCU_SCRATCH_BASE & 0x1fffffffu) + ACCU_PROBE_PACKET_OFFSET,
               "Yield buffers fit in scratch RAM");
_Static_assert(BANK_BASE + 0x200000 >= ACCU_EXPANSION_FIXTURE_BASE &&
               BANK_BASE + 0x200000 + sizeof high_bank <= ACCU_BASE_RAM_BYTES - 0x10000,
               "Remote surfaces fit between the heap and stack");
#endif

struct bracket { uint32_t lo, hi; };
struct state {
    struct bracket count;
    uint32_t start, end, current, status, sp, mi_before, mi_after, beam, old_z;
    uint32_t starts[2], offered[OFFERS];
};
struct event {
    struct bracket count;
    struct state before, seen;
};
struct interrupt {
    struct bracket raw, ack;
    struct state seen;
    uint32_t pc, after_ack;
};
struct depth_sample {
    struct bracket count;
    uint32_t target, previous_current, previous_count, current_before, current_after;
    uint32_t end, status, mi_before, mi_after, early, original, late, guard;
};
#ifdef ACCU64_TERMINAL_PUBLICATION
struct tail_read {
    struct bracket count;
    uint32_t value, mi_before, mi_after;
};
struct publication_tail {
    uint32_t observer, long_list, linear, unread, pre_color, pre_depth, final_color, final_depth;
    struct tail_read negative, positive, promotion;
    uint32_t promotion_status;
    struct bracket pre_ack;
    uint32_t pre_ack_mi, ai_before, ai_after, vi_control, vi_origin;
};
#endif
struct trial {
    uint32_t visit, arm, sequence, errors, epoch, previous_line, new_line;
    uint32_t successor, want[OFFERS], color_hash, depth_hash, guard_errors;
    uint32_t old_pixel, next_pixel, old_z, next_z, upper_hash, lower_hash;
    struct bracket beam;
    struct event cut[CUTS], offer[OFFERS], accepted[OFFERS], milestone[MILESTONES];
    struct interrupt irq[IRQS];
    struct state final;
    uint32_t color, depth, h_start, z_write;
    struct depth_sample depth_samples[2];
#ifdef ACCU64_TERMINAL_PUBLICATION
    struct publication_tail tail;
#endif
#ifdef ACCU64_PUBLICATION_CADENCE
    struct cadence_trace cadence;
#endif
#ifdef ACCU64_VI_ORIGIN
    uint32_t origin_before, origin_after;
#endif
#ifdef ACCU64_TEXTURED_PLACEMENT
    uint32_t texture_hash;
#endif
};
#ifdef ACCU64_TEXTURED_Z_MODE
static const uint32_t z_mode_words[] = {0x00552078, 0x00552478, 0x00442478};
static unsigned z_mode_arm(unsigned index)
{
    const unsigned layout = index % PUBLICATION_MODES;
    /* Select the 0F, Z-enabled half of each scan-origin block. */
    return ORIGINAL_ARMS + 2 * PUBLICATION_MODES + (layout & 7) + 2 * (layout & 8);
}

struct color_sample { uint32_t early, original, late, guard; };
struct z_mode_trial {
    struct trial trace;
    uint32_t modes_lo;
    struct color_sample color;
};
#endif
#ifdef ACCU64_EVENT_SCHEDULER
struct scheduler_trace {
    struct interrupt vi_slot[2], prefix_dp;
    struct state eligible;
    struct bracket prefix_restart;
    uint32_t restart_current, restarted_end;
};
struct scheduler_trial {
    struct trial trace;
    struct scheduler_trace scheduler;
};
#endif

struct rdp_second_yield_report {
    uint32_t magic, version, ready, setup, tv, completed, stride;
    uint32_t upper, lower, old_bytes, next_bytes, color, depth, scan;
    uint32_t yield_pc[2], final_pc, audio_pc;
#ifdef ACCU64_TEXTURED_Z_MODE
    struct z_mode_trial rows[VISITS * ARMS];
#elif defined(ACCU64_EVENT_SCHEDULER)
    struct scheduler_trial rows[VISITS * ARMS];
#else
    struct trial rows[VISITS * ARMS];
#endif
};
#ifdef ACCU64_VI_ORIGIN
#define report (*(struct rdp_second_yield_report *)accu_scratch)
_Static_assert(sizeof report <= ACCU_SCRATCH_BYTES, "Yield packet fits in scratch RAM");
#else
#define report (*(struct rdp_second_yield_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Yield packet fits in RAW scratch");
#endif
#ifdef ACCU64_VI_ORIGIN
#ifdef ACCU64_TEXTURED_PLACEMENT
#define observation (*(struct trial *)0x804d5c80u)
#ifdef ACCU64_TEXTURED_Z_MODE
#define early_color (*(struct color_sample *)(0x804d5c80u + sizeof(struct trial)))
_Static_assert(sizeof(struct trial) == 3452 && sizeof(struct z_mode_trial) == 3472,
               "Textured Z-mode trace layout");
#else
_Static_assert(sizeof(struct trial) == 3452 && sizeof report == 490256, "Textured placement trace layout");
#endif
#else
static _Alignas(64) struct trial observation;
_Static_assert(sizeof(struct trial) == 3448 && sizeof report == 269016, "VI origin trace layout");
#endif
#elif defined(ACCU64_PUBLICATION_CADENCE)
#define cadence_live (*(struct trial *)(ACCU_SCRATCH(probe_packet) + CADENCE_LIVE_OFFSET))
_Static_assert(sizeof(struct cadence_reads) == 60 && offsetof(struct cadence_run, reads) == 24 &&
               sizeof(struct cadence_trace) == 112 && sizeof(struct trial) == 3676 &&
               ARMS == 2 * CADENCE_EXTENT_ARMS &&
               sizeof report <= CADENCE_LIVE_OFFSET &&
               CADENCE_LIVE_OFFSET + sizeof cadence_live <= CADENCE_WORK_OFFSET &&
               CADENCE_WORK_OFFSET + sizeof(struct cadence_run) <= ACCU_probe_packet_BYTES,
               "Cadence data and live trace layout");
#elif defined(ACCU64_TERMINAL_PUBLICATION)
_Static_assert(sizeof(struct publication_tail) == 124 && sizeof(struct trial) == 3564 &&
               sizeof report == 114120, "Terminal report layout");
#elif defined(ACCU64_EVENT_SCHEDULER)
_Static_assert(sizeof(struct trial) == 3440 && sizeof(struct scheduler_trace) == 360 &&
               sizeof(struct scheduler_trial) == 3800 && sizeof report == 45672, "Scheduler USB trace layout");
enum { SCHEDULER_LIVE_OFFSET = 0xc000 };
#define scheduler_live (*(struct scheduler_trial *)(ACCU_SCRATCH(probe_packet) + SCHEDULER_LIVE_OFFSET))
_Static_assert(sizeof report <= SCHEDULER_LIVE_OFFSET &&
               SCHEDULER_LIVE_OFFSET + sizeof scheduler_live <= ACCU_probe_packet_BYTES,
               "Live scheduler state must be disjoint from the report");
static struct scheduler_trace *scheduler(struct trial *r)
{
    return &((struct scheduler_trial *)r)->scheduler;
}
#else
_Static_assert(sizeof(struct trial) == 3440 && sizeof report == 158312, "USB trace layout");
#endif

static bool publication_arm(unsigned arm)
{
#if defined(ACCU64_TERMINAL_PUBLICATION) || defined(ACCU64_EVENT_SCHEDULER)
    (void)arm;
    return false;
#else
    return arm >= ORIGINAL_ARMS;
#endif
}

static bool textured_arm(unsigned arm)
{
#ifdef ACCU64_TEXTURED_PLACEMENT
    return arm >= ORIGINAL_ARMS + 2 * PUBLICATION_MODES;
#else
    (void)arm;
    return false;
#endif
}

#ifdef ACCU64_TERMINAL_PUBLICATION
static bool linear_arm(unsigned arm)
{
#ifdef ACCU64_PUBLICATION_CADENCE
    return (arm / (CADENCE_PERIODS * CADENCE_MODES)) & 1;
#else
    return (arm / OBSERVERS) & 1;
#endif
}
#elif defined(ACCU64_EVENT_SCHEDULER)
static bool linear_arm(unsigned arm) { (void)arm; return true; }
#else
#define linear_arm(arm) ((arm) == LIVE_LINEAR)
#endif

static bool drain_arm(unsigned arm)
{
#if defined(ACCU64_TERMINAL_PUBLICATION) || defined(ACCU64_EVENT_SCHEDULER)
    (void)arm;
    return false;
#else
    return arm >= DRAW_AUDIO;
#endif
}

#ifndef ACCU64_EVENT_SCHEDULER
static bool sham_arm(unsigned arm)
{
#ifdef ACCU64_TERMINAL_PUBLICATION
    (void)arm;
    return false;
#else
    return arm == DRAW_SHAM || arm == NOP_SHAM;
#endif
}

#endif

static unsigned old_words(unsigned arm)
{
#ifdef ACCU64_TERMINAL_PUBLICATION
    return (arm < ARMS / 2 ? TITLE_GROUPS : SHORT_GROUPS) * GROUP_WORDS;
#else
    return drain_arm(arm) ? DRAIN_WORDS : OLD_WORDS;
#endif
}

static void fence(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static uint32_t bus(const void *address)
{
    return PhysicalAddr(address);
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

static bool quiet(void)
{
    if ((*sp & 0xf) != 1 || dp[STATUS] & (BUSY | FREEZE) || ((*pi | *si) & 3) ||
        ai[1] || (ai[3] & 0x80000000))
        return false;
    ai[4] = 1520;
    ai[2] = 1;
    const uint32_t start = TICKS_READ();
    while (ai[3] & 0xc0000000) {
        if (TICKS_READ() - start >= TICKS_FROM_MS(10)) {
            ai[2] = 0;
            return false;
        }
    }
    ai[2] = 0;
    ai[3] = 0;
    return true;
}

#ifdef ACCU64_VI_ORIGIN
static bool video(struct trial *r)
{
#ifdef ACCU64_TEXTURED_PLACEMENT
    const bool reciprocal = r->arm >= ORIGINAL_ARMS &&
                            ((r->arm - ORIGINAL_ARMS) / PUBLICATION_MODES) & 1;
#else
    const bool reciprocal = r->arm >= ORIGINAL_ARMS + PUBLICATION_MODES;
#endif
    const uint32_t origin = reciprocal ? bus(reciprocal_scan) : report.scan;
    /* Use the same field-boundary stores and one settled field on every visit. */
    if (!wait_line(522))
        return false;
    vi[1] = origin;
    vi[9] = r->h_start;
    fence();
    if (!wait_line(0) || !wait_line(522))
        return false;
    r->origin_before = vi[1];
    return r->origin_before == origin && vi[9] == r->h_start;
}
#else
static bool video(unsigned h_start)
{
    if (vi[9] == h_start)
        return true;

    if (!wait_line(522))
        return false;
    vi[9] = h_start;
    fence();
    return wait_line(0) && wait_line(522) && vi[9] == h_start;
}

#endif

static void select_surfaces(struct trial *r)
{
    r->color = report.color;
    r->depth = report.depth;
    r->h_start = H_VISIBLE;
    r->z_write = 1;
    if (publication_arm(r->arm)) {
        const unsigned mode = (r->arm - ORIGINAL_ARMS) % PUBLICATION_MODES;
        const struct surfaces_bank *color = mode & 1 ? &high_bank : &low_bank;

        const struct surfaces_bank *depth = mode & 2 ? &high_bank : &low_bank;
        r->color = bus(color->color + GUARDS);
        r->depth = bus(depth->depth + GUARDS);
        r->h_start = mode & 4 ? H_VISIBLE : 0;
        r->z_write = !(mode & 8);
    }
}

static volatile uint16_t *surface(uint32_t physical)
{
    return (void *)(uintptr_t)(0xa0000000u | (physical - GUARDS * 2));
}

static bool align(struct trial *r)
{
    uint32_t old = vi[4];
    const uint32_t start = TICKS_READ();
    uint32_t previous = start;
    do {
        const uint32_t lo = TICKS_READ();
        const uint32_t line = vi[4];
        if ((old & 0x3fe) == LINE - 2 && (line & 0x3fe) == LINE) {
            r->epoch = TICKS_READ();
            r->beam = (struct bracket){previous, r->epoch};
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

/* Authored shaded-Z lobes shared with the incremental-offer fixture. */
static void draw_lobe(uint32_t *list, bool successor, unsigned first, unsigned end, bool textured)
{
#ifndef ACCU64_TEXTURED_PLACEMENT
    (void)textured;
#endif
#ifndef ACCU64_TERMINAL_PUBLICATION
    const unsigned x = successor ? 64 : 16;
    const unsigned y = successor ? 71 : 9;
    const unsigned width = successor ? 144 : 208;

    const unsigned height = successor ? 39 : 52;
    const unsigned bottom = (y + height) * 4;
#endif
    for (unsigned i = first; i < end; ++i) {
#ifdef ACCU64_TERMINAL_PUBLICATION
        const bool marker = successor && i == SUCCESSOR_GROUPS - 1;
        const unsigned x = successor ? 64 : 16;
        const unsigned y = marker ? 111 : successor ? 71 : 9;
        const unsigned width = successor ? 144 : 160;

        const unsigned height = marker ? 13 : 32;
        const unsigned depth = 0x5900 - i * 0x40;
        const unsigned bottom = (y + height) * 4;
#endif
#ifdef ACCU64_TEXTURED_PLACEMENT
        uint32_t commands[GROUP_WORDS] = {
#else
        const uint32_t commands[] = {
#endif
            [0] = 0xe7000000,
            [2] = 0x0d800000 | bottom, [3] = (bottom << 16) | (y << 2),
            [4] = (x + width) << 16, [6] = x << 16, [8] = (x + width) << 16,
            [10] = successor ? 0x000000c8 : 0x00f00000,
            [11] = successor ? 0x00ff00ff : 0x000000ff,
#ifdef ACCU64_TERMINAL_PUBLICATION
            [26] = depth << 16,
#else
            [26] = (0x5900 - i * 0x100) << 16,
#endif
        };
#ifdef ACCU64_TEXTURED_PLACEMENT
        if (textured) {
            commands[2] = 0x0f800000 | bottom;
            commands[42] = commands[26];
            commands[26] = 0; /* S=T=0 with constant W. */
            commands[27] = 0x40000000;
        }
#endif
        memcpy(list + i * GROUP_WORDS, commands, sizeof commands);
    }
}

static void prepare_lists(unsigned arm)
{
#ifdef ACCU64_EVENT_SCHEDULER
    const unsigned groups = GROUPS, first = 0;
#elif defined(ACCU64_TERMINAL_PUBLICATION)
    const unsigned groups = old_words(arm) / GROUP_WORDS;
    const unsigned first = 0;
#else
    const unsigned groups = drain_arm(arm) ? DRAIN_GROUPS : GROUPS;

    unsigned first = 0;
    if (arm == NOP_AUDIO || arm == NOP_SHAM) {
        first = DRAIN_PREFIX;
        memset(UPPER, 0, first * GROUP_WORDS * sizeof(*UPPER));
    }
#endif
    draw_lobe(UPPER, false, first, groups, textured_arm(arm));
#ifdef ACCU64_EVENT_SCHEDULER
    /* This submission ends at offer 0. The later, nearer triangles
       cover the same pixels with or without the prefix draws. */
    if (nop_prefix(arm))
        memset(UPPER, 0, OLD_WORDS / 2 * sizeof(*UPPER));
    UPPER[OLD_WORDS / 2 - 2] = 0xe9000000;
#endif
#ifdef ACCU64_TEXTURED_PLACEMENT
    draw_lobe(LOWER, true, 0, LOWER_GROUPS, textured_arm(arm));
    data_cache_hit_writeback(LOWER, sizeof LOWER);
#endif
    memcpy(UPPER + old_words(arm), LOWER, sizeof LOWER);

    data_cache_hit_writeback(UPPER, (old_words(arm) + TAIL_WORDS) * sizeof(*UPPER));
    fence();
}

#ifdef ACCU64_TEXTURED_Z_MODE
static bool prime(const struct trial *r, uint32_t modes_lo)
#else
static bool prime(const struct trial *r)
#endif
{
    const uint32_t extent = (((WIDTH - 1) * 4) << 12) | (HEIGHT - 1) * 4;
    const uint64_t shade = textured_arm(r->arm) ? RDPQ_COMBINER_TEX_SHADE : RDPQ_COMBINER_SHADE;
    const uint32_t list[] = {
        0xe7000000, 0, 0xed000000, (WIDTH * 4 << 12) | HEIGHT * 4,
        0xef300000, 0, 0xff100000 | (WIDTH - 1), r->depth,
        0xf7000000, (Z_CLEAR << 16) | Z_CLEAR, 0xf6000000 | extent, 0,
        0xe7000000, 0, 0xff100000 | (WIDTH - 1), r->color,
        0xf7000000, (BG << 16) | BG, 0xf6000000 | extent, 0,
        0xe7000000, 0, 0xfe000000, r->depth, 0xef882c3f,
#ifdef ACCU64_TEXTURED_Z_MODE
        modes_lo,
#else
        r->z_write ? 0x00552078 : 0x00552058,
#endif
#ifdef ACCU64_TEXTURED_PLACEMENT
        /* Both opcode paths start with the same resident tile. */
        0xfd100007, bus(texels), 0xf5100000, 0x07000000,
        0xe6000000, 0, 0xf3000000, 0x07007000, 0xe7000000, 0,
        0xf5100400, 0x00080200, 0xf2000000, 0x0001c000,
#endif
        0xfc000000 | ((shade >> 32) & 0xffffff), (uint32_t)shade, 0xe9000000, 0,
    };
    volatile uint16_t *const c = surface(r->color);
    volatile uint16_t *const z = surface(r->depth);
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

static void setup_producer(struct trial *r)
{
#ifdef ACCU64_TERMINAL_PUBLICATION
    const unsigned bytes = old_words(r->arm) * 4;
    r->successor = linear_arm(r->arm) ? report.upper + bytes : report.lower;
    r->want[0] = report.upper + bytes / 2;
    r->want[1] = report.upper + bytes;
    r->want[2] = r->successor + (SUCCESSOR_GROUPS / 2) * GROUP_WORDS * 4;
#else
    r->successor = linear_arm(r->arm) ? report.upper + report.old_bytes : report.lower;
    r->want[0] = report.upper + (drain_arm(r->arm) ? DRAIN_PREFIX * GROUP_WORDS * 4 : report.old_bytes / 2);
    r->want[1] = report.upper + old_words(r->arm) * 4;
    r->want[2] = r->successor + report.old_bytes / 2;
#endif
    r->want[3] = r->successor + report.next_bytes;
    dmem[START_ADDRESS / 4] = report.upper;
    dmem[WRAP_ADDRESS / 4] = linear_arm(r->arm) ? 0 : r->successor;
#ifdef ACCU64_TERMINAL_PUBLICATION
    dmem[POST_OFFER_ROUNDS / 4] = 8192;
#elif defined(ACCU64_EVENT_SCHEDULER)
    dmem[POST_OFFER_ROUNDS / 4] = short_producer(r->arm) ? 1024 : 8192;
#else
    dmem[POST_OFFER_ROUNDS / 4] = r->arm == SHORT_WRAP ? 1024 : 8192;
#endif
    dmem[AUDIO_ROUNDS / 4] = drain_arm(r->arm) ? LONG_AUDIO : SHORT_AUDIO;

    for (unsigned i = 0; i < OFFERS; ++i) {
        dmem[END_ADDRESSES / 4 + i] = r->want[i];
        dmem[END_LOG / 4 + i] = 0;
    }
    dmem[START_LOG / 4] = dmem[START_LOG / 4 + 1] = 0;
    *sp = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
          SP_WSTATUS_SET_INTR_BREAK | SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_CLEAR_SIG0 |
          SP_WSTATUS_CLEAR_SIG1 | SP_WSTATUS_CLEAR_SIG2;
    *pc = 0;
    fence();
}

static uint32_t now(const struct trial *r)
{
    return TICKS_READ() - r->epoch;
}

static struct state sample(const struct trial *r)
{
    struct state s;
    s.count.lo = now(r);
    s.mi_before = *mi;
    s.start = dp[START];
    s.end = dp[END];
    s.current = dp[CURRENT];
    s.status = dp[STATUS];
    s.sp = *sp;
    s.beam = vi[4];

    const volatile uint16_t *const z = surface(r->depth);
    s.old_z = z[GUARDS + 22 * WIDTH + 40];
    for (unsigned i = 0; i < OFFERS; ++i)
        s.offered[i] = dmem[END_LOG / 4 + i];
    s.starts[0] = dmem[START_LOG / 4];
    s.starts[1] = dmem[START_LOG / 4 + 1];
    s.mi_after = *mi;
    s.count.hi = now(r);
    return s;
}

static void observed(struct event *event, bool condition, const struct state *before, const struct state *s)
{
    if (condition && !event->count.hi)
        *event = (struct event){{before->count.lo, s->count.hi}, *before, *s};
}

static void progress(struct trial *r, const struct state *before, const struct state *s)
{
    for (unsigned i = 0; i < OFFERS; ++i) {
        observed(&r->offer[i], s->offered[i] == r->want[i], before, s);
        observed(&r->accepted[i], s->end == r->want[i] && !(s->status & PENDING), before, s);
    }
    const uint32_t old_end = r->want[1], final = r->want[3];
    observed(&r->milestone[OLD_TAIL], s->current == old_end && s->offered[1] == old_end, before, s);
    const uint32_t first = r->successor + (linear_arm(r->arm) ? 8 : 0);
    observed(&r->milestone[SUCCESSOR], s->current >= first && s->current <= final &&
             !(s->status & PENDING), before, s);
    observed(&r->milestone[TERMINAL], s->current == final && s->end == final, before, s);
}

static void write_sp(struct trial *r, unsigned which, unsigned command, bool set_pc, uint32_t target)
{
    struct event *const cut = &r->cut[which];
    cut->before = sample(r);
    if (set_pc)
        *pc = target;
    cut->count.lo = now(r);
    *sp = command;
    fence();
    cut->count.hi = now(r);
    cut->seen = sample(r);
}

static void acknowledge(struct trial *r, unsigned which, const struct state *before, const struct state *s)
{
    struct interrupt *const irq = &r->irq[which];
    irq->raw = (struct bracket){before->count.lo, s->count.hi};
    irq->seen = *s;
    if (which != DP_EDGE)
        irq->pc = *pc;
#ifdef ACCU64_TERMINAL_PUBLICATION
    if (which == DP_EDGE) {
        r->tail.pre_ack.lo = now(r);
        r->tail.pre_ack_mi = *mi;
        r->tail.pre_ack.hi = now(r);
    }
#endif
    irq->ack.lo = now(r);

    if (which == DP_EDGE)
        *mi_mode = 0x800;
    else
        *sp = SP_WSTATUS_CLEAR_INTR;
    fence();
    irq->after_ack = *mi;
    irq->ack.hi = now(r);
}

#ifndef ACCU64_EVENT_SCHEDULER
static void observe_depth(struct trial *r, const struct state *before, const struct state *seen)
{
    const volatile uint16_t *const depth = surface(r->depth);
    for (unsigned i = 0; i < sizeof depth_offsets / sizeof *depth_offsets; ++i) {
        struct depth_sample *const sample = &r->depth_samples[i];
        /* The wider 0F packet advances to +640 at the first held cut. */
        const unsigned offset = textured_arm(r->arm) && i == 0 ? 640 : depth_offsets[i];
        const uint32_t target = report.upper + offset;
        if (sample->count.hi || seen->current < target)
            continue;
        sample->target = target;
        sample->previous_current = before->current;
        sample->previous_count = before->count.lo;
        sample->count.lo = now(r);
        sample->mi_before = *mi;
        sample->current_before = dp[CURRENT];
        sample->end = dp[END];
        sample->status = dp[STATUS];
        sample->early = depth[GUARDS + 10 * WIDTH + 40];
        sample->original = depth[GUARDS + 22 * WIDTH + 40];
        sample->late = depth[GUARDS + 59 * WIDTH + 40];
        sample->guard = depth[GUARDS - 1];
#ifdef ACCU64_TEXTURED_Z_MODE
        if (i == 0) {
            const volatile uint16_t *const color = surface(r->color);
            early_color.early = color[GUARDS + 10 * WIDTH + 40];
            early_color.original = color[GUARDS + 22 * WIDTH + 40];
            early_color.late = color[GUARDS + 59 * WIDTH + 40];
            early_color.guard = color[GUARDS - 1];
        }
#endif
        sample->current_after = dp[CURRENT];
        sample->mi_after = *mi;
        sample->count.hi = now(r);
    }
}

#endif

#ifdef ACCU64_TERMINAL_PUBLICATION
#ifdef ACCU64_PUBLICATION_CADENCE
#include "rdp_second_yield_cadence.inc"
#endif
#include "rdp_second_yield_tail.inc"
#endif

#ifdef ACCU64_EVENT_SCHEDULER
#include "rdp_second_yield_events.inc"
#else
/* Keep the first handoff in the schedule. The amount of unfinished work it leaves
 * determines the starting conditions for the second yield. */
static bool schedule(struct trial *r)
{
    const unsigned release = SP_WSTATUS_CLEAR_HALT | SP_WSTATUS_CLEAR_BROKE |
                             SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG1 | SP_WSTATUS_CLEAR_SIG2;
    const unsigned audio = (audio_entry - producer) * 4;
    const bool publication = publication_arm(r->arm);
    const unsigned *const deadlines = publication ? publish_due : drain_arm(r->arm) ? drain_due : due;
    unsigned window = RELEASE1;
    int running_audio = -1;

    struct state previous = sample(r);
    for (unsigned next = deadlines[RELEASE1]; next < LIMIT; next += STEP) {
        while (now(r) < next) {}
        const struct state s = sample(r);
        const unsigned pending = s.mi_before | s.mi_after;
        progress(r, &previous, &s);
        if (pending & MI_SP) {
            /* MI can rise after the SP_STATUS read in the first aperture. */
            const struct state halted = sample(r);
            const unsigned which = running_audio >= 0 ? (unsigned)running_audio :
                                   (halted.sp & SP_STATUS_SIG1) ?
                                   (r->irq[YIELD1].raw.hi ? YIELD2 : YIELD1) : FINAL_SP;
            if (!r->irq[which].raw.hi) {
                acknowledge(r, which, &previous, &s);
                r->irq[which].seen = halted;
                running_audio = -1;
            }
        }

        if (pending & MI_DP && !r->irq[DP_EDGE].raw.hi)
            acknowledge(r, DP_EDGE, &previous, &s);

        if (publication && window <= RELEASE2 && r->irq[YIELD1].ack.hi)
            observe_depth(r, &previous, &s);

        if (window < CUTS && now(r) >= deadlines[window]) {
            switch (window) {
            case RELEASE1:
                write_sp(r, window, release, true, 0);
                break;
            case REQUEST1:
            case REQUEST2:
                write_sp(r, window, SP_WSTATUS_SET_SIG0, false, 0);
                break;
            case AUDIO1:
                if (!r->irq[YIELD1].ack.hi)
                    return false;
                if (sham_arm(r->arm))
                    write_sp(r, window, SP_WSTATUS_SET_HALT, true, audio);
                else {
                    running_audio = AUDIO_END1;
                    write_sp(r, window, release, true, audio);
                }
                break;
            case RELEASE2:
                if (!sham_arm(r->arm) && !r->irq[AUDIO_END1].ack.hi)
                    return false;
                write_sp(r, window, release, true, r->irq[YIELD1].pc);
                break;
            case AUDIO2:
                if (!r->irq[YIELD2].ack.hi && !r->irq[FINAL_SP].ack.hi)
                    return false;
                dmem[AUDIO_ROUNDS / 4] = SHORT_AUDIO;
                running_audio = AUDIO_END2;
                write_sp(r, window, release, true, audio);
                break;
            case RELEASE3:
                if (!r->irq[AUDIO_END2].ack.hi)
                    return false;
                if (r->irq[YIELD2].ack.hi)
                    write_sp(r, window, release, true, r->irq[YIELD2].pc);
                else {
                    /* Record the common slot even when graphics has finished. */
                    r->cut[RELEASE3].before = s;
                    r->cut[RELEASE3].seen = sample(r);
                }
                break;
            }
            ++window;
        }
#ifdef ACCU64_TERMINAL_PUBLICATION
        if (window == CUTS && r->irq[FINAL_SP].ack.hi)
            return observe_tail(r, &s);
#endif
        if (window == CUTS && r->irq[FINAL_SP].ack.hi && r->irq[DP_EDGE].ack.hi &&
            s.current == r->want[3] && !(s.status & BUSY)) {
            r->final = sample(r);
            return true;
        }
        previous = s;
    }
    r->final = previous;
    return false;
}
#endif

static void surfaces(struct trial *r)
{
    const volatile uint16_t *const c = surface(r->color);
    const volatile uint16_t *const z = surface(r->depth);
    const unsigned old = GUARDS + 22 * WIDTH + 40;
    const unsigned next = GUARDS + 86 * WIDTH + 102;
    r->old_pixel = c[old];
    r->next_pixel = c[next];
    r->old_z = z[old];
    r->next_z = z[next];
    r->color_hash = hash((volatile uint32_t *)c, sizeof arena.color / 4);
    r->depth_hash = hash((volatile uint32_t *)z, sizeof arena.depth / 4);
    r->upper_hash = hash(UncachedAddr(UPPER), old_words(r->arm));

    const uint32_t *const lower = linear_arm(r->arm) ? UPPER + old_words(r->arm) : LOWER;
    r->lower_hash = hash(UncachedAddr(lower), TAIL_WORDS);
#ifdef ACCU64_TERMINAL_PUBLICATION
    r->tail.final_color = c[GUARDS + FINAL_ROW * WIDTH + FINAL_COLUMN];
    r->tail.final_depth = z[GUARDS + FINAL_ROW * WIDTH + FINAL_COLUMN];
#endif
#ifdef ACCU64_TEXTURED_PLACEMENT
    r->texture_hash = hash(UncachedAddr(texels), sizeof texels / sizeof *texels);
#endif
    for (unsigned i = 0; i < GUARDS; ++i) {
        const unsigned tail = GUARDS + WIDTH * HEIGHT + i;
        r->guard_errors += (c[i] != GUARD) + (z[i] != GUARD) + (c[tail] != GUARD) + (z[tail] != GUARD);
    }
}

#ifndef ACCU64_TERMINAL_PUBLICATION
#include "rdp_second_yield_score.inc"
#endif

static void prepare(void)
{
    draw_lobe(LOWER, true, 0, LOWER_GROUPS, false);
    LOWER[TAIL_WORDS - 2] = 0xe9000000;
    data_cache_hit_writeback(LOWER, sizeof LOWER);
    uint32_t *const scan = UncachedAddr(arena.scan);
    for (unsigned i = 0; i < sizeof arena.scan / sizeof arena.scan[0]; ++i)
        scan[i] = (i / (SCAN_WIDTH / 2) & 16) ? 0x6329294bu : 0x20d93defu;
#ifdef ACCU64_VI_ORIGIN
    volatile uint32_t *const reciprocal = UncachedAddr(reciprocal_scan);

    for (unsigned i = 0; i < sizeof reciprocal_scan / sizeof reciprocal_scan[0]; ++i)
        reciprocal[i] = scan[i];
#endif
#ifdef ACCU64_TEXTURED_PLACEMENT
    /* Sample the first texel; distinct neighbors make the tile contents auditable. */
    const uint32_t tile[] = {0xc63f2953, 0xf0595617, 0x0c7f7ba9, 0xe1b1855d};
    memcpy(texels, tile, sizeof tile);
    data_cache_hit_writeback(texels, sizeof texels);
#endif
    for (unsigned i = 0; i < producer_end - producer; ++i)
        imem[i] = producer[i];

    const uint32_t mode[] = {
        0x13016, report.scan, SCAN_WIDTH, 1023, 0, 0x03e52239,
        525, 3093, 0x0c150c15, H_VISIBLE, 0x002501ff, 0x000e0204, 512, 1024,
    };
    vi[0] = 0;
    for (unsigned i = 1; i < sizeof mode / sizeof *mode; ++i)
        if (i != 4)
            vi[i] = mode[i];
    vi[0] = mode[0];
    dp[STATUS] = 0x15;
    fence();
}

#ifdef ACCU64_PUBLICATION_DISPATCH
__attribute__((noinline))
#endif
static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
#if defined(ACCU64_VI_ORIGIN) || defined(ACCU64_PUBLICATION_CADENCE)
    if (get_memory_size() != 0x800000u) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }
#endif
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    FIXTURE_CLEAR(PROBE_WORKSPACE);
    accu_probe_clear_buffers(&arena, sizeof arena);

    memset(&report, 0, sizeof report);
    report.magic = MAGIC;
    report.version = VERSION;
    report.tv = get_tv_type();
    report.stride = sizeof report.rows[0];
    report.upper = bus(UPPER);
    report.lower = bus(LOWER);
    report.old_bytes = HEAD_WORDS * 4;
    report.next_bytes = TAIL_WORDS * 4;
    report.color = bus(arena.color + GUARDS);
    report.depth = bus(arena.depth + GUARDS);
    report.scan = bus(arena.scan);
    report.yield_pc[0] = (yield_first - producer) * 4;
    report.yield_pc[1] = (yield_second - producer) * 4;
    report.final_pc = (graphics_return - producer) * 4;
    report.audio_pc = (audio_return - producer) * 4;

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (report.tv != TV_NTSC || get_memory_size() < 4 * 1024 * 1024 || !quiet())
        report.setup = BAD_SETUP;
    else {
        prepare();
        if (!wait_line(0) || !wait_line(522) || vi[9] != H_VISIBLE)
            report.setup = BAD_SETUP;
        for (unsigned v = 0; v < VISITS && !report.setup; ++v)
#ifdef ACCU64_VI_ORIGIN
            /* Warm the observer before the first scored SIG0 deadline. */
            for (int step = v ? 0 : -1; step < ARMS; ++step) {
                const unsigned s = step < 0 ? 0 : (unsigned)step;
                /* Keep the observer's memory traffic at the same addresses. */
                struct trial *const r = &observation;
                memset(r, 0, sizeof *r);
#else
            for (unsigned s = 0; s < ARMS; ++s) {
#ifdef ACCU64_EVENT_SCHEDULER
                struct trial *const r = &scheduler_live.trace;
                memset(&scheduler_live, 0, sizeof scheduler_live);
#elif defined(ACCU64_PUBLICATION_CADENCE)
                struct trial *const r = &cadence_live;
                memset(r, 0, sizeof *r);
#else
                struct trial *const r = &report.rows[v * ARMS + s];
#endif
#endif
                r->visit = v;
#ifdef ACCU64_TEXTURED_Z_MODE
                const unsigned arm = v ? ARMS - 1 - s : s;
                const uint32_t modes_lo = z_mode_words[arm / PUBLICATION_MODES];
                r->arm = z_mode_arm(arm);
                early_color = (struct color_sample){0};
#else
                r->arm = v ? ARMS - 1 - s : s;
#endif
                r->sequence = s;
                select_surfaces(r);
                prepare_lists(r->arm);
#ifdef ACCU64_PUBLICATION_CADENCE
                install_cadence_poll(r->arm % CADENCE_MODES == REGISTER_SHAM);
#endif
#ifdef ACCU64_VI_ORIGIN
                const bool settled = video(r);
#else
                const bool settled = video(r->h_start);
#endif
#ifdef ACCU64_TEXTURED_Z_MODE
                const bool primed = settled && prime(r, modes_lo);
#else
                const bool primed = settled && prime(r);
#endif
#ifdef ACCU64_YIELD_SETUP_BEFORE_ALIGNMENT
                /* Load the halted producer before starting the beam-relative
                 * schedule so first-visit setup cannot consume its budget. */
                if (primed)
                    setup_producer(r);
#endif
                if (!primed || !align(r))
                    r->errors = BAD_SETUP;
                else {
#ifdef ACCU64_TERMINAL_PUBLICATION
                    setup_tail(r);
#endif
#ifndef ACCU64_YIELD_SETUP_BEFORE_ALIGNMENT
                    setup_producer(r);
#endif
#ifdef ACCU64_PUBLICATION_CADENCE
                    stage_cadence(r);
#endif
                    if (schedule(r)) {
                        surfaces(r);
#ifdef ACCU64_TERMINAL_PUBLICATION
                        check_tail(r);
#endif
#ifdef ACCU64_VI_ORIGIN
                        r->origin_after = vi[1];
                        if (r->origin_after != r->origin_before || vi[9] != r->h_start)
                            r->errors = BAD_SETUP;
#endif
                    } else {
                        r->errors = BAD_TIME | BAD_SETUP;
                    }
                }
#ifdef ACCU64_VI_ORIGIN
                if (step >= 0)
#ifdef ACCU64_TEXTURED_Z_MODE
                    report.rows[v * ARMS + s] = (struct z_mode_trial){*r, modes_lo, early_color};
#else
                    report.rows[v * ARMS + s] = *r;
#endif
#endif
#ifdef ACCU64_EVENT_SCHEDULER
                report.rows[v * ARMS + s] = scheduler_live;
#elif defined(ACCU64_PUBLICATION_CADENCE)
                report.rows[v * ARMS + s] = *r;
#endif
#ifdef ACCU64_PUBLICATION_CADENCE
                if (r->errors && !r->irq[DP_EDGE].ack.hi) {
#else
                if (r->errors) {
#endif
                    report.setup = r->errors;
                    break;
                }
#ifdef ACCU64_VI_ORIGIN
                if (step < 0)
                    continue;
#endif
                ++report.completed;
            }
    }
#ifdef ACCU64_VI_ORIGIN
    if (!report.setup) {
        const unsigned words = sizeof reciprocal_scan / sizeof reciprocal_scan[0];

        const uint32_t original = hash(UncachedAddr(arena.scan), words);
        if (original != hash(UncachedAddr(reciprocal_scan), words))
            report.setup = BAD_SETUP;
    }
#endif
#ifdef ACCU64_TERMINAL_PUBLICATION
    if (!report.setup)
        check_tail_pairs();
#else
    if (!report.setup)
        check_second_yield_report();
#endif
    *sp = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_INTR_BREAK;
    *mi_mode = 0x800;
    fence();
#ifdef ACCU64_TERMINAL_PUBLICATION
    report.ready = 1;
#else
    report.ready = REPORT_READY | REPORT_ROM_SCORED;
#endif
    data_cache_hit_writeback(&report, sizeof report);

    accu_probe_capture(PROBE_ID, &report, sizeof report);
    accu_exact_scored(result, report.setup, BAD_TIME);
}
