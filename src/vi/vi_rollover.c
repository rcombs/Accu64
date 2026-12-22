#include "accu64.h"
#include "rdram_fixtures.h"
#include "contention/device_overlap.h"
#include "rdp/rdp_test.h"
#include "rdp/rdp_vi.h"
#include "refresh.h"
#include "scratch_code.h"
#include "vi_rollover_observer_layout.h"

#include <rdk.h>
#include <stddef.h>

enum {
    CONTROL, ORIGIN, WIDTH, INTR, CURRENT, BURST, V_TOTAL, H_TOTAL, LEAP,
    H_START, V_START, V_BURST, X_SCALE, Y_SCALE, VI_REGS,
    IRQ_LINE = 128, FIELDS = 3, IRQS = FIELDS + 1, ARMS = 3,
    SP_ITERATIONS = 0x200000, MI_VI = 8, HOLD_COUNT = 12000,
    FIELD_MIN = 760000, FIELD_MAX = 805000,
    NTSC_IRQ_MIN = 781750, NTSC_IRQ_MAX = 782350,
    PHASE_MIN = 180000, PHASE_MAX = 205000,
    BAD_SETUP = 1, BAD_BEAM = 2, BAD_IRQ = 4, BAD_FIELD = 8,
    BAD_CLOCK = 16, BAD_AI = 32, BAD_SP = 64, BAD_ACK = 128,
};
enum { IDLE_BEFORE, ACTIVE, IDLE_AFTER };
enum {
    MI_AI = 4, PROMOTION_LINE = 482, PROMOTION_TRIALS = 4,
    PROMOTION_ACK_PRIOR = 1200000, PROMOTION_POLL = 1470000,
    PROMOTION_ENABLE = 1490000, PROMOTION_STOP = 1550000,
    PROMOTION_PHASE_WINDOW = 12000, HANDLER_WINDOW = 2048,
};

static volatile uint32_t *const vi = (void *)0xa4400000;
static volatile uint32_t *const irq_mask = (void *)0xa430000c;
static volatile uint32_t *const audio = (void *)0xa4500000;
static const uint32_t ai_busy = 0x40000000u, ai_full = 0x80000000u;

struct beam_sample {
    uint32_t lo, hi, current, mi, after;
};
struct edge {
    struct beam_sample before, now;
};
_Static_assert(sizeof(struct beam_sample) == VI_ROLLOVER_SAMPLE_BYTES &&
               offsetof(struct beam_sample, mi) == 12 && offsetof(struct edge, now) == VI_ROLLOVER_SAMPLE_BYTES &&
               sizeof(struct edge) == VI_ROLLOVER_EDGE_BYTES, "VI rollover observer layout");
_Static_assert(VI_ROLLOVER_OBSERVER_BYTES <= ACCU_cache_pressure_code_BYTES &&
               VI_ROLLOVER_EDGE_BYTES <= ACCU_cache_pressure_live_BYTES, "VI rollover scratch capacity");
ACCU_SCRATCH_BEFORE(cache_pressure_code, cache_pressure_live);
extern const uint32_t accu_vi_rollover_observer[VI_ROLLOVER_OBSERVER_BYTES / 4];
static uint32_t field_budget, arm_budget;
struct activity {
    uint32_t lo, hi, ai_first, len, ai_last, sp, work;
};
struct vi_arm {
    uint32_t start, failed, fields, interrupts, wrapped, completed;
    struct edge launch, clock, field[FIELDS], irq[IRQS];
    struct beam_sample held, ack[IRQS];
    struct activity sound[IRQS + 1];
};
struct irq_entry {
    uint32_t count, mi, current, cause, epc, seen;
};
_Static_assert(offsetof(struct irq_entry, seen) == 20 && sizeof(struct irq_entry) == 24,
               "VI promotion IRQ assembly record");
extern const uint32_t accu_vi_promotion_irq_entry[VI_ROLLOVER_IRQ_BYTES / 4];
#define promotion_log (*(volatile struct irq_entry *)VI_ROLLOVER_IRQ_LOG)
_Static_assert(VI_ROLLOVER_EDGE_BYTES <= VI_ROLLOVER_IRQ_LOG_OFFSET &&
               VI_ROLLOVER_IRQ_LOG_OFFSET + sizeof(struct irq_entry) <= ACCU_cache_pressure_live_BYTES &&
               VI_ROLLOVER_OBSERVER_BYTES + VI_ROLLOVER_IRQ_BYTES <= ACCU_cache_pressure_code_BYTES,
               "Disjoint rollover observer and exception views");
extern void inthandler(void);
static volatile uint32_t *const exception_vector = (void *)0x80000180;
static uint32_t original_vector;
static bool own_vector;

struct promotion_trial {
    uint32_t enabled, start, failed, armed_lo, armed_hi, status, status_after, mask, mask_after;
    struct edge launch, ai, vi, next_vi;
    struct beam_sample admission, admission_ack, prior, prior_ack, gate, held, ai_ack, vi_ack, next_ack;
    struct activity before, promoted, later;
    volatile struct irq_entry handler;
};

struct vi_trial {
    uint32_t valid, cpu_status, saved_mask, mask, saved_vi[VI_REGS];
    uint32_t before_arm, active_arm;
    struct vi_arm arm[ARMS];
    unsigned promotion_count;
    uint32_t vector_before, vector_after;
    struct promotion_trial promotion[PROMOTION_TRIALS];
};
static struct vi_trial *trace;
static bool own_vi;

static void barrier(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static uint32_t line(uint32_t current)
{
    return current & 0x3feu;
}

static uint32_t vi_count(void)
{
    uint32_t count;
    __asm__ volatile("mfc0 %0,$9" : "=r"(count) :: "memory");
    return count;
}

static struct beam_sample beam(void)
{
    struct beam_sample s;
    s.lo = vi_count();
    s.current = vi[CURRENT];
    s.mi = *mi_interrupt;
    s.after = vi[CURRENT];
    s.hi = vi_count();
    return s;
}

static struct activity devices(void)
{
    struct activity a;
    a.lo = vi_count();
    a.ai_first = audio[3];
    a.len = audio[1];
    a.ai_last = audio[3];
    a.sp = *sp_status;
    a.work = accu_prior_dp_rsp_work();
    a.hi = vi_count();
    return a;
}

static void write_cpu_status(uint32_t status)
{
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(status) : "memory");
}

static void set_vector_word(uint32_t word)
{
    *exception_vector = word;
    data_cache_hit_writeback((void *)exception_vector, 8);
    inst_cache_hit_invalidate((void *)exception_vector, 8);
    barrier();
}

static uint32_t jump_word(void (*entry)(void))
{
    return 0x08000000u | (((uintptr_t)entry >> 2) & 0x03ffffffu);
}

static void restore_promotion_vector(void)
{
    if (!own_vector)
        return;
    write_cpu_status(C0_STATUS() & ~1u);
    *irq_mask = 0x555;
    set_vector_word(original_vector);
    own_vector = false;
}

static void restore_vi_rollover(void)
{
    restore_promotion_vector();
    accu_overlap_sp_restore();
    accu_overlap_ai_restore();
    if (own_vi) {
        vi[CONTROL] = 0;
        vi[CURRENT] = 0;
        for (unsigned i = 1; i < VI_REGS; ++i)
            if (i != CURRENT)
                vi[i] = trace->saved_vi[i];
        vi[CONTROL] = trace->saved_vi[CONTROL];
    }

    uint32_t command = 0;
    for (unsigned bit = 0; bit < 6; ++bit)
        command |= (trace->saved_mask & (1u << bit) ? 2u : 1u) << (2 * bit);
    *irq_mask = command;
    barrier();
}

static bool count_slot(uint32_t target, uint32_t *observed)
{
    /* This observer neither seeds Count nor uses Compare. The width allows
     * an uninterrupted CPU to catch the slot on its next natural lap. */
    const uint32_t start = vi_count();
    /* Count the opening read too. If it lands at the end of the
     * slot, the next read may already be past it and a full lap
     * would exceed the outside-slot timeout. */
    *observed = start;
    while (*observed - target >= 0x8000u) {
        if (*observed - start >= 0xffff8000u)
            return false;
        *observed = vi_count();
    }
    return true;
}

static unsigned watch(struct edge *edge, uint32_t deadline, unsigned events)
{
    struct edge *const live = (void *)ACCU_SCRATCH(cache_pressure_live);
    live->before = edge->now;
    typedef unsigned (*observer)(struct edge *, uint32_t, unsigned);
    const unsigned seen = ((observer)ACCU_SCRATCH(cache_pressure_code))(live, deadline, events);
    *edge = *live;
    return seen;
}

static bool align_field(struct edge *align)
{
    align->now = beam();
    return watch(align, align->now.hi + field_budget, VI_ROLLOVER_FIELD) != 0;
}

static int32_t lower(struct edge a, struct edge b)
{
    return (int32_t)(a.before.lo - b.now.hi);
}

static int32_t upper(struct edge a, struct edge b)
{
    return (int32_t)(a.now.hi - b.before.lo);
}

static bool within(struct edge a, struct edge b, int32_t lo, int32_t hi)
{
    return accu_timing_at_least(lower(a, b), lo) && accu_timing_at_most(upper(a, b), hi);
}

static uint32_t queued_bytes(const struct activity *a)
{
    return a->len + ((a->ai_last & ai_full) ? VI_ROLLOVER_AI_BYTES : 0);
}

static void check_activity(struct vi_arm *t, unsigned i, bool active)
{
    const struct activity *const a = &t->sound[i];
    if (!(a->ai_first & a->ai_last & ai_busy) || !a->len || a->len > VI_ROLLOVER_AI_BYTES || (a->len & 7) ||
        ((a->ai_first ^ a->ai_last) & ai_full) || (i && queued_bytes(a) >= queued_bytes(&t->sound[i - 1])))
        t->failed |= BAD_AI;
    /* Both descriptors begin queued. By the fourth interrupt the second is
     * playing, and the work witness has advanced since the first interrupt. */
    if ((i == 0 && !(a->ai_first & a->ai_last & ai_full)) ||
        (i == IRQS && ((a->ai_first | a->ai_last) & ai_full)))
        t->failed |= BAD_AI;
    if (active) {
        if ((a->sp & 15u) || !a->work || a->work > SP_ITERATIONS ||
            (i && a->work >= t->sound[i - 1].work))
            t->failed |= BAD_SP;
    } else if ((a->sp & 15u) != 1 || a->work != UINT32_MAX) {
        t->failed |= BAD_SP;
    }
}

/* With V_TOTAL 524 and empty fetch windows the two CURRENT parities
 * have different wrap-to-wrap periods, but equal line IRQ periods. */
static bool field_phase(struct edge irq, struct edge field, bool ntsc)
{
    if (!ntsc)
        return within(irq, field, PHASE_MIN, PHASE_MAX);
    return field.now.current & 1u ? within(irq, field, 188850, 189450) :
                                    within(irq, field, 190350, 190950);
}

static bool irq_period(struct edge irq, struct edge previous, bool ntsc)
{
    return within(irq, previous, ntsc ? NTSC_IRQ_MIN : FIELD_MIN, ntsc ? NTSC_IRQ_MAX : FIELD_MAX);
}

static bool arm(struct vi_arm *t, bool active, bool ntsc)
{
    accu_vi_rollover_rsp_run(false);
    if (!align_field(&t->launch) || ((t->launch.now.current & 1u) && !align_field(&t->launch)) ||
        (t->launch.now.current & 1u)) {
        t->failed = BAD_BEAM;
        return false;
    }
    vi[CURRENT] = 0;
    barrier();
    t->start = vi_count();
    accu_vi_rollover_ai_start();

    if (active)
        accu_vi_rollover_rsp_run(true);
    /* Let the active RSP publish its first DMEM decrement before reading it. */
    while (vi_count() - t->start < 512) {}
    t->sound[0] = devices();
    check_activity(t, 0, active);

    struct edge cut = {.now = beam()};
    const uint32_t deadline = t->start + arm_budget;
    while (t->fields < FIELDS || t->interrupts < IRQS) {
        const unsigned wanted = VI_ROLLOVER_LINE_IRQ |
            (t->fields < FIELDS ? VI_ROLLOVER_FIELD : 0) |
            (t->wrapped ? 0 : VI_ROLLOVER_WRAP);
        const unsigned seen = watch(&cut, deadline, wanted);
        if (!seen)
            break;

        if (seen & VI_ROLLOVER_WRAP) {
            t->clock = cut;
            t->wrapped = 1;
        }
        if (seen & VI_ROLLOVER_FIELD)
            t->field[t->fields++] = cut;
        if (!(seen & VI_ROLLOVER_LINE_IRQ))
            continue;

        const unsigned i = t->interrupts;
        if (i >= IRQS) {
            t->failed |= BAD_IRQ | BAD_BEAM;
            break;
        }
        t->irq[i] = cut;
        if (line(cut.now.current) < IRQ_LINE - 2 || line(cut.now.after) > IRQ_LINE + 2)
            t->failed |= BAD_IRQ | BAD_BEAM;
        if (i == 0) {
            while (vi_count() - cut.now.hi < HOLD_COUNT) {}
            t->held = beam();
            if (!(t->held.mi & MI_VI) || line(t->held.current) <= line(cut.now.after))
                t->failed |= BAD_ACK;
        }
        vi[CURRENT] = 0;
        barrier();
        t->ack[i] = beam();

        if (t->ack[i].mi & MI_VI)
            t->failed |= BAD_ACK;
        if (!t->wrapped && t->ack[i].hi < cut.now.hi) {
            t->clock = (struct edge){cut.now, t->ack[i]};
            t->wrapped = 1;
        }
        t->sound[i + 1] = devices();
        check_activity(t, i + 1, active);
        ++t->interrupts;
        cut.now = t->ack[i];
    }

    if (t->fields != FIELDS || t->interrupts != IRQS) {
        t->failed |= BAD_BEAM;
    } else {
        if (!field_phase(t->irq[0], t->launch, ntsc))
            t->failed |= BAD_IRQ;
        for (unsigned i = 0; i < FIELDS; ++i) {
            const struct edge previous = i ? t->field[i - 1] : t->launch;
            if (((previous.now.current ^ t->field[i].now.current) & 1u) == 0)
                t->failed |= BAD_BEAM;
            const bool odd = t->field[i].now.current & 1u;
            const int center = odd ? 783530 : 780545;
            if (!within(t->field[i], previous, ntsc ? center - 300 : FIELD_MIN,
                        ntsc ? center + 300 : FIELD_MAX) ||
                ((previous.now.current ^ t->field[i].now.current) & 1u) == 0)
                t->failed |= BAD_FIELD;
            if (!irq_period(t->irq[i + 1], t->irq[i], ntsc) ||
                !field_phase(t->irq[i + 1], t->field[i], ntsc))
                t->failed |= BAD_IRQ;
        }

        const uint32_t wrap = 0u - t->start;
        const bool surrounds_wrap = t->wrapped && t->irq[0].now.hi - t->start < wrap &&
                                    wrap < t->irq[IRQS - 1].before.lo - t->start;
        if (active ? !surrounds_wrap : t->wrapped)
            t->failed |= BAD_CLOCK;
    }
    accu_vi_rollover_rsp_run(false);
    t->completed = accu_overlap_ai_drain();
    if (!t->completed)
        t->failed |= BAD_AI;
    return t->completed && t->fields == FIELDS && t->interrupts == IRQS;
}

static void wait_promotion_offset(uint32_t start, uint32_t when)
{
    while (vi_count() - start < when) {}
}

static bool stable_audio(const struct activity *a, bool queued)
{
    const uint32_t expected = ai_busy | (queued ? ai_full : 0);
    return (a->ai_first & (ai_busy | ai_full)) == expected &&
           (a->ai_last & (ai_busy | ai_full)) == expected &&
           a->len && a->len <= VI_ROLLOVER_AI_BYTES && !(a->len & 7);
}

static bool run_promotion(struct promotion_trial *r, bool enabled, uint32_t sr)
{
    r->enabled = enabled;
    promotion_log = (struct irq_entry){0};
    void *const irq = ACCU_SCRATCH(cache_pressure_code) + VI_ROLLOVER_OBSERVER_BYTES;
    for (unsigned offset = 0; offset < VI_ROLLOVER_IRQ_BYTES; offset += 32)
        __asm__ volatile("cache 0x14,0(%0)" :: "r"((uint8_t *)irq + offset) : "memory");
    barrier();
    write_cpu_status(sr);
    *irq_mask = 0x565; /* Only AI contributes to CPU IP2. Raw MI.VI remains observable. */
    vi[INTR] = PROMOTION_LINE;
    accu_vi_rollover_rsp_run(false);
    if (!align_field(&r->launch) ||
        ((r->launch.now.current & 1u) && !align_field(&r->launch))) {
        r->failed = BAD_BEAM;
        return false;
    }

    vi[CURRENT] = 0;
    barrier();
    r->start = vi_count();
    accu_vi_rollover_ai_start();
    accu_vi_rollover_rsp_run(true);
    wait_promotion_offset(r->start, 512);
    r->admission = beam();
    audio[3] = 0;
    barrier();
    r->admission_ack = beam();

    if ((r->admission.mi & (MI_AI | MI_VI)) != MI_AI || (r->admission_ack.mi & (MI_AI | MI_VI)))
        r->failed |= BAD_ACK;

    wait_promotion_offset(r->start, PROMOTION_ACK_PRIOR);
    r->prior = beam();
    vi[CURRENT] = 0;
    barrier();
    r->prior_ack = beam();
    if ((r->prior.mi & (MI_AI | MI_VI)) != MI_VI || (r->prior_ack.mi & (MI_AI | MI_VI)))
        r->failed |= BAD_ACK;

    wait_promotion_offset(r->start, PROMOTION_POLL);
    r->before = devices();
    r->mask = *irq_mask;
    struct edge cut = {.now = beam()};
    const uint32_t gate = r->start + PROMOTION_ENABLE;
    const unsigned requested = VI_ROLLOVER_AI_IRQ | VI_ROLLOVER_LINE_IRQ;
    unsigned seen = watch(&cut, gate, requested);
    if (seen & VI_ROLLOVER_AI_IRQ)
        r->ai = cut;

    if (seen & VI_ROLLOVER_LINE_IRQ)
        r->vi = cut;
    if (seen) {
        const unsigned second = watch(&cut, gate, requested & ~seen);
        if (second & VI_ROLLOVER_AI_IRQ)
            r->ai = cut;
        if (second & VI_ROLLOVER_LINE_IRQ)
            r->vi = cut;
        seen |= second;

        if (second)
            watch(&cut, gate, 0);
    }
    r->gate = cut.now;
    r->armed_lo = vi_count();
    r->status = sr | enabled;
    write_cpu_status(r->status);
    r->armed_hi = vi_count();

    const uint32_t deadline = r->start + PROMOTION_STOP;
    while (seen != requested) {
        const unsigned next = watch(&cut, deadline, requested & ~seen);
        if (!next)
            break;
        if (next & VI_ROLLOVER_AI_IRQ)
            r->ai = cut;
        if (next & VI_ROLLOVER_LINE_IRQ)
            r->vi = cut;
        seen |= next;
    }

    if (enabled && seen == requested)
        while (!promotion_log.seen && (int32_t)(vi_count() - deadline) < 0) {}
    const bool saw_ai = (seen & VI_ROLLOVER_AI_IRQ) != 0;
    const bool saw_vi = (seen & VI_ROLLOVER_LINE_IRQ) != 0;

    r->status_after = C0_STATUS();
    write_cpu_status(sr);
    r->handler = promotion_log;
    r->held = beam();
    r->mask_after = *irq_mask;
    r->promoted = devices();
    if (!r->armed_hi || r->mask != MI_AI || (r->gate.mi & MI_AI) ||
        !saw_ai || (r->ai.before.mi & MI_AI) || !stable_audio(&r->before, true) ||
        !stable_audio(&r->promoted, false) || queued_bytes(&r->promoted) >= queued_bytes(&r->before))
        r->failed |= BAD_AI;

    if (!saw_vi || (r->vi.before.mi & MI_VI) || line(r->vi.now.current) < PROMOTION_LINE - 2 ||
        line(r->vi.now.after) > PROMOTION_LINE + 2)
        r->failed |= BAD_BEAM;
    if (!saw_vi || (r->vi.before.mi & MI_VI) || line(r->vi.now.current) < PROMOTION_LINE - 2 ||
        line(r->vi.now.after) > PROMOTION_LINE + 2 ||
        !within(r->vi, r->ai, -PROMOTION_PHASE_WINDOW, PROMOTION_PHASE_WINDOW))
        r->failed |= BAD_IRQ;
    if ((r->status_after & 1u) || r->mask_after != MI_AI ||
        (enabled ? (r->handler.seen != 1 || !(r->handler.mi & MI_AI) ||
                    (r->handler.cause & 0x47cu) != 0x400 ||
                    (int32_t)(r->handler.count - r->ai.before.lo) < 0 ||
                    (int32_t)(r->handler.count - r->ai.now.hi) > HANDLER_WINDOW) : r->handler.seen != 0))
        r->failed |= BAD_CLOCK;

    if ((r->held.mi & (MI_AI | MI_VI)) != (MI_AI | MI_VI))
        r->failed |= BAD_ACK;
    audio[3] = 0;
    barrier();
    r->ai_ack = beam();
    vi[CURRENT] = 0;
    barrier();
    r->vi_ack = beam();
    if ((r->ai_ack.mi & (MI_AI | MI_VI)) != MI_VI || (r->vi_ack.mi & (MI_AI | MI_VI)))
        r->failed |= BAD_ACK;

    if (saw_vi) {
        r->next_vi.now = r->vi_ack;
        const unsigned next = watch(&r->next_vi, r->vi.now.hi + FIELD_MAX, VI_ROLLOVER_LINE_IRQ);
        if (!next)
            r->next_vi.now.hi = 0;
        if (!r->next_vi.now.hi || ((r->next_vi.now.current ^ r->vi.now.current) & 1u) == 0)
            r->failed |= BAD_BEAM;
        if (!r->next_vi.now.hi || !irq_period(r->next_vi, r->vi, get_tv_type() == TV_NTSC) ||
            ((r->next_vi.now.current ^ r->vi.now.current) & 1u) == 0)
            r->failed |= BAD_FIELD;
    }
    r->later = devices();
    vi[CURRENT] = 0;
    barrier();
    r->next_ack = beam();

    if (r->next_ack.mi & (MI_AI | MI_VI))
        r->failed |= BAD_ACK;
    if (!stable_audio(&r->later, false) || r->later.len >= r->promoted.len)
        r->failed |= BAD_AI;
    if ((r->before.sp | r->promoted.sp | r->later.sp) & 15u ||
        !r->later.work || r->later.work >= r->promoted.work ||
        r->promoted.work >= r->before.work || r->before.work > SP_ITERATIONS)
        r->failed |= BAD_SP;

    accu_vi_rollover_rsp_run(false);
    const bool drained = accu_overlap_ai_drain();
    if (!drained)
        r->failed |= BAD_AI;
    return drained;
}

static uint32_t promotion_pair(void)
{
    original_vector = trace->vector_before = *exception_vector;
    const uint32_t sr = (C0_STATUS() & ~0xff01u) | 0x400u;
    if (original_vector != jump_word(inthandler) || exception_vector[1] || (sr & 0x400006u))
        return BAD_SETUP;
    own_vector = true;
    void *const irq = ACCU_SCRATCH(cache_pressure_code) + VI_ROLLOVER_OBSERVER_BYTES;
    accu_install_code(irq, accu_vi_promotion_irq_entry, sizeof accu_vi_promotion_irq_entry);
    set_vector_word(jump_word(irq));

    uint32_t flags = 0;
    for (unsigned i = 0; i < PROMOTION_TRIALS; ++i) {
        struct promotion_trial *const r = &trace->promotion[trace->promotion_count++];
        const bool drained = run_promotion(r, i == 1 || i == 2, sr);
        flags |= r->failed;
        if (!drained)
            break;
    }
    restore_promotion_vector();
    trace->vector_after = *exception_vector;
    return flags | (trace->vector_after != trace->vector_before ? BAD_SETUP : 0);
}

/* Count wraps during the workload. Durations use differences across the wrap,
 * since the smaller raw timestamp may be the later observation. */
void accu_vi_rollover(struct accu_result *result)
{
    static __typeof__(*trace) layout ACCU_TRACE_LAYOUT;
    trace = accu_trace_work(&layout, sizeof layout);
    *trace = (struct vi_trial){0};
    const volatile uint32_t *const pi_status = (void *)0xa4600010;
    if ((*pi_status & 3u) || (dpc[DPC_STATUS] & DPC_BUSY) || (vi[CONTROL] & 3u)) {
        accu_skip(result, 1);
        return;
    }

    const bool ntsc = get_tv_type() == TV_NTSC;
    field_budget = TICKS_FROM_MS(24);
    arm_budget = TICKS_FROM_MS(62);
    accu_install_code(ACCU_SCRATCH(cache_pressure_code), accu_vi_rollover_observer,
                      sizeof accu_vi_rollover_observer);
    /* Allow two fields for even parity plus the complete AI drain. */
    if (!count_slot(0xff900000u, &trace->before_arm)) {
        accu_exact(result, BAD_CLOCK, 0);
        return;
    }
    trace->saved_mask = *irq_mask;
    own_vi = false;
    if (!accu_vi_rollover_ai_claim(result) || !accu_overlap_sp_claim(result))
        return;
    accu_on_cleanup(restore_vi_rollover);

    if (!accu_vi_rollover_rsp_prepare(SP_ITERATIONS)) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }
    const uint32_t sr = C0_STATUS() & ~1u;
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr) : "memory");
    trace->cpu_status = C0_STATUS();
    *irq_mask = 0x595; /* Set VI and clear every other MI mask. */
    barrier();
    trace->mask = *irq_mask;
    for (unsigned i = 0; i < VI_REGS; ++i)
        trace->saved_vi[i] = vi[i];
    own_vi = true;
    const uint32_t mode[VI_REGS] = {
        0, 0, 64, IRQ_LINE, 0, 0x03e52239, 524, 3093, 0x0c150c15, 0, 0, 0x000e0204, 0x200, 0x400,
    };
    for (unsigned i = 1; i < VI_REGS; ++i)
        vi[i] = mode[i];
    vi[CONTROL] = 0x42; /* Serrate and keep both fetch windows empty. */
    barrier();
    if ((trace->cpu_status & 1u) || trace->mask != MI_VI) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }

    uint32_t flags = 0;
    for (unsigned i = 0; i < ARMS; ++i) {
        if (i == ACTIVE && !count_slot(0xffe40000u, &trace->active_arm)) {
            flags |= BAD_CLOCK << 8;
            break;
        }
        ++trace->valid;
        const bool complete = arm(&trace->arm[i], i == ACTIVE, ntsc);
        flags |= trace->arm[i].failed << (8 * i);

        if (!complete)
            break;
    }
    /* The even launch makes each pair the same parity. Compare the
     * complete signed brackets, including all four poll apertures. */
    if (!flags && ntsc) {
        const struct vi_arm *live = &trace->arm[ACTIVE];
        for (unsigned i = IDLE_BEFORE; i <= IDLE_AFTER; i += IDLE_AFTER) {
            const struct vi_arm *idle = &trace->arm[i];
            for (unsigned j = 0; j < FIELDS; ++j) {
                const struct edge a = j ? live->field[j - 1] : live->launch;
                const struct edge b = j ? idle->field[j - 1] : idle->launch;
                if (!accu_timing_at_least(lower(live->field[j], a) - upper(idle->field[j], b), -320) ||
                    !accu_timing_at_most(upper(live->field[j], a) - lower(idle->field[j], b), 320))
                    flags |= BAD_FIELD << (8 * ACTIVE);
                if (!accu_timing_at_least(lower(live->irq[j + 1], live->irq[j]) -
                                          upper(idle->irq[j + 1], idle->irq[j]), -320) ||
                    !accu_timing_at_most(upper(live->irq[j + 1], live->irq[j]) -
                                         lower(idle->irq[j + 1], idle->irq[j]), 320))
                    flags |= BAD_IRQ << (8 * ACTIVE);
            }
        }
    }
    /* Cadence and delivery have independent results once the prior
     * descriptors have drained and the RSP is halted. */
    if (trace->valid && trace->arm[trace->valid - 1].completed)
        flags |= promotion_pair() << 24;
    accu_exact_scored(result, flags, (BAD_IRQ | BAD_FIELD) * UINT32_C(0x01010101));
}

static void emit_point(struct text_chunk *chunk, rdp_vi_text_line emit, unsigned arm, const char *kind,
                       unsigned n, unsigned side, const struct beam_sample *s)
{
    emit(chunk, "ACCU64/1 VIROLLPOINT %u %s %u %u %08lx %08lx %03lx %02lx %03lx\n",
         arm, kind, n, side, s->lo, s->hi, s->current, s->mi, s->after);
}

static void emit_edge(struct text_chunk *chunk, rdp_vi_text_line emit, unsigned arm,
                      const char *kind, unsigned n, const struct edge *e)
{
    emit_point(chunk, emit, arm, kind, n, 0, &e->before);
    emit_point(chunk, emit, arm, kind, n, 1, &e->now);
}

static void emit_promotion_point(struct text_chunk *chunk, rdp_vi_text_line emit,
                                 unsigned arm, unsigned event, unsigned side, const struct beam_sample *s)
{
    emit(chunk, "ACCU64/1 VIPROMPOINT %u %u %u %08lx %08lx %03lx %02lx %03lx\n",
         arm, event, side, s->lo, s->hi, s->current, s->mi, s->after);
}

static void emit_promotion(struct text_chunk *chunk, rdp_vi_text_line emit)
{
    emit(chunk, "ACCU64/1 VIPROMVECTOR %08lx %08lx\n", trace->vector_before, trace->vector_after);
    for (unsigned i = 0; i < trace->promotion_count; ++i) {
        const struct promotion_trial *const r = &trace->promotion[i];
        emit(chunk, "ACCU64/1 VIPROM %u %lu %08lx %02lx %08lx %08lx %08lx %08lx %02lx %02lx\n",
             i, r->enabled, r->start, r->failed, r->armed_lo, r->armed_hi, r->status, r->status_after,
             r->mask, r->mask_after);
        const struct edge *const edges[] = {&r->launch, &r->ai, &r->vi, &r->next_vi};

        for (unsigned j = 0; j < sizeof edges / sizeof *edges; ++j) {
            emit_promotion_point(chunk, emit, i, j, 0, &edges[j]->before);
            emit_promotion_point(chunk, emit, i, j, 1, &edges[j]->now);
        }
        const struct beam_sample *const points[] = {
            &r->admission, &r->admission_ack, &r->prior, &r->prior_ack, &r->gate,
            &r->held, &r->ai_ack, &r->vi_ack, &r->next_ack,
        };
        for (unsigned j = 0; j < sizeof points / sizeof *points; ++j)
            emit_promotion_point(chunk, emit, i, 4 + j, 0, points[j]);

        const struct activity *const work[] = {&r->before, &r->promoted, &r->later};
        for (unsigned j = 0; j < sizeof work / sizeof *work; ++j) {
            const struct activity *const a = work[j];
            emit(chunk, "ACCU64/1 VIPROMWORK %u %u %08lx %08lx %08lx %lu %08lx %08lx %08lx\n",
                 i, j, a->lo, a->hi, a->ai_first, a->len, a->ai_last, a->sp, a->work);
        }
        const volatile struct irq_entry *const h = &r->handler;
        emit(chunk, "ACCU64/1 VIPROMHANDLER %u %lu %08lx %02lx %03lx %08lx %08lx\n",
             i, h->seen, h->count, h->mi, h->current, h->cause, h->epc);

        if (r->ai.now.hi && r->vi.now.hi) {
            emit(chunk, "ACCU64/1 VIPROMDELTA %u %+ld %+ld %+ld %+ld\n", i,
                 lower(r->vi, r->ai), upper(r->vi, r->ai),
                 (int32_t)(h->seen ? h->count - r->ai.now.hi : 0),
                 (int32_t)(h->seen ? h->count - r->ai.before.lo : 0));
        }
    }
}

void accu_vi_rollover_emit(struct text_chunk *chunk, rdp_vi_text_line emit)
{
    if (!trace || !trace->valid)
        return;
    emit(chunk, "ACCU64/1 VIROLL %08lx %02lx %08lx %08lx\n",
         trace->cpu_status, trace->mask, trace->before_arm, trace->active_arm);
    for (unsigned i = 0; i < trace->valid; ++i) {
        const struct vi_arm *const t = &trace->arm[i];
        emit(chunk, "ACCU64/1 VIROLLARM %u %08lx %lx %lu %lu %lu %lu\n",
             i, t->start, t->failed, t->fields, t->interrupts, t->wrapped, t->completed);
        emit_edge(chunk, emit, i, "launch", 0, &t->launch);

        if (t->wrapped)
            emit_edge(chunk, emit, i, "count", 0, &t->clock);
        for (unsigned j = 0; j < t->fields; ++j) {
            const struct edge *const prev = j ? &t->field[j - 1] : &t->launch;
            emit_edge(chunk, emit, i, "field", j, &t->field[j]);
            emit(chunk, "ACCU64/1 VIROLLPERIOD %u field %u %+ld %+ld\n",
                 i, j, lower(t->field[j], *prev), upper(t->field[j], *prev));
        }
        for (unsigned j = 0; j < t->interrupts; ++j) {
            emit_edge(chunk, emit, i, "irq", j, &t->irq[j]);
            emit_point(chunk, emit, i, "ack", j, 0, &t->ack[j]);
            if (j) {
                emit(chunk, "ACCU64/1 VIROLLPERIOD %u irq %u %+ld %+ld\n",
                     i, j, lower(t->irq[j], t->irq[j - 1]), upper(t->irq[j], t->irq[j - 1]));
            }
        }

        for (unsigned j = 0; j < t->interrupts && (j == 0 || j <= t->fields); ++j) {
            const struct edge *const field = j ? &t->field[j - 1] : &t->launch;
            emit(chunk, "ACCU64/1 VIROLLPERIOD %u phase %u %+ld %+ld\n",
                 i, j, lower(t->irq[j], *field), upper(t->irq[j], *field));
        }
        if (t->interrupts)
            emit_point(chunk, emit, i, "held", 0, 0, &t->held);
        for (unsigned j = 0; j <= t->interrupts; ++j) {
            const struct activity *const a = &t->sound[j];
            emit(chunk, "ACCU64/1 VIROLLWORK %u %u %08lx %08lx %08lx %lu %08lx %08lx %08lx\n",
                 i, j, a->lo, a->hi, a->ai_first, a->len, a->ai_last, a->sp, a->work);
        }
    }
    emit_promotion(chunk, emit);

    if (trace->valid != ARMS)
        return;
    const struct vi_arm *const live = &trace->arm[ACTIVE];
    for (unsigned i = IDLE_BEFORE; i <= IDLE_AFTER; i += IDLE_AFTER) {
        const struct vi_arm *const idle = &trace->arm[i];
        for (unsigned j = 0; j < live->fields && j < idle->fields; ++j) {
            const struct edge a = j ? live->field[j - 1] : live->launch;
            const struct edge b = j ? idle->field[j - 1] : idle->launch;
            emit(chunk, "ACCU64/1 VIROLLDELTA %u field %u %+ld %+ld\n", i, j,
                 lower(live->field[j], a) - upper(idle->field[j], b),
                 upper(live->field[j], a) - lower(idle->field[j], b));
        }

        for (unsigned j = 1; j < live->interrupts && j < idle->interrupts; ++j)
            emit(chunk, "ACCU64/1 VIROLLDELTA %u irq %u %+ld %+ld\n", i, j,
                 lower(live->irq[j], live->irq[j - 1]) - upper(idle->irq[j], idle->irq[j - 1]),
                 upper(live->irq[j], live->irq[j - 1]) - lower(idle->irq[j], idle->irq[j - 1]));
    }
}
