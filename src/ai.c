#include "device_overlap.h"
#include "ai_setup.h"
#include "contention.h"
#include "rdram_fixtures.h"
#include "mode_config.inc"

#include <libdragon.h>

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
extern _Alignas(ACCU_AI_PCM_ALIGN) uint32_t accu_ai_pcm[ACCU_AI_PCM_BYTES / 4];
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
    if (!accu_contention_pcm_available(result))
        return false;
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

#if ACCU64_AI_SETUP_DIAGNOSTIC
void accu_ai_stage_setup_descriptor(unsigned length)
{
    ai[AI_CONTROL] = 0;
    ai[AI_STATUS] = 0;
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
#endif

enum { OVERLAP_AI_BYTES = 512, OVERLAP_AI_NEXT = 8192 };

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

/* Four independent sustained buffers isolate the divider from FIFO service.
 * Their tails are short enough to drain before the next clock is installed.
 * The physical periods give steps near two Count per frame and are within
 * 0.06 Count for 1520/1521. The 30-million-Count window resolves these shifts
 * despite progress being quantized to 8-byte beats. */
static void dac_pair(struct accu_result *result)
{
    if (!claim_ai(result))
        return;
    cleanup_time = TICKS_FROM_MS(950);
    prepare_silence(PAIR_BYTES + 0x2000);
    use_reference_vi_clock();
    uint32_t periods[4];
    for (unsigned i = 0; i < 4; ++i) {
        if (measure_dac(1519 + i, PAIR_BYTES, &periods[i]) || !drain_ai(cleanup_time)) {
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

/* Long descriptors establish the lower neighbor, even/odd pair and upper
 * neighbor. The 1520 queue control uses two 2144-byte silent descriptors. */
#define DAC_CASES(X) \
    X(412, 1519, LONG_BYTES, "long-count") \
    X(413, 1520, LONG_BYTES, "long-count") \
    X(414, 1521, LONG_BYTES, "long-count") \
    X(415, 1522, LONG_BYTES, "long-count") \
    X(416, 1520, QUEUED_BYTES, "queued-count")

#define DAC(id, rate, length, label) \
    static void dac_##id(struct accu_result *r) { dac_observation(r, rate, length); }
DAC_CASES(DAC)
#undef DAC

const struct accu_test accu_ai_tests[] = {
#define REGISTER_BEAT(id, length, next, rate) {id, "AI " #length "/" #next " @" #rate, beat_##id},
    AI_BEAT_CASES(REGISTER_BEAT)
#undef REGISTER_BEAT
#define DAC(id, rate, length, label) ACCU_OBSERVATION(id, "ai.dac." #rate "-" label, dac_##id),
    DAC_CASES(DAC)
#undef DAC
    {417, "ai.dac.adjacent-divider", dac_pair},
#if ACCU64_AI_SETUP_DIAGNOSTIC
    {AI_SETUP_ID, "ai.disabled-descriptor-setup", accu_ai_setup_case},
    {AI_BOOT_SETUP_ID, "AI disabled boot zero and ACK", accu_ai_boot_setup},
#endif

    {0},
};
