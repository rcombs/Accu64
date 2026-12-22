#include "test_policy.h"
#include "probe_devices.h"
#include "probe_capture.h"
#include "memory/memory_map.h"
#include "contention/device_overlap.h"
#include "rdp/rdp_test.h"
#include "rdp/rdp_vi.h"
#include "scratch_code.h"
#include "rdram_fixtures.h"

#include <rdk.h>
#include <stdint.h>

enum {
    MAGIC = 0x41465031,
    VISITS = 2,
    ORDERS = 2,
    MODES = 2,
    DESCRIPTORS = 3,
    RETRACES = 5,
    DACRATE = 1520,
    PRECISION = 22,
    PHASE_GAP = 65536,
    SECOND_GAP = 4096,
    REPLENISH_DELAY = 180224,
    STATE_CADENCE = 2048,
    LIMIT = 5000000,
    PCM_MAX = 2240,
    PCM_STRIDE = 8192,
    VI_MODE = 0x13016,
    VI_REGS = 14,
    BAD_REGION = 1,
    BAD_DEVICE = 2,
    BAD_AUDIO = 4,
    BAD_BEAM = 8,
    BAD_QUEUE = 16,
    BAD_IRQ = 32,
    BAD_TIMEOUT = 64,
    BAD_GUARD = 128,
    BAD_PHASE = 256,
    BAD_PHASE_TIME = 512,
};
enum { AI_ADDR, AI_LEN, AI_CONTROL, AI_STATUS, AI_RATE, AI_BITRATE };
enum { VI_CONTROL, VI_ORIGIN_INDEX, VI_WIDTH_INDEX, VI_INTR, VI_CURRENT };
enum { SP, DP, PI, SI, DEVICES };
#define BUSY UINT32_C(0x40000000)
#define FULL UINT32_C(0x80000000)
#define MI_AI UINT32_C(0x04)
#define MI_VI UINT32_C(0x08)
#define GUARD UINT32_C(0x8843b5ed)

static volatile uint32_t *const ai = (void *)0xa4500000u;
static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const mi = (void *)0xa4300008u;

static const unsigned lengths[DESCRIPTORS] = {2112, 2176, 2240};
/* Each descriptor starts on a separate 8 KiB boundary. The first guard
 * leaves that alignment intact, and the tail guard follows its own LEN. */
#define pcm (*(uint32_t (*)[DESCRIPTORS + 1][PCM_STRIDE / 4])ACCU_SCRATCH(ai_pcm))
_Static_assert((ACCU_SCRATCH_BASE + ACCU_ai_pcm_OFFSET) % PCM_STRIDE == 0, "AI descriptor alignment");
_Static_assert(sizeof pcm <= ACCU_ai_pcm_BYTES, "AI descriptor capacity");

struct bracket { uint32_t lo, hi; };
struct reading {
    struct bracket count;
    uint32_t status, length, confirmed, beam, mi;
};
struct offer {
    struct bracket count;
    uint32_t due, address, length;
    struct reading before, after;
};
struct audio_irq {
    struct bracket edge;
    struct reading prior, service;
    struct bracket ack;
    uint32_t mi_after;
};
struct retrace {
    struct bracket edge;
    struct reading sample;
    struct bracket ack;
    uint32_t mi_after;
};
struct trial {
    uint32_t failed, offers, irqs, retraces, epoch;
    struct bracket anchor[2];
    uint32_t field;
    uint32_t before[DEVICES], after[DEVICES];
    struct reading drain;
    struct offer offered[DESCRIPTORS];
    struct audio_irq audio[DESCRIPTORS];
    struct retrace fields[RETRACES];
    struct bracket refill;
    uint32_t prior_len, next_len;
};
_Static_assert(sizeof(struct trial) == 812, "Trial packet layout");

struct ai_fifo_report {
    uint32_t magic, version, ready, failed, tv, attempted, complete, dacrate, precision,
             phase_gap, replenish_delay, guard_errors;
    struct reading inherited, final;
    uint32_t vi[VI_REGS], sources[DESCRIPTORS];
    struct trial trials[VISITS][ORDERS][MODES];
};
#define report (*(struct ai_fifo_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report <= ACCU_probe_packet_BYTES, "Probe packet scratch capacity");
_Static_assert(sizeof report == 6668, "USB packet layout");

static void sync_bus(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static struct reading sample(uint32_t epoch)
{
    struct reading s;
    s.count.lo = TICKS_READ() - epoch;
    s.status = ai[AI_STATUS];
    s.length = ai[AI_LEN];
    s.confirmed = ai[AI_STATUS];
    s.beam = vi[VI_CURRENT];
    s.mi = *mi;
    s.count.hi = TICKS_READ() - epoch;
    return s;
}

static bool idle(const struct reading *s)
{
    return !((s->status | s->confirmed) & (BUSY | FULL)) && !s->length;
}

static void devices(uint32_t state[DEVICES])
{
    static volatile const uint32_t *const registers[DEVICES] = {
        (void *)0xa4040010u, (void *)0xa410000cu, (void *)0xa4600010u, (void *)0xa4800018u,
    };
    for (unsigned i = 0; i < DEVICES; ++i)
        state[i] = *registers[i];
}

static bool quiet(const uint32_t state[DEVICES])
{
    return (state[SP] & 0xd) == 1 && !(state[DP] & 0x742) &&
           !((state[PI] | state[SI]) & 3);
}

static bool drain_audio(void)
{
    const uint32_t start = TICKS_READ();
    uint32_t idle_since = start;
    do {
        const struct reading s = sample(0);
        if (!idle(&s))
            idle_since = s.count.hi;
        else if (s.count.hi - idle_since >= TICKS_FROM_MS(1))
            return true;
    } while (TICKS_READ() - start < TICKS_FROM_MS(100));
    return false;
}

static bool wait_blank(void)
{
    const uint32_t start = TICKS_READ();
    do {
        if ((vi[VI_CURRENT] & 0x3fe) == 2)
            return true;
    } while (TICKS_READ() - start < TICKS_FROM_MS(40));
    return false;
}

static bool configure_video(uint32_t registers[VI_REGS])
{
    // Keep the NTSC beam running without framebuffer or vertical fetch.
    const uint32_t mode[VI_REGS] = {
        VI_MODE, 0, 320, 2, 0, 0x03e52239, 525, 3093, 0x0c150c15,
        0, 0x03ff0000, 0x000e0204, 512, 1024,
    };
    if ((vi[VI_CONTROL] & 3) && vi[9] && !wait_blank())
        return false;
    vi[VI_CONTROL] = 0;

    for (unsigned i = 1; i < VI_REGS; ++i)
        vi[i] = mode[i];
    vi[VI_CONTROL] = mode[VI_CONTROL];
    sync_bus();
    for (unsigned i = 0; i < VI_REGS; ++i)
        registers[i] = vi[i];
    return true;
}

static struct bracket ack(volatile uint32_t *reg, uint32_t epoch)
{
    struct bracket b;
    b.lo = TICKS_READ() - epoch;
    *reg = 0;
    sync_bus();
    b.hi = TICKS_READ() - epoch;
    return b;
}

static bool wait_anchor(struct bracket *edge)
{
    const uint32_t start = TICKS_READ();
    uint32_t clear = start;
    do {
        const uint32_t before = TICKS_READ();
        if (*mi & MI_VI) {
            *edge = (struct bracket){clear, TICKS_READ()};
            (void)ack(&vi[VI_CURRENT], 0);
            return !(*mi & MI_VI);
        }
        clear = before;
    } while (TICKS_READ() - start < TICKS_FROM_MS(40));
    return false;
}

static void prepare_pcm(void)
{
    memset(pcm, 0, sizeof pcm);
    for (unsigned i = 0; i < DESCRIPTORS; ++i) {
        pcm[i][PCM_STRIDE / 4 - 1] = GUARD;
        pcm[i + 1][lengths[i] / 4] = GUARD;
        report.sources[i] = PhysicalAddr(pcm[i + 1]);
    }
    data_cache_hit_writeback(pcm, sizeof pcm);
    sync_bus();
}

static unsigned pcm_errors(void)
{
    const volatile uint32_t (*observed)[PCM_STRIDE / 4] = UncachedAddr(pcm);
    unsigned errors = 0;
    for (unsigned i = 0; i < DESCRIPTORS; ++i) {
        errors += observed[i][PCM_STRIDE / 4 - 1] != GUARD;
        errors += observed[i + 1][lengths[i] / 4] != GUARD;
        for (unsigned j = 0; j < lengths[i] / 4; ++j)
            errors += observed[i + 1][j] != 0;
    }
    return errors;
}

static bool submit(struct trial *t, unsigned slot, uint32_t due)
{
    struct offer *const o = &t->offered[t->offers];
    o->due = due;
    o->address = report.sources[slot];
    o->length = lengths[slot];
    const struct reading before = sample(t->epoch);
    const uint32_t flags = before.status & (BUSY | FULL);
    if (flags != (t->offers ? BUSY : 0) ||
        flags != (before.confirmed & (BUSY | FULL)) ||
        (t->offers && !before.length) || (before.mi & MI_AI)) {
        o->before = before;
        return false;
    }

    ai[AI_ADDR] = o->address;
    sync_bus();
    const uint32_t lo = TICKS_READ() - t->epoch;
    ai[AI_LEN] = o->length;
    sync_bus();
    const uint32_t hi = TICKS_READ() - t->epoch;
    const struct reading after = sample(t->epoch);
    o->count = (struct bracket){lo, hi};
    o->before = before;
    o->after = after;
    ++t->offers;
    return true;
}

static bool capture_irq(struct trial *t, struct bracket edge, const struct reading *prior)
{
    if (t->irqs >= t->offers)
        return false;
    const struct reading service = sample(t->epoch);
    const struct bracket acknowledged = ack(&ai[AI_STATUS], t->epoch);
    const uint32_t mi_after = *mi;
    struct audio_irq *const event = &t->audio[t->irqs++];
    event->edge = edge;
    event->prior = *prior;
    event->service = service;
    event->ack = acknowledged;
    event->mi_after = mi_after;
    return (service.mi & MI_AI) && !(mi_after & MI_AI);
}

static bool capture_retrace(struct trial *t, struct bracket edge)
{
    const struct reading retrace = sample(t->epoch);
    const struct bracket acknowledged = ack(&vi[VI_CURRENT], t->epoch);
    const uint32_t mi_after = *mi;
    struct retrace *const field = &t->fields[t->retraces++];
    field->edge = edge;
    field->sample = retrace;
    field->ack = acknowledged;
    field->mi_after = mi_after;
    return (retrace.mi & MI_VI) && !(mi_after & MI_VI);
}

/* The second descriptor is queued at +4096. Resolve the fifth
 * eight-byte decrement before the next retrace or promotion. Keep
 * the poll and the last negative stamp in registers until it lands. */
static bool anchor_refill(struct trial *t)
{
    const uint32_t epoch = t->epoch;
    const uint32_t target = t->offered[0].length - 40;
    const uint32_t deadline = t->offered[0].count.hi + 14000;
    uint32_t lo = 0, previous = 0;
    for (;;) {
        uint32_t before, length, after;
        __asm__ volatile("mfc0 %0,$9; lw %1,0(%3); mfc0 %2,$9"
                         : "=&r"(before), "=&r"(length), "=r"(after) : "r"(&ai[AI_LEN]) : "memory");

        if (length <= target || after - epoch >= deadline) {
            t->refill = (struct bracket){lo - epoch, after - epoch};
            t->prior_len = previous;
            t->next_len = length;
            return previous == target + 8 && length == target && after - epoch < deadline;
        }
        previous = length;
        lo = before;
    }
}

static unsigned observe(struct trial *t, bool reverse, bool late)
{
    const uint32_t first = late ? t->field + PHASE_GAP : t->field - PHASE_GAP;
    uint32_t ai_clear = 0, vi_clear = 0, refresh_state = 0;
    struct reading prior = sample(t->epoch);
    while (t->retraces < RETRACES) {
        const uint32_t before = TICKS_READ() - t->epoch;
        const uint32_t pending = *mi;
        const uint32_t after = TICKS_READ() - t->epoch;

        if (after > LIMIT)
            return BAD_TIMEOUT;
        if (!(pending & MI_VI))
            vi_clear = before;
        if (!(pending & MI_AI))
            ai_clear = before;

        /* If both bits are visible in one poll, sample the retrace first
         * and retain both apertures so overlap is still distinguishable. */
        if ((pending & MI_VI) && !capture_retrace(t, (struct bracket){vi_clear, after}))
            return BAD_BEAM;
        if ((pending & MI_AI) &&
            !capture_irq(t, (struct bracket){ai_clear, after}, &prior))
            return BAD_IRQ;

        if (t->offers < DESCRIPTORS) {
            uint32_t due = first + t->offers * SECOND_GAP;
            if (t->offers == 2)
                due = t->retraces >= 2 ? t->fields[1].edge.hi + REPLENISH_DELAY : LIMIT;
            if (after >= due) {
                const unsigned slot = reverse ? DESCRIPTORS - 1 - t->offers : t->offers;
                if (!submit(t, slot, due) || (t->offers == 2 && !anchor_refill(t)))
                    return BAD_QUEUE;
            }
        }

        if (after >= refresh_state) {
            const struct reading s = sample(t->epoch);
            refresh_state = s.count.hi + STATE_CADENCE;
            if (!(s.mi & MI_AI))
                prior = s;
            if (t->irqs == DESCRIPTORS && !t->drain.count.hi && idle(&s))
                t->drain = s;
        }
    }
    return t->offers == DESCRIPTORS && t->irqs == DESCRIPTORS && t->drain.count.hi ?
           0 : BAD_TIMEOUT;
}

static unsigned measure(struct trial *t, bool reverse, bool late)
{
    const struct reading start = sample(0);
    devices(t->before);
    if (!quiet(t->before) || !idle(&start) || (start.mi & MI_AI))
        return BAD_DEVICE;
    vi[VI_CURRENT] = 0;
    sync_bus();
    if (!wait_anchor(&t->anchor[0]) || !wait_anchor(&t->anchor[1]))
        return BAD_BEAM;
    t->epoch = t->anchor[1].hi;
    t->field = t->epoch - t->anchor[0].hi;

    if (t->field < 760000 || t->field > 805000)
        return BAD_BEAM;

    const unsigned failure = observe(t, reverse, late);
    devices(t->after);
    return failure | (quiet(t->after) ? 0 : BAD_DEVICE);
}

static bool ordered(struct bracket event, struct bracket reference, bool late)
{
    return late ? event.lo > reference.hi : event.hi < reference.lo;
}

static bool fifo_matches(const struct reading *s, uint32_t flags)
{
    return (s->status & (BUSY | FULL)) == flags && (s->confirmed & (BUSY | FULL)) == flags &&
           !!s->length == !!flags && !(s->length & 7) && s->length <= PCM_MAX;
}

static unsigned phase_score(const struct trial *t, bool reverse, bool late)
{
    const uint32_t first = late ? t->field + PHASE_GAP : t->field - PHASE_GAP;
    const uint32_t due[] = {first, first + SECOND_GAP, t->fields[1].edge.hi + REPLENISH_DELAY};
    const uint32_t early_flags[] = {BUSY | FULL, BUSY, BUSY, 0, 0};
    const uint32_t late_flags[] = {0, BUSY | FULL, BUSY | FULL, BUSY, 0};
    const uint32_t *const flags = late ? late_flags : early_flags;
    if (t->offers != DESCRIPTORS || t->irqs != DESCRIPTORS || t->retraces != RETRACES ||
        !idle(&t->drain))
        return BAD_PHASE;

    for (unsigned i = 0; i < DESCRIPTORS; ++i) {
        const unsigned slot = reverse ? DESCRIPTORS - 1 - i : i;
        const struct offer *o = &t->offered[i];
        if (o->due != due[i] || o->length != lengths[slot] || o->address != report.sources[slot] ||
            o->count.lo < due[i] || o->count.hi < o->count.lo || o->count.hi > due[i] + 1024 ||
            !fifo_matches(&o->after, BUSY | (i ? FULL : 0)) ||
            (i < 2 && !ordered(o->count, t->fields[0].edge, late)))
            return BAD_PHASE;
    }

    for (unsigned i = 0; i < RETRACES; ++i) {
        const struct retrace *field = &t->fields[i];
        if ((field->sample.beam & 0x3fe) != 2 || !fifo_matches(&field->sample, flags[i]))
            return BAD_PHASE;
        if (i < DESCRIPTORS) {
            const struct audio_irq *irq = &t->audio[i];
            if (!ordered(irq->edge, field->sample.count, late) ||
                !ordered(irq->service.count, field->sample.count, late) ||
                !ordered(irq->ack, field->sample.count, late))
                return BAD_PHASE;
        }
    }

    unsigned failed = 0;
    for (unsigned i = 1; i < RETRACES; ++i) {
        if (!accu_timing_at_least((int32_t)(t->fields[i].edge.lo - t->fields[i - 1].edge.hi), 783300) ||
            !accu_timing_at_most((int32_t)(t->fields[i].edge.hi - t->fields[i - 1].edge.lo), 783775))
            failed |= BAD_PHASE_TIME;
    }
    const struct bracket first_irq = t->audio[0].edge, promotion = t->audio[1].edge;
    if (!accu_timing_at_least((int32_t)(promotion.lo - first_irq.hi), reverse ? 812000 : 765000) ||
        !accu_timing_at_most((int32_t)(promotion.hi - first_irq.lo), reverse ? 816500 : 770000))
        failed |= BAD_PHASE_TIME;
    /* #413 gives 2931 Count per eight bytes. The fifth beat removes
     * the unknown initial DAC alignment from the remaining duration. */
    const int remaining = (t->offered[0].length - 40) / 8 * 2931;
    if (!accu_timing_at_least((int32_t)(promotion.lo - t->refill.hi), remaining - 128) ||
        !accu_timing_at_most((int32_t)(promotion.hi - t->refill.lo), remaining + 128) ||
        !accu_timing_at_least((int32_t)(t->audio[2].edge.lo - promotion.hi), 797100) ||
        !accu_timing_at_most((int32_t)(t->audio[2].edge.hi - promotion.lo), 797380))
        failed |= BAD_PHASE_TIME;
    return failed;
}

#include "ai_graphics_promotion.inc"
#include "ai_idle_refill.inc"
#include "ai_address_carry.inc"
#include "ai_restart_train.inc"
#include "ai_opening.inc"

/* A retrace can fall on either side of descriptor promotion. Keep the length,
 * FIFO flags and interrupt samples together so phase_score can check their order.
 * Explicit parameters select separate workloads below. */
static void fifo_phase(struct accu_result *result)
{
    if (accu_test_argument() == ACCU_AI_GRAPHICS_SCOPE) {
        graphics_promotion(result);
        return;
    }
    const unsigned scope = accu_test_argument();
    if (scope == ACCU_AI_RESTART_TRAIN_SCOPE) {
        ai_restart_train(result);
        return;
    }

    if (scope == ACCU_AI_ADDRESS_CARRY_SCOPE) {
        ai_address_carry(result);
        return;
    }
    if (scope == ACCU_AI_IDLE_REFILL_SCOPE || scope == ACCU_AI_IDLE_REFILL_SCAN_SCOPE) {
        measure_idle_refill(result, scope == ACCU_AI_IDLE_REFILL_SCAN_SCOPE);
        return;
    }
    if (scope == AOC_SCOPE || scope == AOC_REVERSE) {
        ai_opening(result, scope);
        return;
    }

    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_ai_video(result))
        return;
    memset(&report, 0, sizeof report);
    report.magic = MAGIC;
    report.version = 2;
    report.tv = get_tv_type();
    report.dacrate = DACRATE;
    report.precision = PRECISION;
    report.phase_gap = PHASE_GAP;
    report.replenish_delay = REPLENISH_DELAY;

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    report.inherited = sample(0);
    uint32_t state[DEVICES];
    devices(state);

    if (!quiet(state) || report.inherited.length ||
               (report.inherited.status | report.inherited.confirmed) & FULL) {
        report.failed = BAD_DEVICE;
    } else {
        ai[AI_RATE] = DACRATE;
        ai[AI_BITRATE] = PRECISION;
        ai[AI_CONTROL] = 1;
        if (!drain_audio()) {
            report.failed = BAD_AUDIO;
        } else if (!configure_video(report.vi)) {
            report.failed = BAD_BEAM;
        } else {
            (void)ack(&ai[AI_STATUS], 0);
            prepare_pcm();
            for (unsigned visit = 0; visit < VISITS && !report.failed; ++visit)
                for (unsigned i = 0; i < ORDERS && !report.failed; ++i)
                    for (unsigned j = 0; j < MODES && !report.failed; ++j) {
                        const unsigned order = i ^ visit, phase = j ^ (order ^ visit);
                        struct trial *const t = &report.trials[visit][order][phase];
                        ++report.attempted;
                        t->failed = measure(t, order, phase);
                        report.failed |= t->failed;
                        if (!t->failed)
                            ++report.complete;
                    }
            report.guard_errors = pcm_errors();
            if (report.guard_errors)
                report.failed |= BAD_GUARD;
        }

        if (!drain_audio())
            report.failed |= BAD_AUDIO;
        ai[AI_CONTROL] = 0;
        (void)ack(&ai[AI_STATUS], 0);
    }
    report.final = sample(0);
    if (!report.failed) {
        for (unsigned visit = 0; visit < VISITS; ++visit)
            for (unsigned order = 0; order < ORDERS; ++order)
                for (unsigned phase = 0; phase < MODES; ++phase)
                    report.failed |= phase_score(&report.trials[visit][order][phase], order, phase);
    }
    report.ready = 1;

    data_cache_hit_writeback(&report, sizeof report);
    accu_probe_capture(ACCU_AI_FIFO_PHASE, &report, sizeof report);
    accu_exact_scored(result, report.failed, BAD_PHASE_TIME);
}

static const struct accu_parameter_range ranges_1402[] = {
    {0x1, 0x5, 1, "AI scope"},
    {AOC_SCOPE, AOC_REVERSE, 1, "Opening AI request versus a CPU load (forward/reverse first)"},
};

static const struct accu_parameters parameters_1402 = {
    .ranges = ranges_1402,
    .range_count = sizeof ranges_1402 / sizeof *ranges_1402
};

const struct accu_test_meta accu_meta_1402 = {
    .parameters = &parameters_1402
};

ACCU_TEST_TABLE(accu_ai_fifo_phase_tests) = {
    {ACCU_AI_FIFO_PHASE, "ai.fifo-retrace-phase", fifo_phase, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_1402},
    {0},
};
