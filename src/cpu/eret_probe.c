#include "eret_probe.h"

#include <rdk.h>

enum { IE = 1, EXL = 2, ERL = 4, TEST_STATUS = 0x0000ff00 };
enum {
    BAD_INITIAL = 1, BAD_TARGET = 2, BAD_STATUS = 4, BAD_PC_RETENTION = 8,
    BAD_FALLTHROUGH = 16, BAD_SC_CONTROL = 32, BAD_RESERVATION = 64,
    BAD_BACKING = 128, BAD_RESTORE = 256,
};

static const uint32_t fallthrough_guard = 0x7904dca1;
static const uint32_t low_guard = 0x31986be4, high_guard = 0xc64b852f;
static uint32_t line[4] __attribute__((aligned(16)));
static uint32_t saved_epc, saved_error_epc;

struct eret_sample {
    uint32_t status_in, epc_in, error_epc_in;
    uint32_t status_out, epc_out, error_epc_out, target, fallthrough;
    uint32_t control_ll, control_sc, control_word;
    uint32_t across_ll, across_sc, across_word;
};

_Static_assert(offsetof(struct eret_sample, status_in) == ERET_STATUS_IN &&
               offsetof(struct eret_sample, epc_in) == ERET_EPC_IN &&
               offsetof(struct eret_sample, error_epc_in) == ERET_ERROR_EPC_IN &&
               offsetof(struct eret_sample, status_out) == ERET_STATUS_OUT &&
               offsetof(struct eret_sample, epc_out) == ERET_EPC_OUT &&
               offsetof(struct eret_sample, error_epc_out) == ERET_ERROR_EPC_OUT &&
               offsetof(struct eret_sample, target) == ERET_TARGET &&
               offsetof(struct eret_sample, fallthrough) == ERET_FALLTHROUGH &&
               offsetof(struct eret_sample, control_ll) == ERET_CONTROL_LL &&
               offsetof(struct eret_sample, control_sc) == ERET_CONTROL_SC &&
               offsetof(struct eret_sample, control_word) == ERET_CONTROL_WORD &&
               offsetof(struct eret_sample, across_ll) == ERET_ACROSS_LL &&
               offsetof(struct eret_sample, across_sc) == ERET_ACROSS_SC &&
               offsetof(struct eret_sample, across_word) == ERET_ACROSS_WORD &&
               sizeof(struct eret_sample) == ERET_SAMPLE_SIZE, "ERET assembly result layout");

struct eret_trace {
    struct eret_sample sample;
    uint32_t restored_status, backing, guard_lo, guard_hi, failed;
    bool started;
};
static struct eret_trace traces[ERET_TESTS];

extern void accu_eret_program(struct eret_sample *, uint32_t *, uint32_t, uint32_t);
extern const char accu_eret_epc[], accu_eret_error_epc[];

static void restore_return_registers(void)
{
    __asm__ volatile("mtc0 %0,$14; mtc0 %1,$30; nop; nop; nop"
                     :: "r"(saved_epc), "r"(saved_error_epc) : "memory");
}

/* EPC and ErrorEPC are independent return destinations. Track which path executes
 * together with the resulting Status bits to distinguish clearing EXL from
 * clearing ERL. */
static void eret_case(struct accu_result *result, unsigned arm, uint32_t level)
{
    struct eret_trace *const trace = &traces[arm];
    *trace = (struct eret_trace){0};
    uint32_t masked_status = C0_STATUS();
    if (masked_status & (EXL | ERL)) {
        accu_skip(result, 1);
        return;
    }
    masked_status &= ~IE;
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(masked_status) : "memory");
    __asm__ volatile("mfc0 %0,$14; mfc0 %1,$30" : "=r"(saved_epc), "=r"(saved_error_epc));
    accu_on_cleanup(restore_return_registers);

    trace->started = true;
    struct eret_sample *const s = &trace->sample;
    s->fallthrough = fallthrough_guard;
    line[0] = low_guard;
    line[1] = ERET_ORIGINAL;
    line[2] = high_guard;
    const uint32_t before = TEST_STATUS | level;
    accu_eret_program(s, &line[1], before, masked_status);
    trace->restored_status = C0_STATUS();

    data_cache_hit_writeback_invalidate(line, sizeof line);
    const volatile uint32_t *const backing = UncachedAddr(line);
    trace->guard_lo = backing[0];
    trace->backing = backing[1];
    trace->guard_hi = backing[2];

    const bool error = level & ERL;
    uint32_t bad = 0;
    if (s->status_in != before || s->epc_in != (uintptr_t)accu_eret_epc ||
        s->error_epc_in != (uintptr_t)accu_eret_error_epc)
        bad |= BAD_INITIAL;
    if (s->target != (error ? ERET_FROM_ERROR_EPC : ERET_FROM_EPC))
        bad |= BAD_TARGET;
    if (s->status_out != (before & ~(error ? ERL : EXL)))
        bad |= BAD_STATUS;

    if (s->epc_out != s->epc_in || s->error_epc_out != s->error_epc_in)
        bad |= BAD_PC_RETENTION;
    if (s->fallthrough != fallthrough_guard)
        bad |= BAD_FALLTHROUGH;
    if (s->control_ll != ERET_ORIGINAL || s->control_sc != 1 || s->control_word != ERET_CONTROL)
        bad |= BAD_SC_CONTROL;
    if (s->across_ll != ERET_CONTROL || s->across_sc != 0 || s->across_word != ERET_CONTROL)
        bad |= BAD_RESERVATION;
    if (trace->backing != ERET_CONTROL || trace->guard_lo != low_guard || trace->guard_hi != high_guard)
        bad |= BAD_BACKING;

    if (trace->restored_status != masked_status)
        bad |= BAD_RESTORE;
    trace->failed = bad;
    accu_exact(result, bad, 0);
}

static void eret_exl(struct accu_result *r) { eret_case(r, 0, EXL); }
static void eret_erl_exl(struct accu_result *r) { eret_case(r, 1, ERL | EXL); }
static void eret_erl(struct accu_result *r) { eret_case(r, 2, ERL); }

void accu_eret_probe_report(unsigned, const struct accu_result *, struct text_chunk *, accu_text_line);

ACCU_TEST_TABLE(accu_eret_tests) = {
    {ERET_EXL_ID, "cpu.eret.exl", eret_exl, .emit = accu_eret_probe_report},
    {ERET_ERL_EXL_ID, "cpu.eret.erl-exl", eret_erl_exl, .emit = accu_eret_probe_report},
    {ERET_ERL_ID, "cpu.eret.erl", eret_erl, .emit = accu_eret_probe_report},
    {0},
};

void accu_eret_emit(unsigned id, struct text_chunk *chunk, void (*emit)(struct text_chunk *, const char *, ...))
{
    if (id < ERET_EXL_ID || id > ERET_ERL_ID)
        return;
    const struct eret_trace *const t = &traces[id - ERET_EXL_ID];
    if (!t->started)
        return;
    const struct eret_sample *const s = &t->sample;
    emit(chunk, "ACCU64/1 ERETCP0 %u %08x %08x %08x %08x %08x %08x %u %08x %08x %08x\n",
         id, s->status_in, s->epc_in, s->error_epc_in, s->status_out, s->epc_out, s->error_epc_out,
         s->target, s->fallthrough, t->restored_status, t->failed);
    emit(chunk, "ACCU64/1 ERETLL %u %08x %u %08x %08x %u %08x %08x %08x %08x\n",
         id, s->control_ll, s->control_sc, s->control_word,
         s->across_ll, s->across_sc, s->across_word, t->backing, t->guard_lo, t->guard_hi);
}

void accu_eret_probe_report(unsigned id, const struct accu_result *r, struct text_chunk *chunk, accu_text_line line)
{
    if (r->kind == ACCU_SKIPPED || r->kind == ACCU_PENDING)
        return;
    accu_eret_emit(id, chunk, line);
}
