#include "test_policy.h"
#include "contention/device_overlap.h"
#include "ai_setup.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"
#include "rdp/rdp_test.h"

#include <rdk.h>

enum { AI_ADDR, AI_LEN, AI_CONTROL, AI_STATUS, AI_RATE, AI_BITRATE };
#define AI_BUSY UINT32_C(0x40000000)
#define AI_FULL UINT32_C(0x80000000)
#define MI_AI UINT32_C(4)

static volatile uint32_t *const ai = (void *)0xA4500000;
static volatile uint32_t *const mi_pending = (void *)0xA4300008;
static volatile uint32_t *const mi_mask = (void *)0xA430000C;
static volatile uint32_t *const vi = (void *)0xA4400000;
enum { VI_CONTROL = 0, VI_CURRENT = 4, VI_V_SYNC = 6, VI_H_SYNC = 7, VI_LEAP = 8 };
enum { LONG_BYTES = 0x3fff8, QUEUED_BYTES = 0x860 };
/* AI addresses are 8-byte aligned. Start on an 8 KiB boundary and reserve
 * extra zeroes beyond the transfer for the possible address carry quirk. */
#define accu_ai_pcm ACCU_SCRATCH_ARRAY(ai_pcm, uint32_t)
ACCU_SCRATCH_CHECK(ai_pcm, (ACCU_AI_PCM_BYTES / 4) * sizeof(uint32_t), ACCU_AI_PCM_ALIGN);
static uint32_t saved_mask;
static uint32_t cleanup_time;
static uint32_t saved_vi_control, saved_vi_vsync, saved_vi_hsync, saved_vi_leap;
static bool owns_vi_clock;

static bool drain_ai(uint32_t timeout)
{
    /* A single BUSY=0 read can land between descriptor retirement and FIFO
     * promotion. Do not disable AI there and strand a newly active buffer.
     * One millisecond spans more than two stereo frames even at DACRATE
     * 16382, the slowest rate used by these fixtures. This is cleanup time,
     * outside every measured DAC window. */
    __asm__ volatile("sync" ::: "memory");
    uint32_t start = TICKS_READ();
    uint32_t idle_since = start;
    for (;;) {
        uint32_t status = ai[AI_STATUS];
        uint32_t now = TICKS_READ();
        if (status & (AI_BUSY | AI_FULL))
            idle_since = now;
        else if ((uint32_t)(now - idle_since) >= TICKS_FROM_MS(1))
            return true;

        if ((uint32_t)(now - start) >= timeout)
            return false;
    }
}

static void restore_ai(void)
{
    (void)drain_ai(cleanup_time);
    ai[AI_STATUS] = 0;
    ai[AI_CONTROL] = 0;
    if (owns_vi_clock) {
        vi[VI_LEAP] = saved_vi_leap;
        vi[VI_H_SYNC] = saved_vi_hsync;
        vi[VI_V_SYNC] = saved_vi_vsync;
        vi[VI_CONTROL] = saved_vi_control;
    }
    *mi_mask = saved_mask & MI_AI ? 0x20 : 0x10;
}

static bool drain_empty(void)
{
    ai[AI_RATE] = 1520;
    ai[AI_CONTROL] = 1;
    return drain_ai(TICKS_FROM_MS(10));
}

bool accu_ai_finish_empty(void)
{
    const bool pending = (*mi_pending & MI_AI) != 0;
    const bool drained = drain_empty();
    ai[AI_CONTROL] = 0;
    if (!pending)
        ai[AI_STATUS] = 0;
    return drained;
}

static bool claim_ai(struct accu_result *result)
{
    uint32_t status = ai[AI_STATUS];
    if ((status & AI_BUSY) && ai[AI_LEN]) {
        accu_skip(result, 1);
        return false;
    }
    saved_mask = *mi_mask;
    cleanup_time = TICKS_FROM_MS(40);
    owns_vi_clock = false;
    accu_on_cleanup(restore_ai);
    *mi_mask = 0x10;
    /* Audio is private to the diagnostic. A launcher can leave a zero-byte
     * descriptor pending while DMA is disabled. Its raw state was captured
     * before C startup. Drain it before testing nonzero descriptors. Control
     * and DAC registers are write-only, so leave a known disabled channel. */
    if ((status & AI_BUSY) && !drain_empty()) {
        accu_skip(result, 2);
        return false;
    }
    ai[AI_STATUS] = 0;
    return true;
}

static void queue(unsigned word, unsigned bytes)
{
    ai[AI_ADDR] = (uintptr_t)&accu_ai_pcm[word] & 0x1FFFFFFF;
    ai[AI_LEN] = bytes;
}

static void prepare_silence(unsigned extent)
{
    for (unsigned word = 0; word < extent / sizeof *accu_ai_pcm; ++word)
        accu_ai_pcm[word] = 0;
    data_cache_hit_writeback(accu_ai_pcm, extent);
}

void accu_ai_stage_setup_descriptor(unsigned length)
{
    ai[AI_CONTROL] = 0;
    ai[AI_STATUS] = 0;
    /* Keep the diagnostic's divider programmed even on first use after
     * startup, when the audio clock has not played a buffer yet. */
    ai[AI_RATE] = 1520;
    ai[AI_BITRATE] = 15;
    prepare_silence(0x2200);
    queue(0, length);
    __asm__ volatile("sync" ::: "memory");
}

void accu_ai_cleanup_setup_descriptor(void)
{
    (void)drain_empty();
    ai[AI_CONTROL] = 0;
    ai[AI_STATUS] = 0;
}

_Static_assert(ACCU_ai_pcm_OFFSET + OVERLAP_AI_NEXT + OVERLAP_AI_BYTES <= ACCU_si_visibility_OFFSET,
               "AI and SI overlap tests require separate DMA buffers");
_Static_assert(ACCU_ai_pcm_OFFSET + OVERLAP_AI_NEXT + VI_ROLLOVER_AI_BYTES + 0x2000 <=
               ACCU_rsp_progress_source_OFFSET, "Keep compact PCM below SP DMA scratch");

bool accu_overlap_ai_claim(struct accu_result *result)
{
    if (!claim_ai(result))
        return false;
    prepare_silence(OVERLAP_AI_NEXT + OVERLAP_AI_BYTES);
    return true;
}

void accu_overlap_ai_start(bool active)
{
    ai[AI_CONTROL] = active;
    if (active) {
        ai[AI_RATE] = 1520;
        ai[AI_BITRATE] = 15;
        queue(0, OVERLAP_AI_BYTES);
        queue(OVERLAP_AI_NEXT / sizeof *accu_ai_pcm, OVERLAP_AI_BYTES);
    }
    __asm__ volatile("sync" ::: "memory");
}

bool accu_vi_rollover_ai_claim(struct accu_result *result)
{
    if (!claim_ai(result))
        return false;
    cleanup_time = TICKS_FROM_MS(90);
    prepare_silence(OVERLAP_AI_NEXT + VI_ROLLOVER_AI_BYTES + 0x2000);
    return true;
}

void accu_vi_rollover_ai_start(void)
{
    ai[AI_CONTROL] = 1;
    ai[AI_RATE] = 1520;
    ai[AI_BITRATE] = 22;
    queue(0, VI_ROLLOVER_AI_BYTES);
    queue(OVERLAP_AI_NEXT / sizeof *accu_ai_pcm, VI_ROLLOVER_AI_BYTES);
    __asm__ volatile("sync" ::: "memory");
}

bool accu_overlap_ai_drain(void)
{
    if (!drain_ai(cleanup_time))
        return false;
    ai[AI_STATUS] = 0;
    ai[AI_CONTROL] = 0;
    return true;
}

void accu_overlap_ai_restore(void)
{
    restore_ai();
}

/* A descriptor asserts MI.AI on admission to the active position. A queued
 * descriptor asserts it on promotion. The final eight-byte beat remains
 * visible as nonzero length while BUSY holds and draining the last descriptor
 * doesn't assert a new interrupt. Use two status reads to separate stable
 * observations from transition samples. The two rate settings, lengths, and
 * promotion-window control are from the twelve-arm ai-final-beat physical
 * capture. This test owns the AI descriptor address/depth while running. */
static void final_beat(struct accu_result *result, unsigned first, unsigned next, unsigned rate)
{
    if (!claim_ai(result))
        return;
    prepare_silence(0x2080);
    ai[AI_RATE] = rate;
    ai[AI_BITRATE] = 15;
    ai[AI_CONTROL] = 1;
    queue(0, first);

    if (next)
        queue(16, next);

    unsigned interrupts = 0;
    uint32_t failed = 0;
    uint32_t before = ai[AI_STATUS] & (AI_BUSY | AI_FULL);
    uint32_t pending = *mi_pending & MI_AI;
    failed |= !pending;
    if (pending) {
        ai[AI_STATUS] = 0;
        ++interrupts;
    }
    /* An eight-byte first buffer can promote the 24-byte buffer before
     * the first acknowledgement. Only allow a shared IRQ if readback
     * demonstrates that the longer buffer was already active by then. */
    uint32_t after_ack = ai[AI_STATUS] & (AI_BUSY | AI_FULL);
    bool coalesced = first == 8 && next > first && after_ack == AI_BUSY && ai[AI_LEN] > first;

    uint32_t start = TICKS_READ();
    bool saw_busy = (before & AI_BUSY) != 0;
    while ((uint32_t)(TICKS_READ() - start) < TICKS_FROM_MS(30)) {
        uint32_t a = ai[AI_STATUS] & (AI_BUSY | AI_FULL);
        uint32_t length = ai[AI_LEN];
        uint32_t b = ai[AI_STATUS] & (AI_BUSY | AI_FULL);
        pending = *mi_pending & MI_AI;
        /* A descriptor can retire between the status and length reads.
         * Only equal bracketing states make a zero LEN with BUSY set a
         * contradiction. Interrupt accounting continues across transitions. */
        if (a == b && (b & AI_BUSY) && !length)
            failed |= 1u << 1;
        if (pending) {
            ai[AI_STATUS] = 0;
            ++interrupts;
            /* With a stable idle sample following an already observed active
             * descriptor, a later single-buffer IRQ would be a drain pulse. */
            if (!b && saw_busy && !next)
                failed |= 1u << 2;
        }
        saw_busy |= (b & AI_BUSY) != 0;
        if (!b) {
            if (interrupts != (next ? 2u : 1u) && !(coalesced && interrupts == 1))
                failed |= 1u << 3 | (interrupts & 0xFFu) << 16;
            accu_exact(result, failed, 0);
            return;
        }
    }

    accu_exact(result, failed | 1u << 4, 0);
}

#define AI_BEAT_CASES(X) \
    /* One beat can be drained before the first BUSY read, but admission still interrupts. */ \
    X(400, 8, 0, 1520) \
    /* Two beats expose the final-beat LEN transition. */ \
    X(401, 16, 0, 1520) \
    /* Three beats let a stable BUSY/LEN sample be taken before idle. */ \
    X(402, 24, 0, 1520) \
    /* Eight beats extend the stable-active window without queuing another buffer. */ \
    X(403, 64, 0, 1520) \
    /* The shortest first buffer promotes the long descriptor early. */ \
    X(404, 8, 24, 1520) \
    /* A longer first buffer keeps FULL visible before a short second descriptor is promoted. */ \
    X(405, 24, 8, 1520) \
    /* Slow DAC control: one beat can be drained before the first BUSY read, but admission still interrupts. */ \
    X(406, 8, 0, 16382) \
    /* Slow DAC control: two beats expose the final-beat LEN transition. */ \
    X(407, 16, 0, 16382) \
    /* Slow DAC control: three beats let a stable BUSY/LEN sample be taken before idle. */ \
    X(408, 24, 0, 16382) \
    /* Slow DAC control: eight beats extend the stable-active window without queuing another buffer. */ \
    X(409, 64, 0, 16382) \
    /* Slow DAC control: the shortest first buffer promotes the long descriptor early. */ \
    X(410, 8, 24, 16382) \
    /* Slow DAC control: a longer first buffer keeps FULL visible before a short second descriptor is promoted. */ \
    X(411, 24, 8, 16382)

#define DEFINE_BEAT(id, length, next, rate) \
    static void beat_##id(struct accu_result *r) { final_beat(r, length, next, rate); }
AI_BEAT_CASES(DEFINE_BEAT)
#undef DEFINE_BEAT

enum { DAC_WINDOW_COUNT = 30000000, Q16_ONE = 65536, PAIR_BYTES = 0x16000 };
enum { DAC_PHASE_BYTES = 32, DAC_PHASE_POLLS = 512 };

struct ai_progress { uint32_t count, bytes; };

static void use_reference_vi_clock(void)
{
    saved_vi_control = vi[VI_CONTROL];
    saved_vi_vsync = vi[VI_V_SYNC];
    saved_vi_hsync = vi[VI_H_SYNC];
    saved_vi_leap = vi[VI_LEAP];
    owns_vi_clock = true;
    /* Reuse the physical guest's progressive NTSC oscillator geometry.
       Keep the active framebuffer, filter, pixel format and interrupt line. */
    vi[VI_CONTROL] = saved_vi_control & ~0x40u;
    vi[VI_V_SYNC] = 525;
    vi[VI_H_SYNC] = 3093;
    vi[VI_LEAP] = 0x0c150c15;
    __asm__ volatile("sync" ::: "memory");
}

static bool sample_progress(unsigned length, unsigned submitted, struct ai_progress *sample)
{
    for (unsigned n = 0; n < 64; ++n) {
        uint32_t before = ai[AI_STATUS] & (AI_BUSY | AI_FULL);
        uint32_t remaining = ai[AI_LEN];
        uint32_t count = TICKS_READ();
        uint32_t after = ai[AI_STATUS] & (AI_BUSY | AI_FULL);
        if (before != after)
            continue;

        if (!(after & AI_BUSY) || !remaining || (remaining & 7) || remaining > length)
            return false;
        unsigned active = submitted - ((after & AI_FULL) != 0);
        *sample = (struct ai_progress){count, active * length - remaining};
        return true;
    }
    return false;
}

static bool check_dac_phases(unsigned length, unsigned submitted, struct ai_progress end)
{
    /* Poll over several DAC frames to catch a bad LEN on either phase of an
     * eight-byte beat. Retain the original ending sample for the rate estimate. */
    for (unsigned n = 0; n < DAC_PHASE_POLLS; ++n) {
        struct ai_progress sample;
        if (!sample_progress(length, submitted, &sample))
            return false;
        if (sample.bytes >= end.bytes + DAC_PHASE_BYTES)
            return true;
        if (sample.count - end.count >= TICKS_FROM_MS(1))
            break;
    }
    return false;
}

/* Sample AI progress against the CPU Count clock so the caller can leave the
 * display configuration alone. The result is unsigned Q16 Count/stereo frame.
 * Both timestamps use the same STATUS/LEN/COUNT/STATUS sampling order. */
static uint32_t measure_dac(unsigned rate, unsigned length, uint32_t *period)
{
    const bool refill = length == QUEUED_BYTES;
    struct ai_progress first, last;
    unsigned submitted = 1;
    ai[AI_CONTROL] = 1;
    ai[AI_RATE] = rate;
    ai[AI_BITRATE] = 22;
    ai[AI_STATUS] = 0;
    queue(0, length);

    if (refill) {
        queue(0, length);
        ++submitted;
    }
    if (!sample_progress(length, submitted, &first))
        return 1;
    unsigned underruns = 0;
    while ((uint32_t)(TICKS_READ() - first.count) < DAC_WINDOW_COUNT) {
        if (!refill)
            continue;

        const uint32_t status = ai[AI_STATUS];
        if (!(status & AI_FULL)) {
            /* FULL, rather than BUSY alone, grants another FIFO slot. Keep
               refilling and count an empty FIFO as an invalid measurement. */
            underruns += (status & AI_BUSY) == 0;
            queue(0, length);
            ++submitted;
        }
        /* Retain the physical loop's intervening VI bus sample even though
           the final measurement uses Count. */
        (void)vi[VI_CURRENT];
    }
    if (underruns)
        return 2 | ((underruns < 0x10000 ? underruns : 0xffff) << 16);
    if (!sample_progress(length, submitted, &last) || last.bytes <= first.bytes ||
        !check_dac_phases(length, submitted, last))
        return 4;
    const uint32_t stereo_frames = (last.bytes - first.bytes) / 4;
    const uint32_t elapsed = last.count - first.count;
    uint64_t measured = ((uint64_t)elapsed << 16) / stereo_frames;

    if (measured > UINT32_MAX)
        return 8;
    *period = measured;
    return 0;
}

static void dac_observation(struct accu_result *result, unsigned rate, unsigned length)
{
    if (!claim_ai(result))
        return;
    cleanup_time = length == LONG_BYTES ? TICKS_FROM_MS(2700) : TICKS_FROM_MS(80);
    prepare_silence(length == LONG_BYTES ? sizeof accu_ai_pcm : QUEUED_BYTES + 0x2000);
    use_reference_vi_clock();
    uint32_t period = 0;
    uint32_t failed = measure_dac(rate, length, &period);

    if (failed)
        accu_exact(result, failed, 0);
    else
        accu_observe(result, period);
}

enum { EDGE_START_BYTES = 64, EDGE_SPAN_BYTES = 8192, EDGE_BUFFER_BYTES = 8448 };

static bool dac_len_edge(unsigned remaining, uint32_t *edge)
{
    const uint32_t start = TICKS_READ();
    uint32_t lower = start;
    bool seen_before = false;
    do {
        const uint32_t before = TICKS_READ();
        const uint32_t len = ai[AI_LEN];
        const uint32_t after = TICKS_READ();

        if (len <= remaining) {
            if (!seen_before || len != remaining || after - lower > 256)
                return false;
            *edge = lower + (after - lower) / 2;
            return true;
        }
        seen_before = true;
        lower = before;
    } while (lower - start < TICKS_FROM_MS(100));
    return false;
}

static uint32_t measure_dac_edges(unsigned rate, uint32_t *period)
{
    ai[AI_CONTROL] = 1;
    ai[AI_RATE] = rate;
    ai[AI_BITRATE] = 22;
    ai[AI_STATUS] = 0;
    queue(0, EDGE_BUFFER_BYTES);
    struct ai_progress start, end;
    uint32_t first, last;

    if (!sample_progress(EDGE_BUFFER_BYTES, 1, &start) ||
        !dac_len_edge(EDGE_BUFFER_BYTES - EDGE_START_BYTES, &first) ||
        !dac_len_edge(EDGE_BUFFER_BYTES - EDGE_START_BYTES - EDGE_SPAN_BYTES, &last) ||
        !sample_progress(EDGE_BUFFER_BYTES, 1, &end) ||
        !check_dac_phases(EDGE_BUFFER_BYTES, 1, end))
        return 1;

    /* Use the same phase of two LEN beats. The edge brackets contribute
     * at most 256 Count of interval error over 2048 stereo frames. */
    *period = ((uint64_t)(last - first) << 16) / (EDGE_SPAN_BYTES / 4);
    return 0;
}

enum { DAC_ABSOLUTE_ID = 1574 };

static void dac_absolute_short(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!claim_ai(result))
        return;
    cleanup_time = TICKS_FROM_MS(100);
    prepare_silence(EDGE_BUFFER_BYTES + 0x2000);
    use_reference_vi_clock();

    uint32_t period = 0;
    const uint32_t failed = measure_dac_edges(1520, &period);
    if (failed || !drain_ai(cleanup_time)) {
        accu_exact(result, failed ? 1 : 2, 0);
        return;
    }
    /* Count per stereo frame in Q16. The same-LEN-edge spacing contributes
     * up to 0.125 Count/frame of observer uncertainty. */
    accu_exact(result, 0, 0);
    accu_timing_check(result, period, 1465 * Q16_ONE + Q16_ONE / 4,
                                    1465 * Q16_ONE + 3 * Q16_ONE / 4);
}

/* Four independent sustained buffers isolate the divider from FIFO service.
 * Their tails are short enough to drain before the next clock is installed.
 * The physical periods give steps near two Count per frame and are within
 * 0.06 Count for 1520/1521. The 30-million-Count window resolves these shifts
 * despite progress being quantized to 8-byte beats. */
static void dac_pair(struct accu_result *result, bool short_window)
{
    if (!claim_ai(result))
        return;
    cleanup_time = TICKS_FROM_MS(short_window ? 100 : 950);
    prepare_silence((short_window ? EDGE_BUFFER_BYTES : PAIR_BYTES) + 0x2000);
    use_reference_vi_clock();
    uint32_t periods[4];
    for (unsigned i = 0; i < 4; ++i) {
        const uint32_t failed = short_window ? measure_dac_edges(1519 + i, &periods[i])
                                             : measure_dac(1519 + i, PAIR_BYTES, &periods[i]);

        if (failed || !drain_ai(cleanup_time)) {
            accu_exact(result, 1u << i, 0);
            return;
        }
    }
    uint32_t a = periods[1], b = periods[2];
    uint32_t pair_difference = a > b ? a - b : b - a;
    uint32_t failed = (unsigned)(pair_difference > Q16_ONE / 2) << 4;
    failed |= (unsigned)(a <= periods[0] || a - periods[0] < Q16_ONE) << 5;
    failed |= (unsigned)(periods[3] <= b || periods[3] - b < Q16_ONE) << 6;

    accu_exact(result, failed, 0);
}

static void dac_pair_full(struct accu_result *r) { dac_pair(r, false); }
static void dac_pair_short(struct accu_result *r) { dac_pair(r, true); }

/* Long descriptors establish the lower neighbor, even/odd pair and upper
 * neighbor. The 1520 queue control uses two 2144-byte silent descriptors. */
#define DAC_CASES(X) \
    X(412, 1519, LONG_BYTES, "long-count") \
    X(413, 1520, LONG_BYTES, "long-count") \
    X(414, 1521, LONG_BYTES, "long-count") \
    X(415, 1522, LONG_BYTES, "long-count")

#define DAC(id, rate, length, label) \
    static void dac_##id(struct accu_result *r) { dac_observation(r, rate, length); }
DAC_CASES(DAC)
#undef DAC

static void dac_416(struct accu_result *r) { dac_observation(r, 1520, QUEUED_BYTES); }

enum {
    CONTINUITY_RATE = 1520, CONTINUITY_FIRST = 1024, CONTINUITY_SECOND = 1536,
    CONTINUITY_SECOND_OFFSET = 0x2000, CONTINUITY_ARMS = 3, CONTINUITY_TRIALS = 6,
    CONTINUITY_GAP_BEGIN = 2, CONTINUITY_GAP_END = 3,
    CONTINUITY_NTSC_LEN_SLACK = 24, CONTINUITY_LEN_SLACK = 48, CONTINUITY_TIMER = 0x8000,
    CONTINUITY_EDGE = 1, CONTINUITY_LENGTH = 2,
    CONTINUITY_IRQ = 4, CONTINUITY_DRAIN = 8, CONTINUITY_WRAP = 16,
    CONTINUITY_WORK = 32, CONTINUITY_SETUP = 64, CONTINUITY_PROGRESS = 128,
};
enum { CONTINUITY_QUIET, CONTINUITY_CPU, CONTINUITY_ROLLOVER };
static const uint32_t continuity_seed = 0xfff80000u;
static const struct continuity_checkpoint {
    uint32_t count, fifo, mi;
    uint16_t expected_length[2]; /* NTSC-reference and PAL */
} continuity_checkpoints[] = {
    /* 1465.5 NTSC (#413) and 1437.06 PAL (#416) Count per four bytes.
     * Model consumption in eight-byte beats at the same Count cuts. */
    {  20000, AI_BUSY | AI_FULL,     0, { 968,  968} },
    { 140000, AI_BUSY | AI_FULL,     0, { 640,  632} },
    { 260000, AI_BUSY | AI_FULL,     0, { 312,  304} },
    { 540000, AI_BUSY,           MI_AI, {1088, 1056} },
    { 720000, AI_BUSY,           MI_AI, { 592,  552} },
    { 880000, AI_BUSY,           MI_AI, { 160,  112} },
    {1060000,       0,           MI_AI, {   0,    0} },
};
enum { CONTINUITY_SAMPLES = sizeof continuity_checkpoints / sizeof *continuity_checkpoints };
struct continuity_sample {
    uint32_t lo, hi, first, length, last, mi, cause;
};
struct continuity_trial {
    uint32_t arm, failed, start, cpu_status, mask, work;
    uint32_t offer_lo, offer_hi, compare, saved_count, restored_count;
    struct continuity_sample pre, offered, ack, sample[CONTINUITY_SAMPLES], final_ack;
};
struct continuity_capture {
    uint32_t magic, version, tv, count, verdict;
    struct continuity_trial trials[CONTINUITY_TRIALS];
};
static struct continuity_capture continuity_capture;
_Static_assert(offsetof(struct continuity_capture, trials) == 20 &&
               sizeof(struct continuity_trial) == 352, "AI continuity capture layout");
static uint32_t continuity_count, continuity_compare, continuity_timer;
static bool continuity_clock_owned;

static void continuity_set_count(uint32_t count)
{
    __asm__ volatile("mtc0 %0,$9; nop; nop; nop" :: "r"(count) : "memory");
}

static uint32_t continuity_restore_count(void)
{
    /* Borrow Count with the CPU timer masked. Preserve an already-pending
     * IP7 and clear a match caused by the trial clock. */
    if (!continuity_timer && (C0_CAUSE() & CONTINUITY_TIMER))
        C0_WRITE_COMPARE(continuity_compare);
    const uint32_t restored = continuity_count + (TICKS_READ() - continuity_seed);
    continuity_set_count(restored);
    continuity_clock_owned = false;
    return restored;
}

static void continuity_restore(void)
{
    if (continuity_clock_owned)
        (void)continuity_restore_count();
    restore_ai();
    uint32_t command = 0;
    for (unsigned bit = 0; bit < 6; ++bit)
        command |= (saved_mask & (1u << bit) ? 2u : 1u) << (2 * bit);
    *mi_mask = command;
    __asm__ volatile("sync" ::: "memory");
}

static struct continuity_sample continuity_read(void)
{
    struct continuity_sample s;
    s.lo = TICKS_READ();
    s.first = ai[AI_STATUS];
    s.length = ai[AI_LEN];
    s.last = ai[AI_STATUS];
    s.mi = *mi_pending;
    s.cause = C0_CAUSE();
    s.hi = TICKS_READ();
    return s;
}

static bool continuity_fifo(const struct continuity_sample *s, uint32_t fifo)
{
    const uint32_t mask = AI_BUSY | AI_FULL;
    return (s->first & mask) == fifo && (s->last & mask) == fifo;
}

static const uint8_t continuity_pairs[][2] = {{0, 1}, {1, 2}, {0, 2}, {3, 4}, {4, 5}, {3, 5}};
enum { CONTINUITY_PAIRS = sizeof continuity_pairs / sizeof *continuity_pairs };

static bool continuity_progress(const struct continuity_trial *r, tv_type_t tv, unsigned pair,
                                int32_t *bytes, unsigned *minimum, unsigned *maximum)
{
    const unsigned first = continuity_pairs[pair][0], last = continuity_pairs[pair][1];
    const struct continuity_sample *const a = &r->sample[first], *const b = &r->sample[last];
    const uint32_t fifo = continuity_checkpoints[first].fifo;
    if (tv == TV_MPAL || !continuity_fifo(a, fifo) || !continuity_fifo(b, fifo) ||
        !a->length || !b->length || ((a->length | b->length) & 7u))
        return false;

    /* Enclose the observed DAC periods for a two-frame, eight-byte beat.
     * The read could land anywhere in its Count bracket, on either side
     * of a beat. Subtraction also works across the Count rollover. */
    const unsigned fastest = tv == TV_PAL ? 2872 : 2930;
    const unsigned slowest = tv == TV_PAL ? 2876 : 2932;
    const uint32_t shortest = b->lo - a->hi, longest = b->hi - a->lo;
    *minimum = 8 * (shortest / slowest);
    *maximum = 8 * ((longest + fastest - 1) / fastest);
    *bytes = (int32_t)a->length - (int32_t)b->length;
    return true;
}

static void continuity_wait(uint32_t start, uint32_t when, bool compute, uint32_t *work)
{
    if (compute) {
        uint32_t value = *work;
        while ((uint32_t)(TICKS_READ() - start) < when) {
            /* Only cached instructions and a dependent ALU chain in the gap. */
            __asm__ volatile(".rept 64\naddiu %0,%0,1\n.endr" : "+r"(value));
        }
        *work = value;
    } else {
        while ((uint32_t)(TICKS_READ() - start) < when) {}
    }
}

static bool measure_continuity(struct continuity_trial *r, tv_type_t tv)
{
    const bool pal = tv == TV_PAL;
    const int32_t len_slack = tv == TV_NTSC ? CONTINUITY_NTSC_LEN_SLACK : CONTINUITY_LEN_SLACK;
    ai[AI_CONTROL] = 1;
    ai[AI_RATE] = CONTINUITY_RATE;
    ai[AI_BITRATE] = 22;
    ai[AI_STATUS] = 0;
    __asm__ volatile("sync" ::: "memory");
    r->cpu_status = C0_STATUS();
    r->mask = *mi_mask;
    r->compare = C0_COMPARE();
    r->pre = continuity_read();

    if (!continuity_fifo(&r->pre, 0) || r->pre.length || (r->pre.mi & MI_AI) ||
        (r->cpu_status & 1u) || r->mask != MI_AI) {
        r->failed = CONTINUITY_SETUP;
        return false;
    }
    if (r->arm == CONTINUITY_ROLLOVER) {
        if (r->cpu_status & CONTINUITY_TIMER) {
            r->failed = CONTINUITY_SETUP;
            return false;
        }
        continuity_compare = r->compare;
        continuity_timer = C0_CAUSE() & CONTINUITY_TIMER;
        continuity_count = r->saved_count = TICKS_READ();
        continuity_clock_owned = true;
        continuity_set_count(continuity_seed);
    }

    r->start = r->offer_lo = TICKS_READ();
    queue(0, CONTINUITY_FIRST);
    queue(CONTINUITY_SECOND_OFFSET / sizeof *accu_ai_pcm, CONTINUITY_SECOND);
    __asm__ volatile("sync" ::: "memory");
    r->offer_hi = TICKS_READ();
    r->offered = continuity_read();
    /* Keep the first LEN read as a phase observation. Admission permits
     * up to two eight-byte beats to have been consumed by the read. */
    if (!continuity_fifo(&r->offered, AI_BUSY | AI_FULL) ||
        r->offered.length > CONTINUITY_FIRST || r->offered.length < CONTINUITY_FIRST - 16 ||
        (r->offered.length & 7) ||
        !(r->offered.mi & MI_AI))
        r->failed |= CONTINUITY_EDGE;

    /* Clear admission once. The CPU performs no further ACK or FIFO work
     * until the final checkpoint, so promotion is an independent raw edge. */
    ai[AI_STATUS] = 0;
    __asm__ volatile("sync" ::: "memory");
    r->ack = continuity_read();
    if (r->ack.mi & MI_AI)
        r->failed |= CONTINUITY_IRQ;
    for (unsigned i = 0; i < CONTINUITY_SAMPLES; ++i) {
        const struct continuity_checkpoint *const c = &continuity_checkpoints[i];
        const bool compute = r->arm == CONTINUITY_CPU && i == CONTINUITY_GAP_END;
        continuity_wait(r->start, c->count, compute, &r->work);

        struct continuity_sample *const s = &r->sample[i];
        *s = continuity_read();
        const int32_t signed_len = (int32_t)s->length - (int32_t)c->expected_length[pal];
        if (!continuity_fifo(s, c->fifo))
            r->failed |= CONTINUITY_EDGE;
        if ((s->length & 7) || (c->fifo ?
            (!s->length || signed_len < -len_slack || signed_len > len_slack) :
            s->length != 0))
            r->failed |= CONTINUITY_LENGTH;

        if ((s->mi & MI_AI) != c->mi)
            r->failed |= CONTINUITY_IRQ;
        if ((uint32_t)(s->lo - r->start) < c->count || (uint32_t)(s->hi - r->start) > c->count + 512)
            r->failed |= CONTINUITY_EDGE;
    }
    const struct continuity_sample *const end = &r->sample[CONTINUITY_SAMPLES - 1];
    if (!continuity_fifo(end, 0) || end->length)
        r->failed |= CONTINUITY_DRAIN;
    ai[AI_STATUS] = 0;
    __asm__ volatile("sync" ::: "memory");
    r->final_ack = continuity_read();

    if (r->final_ack.mi & MI_AI)
        r->failed |= CONTINUITY_IRQ;
    if (r->arm == CONTINUITY_ROLLOVER) {
        if (r->start < continuity_seed || r->sample[CONTINUITY_GAP_BEGIN].hi < r->start ||
            r->sample[CONTINUITY_GAP_END].lo >= r->start)
            r->failed |= CONTINUITY_WRAP;
        r->restored_count = continuity_restore_count();
    }
    if (r->arm == CONTINUITY_CPU ? !r->work || (r->work & 63u) : r->work != 0)
        r->failed |= CONTINUITY_WORK;
    return (r->failed & CONTINUITY_DRAIN) == 0;
}

/* Mask CPU interrupt delivery during playback. The FIFO still has to advance on
 * its own. Track LEN and STATUS alongside the raw MI bit so an unserviced
 * interrupt cannot be mistaken for a stalled descriptor. */
static void ai_continuity(struct accu_result *result)
{
    continuity_capture.count = 0;
    volatile const uint32_t *const pi_status = (void *)0xa4600010;
    if ((*sp_status & 0xfu) != 1 || (dpc[DPC_STATUS] & DPC_BUSY) ||
        (*pi_status & 3) || (vi[VI_CONTROL] & 3)) {
        accu_skip(result, 1);
        return;
    }

    uint32_t sr = C0_STATUS();
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");
    if (!claim_ai(result))
        return;
    continuity_clock_owned = false;
    accu_on_cleanup(continuity_restore);
    *mi_mask = 0x565; /* Set AI and clear SP, SI, VI, PI and DP. */
    prepare_silence(CONTINUITY_SECOND_OFFSET + CONTINUITY_SECOND + 0x2000);
    use_reference_vi_clock();

    const tv_type_t tv = get_tv_type();
    uint32_t failed = 0, behavior = 0;
    for (unsigned i = 0; i < CONTINUITY_TRIALS; ++i) {
        struct continuity_trial *const r = &continuity_capture.trials[continuity_capture.count++];
        *r = (struct continuity_trial){.arm = i < CONTINUITY_ARMS ? i : CONTINUITY_TRIALS - 1 - i};
        bool complete = measure_continuity(r, tv);
        if (!(r->failed & CONTINUITY_SETUP))
            for (unsigned pair = 0; pair < CONTINUITY_PAIRS; ++pair) {
                int32_t bytes;
                unsigned minimum, maximum;
                if (continuity_progress(r, tv, pair, &bytes, &minimum, &maximum) &&
                    (!accu_timing_in_range(bytes, minimum, maximum)))
                    r->failed |= CONTINUITY_PROGRESS;
            }

        if (r->failed)
            failed |= r->failed | 1u << (8 + r->arm);
        const uint32_t functional = r->failed & ~(uint32_t)CONTINUITY_PROGRESS;
        if (functional)
            behavior |= functional | 1u << (8 + r->arm);
        if (!complete)
            break;
    }
    continuity_capture.magic = 0x41494331; /* AIC1 */
    continuity_capture.version = 1;
    continuity_capture.tv = tv;
    continuity_capture.verdict = failed;
    accu_probe_capture(AI_CONTINUITY_ID, &continuity_capture,
                       offsetof(struct continuity_capture, trials) +
                       continuity_capture.count * sizeof(struct continuity_trial));
    accu_exact(result, behavior, 0);
}

static void emit_continuity_sample(struct text_chunk *chunk, rdp_vi_text_line emit, unsigned i,
                                   const char *stage, unsigned step, uint32_t start,
                                   const struct continuity_sample *s, int32_t expected)
{
    emit(chunk, "ACCU64/1 AICONTLEN %u %s %u %08lX %08lX %lu %lu %08lX %lu %08lX %08lX %08lX %ld\n",
         i, stage, step, s->lo, s->hi, s->lo - start, s->hi - start, s->first, s->length,
         s->last, s->mi, s->cause, (int32_t)s->length - expected);
}

void accu_ai_continuity_emit(struct text_chunk *chunk, rdp_vi_text_line emit)
{
    const tv_type_t tv = get_tv_type();
    for (unsigned i = 0; i < continuity_capture.count; ++i) {
        const struct continuity_trial *const r = &continuity_capture.trials[i];
        emit(chunk, "ACCU64/1 AICONT %u %lu %08lX %08lX %08lX %lu %08lX %08lX %08lX %08lX %08lX\n",
             i, r->arm, r->failed, r->cpu_status, r->mask, r->work, r->offer_lo, r->offer_hi,
             r->compare, r->saved_count, r->restored_count);
        emit_continuity_sample(chunk, emit, i, "pre", 0, r->pre.lo, &r->pre, 0);

        if (r->failed & CONTINUITY_SETUP)
            continue;
        emit_continuity_sample(chunk, emit, i, "offer", 0, r->start, &r->offered, CONTINUITY_FIRST);
        emit_continuity_sample(chunk, emit, i, "ack", 0, r->start, &r->ack, CONTINUITY_FIRST);
        for (unsigned j = 0; j < CONTINUITY_SAMPLES; ++j)
            emit_continuity_sample(chunk, emit, i, "wait", j, r->start, &r->sample[j],
                                   continuity_checkpoints[j].expected_length[tv == TV_PAL]);
        emit_continuity_sample(chunk, emit, i, "lastack", 0, r->start, &r->final_ack, 0);
        for (unsigned pair = 0; pair < CONTINUITY_PAIRS; ++pair) {
            int32_t bytes;
            unsigned minimum, maximum;
            if (continuity_progress(r, tv, pair, &bytes, &minimum, &maximum))
                emit(chunk, "ACCU64/1 AICONTPROGRESS %u %u %u %ld %u %u\n",
                     i, continuity_pairs[pair][0], continuity_pairs[pair][1], bytes, minimum, maximum);
        }
    }

    for (unsigned i = 0; i < CONTINUITY_TRIALS && continuity_capture.count == CONTINUITY_TRIALS; i += CONTINUITY_ARMS) {
        const bool reverse = i != 0;
        const struct continuity_trial *const quiet = &continuity_capture.trials[reverse ? CONTINUITY_TRIALS - 1 : 0];
        for (unsigned j = i; j < i + CONTINUITY_ARMS; ++j) {
            const struct continuity_trial *const r = &continuity_capture.trials[j];
            if (r->arm == CONTINUITY_QUIET || (r->failed & CONTINUITY_SETUP))
                continue;
            for (unsigned k = 0; k < CONTINUITY_SAMPLES; ++k) {
                emit(chunk, "ACCU64/1 AICONTDELTA %u %lu %u %ld\n", reverse, r->arm, k,
                     (int32_t)r->sample[k].length - (int32_t)quiet->sample[k].length);
            }
        }
    }
}

void accu_ai_report(unsigned, const struct accu_result *, struct text_chunk *, accu_text_line);
void accu_ai_admission_epc(struct accu_result *);
void accu_ai_admission_ip2(struct accu_result *);

static const struct accu_parameter_range ranges_419[] = {
    {0x1, 0x2, 1, "AI setup"},
    {ACCU_AI_FIRST_DIVIDER, ACCU_AI_FIRST_DIVIDER_LAST, 1, "AI first divider"},
    {ACCU_AI_WRITE_ORDER, ACCU_AI_WRITE_ORDER_LAST, 1, "AI first write order"},
};

static const struct accu_parameters parameters_419 = {
    .ranges = ranges_419,
    .range_count = sizeof ranges_419 / sizeof *ranges_419
};

static uint32_t accu_ai_setup_enabled = 0;

static const struct accu_catalog_setting setting_418 = {"AI setup diagnostics", "AI_SETUP", (uint32_t *)&accu_ai_setup_enabled, 1};

const struct accu_test_meta accu_meta_418 = {
    .catalog = &setting_418,
    .catalog_modes = 2
};

const struct accu_test_meta accu_meta_419 = {
    .parameters = &parameters_419,
    .catalog = &setting_418,
    .catalog_modes = 2
};

static const struct accu_parameter_range ranges_423[] = {
    {AIP_FULL_SCOPE, AIP_FULL_SCOPE, 1, "Full AI admission sweep"},
};

static const struct accu_parameters parameters_423 = {
    .ranges = ranges_423, .range_count = sizeof ranges_423 / sizeof *ranges_423,
};

const struct accu_test_meta accu_meta_423 = {.parameters = &parameters_423};

ACCU_TEST_TABLE(accu_ai_tests) = {
    {400, "AI " "8" "/" "0" " @" "1520", beat_400, .emit = accu_ai_report},
    {401, "AI " "16" "/" "0" " @" "1520", beat_401, .emit = accu_ai_report},
    {402, "AI " "24" "/" "0" " @" "1520", beat_402, .emit = accu_ai_report},
    {403, "AI " "64" "/" "0" " @" "1520", beat_403, .emit = accu_ai_report},
    {404, "AI " "8" "/" "24" " @" "1520", beat_404, .emit = accu_ai_report},
    {405, "AI " "24" "/" "8" " @" "1520", beat_405, .emit = accu_ai_report},
    {406, "AI " "8" "/" "0" " @" "16382", beat_406, .emit = accu_ai_report},
    {407, "AI " "16" "/" "0" " @" "16382", beat_407, .emit = accu_ai_report},
    {408, "AI " "24" "/" "0" " @" "16382", beat_408, .emit = accu_ai_report},
    {409, "AI " "64" "/" "0" " @" "16382", beat_409, .emit = accu_ai_report},
    {410, "AI " "8" "/" "24" " @" "16382", beat_410, .emit = accu_ai_report},
    {411, "AI " "24" "/" "8" " @" "16382", beat_411, .emit = accu_ai_report},
    {412, "ai.dac." "1519" "-" "long-count", dac_412, .observation = 1, .on_demand = 1, .emit = accu_ai_report},
    {413, "ai.dac." "1520" "-" "long-count", dac_413, .observation = 1, .on_demand = 1, .emit = accu_ai_report},
    {414, "ai.dac." "1521" "-" "long-count", dac_414, .observation = 1, .on_demand = 1, .emit = accu_ai_report},
    {415, "ai.dac." "1522" "-" "long-count", dac_415, .observation = 1, .on_demand = 1, .emit = accu_ai_report},
    {416, "ai.dac.1520-queued-count", dac_416, 1, .emit = accu_ai_report, .flags = ACCU_TEST_SLOW},
    {417, "ai.dac.adjacent-divider", dac_pair_full, 0, 1, .emit = accu_ai_report},
    {421, "ai.dac.adjacent-divider-short", dac_pair_short, .emit = accu_ai_report},
    {AIE_ID, "ai.admission-epc (CPU clocks)", accu_ai_admission_epc, .flags = ACCU_TEST_QUIET},
    {AIP_ID, "ai.admission-ip2 (Count)", accu_ai_admission_ip2, .flags = ACCU_TEST_QUIET, .meta = &accu_meta_423},
    {DAC_ABSOLUTE_ID, "ai.dac.1520-period (Q16 Count/frame)", dac_absolute_short, .flags = ACCU_TEST_QUIET},
    {AI_SETUP_ID, "ai.disabled-descriptor-setup", accu_ai_setup_case, .emit = accu_ai_report, .meta = &accu_meta_418},
    {AI_BOOT_SETUP_ID, "AI disabled boot zero and ACK", accu_ai_boot_setup, .emit = accu_ai_report, .meta = &accu_meta_419},
    {AI_CONTINUITY_ID, "ai.dma-interrupt-masked-continuity", ai_continuity, .emit = accu_ai_report, .flags = ACCU_TEST_QUIET},
    {0},
};

void accu_ai_report(unsigned id, const struct accu_result *r, struct text_chunk *chunk, accu_text_line line)
{
    if (r->kind == ACCU_SKIPPED || r->kind == ACCU_PENDING)
        return;
    if (id == AI_SETUP_ID) accu_ai_setup_diagnostic_emit(chunk, line);
    if (id == AI_BOOT_SETUP_ID) accu_ai_boot_setup_emit(chunk, line);
    if (id == AI_CONTINUITY_ID) accu_ai_continuity_emit(chunk, line);
}
