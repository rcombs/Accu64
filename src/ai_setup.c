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
#endif
