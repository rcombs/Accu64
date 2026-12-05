#include "accu64.h"
#include "device_overlap.h"
#include "rdp_test.h"
#include "rdp_vi.h"
#include "refresh.h"

#include <libdragon.h>
#include <stdlib.h>

enum {
    CONTROL, ORIGIN, WIDTH, INTR, CURRENT, BURST, V_TOTAL, H_TOTAL, LEAP,
    H_START, V_START, V_BURST, X_SCALE, Y_SCALE, VI_REGS,
    IRQ_LINE = 128, FIELDS = 3, IRQS = FIELDS + 1, ARMS = 3,
    SP_ITERATIONS = 0x200000, MI_VI = 8, HOLD_COUNT = 12000,
    FIELD_MIN = 760000, FIELD_MAX = 805000,
    PHASE_MIN = 180000, PHASE_MAX = 205000,
    BAD_SETUP = 1, BAD_BEAM = 2, BAD_IRQ = 4, BAD_FIELD = 8,
    BAD_CLOCK = 16, BAD_AI = 32, BAD_SP = 64, BAD_ACK = 128,
};
enum { IDLE_BEFORE, ACTIVE, IDLE_AFTER };

static volatile uint32_t *const vi = (void *)0xa4400000;
static volatile uint32_t *const irq_mask = (void *)0xa430000c;
static volatile const uint32_t *const audio = (void *)0xa4500000;
static const uint32_t ai_busy = 0x40000000u, ai_full = 0x80000000u;

struct beam_sample {
    uint32_t lo, hi, current, mi, after;
};
struct edge {
    struct beam_sample before, now;
};
struct activity {
    uint32_t lo, hi, ai_first, len, ai_last, sp, work;
};
struct vi_arm {
    uint32_t start, failed, fields, interrupts, wrapped, completed;
    struct edge launch, clock, field[FIELDS], irq[IRQS];
    struct beam_sample held, ack[IRQS];
    struct activity sound[IRQS + 1];
};
struct vi_trial {
    uint32_t valid, cpu_status, saved_mask, mask, saved_vi[VI_REGS];
    uint32_t before_arm, active_arm;
    struct vi_arm arm[ARMS];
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

static void restore_vi_rollover(void)
{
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
    do {
        *observed = vi_count();
        if (*observed - target < 0x8000)
            return true;
    } while (*observed - start < 0xffff8000u);
    return false;
}

static bool field_edge(struct beam_sample before, struct beam_sample after)
{
    return line(before.current) >= 520 && line(after.current) <= 2;
}

static bool align_field(struct edge *align)
{
    const uint32_t start = vi_count();
    struct beam_sample prev = beam();
    do {
        struct beam_sample s = beam();
        if (field_edge(prev, s)) {
            *align = (struct edge){prev, s};
            return true;
        }
        prev = s;
    } while (prev.hi - start < TICKS_FROM_MS(24));
    return false;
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
    return lower(a, b) >= lo && upper(a, b) <= hi;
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

static bool arm(struct vi_arm *t, bool active)
{
    accu_vi_rollover_rsp_run(false);
    if (!align_field(&t->launch)) {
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

    struct beam_sample clear = beam();
    struct beam_sample clock_before = clear;
    struct beam_sample field_prev = t->launch.now;
    do {
        const struct beam_sample s = beam();
        if (!t->wrapped) {
            if (s.hi < t->start) {
                t->clock = (struct edge){clock_before, s};
                t->wrapped = 1;
            } else {
                clock_before = s;
            }
        }
        if (field_edge(field_prev, s) && t->fields < FIELDS)
            t->field[t->fields++] = (struct edge){field_prev, s};
        field_prev = s;
        if (s.mi & MI_VI) {
            const unsigned i = t->interrupts;
            if (i >= IRQS) {
                t->failed |= BAD_IRQ;
                break;
            }
            t->irq[i] = (struct edge){clear, s};
            if (line(s.current) < IRQ_LINE - 2 || line(s.after) > IRQ_LINE + 2)
                t->failed |= BAD_IRQ;
            if (i == 0) {
                while (vi_count() - s.hi < HOLD_COUNT) {}
                t->held = beam();
                if (!(t->held.mi & MI_VI) || line(t->held.current) <= line(s.after))
                    t->failed |= BAD_ACK;
            }
            vi[CURRENT] = 0;
            barrier();
            t->ack[i] = beam();
            if (t->ack[i].mi & MI_VI)
                t->failed |= BAD_ACK;
            t->sound[i + 1] = devices();
            check_activity(t, i + 1, active);
            ++t->interrupts;
            clear = t->ack[i];
        } else {
            clear = s;
        }
        if (t->fields == FIELDS && t->interrupts == IRQS)
            break;
    } while (vi_count() - t->start < TICKS_FROM_MS(62));

    if (t->fields != FIELDS || t->interrupts != IRQS) {
        t->failed |= BAD_BEAM;
    } else {
        if (!within(t->irq[0], t->launch, PHASE_MIN, PHASE_MAX))
            t->failed |= BAD_IRQ;
        for (unsigned i = 0; i < FIELDS; ++i) {
            const struct edge previous = i ? t->field[i - 1] : t->launch;
            if (!within(t->field[i], previous, FIELD_MIN, FIELD_MAX) ||
                ((previous.now.current ^ t->field[i].now.current) & 1u) == 0)
                t->failed |= BAD_FIELD;
            if (!within(t->irq[i + 1], t->irq[i], FIELD_MIN, FIELD_MAX) ||
                !within(t->irq[i + 1], t->field[i], PHASE_MIN, PHASE_MAX))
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

void accu_vi_rollover(struct accu_result *result)
{
    if (!trace)
        trace = malloc(sizeof *trace);
    if (!trace) {
        accu_skip(result, 2);
        return;
    }
    *trace = (struct vi_trial){0};
    const volatile uint32_t *const pi_status = (void *)0xa4600010;
    if ((*pi_status & 3u) || (dpc[DPC_STATUS] & DPC_BUSY) || (vi[CONTROL] & 3u)) {
        accu_skip(result, 1);
        return;
    }
    if (!count_slot(0xffa00000u, &trace->before_arm)) {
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
        const bool complete = arm(&trace->arm[i], i == ACTIVE);
        flags |= trace->arm[i].failed << (8 * i);
        if (!complete)
            break;
    }
    accu_exact(result, flags, 0);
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
