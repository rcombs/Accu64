#include "probe_devices.h"
#include "probe_capture.h"
#include "probe_timing.h"
#include "rdram_fixtures.h"
#include "rdp_late_fullsync_observer.h"
#include "scratch_code.h"

#include <rdk.h>
#include <stdint.h>

enum {
    MAGIC = 0x4c445031, VISITS = 4, PROFILES = 2, TAILS = 2,
    LONG_GROUPS = 24, GROUP_QWORDS = 17, LONG_QWORDS = 6 + LONG_GROUPS * GROUP_QWORDS,
    FRAME_W = 96, FRAME_H = 104, TEXELS = 1024, VI_WORDS = 14,
    MI_DP = 0x20, MI_SP = 1, DPC_QUEUE = 0x742, SP_IDLE = 1, SP_STATE = 0xd,
    LIMIT = 524288, GUARD = 0x091d,
    BAD_SETUP = 1, BAD_PRIMER = 2, BAD_IRQ = 4, BAD_CURSOR = 8, BAD_ACK = 16,
    BAD_RESULT = 32, BAD_TIMING = 64,
};

static volatile uint32_t *const dp = (void *)0xa4100000u;
static volatile uint32_t *const mi_mode = (void *)0xa4300000u;
static volatile const uint32_t *const mi = (void *)0xa4300008u;
static volatile const uint32_t *const sp = (void *)0xa4040010u;
static volatile uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const pi = (void *)0xa4600010u, *const si = (void *)0xa4800018u;

enum { START, END, CURRENT, STATUS, CLOCK, BUF_BUSY, PIPE_BUSY, TMEM };
/* Preserve the original layout within the next 2 MiB device. */
#define primer_list (*(uint32_t (*)[2])0x8021f4c0u)
#define commands (*(uint32_t (*)[2 * (LONG_QWORDS + 1)])0x80226800u)
#define texture_words (*(uint16_t (*)[TEXELS])0x80226000u)
#define frame_pixels (*(uint16_t (*)[FRAME_W * FRAME_H])0x80220a40u)

struct bracket { uint32_t lo, hi; };
struct snapshot {
    struct bracket count;
    uint32_t current, end, status, mi, sp, tmem;
};
struct fullsync_observation {
    uint32_t origin;
    struct bracket offer, fetched, irq;
    struct snapshot opening, first_terminal, first_dp, settled;
};

_Static_assert(offsetof(struct fullsync_observation, origin) == LDP_ORIGIN &&
               offsetof(struct fullsync_observation, offer) == LDP_OFFER &&
               offsetof(struct fullsync_observation, fetched) == LDP_FETCHED &&
               offsetof(struct fullsync_observation, irq) == LDP_IRQ &&
               offsetof(struct fullsync_observation, opening) == LDP_OPENING &&
               offsetof(struct fullsync_observation, first_terminal) == LDP_TERMINAL &&
               offsetof(struct fullsync_observation, first_dp) == LDP_FIRST_DP &&
               offsetof(struct fullsync_observation, settled) == LDP_SETTLED &&
               sizeof(struct fullsync_observation) <= LDP_WORK_BYTES &&
               LDP_OBSERVER_BYTES <= ACCU_dcr_code_BYTES, "FullSync observation layout");
ACCU_SCRATCH_CHECK(dcr_code, DCR_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(matched_fetch_sample, LDP_WORK_BYTES, 16);
ACCU_SCRATCH_BEFORE(dcr_code, matched_fetch_sample);
extern const uint32_t accu_rdp_late_fullsync_observer[];
struct trial {
    uint32_t failed, ordinal, profile, tile, qwords, prefix_hash, tail_opcode;
    uint32_t prior_ack, measured_ack, recovery_ack, pixel_errors, source_errors;
    struct bracket offer, fetched, irq;
    struct snapshot prior, opening, first_terminal, first_dp, settled, recovery;
};
struct rdp_late_fullsync_report {
    uint32_t magic, version, ready, failed, tv, complete, primer, start, texture, frame;
    uint32_t hold, visits, profiles, tails, sp_initial, refresh_age;
    struct trial trials[VISITS][PROFILES][TAILS];
};
#define report (*(struct rdp_late_fullsync_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");
_Static_assert(sizeof(struct trial) == 264 && sizeof report == 4288, "USB report layout");

static void sync_bus(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static void wait_until(uint32_t epoch, uint32_t target)
{
    while (TICKS_READ() - epoch < target) {}
}

static bool wait_line(unsigned line)
{
    const uint32_t epoch = TICKS_READ();
    do {
        if ((vi[4] & 0x3fe) == line)
            return true;
    } while (TICKS_READ() - epoch < TICKS_FROM_MS(40));
    return false;
}

static bool prepare_quiet(void)
{
    if ((report.sp_initial & SP_STATE) != SP_IDLE || (dp[STATUS] & DPC_QUEUE) ||
        (*mi & (MI_DP | MI_SP)) || ((*pi | *si) & 3) ||
        ai[1] || (ai[3] & 0x80000000u))
        return false;
    ai[4] = 0x5f0;
    ai[2] = 1;
    const uint32_t epoch = TICKS_READ();

    while (ai[3] & 0xc0000000u)
        if (TICKS_READ() - epoch >= LIMIT) {
            ai[2] = 0;
            return false;
        }
    ai[2] = 0;
    ai[3] = 0;
    vi[0] = 0;
    vi[1] = report.frame;
    vi[2] = 320;
    vi[6] = 525;
    vi[7] = 3093;
    vi[8] = 0x0c150c15;
    vi[9] = 0;
    vi[10] = 0x03ff0000;
    vi[0] = 0x13016;
    sync_bus();

    if (!wait_line(2) || !wait_line(0) || !wait_line(2) || !wait_line(0))
        return false;
    vi[0] = 0;
    dp[STATUS] = 0x15;
    sync_bus();
    return !vi[0] && !vi[9];
}

static uint32_t ack_dp(void)
{
    *mi_mode = 0x800;
    sync_bus();
    return *mi;
}

static struct snapshot observe(uint32_t origin)
{
    struct snapshot s;
    s.count.lo = TICKS_READ() - origin;
    s.current = dp[CURRENT];
    s.end = dp[END];
    s.status = dp[STATUS];
    s.mi = *mi;
    s.sp = *sp;
    s.tmem = dp[TMEM];
    s.count.hi = TICKS_READ() - origin;
    return s;
}

static struct bracket offer_end(uint32_t origin, uint32_t end)
{
    const uint32_t lo = TICKS_READ() - origin;
    dp[END] = end;
    sync_bus();
    return (struct bracket){lo, TICKS_READ() - origin};
}

static bool wait_dp(uint32_t origin, uint32_t end, struct snapshot *event)
{
    do {
        if (*mi & MI_DP) {
            *event = observe(origin);
            return event->current == end && event->end == end && (event->mi & MI_DP);
        }
    } while (TICKS_READ() - origin < LIMIT);
    return false;
}

static uint32_t xy(unsigned x, unsigned y)
{
    return (x * 4 << 12) | y * 4;
}

static uint16_t color(unsigned group)
{
    return group & 1 ? 0x07e1 : 0xf83f;
}

static uint16_t texel(unsigned index)
{
    return (uint16_t)(0x8241u ^ index * 73u);
}

static void emit(unsigned *qword, uint32_t upper, uint32_t lower)
{
    commands[2 * *qword] = upper;
    commands[2 * *qword + 1] = lower;
    ++*qword;
}

static void build(struct trial *t)
{
    const unsigned groups = t->profile ? LONG_GROUPS : 1;
    unsigned qword = 0;
    emit(&qword, 0xe7000000, 0);
    emit(&qword, 0xff100000 | (FRAME_W - 1), report.frame);
    emit(&qword, 0xed000000, xy(FRAME_W, FRAME_H));
    if (t->profile) {
        emit(&qword, 0xfd100000, report.texture);        // RGBA16, width one
        emit(&qword, 0xf5100000, 7u << 24);             // Load tile, TMEM base zero
    }

    for (unsigned n = 0; n < groups; ++n) {
        if (t->profile) {
            emit(&qword, 0xe7000000, 0);
            emit(&qword, 0xef000000, 0);
            emit(&qword, 0xe6000000, 0);
            emit(&qword, 0xf3000000, (7u << 24) | ((TEXELS - 1) << 12) | 256);
        }
        emit(&qword, 0xe7000000, 0);
        emit(&qword, 0xef300000, 0);
        emit(&qword, 0xf7000000, (uint32_t)color(n) << 16 | color(n));

        const unsigned y = 4 + n * 4;
        emit(&qword, 0xf6000000 | xy(71, y + 2), xy(8, y));
        for (unsigned pad = 0; pad < (t->profile ? 9u : 1u); ++pad)
            emit(&qword, 0, 0);
    }
    uint32_t hash = 2166136261u;
    for (unsigned i = 0; i < 2 * qword; ++i)
        hash = (hash ^ commands[i]) * 16777619u;
    t->prefix_hash = hash;
    t->tail_opcode = t->tile ? 0xe8000000 : 0xe9000000;
    emit(&qword, t->tail_opcode, 0);
    t->qwords = qword;
    emit(&qword, 0xe9000000, 0);  // Offered after the measured observation and ACK.
    data_cache_hit_writeback(commands, qword * 8);
}

static void verify_data(struct trial *t)
{
    volatile const uint16_t *const pixels = UncachedAddr(frame_pixels);
    volatile const uint16_t *const src = UncachedAddr(texture_words);
    const unsigned groups = t->profile ? LONG_GROUPS : 1;
    for (unsigned y = 0; y < FRAME_H; ++y)
        for (unsigned x = 0; x < FRAME_W; ++x) {
            const unsigned row = y - 4;
            const bool painted = row < groups * 4 && (row & 3) < 3 && x >= 8 && x <= 71;
            const uint16_t expected = painted ? color(row / 4) : GUARD;
            t->pixel_errors += pixels[y * FRAME_W + x] != expected;
        }

    for (unsigned i = 0; i < TEXELS; ++i)
        t->source_errors += src[i] != texel(i);
}

static bool measure(struct trial *t, uint32_t end, uint32_t *origin)
{
    struct fullsync_observation *const live = (void *)ACCU_SCRATCH(matched_fetch_sample);
    bool (*const observe_end)(uint32_t, struct fullsync_observation *, uint32_t, bool) =
        (void *)ACCU_SCRATCH(dcr_code);
    memset(live, 0, sizeof *live);
    if (!observe_end(end, live, t->tile ? report.hold : LIMIT, t->tile))
        return false;
    *origin = live->origin;
    t->offer = live->offer;
    t->fetched = live->fetched;
    t->irq = live->irq;
    t->opening = live->opening;
    t->first_terminal = live->first_terminal;
    t->first_dp = live->first_dp;
    t->settled = live->settled;

    if (t->offer.lo - LDP_REFRESH_AGE >= 32)
        t->failed |= BAD_SETUP;
    return true;
}

/* Offer FullSync separately from the preceding work. The interrupt can only
 * report that work after the later command has entered the stream. */
static bool run_trial(struct trial *t)
{
    volatile uint16_t *const pixels = UncachedAddr(frame_pixels);
    for (unsigned i = 0; i < FRAME_W * FRAME_H; ++i)
        pixels[i] = GUARD;
    build(t);
    sync_bus();
    dp[START] = report.primer;
    sync_bus();

    uint32_t origin = TICKS_READ();
    offer_end(origin, report.primer + 8);
    if (!wait_dp(origin, report.primer + 8, &t->prior)) {
        t->failed = BAD_PRIMER;
        return false;
    }
    t->prior_ack = ack_dp();
    if (t->prior_ack & MI_DP) {
        t->failed = BAD_ACK;
        return false;
    }

    const uint32_t end = report.start + t->qwords * 8;
    dp[START] = report.start;
    sync_bus();
    if (!measure(t, end, &origin)) {
        t->failed = BAD_SETUP;
        return false;
    }
    // Keep the fresh IRQ pending until the same aperture used for TileSync.
    if (!t->tile) {
        wait_until(origin, t->offer.hi + report.hold);
        t->settled = observe(origin);
    }

    if (t->tile == (t->irq.hi != 0))
        t->failed |= BAD_IRQ;
    if (!t->fetched.hi || t->settled.current != end || t->settled.end != end)
        t->failed |= BAD_CURSOR;
    t->measured_ack = ack_dp();
    if (t->measured_ack & MI_DP)
        t->failed |= BAD_ACK;
    if (t->failed & (BAD_CURSOR | BAD_ACK))
        return false;

    offer_end(origin, end + 8);
    const uint32_t recovery = TICKS_READ();
    if (!wait_dp(recovery, end + 8, &t->recovery)) {
        t->failed |= BAD_IRQ;
        return false;
    }
    t->recovery_ack = ack_dp();
    if (t->recovery_ack & MI_DP)
        t->failed |= BAD_ACK;
    verify_data(t);
    return true;
}

static void sweep(void)
{
    volatile uint16_t *const src = UncachedAddr(texture_words);
    for (unsigned i = 0; i < TEXELS; ++i)
        src[i] = texel(i);
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned slot = 0; slot < PROFILES * TAILS; ++slot) {
            const unsigned index = visit & 1 ? PROFILES * TAILS - 1 - slot : slot;
            struct trial *const t = &report.trials[visit][index / TAILS][index % TAILS];
            t->ordinal = 1 + visit * PROFILES * TAILS + slot;
            t->profile = index / TAILS;
            t->tile = index % TAILS;
            const bool completed = run_trial(t);
            report.failed |= t->failed;
            if (!completed)
                return;
            ++report.complete;
        }
}

static unsigned score(void)
{
    /* NTSC bands from tests/rdp_late_fullsync/timing-reference-v2.json. */
    static const struct signed_window bands[PROFILES] = {{53, 791}, {21354, 21601}};
    struct signed_window timing[PROFILES][VISITS];
    unsigned failed = 0;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned profile = 0; profile < PROFILES; ++profile) {
            const struct trial *full = &report.trials[visit][profile][0];
            const struct trial *tile = &report.trials[visit][profile][1];
            if (full->prefix_hash != tile->prefix_hash)
                failed |= BAD_RESULT;
            for (unsigned i = 0; i < TAILS; ++i) {
                const struct trial *t = &report.trials[visit][profile][i];
                /* STATUS is sampled before MI in the poll. Only the held
                   snapshot is guaranteed to read STATUS after publication. */
                if (t->pixel_errors || t->source_errors || t->settled.status != (i ? 0xa8 : 0x80) ||
                    !!(t->settled.mi & MI_DP) == !!i)
                    failed |= BAD_RESULT;
            }
            timing[profile][visit] = (struct signed_window){(int32_t)full->irq.lo - (int32_t)full->offer.hi,
                                                           (int32_t)full->irq.hi - (int32_t)full->offer.lo};
        }
    for (unsigned profile = 0; profile < PROFILES; ++profile)
        if (!accu_score_all_overlaps(timing[profile], VISITS, bands[profile]))
            failed |= BAD_TIMING;
    return failed;
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    accu_probe_clear_buffers(primer_list, 0x226800 + sizeof commands - 0x21f4c0);
    primer_list[0] = 0xe9000000;

    data_cache_hit_writeback(primer_list, sizeof primer_list);
    memset(&report, 0, sizeof report);
    report.magic = MAGIC;
    report.version = 3;
    report.tv = get_tv_type();
    report.primer = PhysicalAddr(primer_list);
    report.start = PhysicalAddr(commands);
    report.texture = PhysicalAddr(texture_words);
    report.frame = PhysicalAddr(frame_pixels);
    report.hold = TICKS_FROM_MS(80);
    report.visits = VISITS;
    report.profiles = PROFILES;
    report.tails = TAILS;
    report.refresh_age = LDP_REFRESH_AGE;

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    report.sp_initial = *sp;
    uint32_t saved_vi[VI_WORDS];
    for (unsigned i = 0; i < VI_WORDS; ++i)
        saved_vi[i] = vi[i];
    if (report.tv == TV_NTSC && prepare_quiet()) {
        accu_install_code(ACCU_SCRATCH(dcr_code), accu_rdp_late_fullsync_observer, LDP_OBSERVER_BYTES);
        sweep();
    } else
        report.failed = BAD_SETUP;

    if (*mi & MI_DP)
        ack_dp();
    vi[0] = 0;
    for (unsigned i = 1; i < VI_WORDS; ++i)
        if (i != 4)
            vi[i] = saved_vi[i];
    vi[4] = 0;
    vi[0] = saved_vi[0];
    sync_bus();

    if (!report.failed)
        report.failed |= score();
    report.ready = 1;
    data_cache_hit_writeback(&report, sizeof report);
    accu_probe_capture(ACCU_RDP_LATE_FULLSYNC, &report, sizeof report);
    accu_exact_scored(result, report.failed, BAD_TIMING);
}

ACCU_TEST_TABLE(accu_rdp_late_fullsync_tests) = {
    {ACCU_RDP_LATE_FULLSYNC, "rdp.late-fullsync", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW | ACCU_TEST_CLEAR_PI},
    {0},
};
