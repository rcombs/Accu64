#define FIXTURE_BUFFER(name) ACCU_PROBE_BUFFER(name)
#define FIXTURE_CLEAR(name) ACCU_PROBE_CLEAR_BUFFERS(name)

#include "probe_devices.h"
#include "probe_capture.h"
#include "probe_timing.h"
#include "memory/memory_map.h"
#include "rdram_fixtures.h"
#include "rdp_pending_wrap_poll.h"
#include "scratch_code.h"

#include <rdk.h>
#include <stdint.h>

enum {
    MAGIC = 0x52505731, VISITS = 4, MODES = 5,
    WIDTH = 256, HEIGHT = 192, OLD_X = 8, OLD_Y = 8, OLD_W = 232, OLD_H = 120,
    NEXT_X = 32, NEXT_Y = 144, NEXT_W = 88, NEXT_H = 32,
    TRI_WORDS = 28, PADDING = 128, GROUP_WORDS = 2 + TRI_WORDS + PADDING * 2,
    OLD_GROUPS = 12, NEXT_GROUPS = 5, OLD_WORDS = OLD_GROUPS * GROUP_WORDS,
    NEXT_WORDS = NEXT_GROUPS * GROUP_WORDS + 2, GUARDS = 16,
    GREY = 0x2223, RED = 0xf801, BLUE = 0x003f, FAR = 0xfffc, GUARD = 0x716d,
    MI_DP = 0x20, MI_SP = 1, PENDING = 0x600, BUSY = 0x740,
    FREEZE = 2, LIMIT = RPW_LIMIT, VI_REGS = 14,
    EARLY_FIRST = 8192, LATE_FIRST = 0x120000, DRAINED_LATE_FIRST = 0x8000,
    POLL_PHASE_STEP = RPW_STEP / 2,
};
/* Two extra draw markers occupy the first group's existing NOP padding. */
enum {
    WORD_VERSION = 6, WORD_ARMS = 5, WORD_TARGETS = 2,
    WORD_Y = 132, WORD_W = 8, WORD_H = 4, WORD_X = 8, WORD_X_STEP = 32,
    FIRST_MARK = 32, SECOND_MARK = 96, MARK_OPERAND = 3, MARK_WORDS = 36,
    SCISSOR_FULL = (WIDTH * 4 << 12) | HEIGHT * 4,
    SCISSOR_SHORT = (4 * 4 << 12) | HEIGHT * 4,
    HELD_PREFETCH = 0xf0, WORD_BAD_HOLD = 1, WORD_BAD_EDIT = 2, WORD_BAD_BACKING = 4,
    WORD_BAD_DEPTH = 8, WORD_BAD_TRIAL = 16,
};
enum { WORD_PARKED, WORD_EARLY_SHAM, WORD_EARLY_EDIT, WORD_LATE_SHAM, WORD_LATE_EDIT };
#define WORD_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.5.pending_wrap_word")))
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
struct poll_witness { uint32_t first, max_lag, samples; };
struct poll_work {
    uint64_t saved[8];
    uint32_t successor, max_lag, samples, snapshot;
    uint64_t saved_fp;
    uint32_t snapshot_mi, stack;
    _Alignas(32) struct state previous;
    uint32_t target_mi[2];
    _Alignas(16) struct state current;
};
struct rdp_pending_wrap_report {
    uint32_t magic, version, ready, setup, tv, attempts, visits, modes;
    uint32_t old_start, lower, old_bytes, next_bytes, frame, depth, cleared_old, cleared_next;
    uint32_t entry_sp, entry_dp, entry_mi, entry_ai, entry_ai_len, entry_pi, entry_si, entry_vi;
    struct trial trial[VISITS][MODES];
    uint32_t late;
    struct poll_witness poll[VISITS][MODES];
    struct trial warmup;
};
struct cache_sample { uint32_t mi, snapshot, stack; };
struct cache_layout {
    uint32_t profile, source, snapshot, tag, errors, entry_ai_control, ri_refresh_before, ri_refresh_after;
    struct cache_sample sample[1 + VISITS * MODES];
};
struct extended_report {
    struct rdp_pending_wrap_report base;
    struct cache_layout layout;
};
struct word_witness {
    struct bracket issue;
    uint32_t ordered, address, offered, backing_hash, expected_hash;
    uint32_t backing[WORD_TARGETS], colors[WORD_TARGETS], z[WORD_TARGETS];
    struct bracket held_read;
    uint32_t held_colors[WORD_TARGETS], failed;
};
struct cadence_sample { uint32_t mi[2], value[2], stores, next_target; };
#define packet (*(struct extended_report *)ACCU_SCRATCH(probe_packet))
#define report packet.base
#define word_samples ACCU_SCRATCH_ARRAY(pending_wrap_words, struct word_witness)
#define cadence_samples ACCU_SCRATCH_ARRAY(pending_wrap_cadence, struct cadence_sample)

enum pending_wrap_profile accu_pending_wrap_profile;

ACCU_SCRATCH_CHECK(pending_wrap_trial, sizeof(struct trial), 16);
ACCU_SCRATCH_CHECK(pending_wrap_poll, sizeof(struct poll_work), 32);
ACCU_SCRATCH_CHECK(pending_wrap_code, RPW_CODE_BYTES, RPW_ICACHE_LINE);
ACCU_SCRATCH_CHECK(pending_wrap_word_code, 0x80, RPW_ICACHE_LINE);
ACCU_SCRATCH_CHECK(pending_wrap_words, VISITS * WORD_ARMS * sizeof(struct word_witness), 16);
ACCU_SCRATCH_BEFORE(pending_wrap_poll, pending_wrap_word_code);
ACCU_SCRATCH_BEFORE(pending_wrap_word_code, pending_wrap_code);
ACCU_SCRATCH_BEFORE(pending_wrap_code, pending_wrap_words);
_Static_assert(sizeof(struct word_witness) == 72 &&
               offsetof(struct word_witness, issue.lo) == RPW_EDIT_LO &&
               offsetof(struct word_witness, issue.hi) == RPW_EDIT_HI &&
               offsetof(struct word_witness, ordered) == RPW_EDIT_ORDERED &&
               sizeof report + sizeof word_samples <= ACCU_pending_wrap_poll_OFFSET - ACCU_probe_packet_OFFSET &&
               sizeof word_samples <= ACCU_pending_wrap_trial_OFFSET % 0x2000 &&
               MARK_WORDS + FIRST_MARK <= SECOND_MARK && MARK_WORDS + SECOND_MARK < GROUP_WORDS &&
               (FIRST_MARK + MARK_OPERAND + 1) * 4 < HELD_PREFETCH &&
               (SECOND_MARK + MARK_OPERAND) * 4 >= HELD_PREFETCH &&
               OLD_Y + OLD_H < WORD_Y && WORD_Y + WORD_H < NEXT_Y,
               "Frozen command data, timed writer and fixed report layout");
ACCU_SCRATCH_CHECK(pending_wrap_cadence, (1 + VISITS * MODES) * sizeof(struct cadence_sample), 16);
ACCU_SCRATCH_CHECK(pending_wrap_source, 16, 16);
ACCU_SCRATCH_CHECK(pending_wrap_snapshot, 32, 16);
ACCU_SCRATCH_BEFORE(pending_wrap_code, pending_wrap_snapshot);
ACCU_SCRATCH_BEFORE(pending_wrap_code, pending_wrap_cadence);
ACCU_SCRATCH_BEFORE(pending_wrap_cadence, pending_wrap_snapshot);
ACCU_SCRATCH_BEFORE(pending_wrap_snapshot, pending_wrap_source);
ACCU_SCRATCH_BEFORE(pending_wrap_trial, pending_wrap_poll);
ACCU_SCRATCH_BEFORE(pending_wrap_poll, pending_wrap_code);
_Static_assert(sizeof arena <= ACCU_probe_packet_OFFSET &&
               sizeof packet <= ACCU_pending_wrap_trial_OFFSET - ACCU_probe_packet_OFFSET &&
               ACCU_pending_wrap_code_OFFSET + ACCU_pending_wrap_code_BYTES <=
                   ACCU_probe_packet_OFFSET + ACCU_probe_packet_BYTES,
               "Pending wrap arena, packet and observer must be disjoint");
enum { DCACHE_BYTES = 0x2000, ICACHE_BYTES = 0x4000 };
_Static_assert(ACCU_pending_wrap_source_OFFSET % DCACHE_BYTES == 0x10d0 &&
               ACCU_pending_wrap_snapshot_OFFSET % DCACHE_BYTES == 0x10d0 &&
               ACCU_pending_wrap_snapshot_OFFSET / 0x800 ==
                   (ACCU_pending_wrap_snapshot_OFFSET + ACCU_pending_wrap_snapshot_BYTES - 1) / 0x800,
               "Colliding index and same-page disjoint control");
_Static_assert(((ACCU_pending_wrap_snapshot_OFFSET ^ (ACCU_pending_wrap_snapshot_OFFSET + 16)) == RPW_TARGET_XOR) &&
               !(ACCU_pending_wrap_snapshot_OFFSET & RPW_TARGET_BIT) &&
               ((ACCU_pending_wrap_snapshot_OFFSET + 16) & RPW_TARGET_BIT),
               "Cadence target selection and MI witness index");
_Static_assert(ACCU_pending_wrap_cadence_OFFSET % DCACHE_BYTES + sizeof cadence_samples <=
                   ACCU_pending_wrap_trial_OFFSET % DCACHE_BYTES &&
               sizeof packet + sizeof cadence_samples <= ACCU_pending_wrap_poll_OFFSET - ACCU_probe_packet_OFFSET,
               "Cadence records avoid live indices and reuse the retired trial at export");
_Static_assert((ACCU_probe_packet_OFFSET + offsetof(struct rdp_pending_wrap_report, warmup)) %
                   DCACHE_BYTES + sizeof(struct trial) <= ACCU_pending_wrap_trial_OFFSET % DCACHE_BYTES,
               "Warmup export must stay outside the live trial and poll cache indices");
_Static_assert(ACCU_pending_wrap_trial_OFFSET % DCACHE_BYTES + ACCU_pending_wrap_trial_BYTES <=
                   ACCU_pending_wrap_poll_OFFSET % DCACHE_BYTES &&
               ACCU_pending_wrap_poll_OFFSET % DCACHE_BYTES + ACCU_pending_wrap_poll_BYTES <= DCACHE_BYTES &&
               ACCU_pending_wrap_code_OFFSET % ICACHE_BYTES + RPW_CODE_BYTES <= ICACHE_BYTES,
               "Fixed observer must fit in disjoint cache indices");
_Static_assert(sizeof(struct state) == RPW_STATE_BYTES && offsetof(struct trial, next_end) == RPW_NEXT_END &&
               offsetof(struct trial, state[CUT]) == RPW_CUT && offsetof(struct trial, state[OPEN]) == RPW_OPEN &&
               offsetof(struct trial, state[SETTLED]) == RPW_SETTLED &&
               offsetof(struct trial, event[PENDING_CLEAR]) == RPW_EVENTS &&
               offsetof(struct trial, event[ENTERED]) == RPW_ENTERED &&
               offsetof(struct trial, event[FETCHED]) == RPW_FETCHED &&
               offsetof(struct trial, event[IRQ]) == RPW_IRQ, "Observer trial offsets");
_Static_assert(offsetof(struct poll_work, successor) == RPW_THRESHOLD &&
               offsetof(struct poll_work, max_lag) == RPW_LAG && offsetof(struct poll_work, samples) == RPW_POLLS &&
               offsetof(struct poll_work, snapshot) == RPW_SNAPSHOT &&
               offsetof(struct poll_work, saved_fp) == RPW_SAVED_FP &&
               offsetof(struct poll_work, snapshot_mi) == RPW_SNAPSHOT_MI &&
               offsetof(struct poll_work, stack) == RPW_STACK &&
               offsetof(struct poll_work, previous) == RPW_PREVIOUS &&
               offsetof(struct poll_work, target_mi) == RPW_TARGET_MI &&
               offsetof(struct poll_work, current) == RPW_CURRENT && sizeof(struct poll_work) == RPW_POLL_BYTES,
               "Observer work offsets");
_Static_assert(offsetof(struct rdp_pending_wrap_report, late) == 17056 &&
               offsetof(struct rdp_pending_wrap_report, warmup) == 17300 &&
               sizeof report == 18148 && sizeof packet == 18432, "USB packet layout");

extern const uint32_t accu_rdp_pending_wrap_poll[RPW_CODE_BYTES / 4];
extern const uint32_t accu_rdp_pending_wrap_walk[RPW_CODE_BYTES / 4];
enum { RPW_FIXED_OBSERVER = 0x34, RPW_WALK_VERSION = 7 };
extern const uint32_t accu_rdp_pending_wrap_layout[RPW_CODE_BYTES / 4];
extern const uint32_t accu_rdp_pending_wrap_cadence[RPW_CODE_BYTES / 4];
extern const uint32_t accu_rdp_pending_wrap_cadence_toggle[];
typedef unsigned poll_runner(struct trial *, uint32_t epoch, unsigned first, struct poll_work *);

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

static void install_observer(void)
{
    const uint32_t *const template = report.version == 5 ? accu_rdp_pending_wrap_cadence :
        report.version == RPW_WALK_VERSION ? accu_rdp_pending_wrap_walk :
        accu_pending_wrap_profile ? accu_rdp_pending_wrap_layout : accu_rdp_pending_wrap_poll;
    void *const code = ACCU_SCRATCH(pending_wrap_code);
    volatile uint32_t *words = UncachedAddr(code);
    data_cache_hit_writeback_invalidate(code, RPW_CODE_BYTES);
    for (unsigned i = 0; i < RPW_CODE_BYTES / 4; ++i)
        words[i] = template[i];

    if (report.version == 5 && packet.layout.profile <= 2) {
        const unsigned toggle = ((uintptr_t)accu_rdp_pending_wrap_cadence_toggle -
                                 (uintptr_t)accu_rdp_pending_wrap_cadence) / sizeof(uint32_t);
        words[toggle] &= 0xffff0000u;
    }
    sync_bus();
    inst_cache_hit_invalidate(code, RPW_CODE_BYTES);
}

static void surfaces(struct trial *r, unsigned marks)
{
    volatile const uint16_t *const c = UncachedAddr(arena.color);
    volatile const uint16_t *const z = UncachedAddr(arena.depth);
    const bool shallow = r->mode == DRAINED_WRAP;
    for (unsigned y = 0; y < HEIGHT; ++y)
        for (unsigned x = 0; x < WIDTH; ++x) {
            const bool old = !shallow && x >= OLD_X && x < OLD_X + OLD_W &&
                y >= OLD_Y && y < OLD_Y + OLD_H;
            const bool next = x >= NEXT_X && x < NEXT_X + NEXT_W && y >= NEXT_Y && y < NEXT_Y + NEXT_H;
            uint16_t expected = old ? RED : next ? BLUE : GREY;
            if (marks && y >= WORD_Y && y < WORD_Y + WORD_H) {
                if ((marks & 1) && x >= WORD_X && x < WORD_X + WORD_W)
                    expected = RED;
                if ((marks & 2) && x >= WORD_X + WORD_X_STEP && x < WORD_X + WORD_X_STEP + WORD_W)
                    expected = BLUE;
            }
            r->color_errors += c[GUARDS + y * WIDTH + x] != expected;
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

static void word_before_thaw(struct word_witness *word, uint32_t epoch);

static void run(struct trial *r, unsigned mode, unsigned first, struct poll_witness *witness,
                struct word_witness *word)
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

    if (word)
        word_before_thaw(word, epoch);
    sample_before_offer(r, epoch, CUT, W_THAW, dp + STATUS, held ? 4 : 0);
    struct poll_work *const work = (void *)ACCU_SCRATCH(pending_wrap_poll);
    poll_runner *const poll = (void *)ACCU_SCRATCH(pending_wrap_code);
    work->successor = r->next_start + (linear ? 8 : 0);
    r->completed = poll(r, epoch, first, work);
    if (r->completed) {
        *mi_mode = 0x800;
        sync_bus();
        r->dp_ack = *mi;
    }

    if (witness)
        *witness = (struct poll_witness){first, work->max_lag, work->samples};
    unsigned marks = 0;
    if (word)
        marks = word->offered == SCISSOR_SHORT &&
                word->address == report.old_start + (SECOND_MARK + MARK_OPERAND) * 4 ? 1 : 3;
    surfaces(r, marks);
}

/* Count brackets from two cold original-console boots with the fixed
   observer. Each profile was measured twice per boot at both phases.
   On the early profile, include the independently captured faster
   old-range drain with the same staged state and output. The drained
   control and the two post-admission timing bands are unchanged.
   A zero band marks an event already true at the pre-release cut. */
static const struct signed_window reference[2][MODES][EVENTS + 2] = {
    [0] = { /* Early */
        [HELD_WRAP] = {{1237119, 1239693}, {1237119, 1239693}, {1281853, 1284526},
                       {1292799, 1295373}, {44462, 45198}, {10482, 11213}},
        [HELD_LINEAR] = {{0, 0}, {1236925, 1239692}, {1281759, 1284525},
                         {1292605, 1295370}, {44463, 45198}, {10479, 11212}},
        [DRAINED_WRAP] = {{0, 0}, {0, 0}, {44991, 45458},
                          {55839, 56301}, {0, 0}, {10477, 11213}},
        [LIVE_WRAP] = {{1233855, 1236713}, {1233951, 1237388}, {1278689, 1281552},
                       {1289631, 1292396}, {43699, 45201}, {10479, 11213}},
        [LIVE_LINEAR] = {{0, 0}, {1234046, 1236717}, {1278783, 1281549},
                         {1289727, 1292395}, {44463, 45197}, {10480, 11212}},
    },
    [1] = { /* Late */
        [HELD_WRAP] = {{1229310, 1229964}, {1229310, 1229964}, {1274142, 1274705},
                       {1284990, 1285644}, {44462, 45202}, {10478, 11212}},
        [HELD_LINEAR] = {{0, 0}, {1229406, 1229967}, {1274142, 1274702},
                         {1284989, 1285643}, {44464, 45198}, {10480, 11212}},
        [DRAINED_WRAP] = {{0, 0}, {0, 0}, {44797, 45171},
                          {55549, 56013}, {0, 0}, {10477, 11211}},
        [LIVE_WRAP] = {{1226334, 1226801}, {1226334, 1227661}, {1271164, 1271726},
                       {1282014, 1282476}, {43697, 45197}, {10479, 11212}},
        [LIVE_LINEAR] = {{0, 0}, {1226240, 1226801}, {1271070, 1271535},
                         {1281920, 1282476}, {44464, 45198}, {10481, 11212}},
    },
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

static bool valid_timing(const struct trial *r, const struct signed_window bands[EVENTS + 2])
{
    struct bracket edge[EVENTS];
    struct signed_window observed[EVENTS + 2];
    for (unsigned i = 0; i < EVENTS; ++i) {
        const struct event *e = &r->event[i];
        edge[i] = (struct bracket){e->last.count.lo, e->first.count.hi};
        if ((!accu_timing_at_most(e->last.count.lo, e->last.count.hi) ||
             !accu_timing_at_most(e->last.count.hi, e->first.count.lo) ||
             !accu_timing_at_most(e->first.count.hi - e->first.count.lo, (RPW_STEP)-1)))
            return false;
        /* A scored edge must be bracketed by the observer. The last
           negative and first positive can straddle one recording pause. */
        if ((bands[i].hi && (!accu_timing_at_least(edge[i].lo, r->state[OPEN].count.lo) ||
                             !accu_timing_at_most(edge[i].hi - edge[i].lo, (RPW_RECORD_PAUSE + 3 * RPW_STEP) - 1))))
            return false;
        observed[i] = difference(edge[i], r->writes[W_THAW].count);
    }
    observed[EVENTS] = difference(edge[FETCHED], edge[ENTERED]);
    observed[EVENTS + 1] = difference(edge[IRQ], edge[FETCHED]);
    for (unsigned i = 0; i < EVENTS + 2; ++i) {
        const struct signed_window band = bands[i];

        if ((band.hi &&
             (!accu_timing_at_least(observed[i].hi, band.lo) || !accu_timing_at_most(observed[i].lo, band.hi))))
            return false;
    }
    return true;
}

static bool valid_layout_edges(const struct trial *r)
{
    if (r->mode != LIVE_LINEAR)
        return true;
    const struct state *before_entry = &r->event[ENTERED].last;
    const struct state *before_end = &r->event[FETCHED].last;
    const struct state *before_irq = &r->event[IRQ].last;
    return before_entry->current < r->next_start + 8 &&
           before_end->current != r->next_end && !(before_irq->mi & MI_DP) &&
           before_entry->count.lo >= r->state[OPEN].count.lo &&
           before_end->count.lo >= r->state[OPEN].count.lo &&
           before_irq->count.lo >= r->state[OPEN].count.lo;
}

static unsigned first_poll(bool late, unsigned mode, unsigned visit)
{
    const unsigned first = late ? (mode == DRAINED_WRAP ? DRAINED_LATE_FIRST : LATE_FIRST) : EARLY_FIRST;
    return first + (visit == 1 || visit == 2 ? POLL_PHASE_STEP : 0);
}

static bool valid_trial(const struct trial *r, const struct poll_witness *witness, unsigned first, bool layout)
{
    const bool drained = r->mode == DRAINED_WRAP;
    const bool linear = r->mode == HELD_LINEAR || r->mode == LIVE_LINEAR;
    const bool held = r->mode < LIVE_WRAP;
    const uint32_t old_end = report.old_start + (drained ? 0 : report.old_bytes);
    const uint32_t next_start = linear ? old_end : report.lower;
    const uint32_t next_end = next_start + report.next_bytes;
    const struct state *open = &r->state[OPEN];

    if (r->old_end != old_end || r->next_start != next_start || r->next_end != next_end ||
        witness->first != first || !witness->samples || witness->max_lag >= (layout ? RPW_LAYOUT_STEP : RPW_STEP) ||
        open->count.lo < first || open->count.lo - first > witness->max_lag ||
        open->count.hi - open->count.lo >= RPW_STEP || (open->mi & MI_DP) || open->current == next_end ||
        (report.late && !drained && !(open->status & PENDING) &&
         open->current >= next_start + (linear ? 8 : 0) && open->current <= next_end))
        return false;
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
    static const uint32_t registers[WRITES] = {
        0xa4040010, 0xa410000c, 0xa4100000, 0xa4100004, 0xa4040010, 0xa4100000, 0xa4100004, 0xa410000c,
    };

    const uint32_t values[WRITES] = {
        SP_WSTATUS_CLEAR_HALT, held ? 8 : 0, report.old_start, old_end,
        SP_WSTATUS_CLEAR_HALT | SP_WSTATUS_CLEAR_BROKE, linear ? 0 : next_start, next_end, held ? 4 : 0,
    };
    for (unsigned i = 0; i < WRITES; ++i) {
        const struct offer *w = &r->writes[i];
        const uint32_t addr = linear && i == W_NEXT_START ? 0 : registers[i];
        if (w->address != addr || w->value != values[i] || w->count.lo < deadlines[i] ||
            w->count.hi < w->count.lo || w->count.hi > deadlines[i] + (layout && i == W_OLD_END ? 128 : 96))
            return false;
    }

    for (unsigned i = 0; i < EVENTS; ++i)
        if (!r->event[i].first.count.hi)
            return false;
    return valid_cut(r);
}

/* Copy only after the warmup's last observation and before reusing the
 * fixed trial workspace. The numbered arms keep their original offsets. */
__attribute__((noinline, section(".text.accu64.after_timing.pending_wrap")))
static void retain_warmup(const struct trial *work)
{
    if (work)
        report.warmup = *work;
    else
        memset(&report.warmup, 0, sizeof report.warmup);
}

enum { LAYOUT_TAG = 0x1431cace, LAYOUT_GUARD = 0x650d716d };

__attribute__((noinline, section(".text.accu64.after_timing.pending_wrap")))
static void setup_layout(void)
{
    struct cache_layout *const layout = &packet.layout;
    memset(layout, 0, sizeof *layout);
    layout->profile = report.version == 5 ? 1 + (accu_test_argument() - ACCU_WRAP_CADENCE_FIRST) / 4 :
                       accu_pending_wrap_profile;
    if (report.version == 5)
        memset(cadence_samples, 0, sizeof cadence_samples);
    layout->source = (uint32_t)ACCU_SCRATCH(pending_wrap_source);
    layout->snapshot = (uint32_t)ACCU_SCRATCH(pending_wrap_snapshot) +
        (((layout->profile - 1) & 1) * 16);
    layout->tag = LAYOUT_TAG;
    layout->entry_ai_control = ai[2];
    layout->ri_refresh_before = *(volatile uint32_t *)0xa4700010u;
}

__attribute__((noinline, section(".text.accu64.after_timing.pending_wrap")))
static void prepare_layout_sample(void)
{
    struct poll_work *const poll = (void *)ACCU_SCRATCH(pending_wrap_poll);
    uint32_t *const source = (void *)ACCU_SCRATCH(pending_wrap_source);
    uint32_t *const snapshot = (void *)ACCU_SCRATCH(pending_wrap_snapshot);
    data_cache_hit_writeback_invalidate(source, ACCU_pending_wrap_source_BYTES);
    data_cache_hit_writeback_invalidate(snapshot, ACCU_pending_wrap_snapshot_BYTES);
    volatile uint32_t *const uncached_source = UncachedAddr(source);

    volatile uint32_t *const uncached_snapshot = UncachedAddr(snapshot);
    for (unsigned i = 0; i < ACCU_pending_wrap_source_BYTES / 4; ++i)
        uncached_source[i] = i ? LAYOUT_GUARD : LAYOUT_TAG;
    for (unsigned i = 0; i < ACCU_pending_wrap_snapshot_BYTES / 4; ++i)
        uncached_snapshot[i] = LAYOUT_GUARD;
    sync_bus();
    poll->snapshot = packet.layout.snapshot;
    poll->snapshot_mi = 0xffffffffu;
    poll->stack = 0;

    if (report.version == 5) {
        poll->samples = 0;
        poll->target_mi[0] = UINT32_MAX;
        poll->target_mi[1] = UINT32_MAX;
    }
}

__attribute__((noinline, section(".text.accu64.after_timing.pending_wrap")))
static void retain_cadence_sample(unsigned sequence)
{
    struct cache_layout *const layout = &packet.layout;
    const struct poll_work *const poll = (void *)ACCU_SCRATCH(pending_wrap_poll);
    const struct trial *const work = (void *)ACCU_SCRATCH(pending_wrap_trial);
    uint32_t *const snapshot = (void *)ACCU_SCRATCH(pending_wrap_snapshot);
    const volatile uint32_t *const source = UncachedAddr(ACCU_SCRATCH(pending_wrap_source));
    const volatile uint32_t *const observed = UncachedAddr(snapshot);

    data_cache_hit_writeback(snapshot, ACCU_pending_wrap_snapshot_BYTES);
    sync_bus();
    const unsigned first = (layout->profile - 1) & 1;
    const bool alternate = layout->profile >= 3;
    const unsigned stores = poll->samples ? poll->samples - !!work->completed : 0;
    const unsigned last = first ^ (alternate && stores && !(stores & 1));
    const struct cadence_sample cadence = {
        {poll->target_mi[0], poll->target_mi[1]}, {observed[0], observed[4]}, stores, poll->snapshot,
    };
    cadence_samples[sequence] = cadence;

    const struct cache_sample sample = {cadence.mi[last], cadence.value[last], poll->stack};
    layout->sample[sequence] = sample;
    bool good = stores && cadence.next_target == (layout->snapshot ^ (alternate && (stores & 1) ? RPW_TARGET_XOR : 0)) &&
                sample.stack == layout->sample[0].stack && sample.stack >= 0x80000000u &&
                sample.stack < 0x80800000u && !(sample.stack & 7u);
    for (unsigned target = 0; target < 2; ++target) {
        const bool written = stores && (target == first || (alternate && stores > 1));
        good &= written ? cadence.mi[target] != UINT32_MAX && cadence.value[target] == (LAYOUT_TAG ^ cadence.mi[target]) :
                          cadence.mi[target] == UINT32_MAX && cadence.value[target] == LAYOUT_GUARD;
    }

    for (unsigned i = 0; i < ACCU_pending_wrap_source_BYTES / 4; ++i)
        good &= source[i] == (i ? LAYOUT_GUARD : LAYOUT_TAG);
    for (unsigned i = 0; i < ACCU_pending_wrap_snapshot_BYTES / 4; ++i)
        if (i & 3)
            good &= observed[i] == LAYOUT_GUARD;
    layout->errors += !good;
}

__attribute__((noinline, section(".text.accu64.after_timing.pending_wrap")))
static void retain_layout_sample(unsigned sequence)
{
    if (report.version == 5) {
        retain_cadence_sample(sequence);
        return;
    }
    struct cache_layout *const layout = &packet.layout;
    const struct poll_work *const poll = (void *)ACCU_SCRATCH(pending_wrap_poll);

    const uint32_t *const source = (void *)ACCU_SCRATCH(pending_wrap_source);
    uint32_t *const snapshot = (void *)ACCU_SCRATCH(pending_wrap_snapshot);
    data_cache_hit_writeback(snapshot, ACCU_pending_wrap_snapshot_BYTES);
    sync_bus();
    const volatile uint32_t *const uncached_source = UncachedAddr(source);
    const volatile uint32_t *const uncached_snapshot = UncachedAddr(snapshot);
    const unsigned word = (layout->snapshot - (uint32_t)snapshot) / 4;
    const struct cache_sample sample = {poll->snapshot_mi, uncached_snapshot[word], poll->stack};
    layout->sample[sequence] = sample;

    bool good = sample.snapshot == (LAYOUT_TAG ^ sample.mi) && sample.mi != 0xffffffffu &&
        sample.stack == layout->sample[0].stack && sample.stack >= 0x80000000u &&
        sample.stack < 0x80800000u && !(sample.stack & 7u);
    for (unsigned i = 0; i < ACCU_pending_wrap_source_BYTES / 4; ++i)
        good &= uncached_source[i] == (i ? LAYOUT_GUARD : LAYOUT_TAG);
    for (unsigned i = 0; i < ACCU_pending_wrap_snapshot_BYTES / 4; ++i)
        good &= uncached_snapshot[i] == (i == word ? sample.snapshot : LAYOUT_GUARD);
    layout->errors += !good;
}

#include "rdp_pending_wrap_word.inc"

/* Offer a new range around the cursor wrap. The early and late paths change which
 * request is pending when the previous range reaches its end. */
static void test(struct accu_result *result, bool late)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    const uint32_t selection = accu_test_argument();

    const bool fixed = selection == RPW_FIXED_OBSERVER;
    const bool retention = !late && selection == ACCU_WRAP_WORD_RETENTION;
    const bool cadence = !late && selection && !retention && !fixed;
    const bool layout = !late && !fixed && (cadence || accu_pending_wrap_profile != PENDING_WRAP_DEFAULT);
    const bool walk = !late && !fixed && !layout && !retention;
    FIXTURE_CLEAR(PROBE_WORKSPACE);
    if (retention)
        memset(word_samples, 0, sizeof word_samples);
    memset(&report, 0, offsetof(struct rdp_pending_wrap_report, warmup));
    report.magic = MAGIC;
    report.version = retention ? WORD_VERSION : cadence ? 5 : layout ? 4 : walk ? RPW_WALK_VERSION : 3;
    report.late = late;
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
    /* Establish an idle snapshot before crossing the empty VI fields.
     * Give an initially busy device time to finish on its own. */
    const uint32_t setup_start = TICKS_READ();
    bool idle;
    do {
        report.entry_sp = *sp;
        report.entry_dp = dp[STATUS];
        report.entry_mi = *mi;
        report.entry_ai = ai[3];
        report.entry_ai_len = ai[1];
        report.entry_pi = *pi;
        report.entry_si = *si;
        idle = (report.entry_sp & 0xd) == 1 && !(report.entry_dp & (BUSY | FREEZE)) &&
               !report.entry_ai_len && !(report.entry_ai & 0x80000000u) &&
               !((report.entry_pi | report.entry_si) & 3);
    } while (!idle && TICKS_READ() - setup_start < TICKS_FROM_MS(5));

    if (layout)
        setup_layout();
    if (!idle) {
        report.setup = 1;
    } else if (!accu_probe_quiet_ntsc_video()) {
        report.setup = 2;
    } else {
        dp[STATUS] = 0x15;
        *mi_mode = 0x800;
        build();

        if (retention && !prepare_word_scope())
            report.setup = 4;
        install_observer();
        struct trial *const work = (void *)ACCU_SCRATCH(pending_wrap_trial);
        memset(work, 0, sizeof *work);
        if (layout)
            prepare_layout_sample();
        run(work, DRAINED_WRAP, first_poll(late, DRAINED_WRAP, 0), NULL, NULL);
        if (layout)
            retain_layout_sample(0);

        if (!work->completed && !report.setup)
            report.setup = 3;
        retain_warmup(work);
        if (retention) {
            if (!report.setup)
                word_trials(work);
        } else {
            for (unsigned p = 0; p < VISITS && !report.setup; ++p)
                for (unsigned i = 0; i < MODES; ++i) {
                    const unsigned mode = p & 1 ? MODES - i - 1 : i;
                    memset(work, 0, sizeof *work);
                    work->sequence = ++report.attempts;
                    if (layout)
                        prepare_layout_sample();
                    run(work, mode, first_poll(late, mode, p), &report.poll[p][mode], NULL);
                    if (layout)
                        retain_layout_sample(work->sequence);
                    report.trial[p][mode] = *work;
                }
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

    if (report.setup == 1 || report.setup == 2)
        retain_warmup(NULL);
    report.ready = 1;
    if (layout)
        packet.layout.ri_refresh_after = *(volatile uint32_t *)0xa4700010u;
    if (retention) {
        word_export(result);
        return;
    }
    size_t bytes = layout ? sizeof packet : sizeof report;

    if (cadence) {
        /* The fixed trial is dead after retain_warmup / the numbered
         * copies. Reuse it as the contiguous USB extension only now. */
        memcpy(ACCU_SCRATCH(probe_packet) + bytes, cadence_samples, sizeof cadence_samples);
        bytes += sizeof cadence_samples;
    }
    data_cache_hit_writeback(&packet, bytes);
    accu_probe_capture(late ? ACCU_RDP_PENDING_WRAP_LATE : ACCU_RDP_PENDING_WRAP, &packet, bytes);
    unsigned timing_failed = 0;
    unsigned failed = report.setup;
    if (!failed) {
        for (unsigned p = 0; p < VISITS; ++p)
            for (unsigned mode = 0; mode < MODES; ++mode) {
                const struct trial *r = &report.trial[p][mode];
                if (!valid_trial(r, &report.poll[p][mode], first_poll(late, mode, p), layout) ||
                    (layout && !valid_layout_edges(r)))
                    ++failed;
                else
                    timing_failed |=
                        !valid_timing(r, layout ? (const struct signed_window[EVENTS + 2]){0} : reference[late][mode]);
            }
    }

    accu_exact_scored(result, (failed + (layout ? packet.layout.errors : 0)) | (timing_failed ? 0x80000000u : 0),
                      0x80000000u);
}
