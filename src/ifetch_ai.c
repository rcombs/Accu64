#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

#include <libdragon.h>
#include <stddef.h>
#include <stdint.h>

enum {
    MAGIC = 0x49464132, TARGET = 0x80580020, SLOT = 4, ORIGIN = 0x540000,
    PCM = 0x680000, PCM_BYTES = 4096, DAC_RATE = 0x05f0, BEAT_COUNT = 2931,
    CONTROL = 0x13016, VISITS = 4, PHASES = 24, MODES = 2, ARMS = 2, VI_REGS = 14,
    PRE_READ_LEAD = 16, DRAIN_LIMIT = 10000000, LINE_BYTES = 32, ICACHE_BYTES = 16384,
    BAD_REGION = 1, BAD_LAYOUT = 2, BAD_AI = 4, BAD_DEVICE = 8,
    NO_EDGE = 16, BAD_SAMPLE = 32, BAD_PCM = 64,
};
enum { EMPTY, ACTIVE };
enum { STATE_SP, STATE_DP, STATE_DP_START, STATE_DP_END, STATE_DP_CURRENT, STATE_PI, STATE_SI, STATE_STATUS_AI, STATE_LENGTH_AI, STATE_CONTROL_VI, STATE_HSTART, STATE_MI, DEVICES };
enum { AI_ADDR, AI_LEN, AI_CONTROL, AI_STATUS, AI_DACRATE, AI_BITRATE };
static const uint32_t busy_full = 0xc0000000u;
static const uint32_t guard_before = 0x4e1a1309u, guard_after = 0xa09752e3u;
static const int32_t phases[PHASES] = {
    -384, -160, -104, -80, -64, -56, -48, -40, -32, -24, -16, -8,
    0, 8, 16, 24, 32, 40, 48, 56, 64, 96, 160, 384,
};
static volatile uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;
static volatile uint32_t *const pcm = (void *)(0xa0000000u | PCM);

struct sample {
    uint32_t begin, end, tag, deadline;
    uint32_t before_lo, before_hi, before_len, after_lo, after_hi, after_len;
    uint32_t edge_lo, edge_hi, edge_len;
    uint32_t status_before, status_after, beam_before, beam_after;
};
_Static_assert(sizeof(struct sample) == 68 && offsetof(struct sample, deadline) == 12 &&
               offsetof(struct sample, after_len) == 36, "Assembly result layout");
struct trace {
    uint32_t before[DEVICES], after[DEVICES], vi[VI_REGS];
    struct sample rows[PHASES][ARMS];
};
struct ifetch_ai_report {
    uint32_t magic, version, ready, failed, tv, completed, target, caller, pcm, bytes,
             dac_rate, beat, visits, phases, first_guard, last_guard, drained, entry_ai, silence_or, reserved;
    int32_t offsets[PHASES];
    struct trace traces[VISITS][MODES];
};
#define report (*(struct ifetch_ai_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");
_Static_assert(sizeof report == 27504, "USB packet layout");

extern void accu_ifetch_ai_at(uint32_t *, uint32_t *, unsigned, struct sample *);
extern const char accu_ifetch_ai_end[], accu_ifetch_count_start[], accu_ifetch_measure_end[];

static bool independent_indices(uintptr_t begin, uintptr_t end)
{
    for (uintptr_t pc = begin; pc < end; pc += LINE_BYTES)
        for (unsigned i = 0; i < 3; ++i)
            if (!((pc ^ (TARGET - LINE_BYTES + i * LINE_BYTES)) & (ICACHE_BYTES - LINE_BYTES)))
                return false;
    return true;
}

static void snapshot(uint32_t *s)
{
    static volatile const uint32_t *const registers[DEVICES] = {
        (void *)0xa4040010, (void *)0xa410000c, (void *)0xa4100000, (void *)0xa4100004,
        (void *)0xa4100008, (void *)0xa4600010, (void *)0xa4800018, (void *)0xa450000c,
        (void *)0xa4500004, (void *)0xa4400000, (void *)0xa4400024, (void *)0xa4300008,
    };
    for (unsigned i = 0; i < DEVICES; ++i)
        s[i] = *registers[i];
}

static bool status_matches(uint32_t status, unsigned mode)
{
    return (status & busy_full) == (mode == ACTIVE ? 0x40000000u : 0);
}

static bool expected_devices(const uint32_t *s, unsigned mode)
{
    return (s[STATE_SP] & 0xdu) == 1 && !(s[STATE_DP] & 0x740u) && !(s[STATE_PI] & 3) && !(s[STATE_SI] & 3) &&
           s[STATE_CONTROL_VI] == CONTROL && !s[STATE_HSTART] && status_matches(s[STATE_STATUS_AI], mode) &&
           !!s[STATE_LENGTH_AI] == (mode == ACTIVE);
}

static bool quiet_ai(void)
{
    const uint32_t start = TICKS_READ();
    while (ai[AI_LEN] || (ai[AI_STATUS] & busy_full))
        if (TICKS_READ() - start >= DRAIN_LIMIT)
            return false;
    return true;
}

static void closed_aperture(void)
{
    const uint32_t mode[VI_REGS] = {
        CONTROL, ORIGIN, 320, 2, 0, 0x03e52239, 525, 3093, 0x0c150c15,
        0, 0x002501ff, 0x000e0204, 512, 1024,
    };
    vi[0] = 0;
    for (unsigned i = 1; i < VI_REGS; ++i)
        if (i != 4)
            vi[i] = mode[i];
    vi[0] = mode[0];
    __asm__ volatile("sync" ::: "memory");
}

static void prepare(void)
{
    volatile uint32_t *const code = (void *)((TARGET - LINE_BYTES) | 0x20000000u);
    for (unsigned i = 0; i < 24; ++i)
        code[i] = 0;
    code[8 + SLOT] = 0x01400008u; /* JR $t2. */
    code[8 + SLOT + 1] = 0x34026100u | SLOT;
    pcm[-1] = guard_before;
    pcm[PCM_BYTES / 4] = guard_after;
    for (unsigned i = 0; i < PCM_BYTES / 4; ++i)
        pcm[i] = 0;
    __asm__ volatile("sync" ::: "memory");
}

static bool prior_edge(struct sample *p)
{
    const uint32_t start = TICKS_READ();
    uint32_t last = start, previous = ai[AI_LEN];
    do {
        const uint32_t lo = TICKS_READ();
        const uint32_t length = ai[AI_LEN];
        const uint32_t hi = TICKS_READ();
        if (length && length + 8 == previous) {
            p->edge_lo = last;
            p->edge_hi = hi;
            p->edge_len = length;
            return true;
        }
        last = lo;
        previous = length;
    } while (TICKS_READ() - start < 12 * BEAT_COUNT);
    return false;
}

static bool valid_sample(const struct sample *p, unsigned mode)
{
    if (p->tag != (0x6100 | SLOT) || !((p->end - p->begin) < 512) || p->begin == p->end ||
        !status_matches(p->status_before, mode) || !status_matches(p->status_after, mode))
        return false;
    if (mode == EMPTY)
        return !p->before_len && !p->after_len;
    const uint32_t decrement = p->before_len - p->after_len;
    return p->after_len && p->before_len <= p->edge_len && !((p->after_len | p->before_len | p->edge_len) & 7) &&
           (decrement == 0 || decrement == 8);
}

static uint32_t measure(unsigned visit, unsigned mode)
{
    struct trace *const trace = &report.traces[visit][mode];
    if (mode == ACTIVE) {
        ai[AI_ADDR] = PCM;
        ai[AI_LEN] = PCM_BYTES;
    }
    snapshot(trace->before);
    if (!expected_devices(trace->before, mode))
        return BAD_DEVICE;
    for (unsigned i = 0; i < VI_REGS; ++i)
        trace->vi[i] = vi[i];
    uint32_t *const target = (void *)TARGET;
    for (unsigned i = 0; i < PHASES; ++i) {
        const unsigned offset = (i + visit * 7) % PHASES;
        const unsigned phase = (visit & 1) ? PHASES - 1 - offset : offset;
        for (unsigned arm = 0; arm < ARMS; ++arm) {
            const unsigned cold = arm ^ ((phase + visit) & 1);
            struct sample *const p = &trace->rows[phase][cold];
            if (mode == ACTIVE) {
                if (!prior_edge(p))
                    return NO_EDGE;
            } else {
                p->edge_lo = p->edge_hi = TICKS_READ();
            }
            p->beam_before = vi[4];
            p->status_before = ai[AI_STATUS];
            p->deadline = p->edge_lo + (p->edge_hi - p->edge_lo) / 2 +
                          BEAT_COUNT + phases[phase] - PRE_READ_LEAD;
            accu_ifetch_ai_at(target, target + SLOT, cold, p);
            p->status_after = ai[AI_STATUS];
            p->beam_after = vi[4];
            if (!valid_sample(p, mode))
                return BAD_SAMPLE;
        }
    }
    snapshot(trace->after);
    if (!expected_devices(trace->after, mode))
        return BAD_DEVICE;
    for (unsigned i = STATE_SP; i <= STATE_SI; ++i)
        if (trace->before[i] != trace->after[i])
            return BAD_DEVICE;
    if (mode == ACTIVE) {
        if (!quiet_ai())
            return BAD_AI;
        ai[AI_STATUS] = 0; /* ACK the descriptor's completion before the next arm. */
        report.drained |= 1u << visit;
    }
    return 0;
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (get_memory_size() != 0x800000u) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }
    if (!accu_probe_claim_ai_video(result))
        return;
    memset(&report, 0, sizeof report);
    report.magic = MAGIC;
    report.version = 1;
    report.tv = get_tv_type();
    report.target = TARGET;
    report.caller = (uintptr_t)accu_ifetch_count_start;
    report.pcm = PCM;
    report.bytes = PCM_BYTES;
    report.dac_rate = DAC_RATE;
    report.beat = BEAT_COUNT;
    report.visits = VISITS;
    report.phases = PHASES;
    for (unsigned i = 0; i < PHASES; ++i)
        report.offsets[i] = phases[i];

    if (report.tv != TV_NTSC || get_memory_size() < PCM + PCM_BYTES + 4)
        report.failed = BAD_REGION;
    else if (!independent_indices(report.caller, (uintptr_t)accu_ifetch_measure_end) ||
             !independent_indices((uintptr_t)accu_ifetch_ai_at, (uintptr_t)accu_ifetch_ai_end))
        report.failed = BAD_LAYOUT;
    else {
        C0_WRITE_STATUS(C0_STATUS() & ~1u);
        uint32_t saved_vi[VI_REGS];
        for (unsigned i = 0; i < VI_REGS; ++i)
            saved_vi[i] = vi[i];
        report.entry_ai = ai[AI_STATUS];
        /* Enabling can dispose of a loader's zero-byte descriptor. Refuse
           ownership if there is already real data or a full queue. */
        const bool own_ai = !ai[AI_LEN] && !(report.entry_ai & 0x80000000u);
        report.failed = BAD_AI;
        if (own_ai) {
            ai[AI_DACRATE] = DAC_RATE;
            ai[AI_BITRATE] = 15;
            ai[AI_CONTROL] = 1;
            if (quiet_ai()) {
                ai[AI_STATUS] = 0;
                closed_aperture();
                prepare();
                report.failed = 0;
                for (unsigned visit = 0; visit < VISITS && !report.failed; ++visit)
                    for (unsigned i = 0; i < MODES && !report.failed; ++i) {
                        report.failed = measure(visit, i ^ (visit & 1));
                        if (!report.failed)
                            ++report.completed;
                    }
                report.first_guard = pcm[-1];
                report.last_guard = pcm[PCM_BYTES / 4];
                for (unsigned i = 0; i < PCM_BYTES / 4; ++i)
                    report.silence_or |= pcm[i];
                if (report.first_guard != guard_before || report.last_guard != guard_after || report.silence_or)
                    report.failed |= BAD_PCM;
            }
            ai[AI_CONTROL] = 0;
            ai[AI_STATUS] = 0;
        }
        vi[0] = 0;
        for (unsigned i = 1; i < VI_REGS; ++i)
            if (i != 4)
                vi[i] = saved_vi[i];
        vi[0] = saved_vi[0];
        __asm__ volatile("sync" ::: "memory");
    }
    data_cache_hit_writeback(&report, sizeof report);
    report.ready = 1;
    data_cache_hit_writeback(&report, 16);
    accu_probe_capture(ACCU_IFETCH_AI, &report, sizeof report);
    accu_exact(result, report.failed, 0);
}

ACCU_TEST_TABLE(accu_ifetch_ai_tests) = {
    ACCU_ON_DEMAND(ACCU_IFETCH_AI, "cpu.ifetch-ai", test),
    {0},
};
