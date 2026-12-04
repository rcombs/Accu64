#include "accu64.h"
#include "ai_setup.h"
#include "mode_config.inc"
#include "contention.h"

enum { AI_LEN = 1, AI_STATUS = 3 };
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

#if ACCU64_AI_SETUP_DIAGNOSTIC
#include <libdragon.h>
#include <malloc.h>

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
    if (!accu_contention_pcm_available(r) || !accu_ai_retrace_ready(r, 1))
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
    ai_write[AI_STATUS] = 0; /* The later libdragon RCP-reset acknowledgement. */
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

void accu_ai_boot_setup(struct accu_result *r)
{
    if (!boot_trace)
        boot_trace = malloc(BOOT_ARMS * sizeof *boot_trace);
    if (!boot_trace) {
        accu_skip(r, 2);
        return;
    }
    memset(boot_trace, 0, BOOT_ARMS * sizeof *boot_trace);
    if (!accu_contention_pcm_available(r))
        return;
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
#endif
