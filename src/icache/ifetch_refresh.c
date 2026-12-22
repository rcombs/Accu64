#include "ifetch_layout.h"
#include "contention/device_overlap.h"
#include "fault.h"
#include "probe_devices.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"
#include "rdp/rdp_vi.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <exception.h>
#include <rdk.h>
#include <stddef.h>
#include <stdint.h>

enum { MAGIC = 0x49524631, TARGET = 0x80240020, SLOT = 4, ORIGIN = 0x200000,
       CONTROL = 0x13016, PASS_WINDOW = 0x002501ff, CLOSED_WINDOW = 0x03ff0000,
       LINE = 116, LINE_COUNT = IFETCH_NTSC_LINE_COUNT, PRE_READ_LEAD = 38, OFF_MAX = 6000,
       MODES = 4, PASSES = 2, PHASES = 13, AI_PHASES = 12, ARMS = 2,
       DAC_RATE = 0x05f0, AI_BEAT = 2931, PCM_BYTES = 4096,
       SEEK_LIMIT = 0x200000, AI_LIMIT = 6000000,
       ENABLE = 0x20000, LINE_BYTES = IFETCH_LINE_BYTES,
       BAD_GEOMETRY = 1, BAD_DEVICE = 2, BAD_EDGE = 4,
       BAD_REFRESH = 8, BAD_DEMAND = 16, BAD_AI = 32 };
static volatile uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;
static volatile uint32_t *const ri = (void *)0xa4700010u;
static volatile uint32_t armed_refresh;
static exception_handler_t previous_handler;
static const int32_t phases[PHASES] = {-168,-72,-60,-48,-36,-24,-12,0,12,24,36,60,168};
static const int32_t ai_phases[AI_PHASES] = {-96,-64,-48,-40,-32,-24,-16,-8,0,8,16,32};
#define pcm (*(uint32_t (*)[PCM_BYTES / 4 + 32])(accu_scratch + 0x82000))

struct reading {
    uint32_t lo, value, hi;
};

struct sample {
    uint32_t begin, end, tag, deadline;
    struct reading beam_before, length_before, length_after, beam_after;
    uint32_t ai_before, ai_after;
    uint32_t anchor_lo, anchor_hi, anchor_line, previous_line;
    uint32_t ri_before, ri_in, ri_after, pause, resume;
    uint32_t prior_lo, prior_hi, prior_len;
};

struct ifetch_refresh_report {
    uint32_t magic, version, ready, failed, tv, completed, ai_completed, target, caller,
             initial_ri, final_ri, pcmbus, off_max, config[14], initial_ai, pcm_errors,
             quiet_begin, quiet_end, recovery_count;
    int32_t phases[PHASES], ai_phases[AI_PHASES];
    struct sample rows[PASSES][MODES][PHASES][ARMS];
    struct sample audio[PASSES][AI_PHASES][ARMS];
};
#define report (*(struct ifetch_refresh_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");
_Static_assert(sizeof(struct sample) == 120 && offsetof(struct sample, ai_before) == 64,
               "Assembly sample layout");
_Static_assert(sizeof report == 30948, "USB packet layout");

extern void accu_ifetch_refresh_at(uint32_t *, uint32_t *, unsigned, struct sample *);
extern const char accu_ifetch_refresh_count[];
_Static_assert(TARGET % IFETCH_CODE_ALIGN == IFETCH_LINE_BYTES,
               "Target and neighbors occupy the reserved I-cache indices");

static unsigned beam_line(uint32_t v)
{
    return v & 0x3fe;
}

static void sync_bus(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static void resume_refresh(void)
{
    if (armed_refresh & ENABLE) {
        *ri = armed_refresh;
        sync_bus();
        armed_refresh = 0;
    }
}

static void fault(exception_t *exception)
{
    resume_refresh();
    if (previous_handler)
        previous_handler(exception);
}

static void restore(void)
{
    resume_refresh();
    register_exception_handler(previous_handler);
    accu_overlap_ai_restore();
    accu_probe_restore_video();
}

static unsigned devices(void)
{
    static volatile const uint32_t *const sp = (void *)0xa4040010u, *const dp = (void *)0xa410000cu;
    static volatile const uint32_t *const pi = (void *)0xa4600010u, *const si = (void *)0xa4800018u;
    return ((*sp & 0xd) != 1) | (!!(*dp & 0x740) << 1) |
           (!!(*pi & 3) << 2) | (!!(*si & 3) << 3) |
           (!!ai[1] << 4) | (!!(ai[3] & 0xc0000000u) << 5);
}

static bool wait_audio_drain(void)
{
    const uint32_t start = TICKS_READ();
    while (ai[1] || (ai[3] & 0xc0000000u))
        if (TICKS_READ() - start >= AI_LIMIT)
            return false;
    return true;
}

static void wait_count(uint32_t n)
{
    const uint32_t start = TICKS_READ();
    while (TICKS_READ() - start < n) {}
}

static void prepare(void)
{
    volatile uint32_t *const code = (void *)((TARGET - LINE_BYTES) | 0x20000000u);
    for (unsigned i = 0; i < 24; ++i)
        code[i] = 0;
    code[8 + SLOT] = 0x01400008u; /* JR $t2. */
    code[8 + SLOT + 1] = 0x34026100u | SLOT;
    for (unsigned i = 0; i < sizeof pcm / sizeof *pcm; ++i)
        pcm[i] = (i < 16 || i >= 16 + PCM_BYTES / 4) ? 0x561bd17a : 0;
    data_cache_hit_writeback(pcm, sizeof pcm);
    sync_bus();
}

static void configure_vi(unsigned window)
{
    const uint32_t mode[] = {
        CONTROL, ORIGIN, 320, 2, 0, 0x03e52239, 525, 3093, 0x0c150c15,
        0, window, 0x000e0204, 512, 1024,
    };
    vi[0] = 0;
    for (unsigned i = 1; i < 14; ++i)
        if (i != 4)
            vi[i] = mode[i];
    vi[4] = 0;
    vi[0] = CONTROL;
    sync_bus();

    for (unsigned i = 0; i < 14; ++i)
        report.config[i] = vi[i];
    /* Start each sweep with a complete field in the programmed window. */
    wait_count(TICKS_FROM_MS(45));
}

static struct reading read_reg(volatile uint32_t *reg)
{
    struct reading r;
    r.lo = TICKS_READ();
    r.value = *reg;
    r.hi = TICKS_READ();
    return r;
}

static void edge(struct sample *p, const struct reading *previous, const struct reading *current)
{
    p->anchor_lo = previous->lo;
    p->anchor_hi = current->hi;
    p->previous_line = previous->value;
    p->anchor_line = current->value;
}

static bool anchor_line(struct sample *p, unsigned anchor)
{
    const uint32_t start = TICKS_READ();
    struct reading previous = read_reg(vi + 4);
    do {
        const struct reading current = read_reg(vi + 4);
        if (beam_line(previous.value) == anchor - 2 && beam_line(current.value) == anchor) {
            edge(p, &previous, &current);
            return true;
        }
        previous = current;
    } while (TICKS_READ() - start < SEEK_LIMIT);
    return false;
}

static void demand(struct sample *p, unsigned cold)
{
    uint32_t *const target = (void *)TARGET;
    accu_ifetch_refresh_at(target, target + SLOT, cold, p);
}

static bool valid_demand(const struct sample *p)
{
    return p->tag == (0x6100 | SLOT) && p->end - p->begin > 0 && p->end - p->begin < 512;
}

static unsigned measure_empty(struct sample *p, unsigned cold, int32_t phase, bool off)
{
    if (!anchor_line(p, LINE - 2))
        return BAD_EDGE;
    p->deadline = p->anchor_hi + LINE_COUNT + phase - PRE_READ_LEAD;
    p->ri_before = *ri;
    if (!(p->ri_before & ENABLE))
        return BAD_REFRESH;

    const int32_t until = (int32_t)(p->deadline - TICKS_READ());
    if (until < 128 || until > 3500)
        return BAD_EDGE;
    if (off)
        armed_refresh = p->ri_before;
    p->pause = TICKS_READ();
    if (off) {
        *ri = armed_refresh & ~ENABLE;
        sync_bus();
    }
    /* As in the qualified pause helper, finish already-issued refresh work. */
    wait_count(TICKS_FROM_US(2));
    p->ri_in = *ri;
    const bool valid = !!(p->ri_in & ENABLE) == !off;
    if (valid)
        demand(p, cold);
    resume_refresh();
    p->resume = TICKS_READ();
    p->ri_after = *ri;
    if (!valid || !(p->ri_after & ENABLE) || p->resume - p->pause >= OFF_MAX)
        return BAD_REFRESH;

    if (!valid_demand(p) || p->length_before.value || p->length_after.value ||
        (p->ai_before | p->ai_after) & 0xc0000000u)
        return BAD_DEMAND;
    if (off) {
        /* More than 512 normal scanlines with automatic refresh enabled
         * before a new pause. The off window itself is below 128 us. */
        wait_count(TICKS_FROM_MS(45));
        ++report.recovery_count;
    }
    return 0;
}

static unsigned empty_sweep(unsigned visit, unsigned mode)
{
    const bool off = mode & 1;
    configure_vi(mode & 2 ? CLOSED_WINDOW : PASS_WINDOW);
    if (devices() || vi[0] != CONTROL || vi[9] ||
        vi[10] != (mode & 2 ? CLOSED_WINDOW : PASS_WINDOW))
        return BAD_DEVICE;

    for (unsigned i = 0; i < PHASES; ++i) {
        const unsigned n = visit & 1 ? PHASES - 1 - i : i;
        for (unsigned j = 0; j < ARMS; ++j) {
            const unsigned cold = j ^ ((n + visit) & 1);
            const unsigned failed = measure_empty(&report.rows[visit][mode][n][cold],
                                                  cold, phases[n], off);
            if (failed)
                return failed;
            ++report.completed;
        }
    }
    return devices() ? BAD_DEVICE : 0;
}

static bool audio_anchor(struct sample *p, int32_t phase)
{
    uint32_t start = TICKS_READ();
    struct reading prev_vi = read_reg(vi + 4), prev_ai = read_reg(ai + 1);
    do {
        const struct reading beam = read_reg(vi + 4);
        if (beam_line(beam.value) != beam_line(prev_vi.value))
            edge(p, &prev_vi, &beam);
        prev_vi = beam;

        const struct reading len = read_reg(ai + 1);
        if (p->anchor_hi && len.value && len.value + 8 == prev_ai.value) {
            p->prior_lo = prev_ai.lo;
            p->prior_hi = len.hi;
            p->prior_len = len.value;
            p->deadline = prev_ai.lo + (len.hi - prev_ai.lo) / 2 + AI_BEAT + phase - PRE_READ_LEAD;
            break;
        }
        prev_ai = len;
    } while (TICKS_READ() - start < 12 * AI_BEAT);

    if (!p->prior_len)
        return false;

    /* Keep the latest directly observed edge up to a short cached wait.
     * The two VI reads around demand identify any intervening transition. */
    while ((int32_t)(p->deadline - TICKS_READ()) > 160) {
        const struct reading beam = read_reg(vi + 4);
        if (beam_line(beam.value) != beam_line(prev_vi.value))
            edge(p, &prev_vi, &beam);
        prev_vi = beam;
    }
    return true;
}

/* Repeat the phase sweep with audio as another bus user. Keep the empty sweep
 * separate so refresh delays remain distinguishable from audio traffic. */
static unsigned audio_sweep(unsigned pass)
{
    configure_vi(PASS_WINDOW);
    struct sample align = {0};
    if (!anchor_line(&align, 92) || devices())
        return BAD_EDGE;
    ai[0] = report.pcmbus;
    ai[1] = PCM_BYTES;
    unsigned failed = 0;

    for (unsigned i = 0; i < AI_PHASES && !failed; ++i) {
        const unsigned n = pass & 1 ? AI_PHASES - 1 - i : i;
        for (unsigned j = 0; j < ARMS; ++j) {
            const unsigned cold = j ^ ((n + pass) & 1);
            struct sample *const p = &report.audio[pass][n][cold];
            if (!audio_anchor(p, ai_phases[n])) {
                failed = BAD_EDGE;
                break;
            }
            demand(p, cold);
            if (!valid_demand(p) || (p->ai_before & 0xc0000000u) != 0x40000000u ||
                (p->ai_after & 0xc0000000u) != 0x40000000u || !p->length_after.value ||
                (p->length_before.value - p->length_after.value) > 8) {
                failed = BAD_AI;
                break;
            }
            ++report.ai_completed;
        }
    }

    if (!wait_audio_drain())
        return failed | BAD_AI;
    ai[3] = 0;
    return failed;
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_ai_video(result))
        return;
    memset(&report, 0, sizeof report);
    report.magic = MAGIC;
    report.version = 1;
    report.tv = get_tv_type();
    report.target = TARGET;
    report.caller = (uintptr_t)accu_ifetch_refresh_count;
    report.pcmbus = PhysicalAddr(pcm + 16);
    report.off_max = OFF_MAX;
    report.initial_ri = *ri;
    report.initial_ai = ai[3];

    memcpy(report.phases, phases, sizeof phases);
    memcpy(report.ai_phases, ai_phases, sizeof ai_phases);
    if (report.tv != TV_NTSC || get_memory_size() < 0x240060) {
        report.failed = BAD_GEOMETRY;
    } else if (!(report.initial_ri & ENABLE) || ai[1] || (report.initial_ai & 0x80000000u)) {
        report.failed = BAD_DEVICE;
    } else {
        C0_WRITE_STATUS(C0_STATUS() & ~1u);
        previous_handler = register_exception_handler(fault);
        accu_on_cleanup(restore);
        ai[3] = 0;
        ai[4] = DAC_RATE;
        ai[5] = 15;
        ai[2] = 1;

        if (!wait_audio_drain()) {
            report.failed = BAD_AI;
        } else {
            ai[3] = 0;
            prepare();
            report.quiet_begin = devices();
            if (report.quiet_begin)
                report.failed = BAD_DEVICE;
            for (unsigned pass = 0; pass < PASSES && !report.failed; ++pass)
                for (unsigned i = 0; i < MODES && !report.failed; ++i)
                    report.failed = empty_sweep(pass, pass & 1 ? MODES - 1 - i : i);
            for (unsigned pass = 0; pass < PASSES && !report.failed; ++pass)
                report.failed = audio_sweep(pass);
            report.quiet_end = devices();
            if (report.quiet_end)
                report.failed |= BAD_DEVICE;
            volatile const uint32_t *const observed = UncachedAddr(pcm);
            for (unsigned i = 0; i < sizeof pcm / sizeof *pcm; ++i)
                report.pcm_errors += observed[i] != ((i < 16 || i >= 16 + PCM_BYTES / 4) ? 0x561bd17a : 0);
            if (report.pcm_errors)
                report.failed |= BAD_AI;
        }
        resume_refresh();
        ai[2] = 0;
        ai[3] = 0;
        sync_bus();
    }
    report.final_ri = *ri;

    data_cache_hit_writeback(&report, sizeof report);
    report.ready = 1;
    data_cache_hit_writeback(&report, 16);
    accu_probe_capture(ACCU_IFETCH_REFRESH, &report, sizeof report);
    accu_exact(result, report.failed, 0);
}

#include "ifetch_refresh_edge.inc"

static void select_refresh_profile(struct accu_result *result)
{
    if (accu_test_argument() == 1)
        edge_test(result);
    else
        test(result);
}

static const struct accu_parameter_range refresh_profiles[] = {
    {1, 1, 1, "Visible and data edge"},
};
static const struct accu_parameters refresh_parameters = {
    .ranges = refresh_profiles,
    .range_count = sizeof refresh_profiles / sizeof *refresh_profiles,
};
const struct accu_test_meta accu_meta_1456 = {.parameters = &refresh_parameters};

ACCU_TEST_TABLE(accu_ifetch_refresh_tests) = {
    ACCU_ON_DEMAND(ACCU_IFETCH_REFRESH, "cpu.ifetch-refresh", select_refresh_profile,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_1456),
    {0},
};
