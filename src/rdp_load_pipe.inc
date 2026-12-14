#define FIXTURE_BUFFER(name) ACCU_PROBE_BUFFER(name)
#define FIXTURE_CLEAR(name) ACCU_PROBE_CLEAR_BUFFERS(name)

#include "probe_devices.h"
#include "probe_capture.h"
#include "probe_timing.h"
#include "rdram_fixtures.h"

#include <libdragon.h>
#include <stdint.h>

enum {
#if defined(LOAD_PIPE_SIZE)
    MAGIC = 0x4c505a31, GROUPS = 2, PROFILES = 10,
#elif defined(LOAD_PIPE_STATUS)
    PROFILES = 2,
    MAGIC = 0x4c505333, GROUPS = 2,
#elif defined(LOAD_PIPE_PAIR)
    MAGIC = 0x4c505032, GROUPS = 2, PROFILES = 2,
#else
    MAGIC = 0x4c505631, GROUPS = 16, PROFILES = 2,
#endif
    ARMS = 4, PASSES = 4,
    GROUP_QWORDS = 32, HEAD = 4, OFFERS = GROUPS + 1,
    DATA_QWORDS = HEAD + GROUPS * GROUP_QWORDS, CUTS = 4,
    FIRST = 384, STEP = 384, LEAD = 112, POLL = 128, HOLD = 32768,
    END_TARGET = FIRST + GROUPS * STEP, SYNC_TARGET = END_TARGET + HOLD,
    LIMIT = 524288, PI_BUSY = 3, MI_DP = 0x20, DPC_UNSETTLED = 0x742,
    PAGE = 2048, GUARD_WORDS = 16, FRAME_WIDTH = 96, FRAME_HEIGHT = 6, VI_WORDS = 14,
    GUARD = 0x13ce, BAD_SETUP = 1, BAD_DP = 2, BAD_DATA = 4, BAD_PACE = 8, BAD_REFERENCE = 16,
    REPEATED = 1, PIPE_SYNC = 2,
};
enum { START, END, CURRENT, STATUS, CLOCK, BUF_BUSY, PIPE_BUSY, TMEM };

static volatile uint32_t *const dp = (void *)0xa4100000u, *const mi_mode = (void *)0xa4300000u;
static volatile const uint32_t *const mi = (void *)0xa4300008u, *const sp = (void *)0xa4040010u;
static volatile const uint32_t *const pi = (void *)0xa4600010u, *const si = (void *)0xa4800018u;
static volatile uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;

/* Keep the qualified strides, page phases and relative address placement. */
#if defined(LOAD_PIPE_STATUS)
enum { AUXILIARY = 0x1a3040, COMMANDS = 0x1a30c0, FRAME = 0x1a3300,
       SEED = 0x1a3780, SOURCE = 0x1a4000 };
#elif defined(LOAD_PIPE_SIZE)
enum { AUXILIARY = 0x230b00, COMMANDS = 0x230b80, FRAME = 0x230dc0,
       SEED = 0x231240, SOURCE = 0x231800 };
#elif defined(LOAD_PIPE_PAIR)
enum { AUXILIARY = 0x223040, COMMANDS = 0x2230c0, FRAME = 0x223300,
       SEED = 0x223780, SOURCE = 0x224000 };
#else
/* Keep the 16-upload sweep on the original RDRAM device. */
enum { AUXILIARY = 0x1a6f40, COMMANDS = 0x1a6fc0, FRAME = 0x1a8000,
       SEED = 0x1a8480, SOURCE = 0x1a8800 };
#endif
#define auxiliary (*(uint32_t (*)[32])(accu_scratch + (AUXILIARY - (ACCU_SCRATCH_BASE & 0x1fffffffu))))
#define commands (*(uint32_t (*)[2 * (DATA_QWORDS + 1)])(accu_scratch + (COMMANDS - (ACCU_SCRATCH_BASE & 0x1fffffffu))))
#define frame (*(uint16_t (*)[FRAME_WIDTH * FRAME_HEIGHT])(accu_scratch + (FRAME - (ACCU_SCRATCH_BASE & 0x1fffffffu))))
#define seed (*(uint16_t (*)[160])(accu_scratch + (SEED - (ACCU_SCRATCH_BASE & 0x1fffffffu))))
#ifdef LOAD_PIPE_SIZE
#define source_page (*(uint16_t (*)[PAGE + 2048 + GUARD_WORDS])(accu_scratch + (SOURCE - (ACCU_SCRATCH_BASE & 0x1fffffffu))))
#else
#define source_page (*(uint16_t (*)[PAGE / 2 + 2048 + GUARD_WORDS])(accu_scratch + (SOURCE - (ACCU_SCRATCH_BASE & 0x1fffffffu))))
#endif
_Static_assert(SOURCE + sizeof source_page <= (ACCU_SCRATCH_BASE & 0x1fffffffu) + ACCU_PROBE_PACKET_OFFSET,
               "Load pipe buffers fit before RAW");
#if defined(LOAD_PIPE_SIZE)
// Each texture layout is visited at both END spacings.
static const unsigned texels[PROFILES] = {1024, 1024, 1024, 1024, 1024, 1024, 1600, 1600, 1600, 1600};
static const unsigned dxt[PROFILES] = {0x100, 0x100, 0x100, 0x100, 0x100, 0x100, 0x067, 0x067, 0x067, 0x067};
static const unsigned columns[PROFILES] = {32, 32, 32, 32, 32, 32, 80, 80, 80, 80};
static const unsigned source_offsets[PROFILES] = {0, 0, 0x0c8, 0x0c8, 0x3c8, 0x3c8, 0, 0, 0x740, 0x740};
static const unsigned second_gap[PROFILES] = {384, 1024, 384, 1024, 384, 1024, 384, 1024, 384, 1024};
#elif defined(LOAD_PIPE_PAIR)
static const unsigned texels[PROFILES] = {1024, 1024};
static const unsigned dxt[PROFILES] = {256, 256};
static const unsigned columns[PROFILES] = {32, 32};
static const unsigned second_gap[PROFILES] = {384, 1024};
#else
static const unsigned texels[PROFILES] = {1024, 1600};
static const unsigned dxt[PROFILES] = {256, 103};
static const unsigned columns[PROFILES] = {32, 80};
#endif
#ifndef LOAD_PIPE_STATUS
static const unsigned cut_offsets[CUTS] = {128, 384, 768, 1536};
#endif

struct bracket { uint32_t lo, hi; };
struct sample {
    struct bracket tick;
    uint32_t current, end, status, mi, tmem;
};
#ifdef LOAD_PIPE_STATUS
enum { STATUS_ONLY, STATUS_FIRST, CURRENT_FIRST, COUNTERS };
enum { AFTER_SECOND = 1 << 16 };

struct probe {
    struct bracket tick;
    uint32_t status, current, end, mi, clock, tmem;
};
#endif
struct offer {
#ifndef LOAD_PIPE_STATUS
    struct sample before;
#endif
    struct bracket write;
    uint32_t end;
};
struct trial {
    uint32_t failed, sequence, profile, arm, load_count, pipe_count;
    uint32_t bad_source, bad_pixels, bad_guards;
    struct bracket data_current, sync_offer, sync_current, raw_dp;
#ifdef LOAD_PIPE_STATUS
    struct probe cut;
    struct sample before_sync, terminal;
#else
    struct sample cuts[CUTS], before_sync, terminal;
#endif
    struct offer offers[OFFERS];
    uint32_t pixels[4], start_tmem, ack;
#if defined(LOAD_PIPE_PAIR) && !defined(LOAD_PIPE_STATUS)
    struct sample last_data_pending, first_data_done;
#endif
};
struct rdp_load_pipe_report {
    uint32_t magic, version, ready, failed, tv, complete, base, data_end, sync_end;
    uint32_t source, step, append_target, profiles, arms, passes, warmup;
#ifdef LOAD_PIPE_STATUS
    uint32_t plan, frame_bus, auxiliary_bus, seed_bus;
#endif
    struct trial trials[PASSES][PROFILES][ARMS];
#ifdef LOAD_PIPE_SIZE
    uint32_t geometry[PROFILES][5];
#endif
};
#define report (*(struct rdp_load_pipe_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");
#if defined(LOAD_PIPE_STATUS)
_Static_assert(sizeof(struct trial) == 216 && sizeof report == 6992, "Status USB layout");
#elif defined(LOAD_PIPE_SIZE)
_Static_assert(sizeof(struct trial) == 436 && sizeof report == 70024, "Size comparison USB layout");
#elif defined(LOAD_PIPE_PAIR)
_Static_assert(sizeof(struct trial) == 436 && sizeof report == 14016, "Paired USB layout");
#else
_Static_assert(sizeof(struct trial) == 940 && sizeof report == 30144, "Timed USB layout");
#endif

static void barrier(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static inline __attribute__((always_inline)) void wait_until(uint32_t epoch, uint32_t deadline)
{
    while (TICKS_READ() - epoch < deadline) {}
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

static bool prepare_quiet(void)
{
    if ((*sp & 0xd) != 1 || (dp[STATUS] & DPC_UNSETTLED) || (*mi & (MI_DP | 1)) ||
        ((*pi | *si) & PI_BUSY) || ai[1] || (ai[3] & 0x80000000u))
        return false;
    ai[4] = 0x5f0;
    ai[2] = 1;
    const uint32_t begin = TICKS_READ();
    while (ai[3] & 0xc0000000u)
        if (TICKS_READ() - begin >= LIMIT) {
            ai[2] = 0;
            return false;
        }
    ai[2] = 0;
    ai[3] = 0;

    vi[0] = 0;
    vi[1] = PhysicalAddr(frame);
    vi[2] = 320;
    vi[6] = 525;
    vi[7] = 3093;
    vi[8] = 0x0c150c15;
    vi[9] = 0;
    vi[10] = 0x03ff0000;
    vi[0] = 0x13016;
    barrier();
    if (!wait_line(2) || !wait_line(0) || !wait_line(2) || !wait_line(0))
        return false;
    vi[0] = 0;
    dp[STATUS] = 0x15;
    barrier();
    return !vi[0] && !vi[9];
}

static uint32_t xy(unsigned x, unsigned y)
{
    return (x * 4 << 12) | y * 4;
}

static uint16_t tag(unsigned i)
{
    return 0xa001u | (((i * 293u + 17u) & 2047u) << 1);
}

static uint32_t ack_dp(void)
{
    *mi_mode = 0x800;
    barrier();
    return *mi;
}

static bool submit_auxiliary(const uint32_t *words, unsigned count)
{
    memcpy(auxiliary, words, count * 4);
    data_cache_hit_writeback(auxiliary, count * 4);
    const uint32_t start = PhysicalAddr(auxiliary), end = start + count * 4;
    dp[START] = start;
    barrier();
    dp[END] = end;
    barrier();
    const uint32_t begin = TICKS_READ();
    do {
        if (*mi & MI_DP)
            return dp[CURRENT] == end && !(ack_dp() & MI_DP);
    } while (TICKS_READ() - begin < LIMIT);
    return false;
}

static bool prime(unsigned cols)
{
    const uint32_t words[] = {
        0xe7000000, 0, 0xef000000, 0,
        0xfd100000 | (cols - 1), PhysicalAddr(seed),
        0xf5100000 | ((cols / 4) << 9), 7u << 24,
        0xe6000000, 0, 0xf4000000, (7u << 24) | xy(cols - 1, 1),
        0xe9000000, 0,
    };
    return submit_auxiliary(words, sizeof words / 4);
}

static bool copy_out(unsigned cols)
{
    const uint32_t words[] = {
        0xe7000000, 0,
        0xff100000 | (FRAME_WIDTH - 1), PhysicalAddr(frame),
        0xed000000, xy(FRAME_WIDTH, FRAME_HEIGHT),
        0xf5100000 | ((cols / 4) << 9), 0,
        0xf2000000, xy(cols - 1, 1), 0xef200000, 0,
        0xe4000000 | xy(4 + cols - 1, 3), xy(4, 2), 0, 0x10000400,
        0xe9000000, 0,
    };
    return submit_auxiliary(words, sizeof words / 4);
}

static void build_list(struct trial *r)
{
#ifdef LOAD_PIPE_SIZE
    uint32_t source = report.source;
    source += source_offsets[r->profile];
    const uint32_t head[] = {0xe7000000, 0, 0xef000000, 0,
                             0xfd100000, source, 0xf5100000, 7u << 24};
#else
    const uint32_t head[] = {0xe7000000, 0, 0xef000000, 0,
                             0xfd100000, report.source, 0xf5100000, 7u << 24};
#endif
    memset(commands, 0, sizeof commands);
    memcpy(commands, head, sizeof head);
    for (unsigned group = 0; group < GROUPS; ++group) {
        uint32_t *const block = commands + 2 * (HEAD + group * GROUP_QWORDS);
        block[0] = 0xe6000000;
        if ((r->arm & REPEATED) || group == GROUPS - 1) {
            block[2] = 0xf3000000;
            block[3] = (7u << 24) | ((texels[r->profile] - 1) << 12) | dxt[r->profile];
            ++r->load_count;
        }
        if ((r->arm & PIPE_SYNC)
#ifdef LOAD_PIPE_PAIR
            && group == 0
#endif
        ) {
            block[4] = 0xe7000000;
            ++r->pipe_count;
        }
    }
#ifdef LOAD_PIPE_SIZE
    // The second data group always loads. Attest the actual command words.
    const unsigned block = 2 * (HEAD + GROUP_QWORDS);
    uint32_t *const geometry = report.geometry[r->profile];
    geometry[0] = commands[5];
    geometry[1] = commands[4];
    geometry[2] = commands[block + 2];
    geometry[3] = commands[block + 3];
    geometry[4] = second_gap[r->profile];
#endif
    commands[2 * DATA_QWORDS] = 0xe9000000;
    data_cache_hit_writeback(commands, sizeof commands);
}

static inline __attribute__((always_inline)) struct sample observe_window(uint32_t epoch, bool cursor_cut)
{
    struct sample s;
    s.tick.lo = TICKS_READ() - epoch;
    s.current = dp[CURRENT];
    if (cursor_cut)
        s.tick.hi = TICKS_READ() - epoch;
    s.end = dp[END];
    s.status = dp[STATUS];
    s.mi = *mi;
    s.tmem = dp[TMEM];
    if (!cursor_cut)
        s.tick.hi = TICKS_READ() - epoch;
    return s;
}

static inline __attribute__((always_inline)) struct sample observe(uint32_t epoch)
{
    return observe_window(epoch, false);
}

static inline __attribute__((always_inline)) struct bracket extend(uint32_t epoch, uint32_t end)
{
    struct bracket t;
    t.lo = TICKS_READ() - epoch;
    dp[END] = end;
    barrier();
    t.hi = TICKS_READ() - epoch;
    return t;
}

static void record_edge(struct bracket *event, bool seen, struct bracket tick)
{
    if (!event->hi) {
        if (seen)
            event->hi = tick.hi;
        else
            event->lo = tick.lo;
    }
}

#ifndef LOAD_PIPE_PAIR
enum { COMPLETION_POLL = 32, CONTEXT_GAP = 96, CUT_LEAD = 64 };

/* MI.DP stays pending until ACK. The fixed cuts and pre-FullSync sample
 * catch an early interrupt without adding context reads to every poll. */
static __attribute__((noinline)) void sample_data_completion(uint32_t epoch, uint32_t final_target,
                                                                uint32_t limit, unsigned fine_begin,
                                                                struct sample cuts[CUTS],
                                                                struct bracket *edge, uint32_t *failed)
{
    for (unsigned cut = 0; cut <= 1; ++cut) {
        record_edge(edge, cuts[cut].current == report.data_end, cuts[cut].tick);
        if (cuts[cut].mi & MI_DP)
            *failed |= BAD_DP;
    }
    for (unsigned cut = 2; cut <= CUTS; ++cut) {
        unsigned target = final_target + cut_offsets[cut - 1] + CONTEXT_GAP;
        const unsigned stop = cut == CUTS ? limit : final_target + cut_offsets[cut] - CUT_LEAD;
        for (; !edge->hi && target < stop; target += target < fine_begin ? POLL : COMPLETION_POLL) {
            wait_until(epoch, target);
            const uint32_t lo = TICKS_READ() - epoch;
            if (lo >= stop)
                break;
            const uint32_t current = dp[CURRENT];
            const uint32_t hi = TICKS_READ() - epoch;
            record_edge(edge, current == report.data_end, (struct bracket){lo, hi});
        }
        if (cut == CUTS)
            break;
        wait_until(epoch, final_target + cut_offsets[cut]);
        const struct sample observation = observe_window(epoch, true);
        cuts[cut] = observation;
        record_edge(edge, observation.current == report.data_end, observation.tick);
        if (observation.mi & MI_DP)
            *failed |= BAD_DP;
    }
}
#endif

#ifdef LOAD_PIPE_PAIR
/* The linker generator checks this absolute capacity against trial's complete
 * compiled body, including the inlined pacing loop and its cold branches. */
__asm__(".globl accu_load_pipe_pair_prefill_bytes\n.set accu_load_pipe_pair_prefill_bytes, 4096");
extern const uint8_t accu_load_pipe_pair_prefill_bytes[];
static bool trial(struct trial *) __attribute__((noinline, noclone, aligned(32)));
#endif

#ifdef LOAD_PIPE_STATUS
#include "../tests/rdp_load_pipe/status_probe.h"
#else
#ifdef LOAD_PIPE_PAIR_OBSERVER
#include "rdp_load_pipe_pair_observer.inc"
#endif
#ifdef LOAD_PIPE_PAIR
static inline __attribute__((always_inline)) bool paced(struct trial *r)
#else
static bool paced(struct trial *r)
#endif
{
#ifdef LOAD_PIPE_PAIR
    const uint32_t final_target = FIRST + STEP + second_gap[r->profile];
#else
    const uint32_t final_target = END_TARGET;
#endif
    const uint32_t sync_target = final_target + HOLD;
#ifdef LOAD_PIPE_PAIR
    /* Setup's cache-maintenance helper can evict a branch in this caller.
       Warm the whole measured path after the final setup call, each visit. */
    const uintptr_t entry = (uintptr_t)trial & ~(uintptr_t)31;
    const uintptr_t bytes = (uintptr_t)accu_load_pipe_pair_prefill_bytes;
    for (uintptr_t line = entry; line < entry + bytes; line += 32)
        __asm__ volatile("cache 0x14,0(%0)" :: "r"(line) : "memory");
    barrier();
#endif
    r->start_tmem = dp[TMEM];
    dp[START] = report.base;
    barrier();
    const uint32_t epoch = TICKS_READ();
#ifdef LOAD_PIPE_PAIR_OBSERVER
    const unsigned offers = OFFERS - 1;
#else
    const unsigned offers = OFFERS;
    struct sample cuts[CUTS];
#endif
    for (unsigned i = 0; i < offers; ++i) {
        struct offer *const o = &r->offers[i];
        uint32_t target = FIRST + i * STEP;
#ifdef LOAD_PIPE_PAIR
        if (i == OFFERS - 1)
            target = final_target;
#endif
        const uint32_t end = report.base + 8 * (HEAD + i * GROUP_QWORDS);
        wait_until(epoch, target - LEAD);
        const struct sample before = observe(epoch);
        wait_until(epoch, target);
        const struct bracket write = extend(epoch, end);
#ifndef LOAD_PIPE_PAIR_OBSERVER
        if (i == OFFERS - 1) {
            /* Take the opening cursor samples before writing the final offer record. */
            wait_until(epoch, final_target + cut_offsets[0]);
            cuts[0] = observe_window(epoch, true);
#ifndef LOAD_PIPE_PAIR
            wait_until(epoch, final_target + cut_offsets[1]);
            cuts[1] = observe_window(epoch, true);
#endif
        }
#endif
        o->before = before;
        o->write = write;
        o->end = end;
        if (write.hi > target + POLL)
            r->failed |= BAD_PACE;
        if (before.mi & MI_DP)
            r->failed |= BAD_DP;
    }

#ifdef LOAD_PIPE_PAIR_OBSERVER
    const struct pair_sample *samples_end = capture_pair_window(epoch, final_target, report.data_end);
    const bool data_complete = pair_work.data_complete;
#else
    unsigned cut = 1;
    struct bracket data_current = {r->offers[OFFERS - 1].write.lo, 0};
#ifdef LOAD_PIPE_PAIR
    struct sample pending = {0}, done = {0};
#endif
#ifndef LOAD_PIPE_PAIR
    const unsigned offset = r->arm & REPEATED ? (r->profile ? 9216 : 4096) : 384;
    sample_data_completion(epoch, final_target, sync_target - POLL, final_target + offset, cuts,
                           &data_current, &r->failed);
    cut = CUTS;
#else
    for (uint32_t target = final_target + POLL; target < sync_target - POLL; target += POLL) {
        const bool first = target == final_target + cut_offsets[0];
        const uint32_t next_cut = cut < CUTS ? final_target + cut_offsets[cut] : 0;
        /* A full MMIO sample can run into the next slot. Reserve the slot
           before each fixed cursor checkpoint for the checkpoint itself. */
        if (target + POLL == next_cut)
            continue;
        struct sample s;
        if (first) {
            s = cuts[0];
        } else {
            wait_until(epoch, target);
            s = observe_window(epoch, true);
        }
#ifdef LOAD_PIPE_PAIR
        if (!data_current.hi) {
            if (s.current == report.data_end)
                done = s;
            else
                pending = s;
        }
#endif
        record_edge(&data_current, s.current == report.data_end, s.tick);
        if (s.mi & MI_DP)
            r->failed |= BAD_DP;
        if (target == next_cut)
            cuts[cut++] = s;
        if (cut == CUTS && data_current.hi)
            break;
    }
#endif
#ifndef LOAD_PIPE_SIZE
    for (unsigned i = 0; i < cut; ++i) {
#ifdef LOAD_PIPE_PAIR
        const unsigned latest = cuts[i].tick.lo;
#else
        const unsigned latest = cuts[i].tick.hi;
#endif
        if (latest > final_target + cut_offsets[i] + POLL)
            r->failed |= BAD_PACE;
    }
#endif
    r->data_current = data_current;
    memcpy(r->cuts, cuts, cut * sizeof cuts[0]);
#ifdef LOAD_PIPE_PAIR
    r->last_data_pending = pending;
    r->first_data_done = done;
#endif
    const bool data_complete = r->data_current.hi != 0;
#endif
    wait_until(epoch, sync_target - LEAD);
    const struct sample before_sync = observe(epoch);
    if (!data_complete || before_sync.current != report.data_end ||
        before_sync.end != report.data_end || (before_sync.mi & MI_DP)) {
#ifdef LOAD_PIPE_PAIR_OBSERVER
        record_pair_window(r, final_target, samples_end);
#endif
        return false;
    }

    wait_until(epoch, sync_target);
    const struct bracket sync_offer = extend(epoch, report.sync_end);
    r->before_sync = before_sync;
    r->sync_offer = sync_offer;
    if (r->sync_offer.hi > sync_target + POLL)
        r->failed |= BAD_PACE;
    r->sync_current.lo = r->raw_dp.lo = r->sync_offer.lo;
    for (uint32_t target = sync_target + POLL; target < LIMIT; target += POLL) {
        wait_until(epoch, target);
        const struct sample s = observe(epoch);
        record_edge(&r->sync_current, s.current == report.sync_end, s.tick);
        record_edge(&r->raw_dp, s.mi & MI_DP, s.tick);
        if (r->sync_current.hi && r->raw_dp.hi) {
            r->terminal = s;
            r->ack = ack_dp();
#ifdef LOAD_PIPE_PAIR_OBSERVER
            record_pair_window(r, final_target, samples_end);
#endif
            return s.end == report.sync_end && !(s.status & DPC_UNSETTLED) &&
                   (s.mi & MI_DP) && !(r->ack & MI_DP);
        }
    }
#ifdef LOAD_PIPE_PAIR_OBSERVER
    record_pair_window(r, final_target, samples_end);
#endif
    return false;
}

#endif

static void verify_pixels(struct trial *r, unsigned cols)
{
    volatile const uint16_t *const pixel = UncachedAddr(frame);
    for (unsigned i = 0; i < FRAME_WIDTH * FRAME_HEIGHT; ++i) {
        const unsigned x = i % FRAME_WIDTH - 4, y = i / FRAME_WIDTH - 2;
        if (x < cols && y < 2)
            r->bad_pixels += pixel[i] != tag(y * cols + x);
        else
            r->bad_guards += pixel[i] != GUARD;
    }
    for (unsigned i = 0; i < 2; ++i) {
        const unsigned offset = FRAME_WIDTH * (2 + i) + 4;
        r->pixels[2 * i] = pixel[offset];
        r->pixels[2 * i + 1] = pixel[offset + cols - 1];
    }
}

static bool trial(struct trial *r)
{
    const unsigned cols = columns[r->profile], words = texels[r->profile];
#ifdef LOAD_PIPE_SIZE
    uint16_t *source = source_page + PAGE / 2;
    source += source_offsets[r->profile] / 2;
#else
    uint16_t *const source = source_page + PAGE / 2;
#endif
    volatile uint16_t *const pixel = UncachedAddr(frame);
    for (unsigned i = 0; i < FRAME_WIDTH * FRAME_HEIGHT; ++i)
        pixel[i] = GUARD;
    for (unsigned i = 0; i < sizeof seed / sizeof *seed; ++i)
        seed[i] = 0x2001u | (i << 1);
    for (unsigned i = 0; i < words; ++i)
        source[i] = tag(i);
    for (unsigned i = 0; i < GUARD_WORDS; ++i)
        source[(int)i - GUARD_WORDS] = source[words + i] = GUARD;
    data_cache_hit_writeback(seed, sizeof seed);
    data_cache_hit_writeback(source - GUARD_WORDS, (words + 2 * GUARD_WORDS) * sizeof *source);
    barrier();

    build_list(r);
    if (!prime(cols) || !paced(r) || !copy_out(cols)) {
        r->failed |= BAD_DP;
        return false;
    }
    verify_pixels(r, cols);
    volatile const uint16_t *const backing = UncachedAddr(source);
    for (unsigned i = 0; i < words; ++i)
        r->bad_source += backing[i] != tag(i);
    for (unsigned i = 0; i < GUARD_WORDS; ++i)
        r->bad_source += backing[(int)i - GUARD_WORDS] != GUARD || backing[words + i] != GUARD;
    if (r->bad_pixels || r->bad_guards || r->bad_source)
        r->failed |= BAD_DATA;
    return true;
}

static void sweep(void)
{
    struct trial *const warm = &report.trials[0][0][0];
    if (!trial(warm) || warm->failed) {
        /* A cold instruction-cache fill can miss the first unscored
         * deadline. Retry only after the terminated, acknowledged trial. */
        if (warm->failed == BAD_PACE) {
            memset(warm, 0, sizeof *warm);
            trial(warm);
        }
        if (warm->failed) {
            report.failed = warm->failed;
            return;
        }
    }
    memset(warm, 0, sizeof *warm);
    report.warmup = 1;
    for (unsigned p = 0; p < PASSES && !report.failed; ++p)
        for (unsigned slot = 0; slot < PROFILES * ARMS && !report.failed; ++slot) {
            const unsigned index = p & 1 ? PROFILES * ARMS - 1 - slot : slot;
            const unsigned profile = index / ARMS, arm = index % ARMS;
            struct trial *const r = &report.trials[p][profile][arm];
            /* Retry an invalid CPU schedule only after a clean RDP drain,
               readback and ACK. A device or payload failure is scored. */
            for (unsigned attempt = 0; attempt < 4; ++attempt) {
                memset(r, 0, sizeof *r);
                r->sequence = 1 + p * PROFILES * ARMS + slot;
                r->profile = profile;
                r->arm = arm;
                const bool complete = trial(r);
                if (complete && r->failed == BAD_PACE && attempt != 3)
                    continue;
                report.complete += complete;
                break;
            }
            report.failed |= r->failed;
        }
}

#if !defined(LOAD_PIPE_STATUS) && !defined(LOAD_PIPE_SIZE)
/* Original-console bands from tests/rdp_load_pipe. */
#ifdef LOAD_PIPE_PAIR
static const struct signed_window latency[PROFILES][2] = {
    {{73, 564}, {67, 568}},
    {{-309, 196}, {-311, 191}},
};
#else
static const struct signed_window unread[PROFILES][2][CUTS] = {
    {{{1760, 1840}, {1760, 1760}, {1536, 1776}, {1296, 1296}},
     {{1760, 2064}, {1760, 1760}, {1760, 1776}, {1456, 1536}}},
    {{{2544, 2544}, {2544, 2544}, {2304, 2544}, {2320, 2320}},
     {{2544, 2544}, {2544, 2544}, {2544, 2544}, {2320, 2320}}},
};
static const struct signed_window latency[PROFILES][2] = {
    {{4700, 5150}, {4990, 5310}},
    {{9900, 10350}, {10500, 10900}},
};
#endif

static bool valid_schedule(const struct trial *r, unsigned final_target)
{
    uint32_t previous = report.base;
    for (unsigned i = 0; i < OFFERS; ++i) {
        const struct offer *o = &r->offers[i];
        const unsigned target = i == OFFERS - 1 ? final_target : FIRST + i * STEP;
        if (o->before.tick.lo < target - LEAD || o->before.tick.hi < o->before.tick.lo ||
            o->write.lo < target || o->write.lo < o->before.tick.hi || o->write.hi < o->write.lo ||
            o->write.hi > target + POLL || (o->before.mi & MI_DP) || (o->before.status & 2))
            return false;
        if (i) {
            if (o->before.end != r->offers[i - 1].end || o->before.current < previous ||
                o->before.current > o->before.end || (o->before.current & 7))
                return false;
            previous = o->before.current;
        }
    }
    uint32_t prior_count = r->offers[OFFERS - 1].write.hi;
    for (unsigned i = 0; i < CUTS; ++i) {
        const struct sample *s = &r->cuts[i];
        const unsigned target = final_target + cut_offsets[i];
#ifdef LOAD_PIPE_PAIR
        const unsigned latest = s->tick.lo;
#else
        const unsigned latest = s->tick.hi;
#endif
        if (s->end != report.data_end || (s->mi & MI_DP) || (s->status & 2) ||
            s->current < previous || s->current > s->end || (s->current & 7) ||
            s->tick.lo < target || s->tick.lo < prior_count || s->tick.hi < s->tick.lo ||
            latest > target + POLL)
            return false;
        previous = s->current;
        prior_count = s->tick.hi;
    }
    const struct sample *before = &r->before_sync, *done = &r->terminal;
    if (before->tick.lo < prior_count || r->data_current.lo < r->offers[OFFERS - 1].write.lo ||
        r->data_current.hi < r->data_current.lo || r->data_current.hi > before->tick.hi ||
        r->sync_offer.lo < before->tick.hi || r->sync_offer.lo < final_target + HOLD ||
        r->sync_offer.hi < r->sync_offer.lo || r->sync_offer.hi > final_target + HOLD + POLL ||
        r->sync_current.lo < r->sync_offer.lo || r->sync_current.hi < r->sync_current.lo ||
        r->sync_current.hi > done->tick.hi || r->raw_dp.lo < r->sync_offer.lo ||
        r->raw_dp.hi < r->raw_dp.lo || r->raw_dp.hi > done->tick.hi)
        return false;
#ifdef LOAD_PIPE_PAIR
    const struct sample *pending = &r->last_data_pending, *fetched = &r->first_data_done;
    if (fetched->end != report.data_end || fetched->current != report.data_end ||
        (fetched->mi & MI_DP) || (fetched->status & 2) ||
        fetched->tick.hi != r->data_current.hi || fetched->tick.lo > fetched->tick.hi ||
        fetched->tick.lo < r->offers[OFFERS - 1].write.hi ||
        (pending->tick.hi && (pending->end != report.data_end ||
         pending->current < report.base || pending->current >= pending->end || (pending->current & 7) ||
         (pending->mi & MI_DP) || (pending->status & 2) || pending->tick.lo != r->data_current.lo ||
         pending->tick.lo < r->offers[OFFERS - 1].write.hi || pending->tick.hi > fetched->tick.lo)))
        return false;
#endif
    return true;
}

static bool within_reference(unsigned profile, unsigned pipe)
{
    struct signed_window delay[PASSES];
#ifndef LOAD_PIPE_PAIR
    struct signed_window backlog[CUTS][PASSES];
    const struct signed_window reference = latency[profile][pipe];
#endif
    for (unsigned p = 0; p < PASSES; ++p) {
        const struct trial *const single = &report.trials[p][profile][2 * pipe], *const repeat = single + 1;
        const struct offer *a = &single->offers[OFFERS - 1], *b = &repeat->offers[OFFERS - 1];
#ifdef LOAD_PIPE_PAIR
        const int32_t delta = (int32_t)a->before.current - (int32_t)b->before.current;
        if (!accu_timing_in_range(delta, (profile ? 0 : 16), (profile ? 0 : 16)))
            return false;
#else
        for (unsigned i = 0; i < CUTS; ++i) {
            const int32_t delta = (int32_t)single->cuts[i].current - (int32_t)repeat->cuts[i].current;
            backlog[i][p] = (struct signed_window){delta, delta};
        }
#endif
        const int32_t lo = ((int32_t)repeat->data_current.lo - (int32_t)b->write.hi) -
                           ((int32_t)single->data_current.hi - (int32_t)a->write.lo);
        const int32_t hi = ((int32_t)repeat->data_current.hi - (int32_t)b->write.lo) -
                           ((int32_t)single->data_current.lo - (int32_t)a->write.hi);
#ifdef LOAD_PIPE_PAIR
        delay[p] = (struct signed_window){lo, hi};
#else
        /* The 2 KiB NOP arm can have already fetched more of its prefix at
           the last scheduled offer. Qualify that measured backlog separately. */
        const bool advanced = profile == 0 && pipe == 0 && a->before.current == a->before.end &&
                              a->before.current - b->before.current == 1520;
        /* Express the per-trial lower bound as extra feasible headroom.
           Against the common reference this retains exactly hi < minimum
           and lo > maximum, including the original feasible-median rule. */
        delay[p] = (struct signed_window){lo, hi + reference.lo - (advanced ? 4520 : reference.lo)};
#endif
    }
#ifndef LOAD_PIPE_PAIR
    for (unsigned i = 0; i < CUTS; ++i)
        if (!accu_score_median_overlaps(backlog[i], PASSES, unread[profile][pipe][i]))
            return false;
#endif
    return accu_score_median_overlaps(delay, PASSES, latency[profile][pipe]);
}

static unsigned score(void)
{
    unsigned failed = 0;
    for (unsigned p = 0; p < PASSES; ++p)
        for (unsigned profile = 0; profile < PROFILES; ++profile) {
            const struct trial *arms = report.trials[p][profile];
#ifdef LOAD_PIPE_PAIR
            const unsigned final_target = FIRST + STEP + second_gap[profile];
#else
            const unsigned final_target = END_TARGET;
#endif
            for (unsigned arm = 0; arm < ARMS; ++arm)
                if (!valid_schedule(&arms[arm], final_target))
                    failed |= BAD_PACE;
        }
    if (!failed)
        for (unsigned profile = 0; profile < PROFILES; ++profile)
            for (unsigned pipe = 0; pipe < 2; ++pipe)
                if (!within_reference(profile, pipe))
                    failed |= BAD_REFERENCE;
    return failed;
}
#endif

static void test(struct accu_result *result)
{
    accu_timing_relative();
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_ai_video(result))
        return;
    accu_probe_clear_buffers(auxiliary, SOURCE + sizeof source_page - AUXILIARY);
    memset(&report, 0, sizeof report);
    report.magic = MAGIC;
#ifdef LOAD_PIPE_STATUS
    report.version = 1;
#elif defined(LOAD_PIPE_PAIR)
    report.version = 2; /* Data cuts bracket CURRENT alone. */
#else
    report.version = 3; /* Separate cursor cuts and completion polling. */
#endif
    report.tv = get_tv_type();
    report.base = PhysicalAddr(commands);
    report.data_end = report.base + DATA_QWORDS * 8;
    report.sync_end = report.data_end + 8;
    report.source = PhysicalAddr(source_page + PAGE / 2);
    report.step = STEP;
    report.append_target = SYNC_TARGET;
    report.profiles = PROFILES;
    report.arms = ARMS;
    report.passes = PASSES;
#ifdef LOAD_PIPE_STATUS
    report.plan = accu_load_pipe_plan;
    report.frame_bus = PhysicalAddr(frame);
    report.auxiliary_bus = PhysicalAddr(auxiliary);
    report.seed_bus = PhysicalAddr(seed);
#endif

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    uint32_t saved_vi[VI_WORDS];
    for (unsigned i = 0; i < VI_WORDS; ++i)
        saved_vi[i] = vi[i];
    if (report.tv == TV_NTSC && prepare_quiet())
        sweep();
    else
        report.failed = BAD_SETUP;
    if (*mi & MI_DP)
        ack_dp();
    vi[0] = 0;
    for (unsigned i = 1; i < VI_WORDS; ++i)
        if (i != 4)
            vi[i] = saved_vi[i];
    vi[4] = 0;
    vi[0] = saved_vi[0];
    barrier();

    data_cache_hit_writeback(&report, sizeof report);
    report.ready = 1;
    data_cache_hit_writeback(&report, 16);
    data_cache_hit_writeback(&report, sizeof report);
    accu_probe_capture(PROBE_ID, &report, sizeof report);
    unsigned failed = report.failed;
#if !defined(LOAD_PIPE_STATUS) && !defined(LOAD_PIPE_SIZE)
    if (!failed)
        failed = report.complete == PASSES * PROFILES * ARMS ? score() : BAD_SETUP;
#endif
    accu_exact_scored(result, failed, BAD_REFERENCE);
}
