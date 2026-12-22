#include "accu64.h"
#include "rdram_fixtures.h"
#include "ai_setup.h"
#include "memory/memory_map.h"
#include "probe_capture.h"
#include "probe_devices.h"

#include <rdk.h>

enum { AI_ADDR, AI_LEN, AI_CONTROL, AI_STATUS, AI_RATE, AI_BITRATE };
enum { AI_IDLE, AI_REJECTED, AI_TIMED_OUT, AI_DRAINED };
#define AI_BUSY UINT32_C(0x40000000)
#define AI_FULL UINT32_C(0x80000000)

static volatile const uint32_t *const ai = (void *)0xa4500000;
static uint32_t sp_entry, before, len, after, disposition;

struct accu_ai_sample accu_ai_sample_status(void)
{
    struct accu_ai_sample sample;
    sample.status = ai[AI_STATUS];
    sample.length = ai[AI_LEN];
    sample.confirmed = ai[AI_STATUS];
    sample.mi = *(volatile const uint32_t *)0xa4300008;
    sample.mask = *(volatile const uint32_t *)0xa430000c;
    return sample;
}

bool accu_ai_retrace_ready(struct accu_result *r, uint32_t sp)
{
    sp_entry = sp;
    before = ai[AI_STATUS];
    len = ai[AI_LEN];
    after = ai[AI_STATUS];
    disposition = AI_IDLE;
    if ((sp & 15u) != 1 || len || ((before | after) & AI_FULL) ||
        ((before ^ after) & AI_BUSY)) {
        disposition = AI_REJECTED;
    } else if (after & AI_BUSY) {
        disposition = accu_ai_finish_empty() ? AI_DRAINED : AI_TIMED_OUT;
    }

    if (disposition == AI_REJECTED || disposition == AI_TIMED_OUT) {
        accu_skip(r, disposition);
        return false;
    }
    return true;
}

void accu_ai_setup_emit(struct text_chunk *chunk, rdp_vi_text_line emit)
{
    emit(chunk, "ACCU64/1 RETRACEAI 380 %08x %08x %08x %08x %u\n", sp_entry, before, len, after, disposition);
}

enum { CLEAN, ZERO, ZERO_MASKED, NONZERO, SETUP_ARMS, SILENT_BYTES = 512, MI_AI = 4 };
static const uint32_t lengths[SETUP_ARMS] = {0, 0, 7, SILENT_BYTES};
static volatile const uint32_t *const mi = (void *)0xa4300008;
struct diagnostic {
    uint32_t status, len, confirmed, irq, action, count, final_status, final_len, final_irq;
};
static struct diagnostic controls[SETUP_ARMS];

void accu_ai_setup_case(struct accu_result *r)
{
    uint32_t status;
    __asm__ volatile("mfc0 %0,$12" : "=r"(status));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(status & ~1u) : "memory");
    const uint32_t saved[] = {sp_entry, before, len, after, disposition};

    memset(controls, 0, sizeof controls);
    if (!accu_ai_retrace_ready(r, 1))
        goto done;
    accu_on_cleanup(accu_ai_cleanup_setup_descriptor);

    uint32_t failed = 0;
    for (unsigned arm = CLEAN; arm < SETUP_ARMS; ++arm) {
        struct diagnostic *trace = &controls[arm];
        if (arm != CLEAN)
            accu_ai_stage_setup_descriptor(lengths[arm]);
        trace->irq = *mi;
        const uint32_t start = TICKS_READ();
        struct accu_result gate = {0};
        const bool ready = accu_ai_retrace_ready(&gate, 1);
        trace->status = before;
        trace->len = len;
        trace->confirmed = after;
        trace->action = disposition;

        bool ok = ready;
        if (arm == ZERO || arm == ZERO_MASKED) {
            /* Silicon can retire a zero-byte offer before the CPU samples
             * BUSY. Still exercise the same empty enable/drain/disable. */
            if (ready && disposition == AI_IDLE)
                ok = accu_ai_finish_empty();
            ok &= (trace->irq & MI_AI) != 0;
            trace->count = TICKS_READ() - start;
        }
        trace->final_status = ai[AI_STATUS];
        trace->final_len = ai[AI_LEN];
        trace->final_irq = *mi;
        if (arm == NONZERO) {
            ok = !ready && disposition == AI_REJECTED && trace->len == SILENT_BYTES &&
                 trace->final_len == SILENT_BYTES && (trace->confirmed & AI_BUSY) &&
                 (trace->final_status & AI_BUSY);
        } else {
            ok &= trace->len == 0 && !(trace->confirmed & AI_FULL) &&
                  !(trace->final_status & (AI_BUSY | AI_FULL)) && !trace->final_len;
        }
        ok &= !((trace->irq ^ trace->final_irq) & MI_AI);

        if (!ok)
            failed |= 1u << arm;
    }
    accu_exact(r, failed, 0);

done:
    sp_entry = saved[0];
    before = saved[1];
    len = saved[2];
    after = saved[3];
    disposition = saved[4];
}

void accu_ai_setup_diagnostic_emit(struct text_chunk *chunk, rdp_vi_text_line emit)
{
    for (unsigned arm = CLEAN; arm < SETUP_ARMS; ++arm) {
        const struct diagnostic *t = &controls[arm];
        emit(chunk, "ACCU64/1 AISETUP 418 %u %u %08x %08x %08x %02x %u %u %08x %08x %02x\n",
             arm, lengths[arm], t->status, t->len, t->confirmed, t->irq, t->action, t->count,
             t->final_status, t->final_len, t->final_irq);
    }
}

enum { SHORT_ACK, BOOT_DELAY, OCCUPIED_ACK, BOOT_ARMS };
enum { PRE_OFFER, PRE_ACK, POST_ACK, SETTLED, BOOT_EDGES };
enum { BOOT_SETTLE = 4096, BOOT_ACK_DELAY = 0x56c000 };
static const uint32_t boot_lengths[BOOT_ARMS] = {0, 0, SILENT_BYTES};
static const uint32_t boot_delays[BOOT_ARMS] = {0, BOOT_ACK_DELAY, 0};
struct boot_edge { uint32_t count; struct accu_ai_sample ai; };
_Static_assert(sizeof(struct boot_edge) == 24 && BOOT_EDGES == 4, "AI boot trace layout");
/* Keep the diagnostic packet outside the fixed COPY buffer reservation. */
static struct boot_edge (*boot_trace)[BOOT_EDGES];

static void boot_edge(struct boot_edge *edge, uint32_t origin)
{
    edge->count = TICKS_READ() - origin;
    edge->ai = accu_ai_sample_status();
}

/* A descriptor can be programmed before playback is enabled. Keep the
 * observations on either side of each write so the tests can distinguish
 * accepting a length from starting the DAC. */
static uint32_t boot_sequence(struct boot_edge trace[BOOT_EDGES], unsigned arm)
{
    volatile uint32_t *const ai_write = (void *)0xa4500000;
    ai_write[2] = 0; /* Explicit disabled state, matching the cold native PIF. */
    ai_write[AI_STATUS] = 0;
    uint32_t start = TICKS_READ();
    boot_edge(&trace[PRE_OFFER], start);
    start = TICKS_READ();
    if (arm == OCCUPIED_ACK) {
        accu_ai_stage_setup_descriptor(boot_lengths[arm]);
    } else {
        ai_write[0] = 0;      /* PIF writes AI_DRAM_ADDR, then AI_LEN. */
        ai_write[AI_LEN] = 0;
        __asm__ volatile("sync" ::: "memory");
    }
    while (TICKS_READ() - start < boot_delays[arm]) {}
    boot_edge(&trace[PRE_ACK], start);
    ai_write[AI_STATUS] = 0; /* The later RDK RCP-reset acknowledgement. */
    __asm__ volatile("sync" ::: "memory");
    boot_edge(&trace[POST_ACK], start);
    uint32_t settled = TICKS_READ();
    while (TICKS_READ() - settled < BOOT_SETTLE) {}
    boot_edge(&trace[SETTLED], start);

    const struct accu_ai_sample *entry = &trace[PRE_OFFER].ai;
    const struct accu_ai_sample *offered = &trace[PRE_ACK].ai;
    const struct accu_ai_sample *acked = &trace[POST_ACK].ai;
    const struct accu_ai_sample *late = &trace[SETTLED].ai;
    uint32_t bad = 0;
    if (entry->length || ((entry->status | entry->confirmed) & (AI_BUSY | AI_FULL)) || (entry->mi & MI_AI))
        bad |= 1;
    if (!(offered->mi & MI_AI) || ((acked->mi | late->mi) & MI_AI))
        bad |= 2;

    if ((offered->status | offered->confirmed | acked->status | acked->confirmed |
         late->status | late->confirmed) & AI_FULL)
        bad |= 4;
    if (offered->length != boot_lengths[arm] || acked->length != boot_lengths[arm] ||
        late->length != boot_lengths[arm])
        bad |= 8;
    /* A zero descriptor can pass a transient first BUSY sample. Its
       long-disabled state is distinct from an occupied, disabled FIFO. */
    const uint32_t want_busy = arm == OCCUPIED_ACK ? AI_BUSY : 0;
    if ((late->status & AI_BUSY) != want_busy || (late->confirmed & AI_BUSY) != want_busy ||
        (arm == OCCUPIED_ACK && (!(offered->confirmed & AI_BUSY) || !(acked->confirmed & AI_BUSY))))
        bad |= 16;
    return bad;
}

static void ai_idle_scope(struct accu_result *r);
static void ai_divider_scope(struct accu_result *r);
static void ai_first_divider_scope(struct accu_result *r, unsigned variant);
static void ai_write_order_scope(struct accu_result *r, unsigned variant);

void accu_ai_boot_setup(struct accu_result *r)
{
    if (accu_test_argument() == ACCU_AI_IDLE_SCOPE) {
        ai_idle_scope(r);
        return;
    }
    if (accu_test_argument() == ACCU_AI_DIVIDER_SCOPE) {
        ai_divider_scope(r);
        return;
    }

    if (accu_test_argument() >= ACCU_AI_WRITE_ORDER) {
        ai_write_order_scope(r, accu_test_argument() - ACCU_AI_WRITE_ORDER);
        return;
    }
    if (accu_test_argument() >= ACCU_AI_FIRST_DIVIDER) {
        ai_first_divider_scope(r, accu_test_argument() - ACCU_AI_FIRST_DIVIDER);
        return;
    }
    static __typeof__(*boot_trace) layout[BOOT_ARMS] ACCU_TRACE_LAYOUT;
    boot_trace = accu_trace_work(&layout, sizeof layout);

    memset(boot_trace, 0, BOOT_ARMS * sizeof *boot_trace);
    uint32_t status;
    __asm__ volatile("mfc0 %0,$12" : "=r"(status));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(status & ~1u) : "memory");
    struct accu_ai_sample current = accu_ai_sample_status();
    if (current.length || ((current.status | current.confirmed) & AI_FULL)) {
        accu_skip(r, 1);
        return;
    }

    if (((current.status | current.confirmed) & AI_BUSY) && !accu_ai_finish_empty()) {
        accu_skip(r, 2);
        return;
    }
    accu_on_cleanup(accu_ai_cleanup_setup_descriptor);
    uint32_t bad = 0;
    for (unsigned arm = 0; arm < BOOT_ARMS; ++arm) {
        bad |= boot_sequence(boot_trace[arm], arm) << (5 * arm);
        if (arm != OCCUPIED_ACK && (boot_trace[arm][SETTLED].ai.confirmed & AI_BUSY)) {
            /* Restore the same disabled idle state for the next control. */
            if (!accu_ai_finish_empty()) {
                bad |= 1u << 15;
                break;
            }
        }
    }
    data_cache_hit_writeback(boot_trace, BOOT_ARMS * sizeof *boot_trace);
    data_cache_hit_writeback(&boot_trace, sizeof boot_trace);
    accu_exact(r, bad, 0);
}

void accu_ai_boot_setup_emit(struct text_chunk *chunk, rdp_vi_text_line emit)
{
    if (!boot_trace)
        return;
    for (unsigned arm = 0; arm < BOOT_ARMS; ++arm)
        for (unsigned phase = 0; phase < BOOT_EDGES; ++phase) {
            const struct boot_edge *edge = &boot_trace[arm][phase];
            const struct accu_ai_sample *s = &edge->ai;
            emit(chunk, "ACCU64/1 AIBOOT 419 %u %u %u %u %08x %08x %08x %02x %02x\n",
                 arm, phase, boot_lengths[arm], edge->count, s->status, s->length, s->confirmed, s->mi, s->mask);
        }
}

#define IDLE_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.3.ai_idle")))
#define IDLE_DATA __attribute__((section(".rodata.accu64.after_scopes.final.3.ai_idle")))
enum {
    IDLE_ENTRY, ENABLE_EMPTY, DISABLE_EMPTY, ACK_EMPTY, OFFER_ZERO, ACK_ZERO,
    OFFER_SILENT, DRAIN_SILENT, ACK_DRAINED, DISABLE_DRAINED, IDLE_PHASES,
    IDLE_VISITS = 2, IDLE_DACRATE = 1520,
    IDLE_READBACK_BAD = 0x00400000, IDLE_BIT19_BAD = 0x00800000,
    IDLE_SETUP_BAD = 0x10000000, IDLE_DRAIN_BAD = 0x20000000,
    IDLE_FIXED = 0x01100000, IDLE_ENABLE = 0x02000000, IDLE_BIT19 = 0x00080000,
};
static const uint32_t idle_offsets[] IDLE_DATA = {0, 192, 512, 896, 1408, 2048, 4096};
enum { IDLE_SAMPLES = sizeof idle_offsets / sizeof *idle_offsets };
struct idle_sample {
    uint32_t lo;
    struct accu_ai_sample regs;
    uint32_t hi;
};
struct idle_phase {
    uint32_t issue, returned;
    struct idle_sample samples[IDLE_SAMPLES];
};
struct idle_trace {
    uint32_t magic, visits, phases, samples, rate, length, address, mi_mask, cpu_status;
    uint32_t flags, fifo, irq, readback;
    uint32_t offsets[IDLE_SAMPLES];
    struct idle_phase phase[IDLE_VISITS][IDLE_PHASES];
};
_Static_assert(sizeof(struct idle_sample) == 28 && sizeof(struct idle_trace) == 4160,
               "AIS1 wire layout");

IDLE_CODE static bool idle_drain(void)
{
    const uint32_t start = TICKS_READ();
    do {
        if (!(ai[AI_STATUS] & (AI_BUSY | AI_FULL)) && !ai[AI_LEN] &&
            !(ai[AI_STATUS] & (AI_BUSY | AI_FULL)))
            return true;
    } while (TICKS_READ() - start < TICKS_FROM_MS(20));
    return false;
}

IDLE_CODE static void idle_collect(struct idle_phase *phase, unsigned shift)
{
    __asm__ volatile("sync" ::: "memory");
    phase->returned = TICKS_READ();
    for (unsigned i = 0; i < IDLE_SAMPLES; ++i) {
        struct idle_sample *const s = &phase->samples[i];
        const uint32_t offset = idle_offsets[i] + shift;
        while (TICKS_READ() - phase->returned < offset) {}
        s->lo = TICKS_READ();
        s->regs = accu_ai_sample_status();
        s->hi = TICKS_READ();
    }
}

IDLE_CODE static unsigned idle_check(struct idle_trace *trace, const struct idle_phase *phase, unsigned arm)
{
    const bool active = arm == OFFER_SILENT;
    const bool enabled = arm == ENABLE_EMPTY || active || arm == DRAIN_SILENT || arm == ACK_DRAINED;
    const bool pending = arm == OFFER_ZERO || active || arm == DRAIN_SILENT;
    const bool zero = arm == OFFER_ZERO || arm == ACK_ZERO;
    const uint32_t expected = IDLE_FIXED | (enabled ? IDLE_ENABLE : 0);
    unsigned bit19 = 0;
    for (unsigned i = 0; i < IDLE_SAMPLES; ++i) {
        const struct accu_ai_sample *const s = &phase->samples[i].regs;

        const uint32_t combined = s->status | s->confirmed;
        const uint32_t agreed = s->status & s->confirmed;
        /* Disabled zero may be transiently busy. Judge stable retirement
           at the independently timed final sample. */
        const bool busy_allowed = zero && i < IDLE_SAMPLES - 1;
        const bool wrong_length = active ? !s->length || s->length > SILENT_BYTES || (s->length & 7)
                                         : s->length != 0;
        const bool wrong_busy = active ? !(agreed & AI_BUSY) : !busy_allowed && (combined & AI_BUSY);
        if ((combined & AI_FULL) || wrong_length || wrong_busy)
            trace->fifo |= 1u << arm;
        if (!!(s->mi & MI_AI) != pending || s->mask != trace->mi_mask)
            trace->irq |= 1u << arm;

        if (!s->length && !(combined & (AI_BUSY | AI_FULL))) {
            if (((agreed ^ expected) | (combined ^ expected)) & (IDLE_FIXED | IDLE_ENABLE))
                trace->readback |= 1u << arm;
            if (combined & IDLE_BIT19)
                bit19 |= 1;
            if (!(agreed & IDLE_BIT19))
                bit19 |= 2;
        }
    }
    return bit19;
}

IDLE_CODE static void ai_idle_scope(struct accu_result *r)
{
    volatile uint32_t *const write = (void *)0xa4500000;
    struct idle_trace *const trace = (void *)ACCU_SCRATCH(probe_packet);
    boot_trace = NULL;
    memset(trace, 0, sizeof *trace);
    trace->magic = 0x41495331; /* AIS1 */
    trace->phases = IDLE_PHASES;
    trace->samples = IDLE_SAMPLES;
    trace->rate = IDLE_DACRATE;
    trace->length = SILENT_BYTES;
    trace->address = (uintptr_t)ACCU_SCRATCH(ai_pcm) & 0x1fffffffu;
    memcpy(trace->offsets, idle_offsets, sizeof trace->offsets);

    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");
    __asm__ volatile("mfc0 %0,$12" : "=r"(trace->cpu_status));
    trace->mi_mask = *(volatile const uint32_t *)0xa430000c;

    unsigned bit19 = 0;
    for (unsigned v = 0; v < IDLE_VISITS; ++v) {
        struct idle_phase *const phases = trace->phase[v];
        const unsigned shift = v * 64;
        phases[IDLE_ENTRY].issue = TICKS_READ();
        idle_collect(&phases[IDLE_ENTRY], shift);
        const struct accu_ai_sample *const initial = &phases[IDLE_ENTRY].samples[0].regs;
        if (initial->length || ((initial->status | initial->confirmed) & AI_FULL)) {
            trace->flags |= IDLE_SETUP_BAD;
            break;
        }

        if (!v)
            accu_on_cleanup(accu_ai_cleanup_setup_descriptor);
        if (((initial->status | initial->confirmed) & AI_BUSY) && !accu_ai_finish_empty()) {
            trace->flags |= IDLE_SETUP_BAD;
            break;
        }
        memset(ACCU_SCRATCH(ai_pcm), 0, SILENT_BYTES);
        data_cache_hit_writeback(ACCU_SCRATCH(ai_pcm), SILENT_BYTES);
        write[AI_RATE] = IDLE_DACRATE;
        write[AI_BITRATE] = 15;
        write[AI_STATUS] = 0;

        for (unsigned arm = ENABLE_EMPTY; arm < IDLE_PHASES; ++arm) {
            struct idle_phase *const phase = &phases[arm];
            phase->issue = TICKS_READ();
            switch (arm) {
            case ENABLE_EMPTY:
                write[AI_CONTROL] = 1;
                break;
            case DISABLE_EMPTY:
            case DISABLE_DRAINED:
                write[AI_CONTROL] = 0;
                break;
            case ACK_EMPTY:
            case ACK_ZERO:
            case ACK_DRAINED:
                write[AI_STATUS] = 0;
                break;
            case OFFER_ZERO:
                write[AI_ADDR] = 0;
                write[AI_LEN] = 0;
                break;
            case OFFER_SILENT:
                write[AI_CONTROL] = 1;
                write[AI_ADDR] = trace->address;
                write[AI_LEN] = SILENT_BYTES;
                break;
            case DRAIN_SILENT:
                if (!idle_drain())
                    trace->flags |= IDLE_DRAIN_BAD;
                break;
            }
            idle_collect(phase, shift);
            bit19 |= idle_check(trace, phase, arm);
            if (arm == ACK_ZERO && (phase->samples[IDLE_SAMPLES - 1].regs.confirmed & AI_BUSY) &&
                !accu_ai_finish_empty()) {
                trace->flags |= IDLE_DRAIN_BAD;
                goto done;
            }
        }
        ++trace->visits;
    }

done:
    if (trace->visits == IDLE_VISITS && bit19 != 3)
        trace->flags |= IDLE_BIT19_BAD;
    const uint32_t failed = trace->flags | trace->fifo | (trace->irq << IDLE_PHASES) |
                            (trace->readback ? IDLE_READBACK_BAD : 0);
    accu_probe_capture(AI_BOOT_SETUP_ID, trace, sizeof *trace);
    accu_exact(r, failed, 0);
}

#include "ai_divider.inc"
#include "ai_first_divider.inc"
#include "ai_write_order.inc"
