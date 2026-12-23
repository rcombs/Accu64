#include "cop1_convert.h"

#include <rdk.h>

enum { BOUNDS_ID = 16, NONFINITE_ID, INEXACT_ID };
enum {
    FCSR_INEXACT_FLAG = 0x00004,
    FCSR_INEXACT_ENABLE = 0x00080,
    FCSR_INVALID_ENABLE = 0x00800,
    FCSR_INEXACT_CAUSE = 0x01000,
    FCSR_UNIMPLEMENTED = 0x20000,
    FCSR_FLUSH_SUBNORMALS = 0x01000000,
    FLUSH_AND_INVALID = FCSR_FLUSH_SUBNORMALS | FCSR_INVALID_ENABLE,
};
enum {
    BAD_TRAP = 1, BAD_FCSR = 2, BAD_DESTINATION = 4, BAD_SOURCE = 8,
};
static const uint32_t sentinel = 0x13579bdf;

struct conversion {
    uint32_t input, settings, result, fcsr;
    bool traps;
};

static const struct conversion bounds[] = {
    {0x4effffff, FLUSH_AND_INVALID, 0x7fffff80, FLUSH_AND_INVALID, false},
    {0x4f000000, FLUSH_AND_INVALID, sentinel, FLUSH_AND_INVALID | FCSR_UNIMPLEMENTED, true},
    {0x4f800000, FLUSH_AND_INVALID, sentinel, FLUSH_AND_INVALID | FCSR_UNIMPLEMENTED, true},
    {0xcf000000, FLUSH_AND_INVALID, 0x80000000, FLUSH_AND_INVALID, false},
    {0xcf000001, FLUSH_AND_INVALID, sentinel, FLUSH_AND_INVALID | FCSR_UNIMPLEMENTED, true},
    {0x4f000000, 0, sentinel, FCSR_UNIMPLEMENTED, true},
};

static const struct conversion nonfinite[] = {
    {0x7f800000, 0, sentinel, FCSR_UNIMPLEMENTED, true},
    {0xff800000, 0, sentinel, FCSR_UNIMPLEMENTED, true},
    /* Both NaN classes under the VR4300's legacy encoding. */
    {0x7fbfffff, 0, sentinel, FCSR_UNIMPLEMENTED, true},
    {0x7fc00000, 0, sentinel, FCSR_UNIMPLEMENTED, true},
    {0x7f800000, FCSR_INVALID_ENABLE, sentinel,
     FCSR_INVALID_ENABLE | FCSR_UNIMPLEMENTED, true},
};

static const struct conversion inexact[] = {
    {0x42140000, FCSR_INEXACT_ENABLE, 37, FCSR_INEXACT_ENABLE, false}, /* 37 */
    {0x42168000, 0, 37, FCSR_INEXACT_CAUSE | FCSR_INEXACT_FLAG, false}, /* 37.625 */
    {0x42168000, FCSR_INEXACT_ENABLE, sentinel,
     FCSR_INEXACT_ENABLE | FCSR_INEXACT_CAUSE, true},
};

struct readback { uint32_t fcsr, source; };
struct sample {
    struct readback readback;
    uint32_t cause, epc, trap_fcsr, hits, result, failed;
};

extern uint32_t accu_convert_trunc(uint32_t, uint32_t, struct readback *);
extern const char accu_convert_site[];

static struct sample bounds_samples[sizeof bounds / sizeof *bounds];
static struct sample nonfinite_samples[sizeof nonfinite / sizeof *nonfinite];
static struct sample inexact_samples[sizeof inexact / sizeof *inexact];

struct conversion_test {
    const struct conversion *cases;
    struct sample *samples;
    unsigned count, completed;
};

#define TEST(name) {name, name##_samples, sizeof name / sizeof *name, 0}
static struct conversion_test tests[] = {
    TEST(bounds), TEST(nonfinite), TEST(inexact),
};
#undef TEST

static struct sample *volatile active_sample;
static uint32_t saved_fcsr;
static exception_handler_t previous_handler;

static void capture_conversion(exception_t *exception)
{
    struct sample *s = active_sample;
    reg_block_t *regs = exception->regs;
    if (!s || exception->type != EXCEPTION_TYPE_CRITICAL ||
        regs->epc != (uintptr_t)accu_convert_site ||
        (regs->cr & 0x80000000u) || s->hits) {
        previous_handler(exception);
        return;
    }
    s->hits = 1;
    s->cause = regs->cr;
    s->epc = regs->epc;
    s->trap_fcsr = regs->fc31;
    /* Clear pending FPU causes before the SDK restores the frame. */
    regs->fc31 = 0;
    regs->epc += 4;
}

static void restore_conversion(void)
{
    active_sample = NULL;
    register_exception_handler(previous_handler);
    __asm__ volatile("ctc1 %0,$31; nop; nop; nop" :: "r"(saved_fcsr) : "memory");
}

/* Drive conversion across the signed word limits. Check the integer bits and the
 * floating-point exception state together, since an invalid conversion can return
 * the same bits as a valid boundary value. */
static void run_conversions(struct accu_result *result, unsigned index)
{
    struct conversion_test *test = &tests[index];
    test->completed = 0;
    uint32_t status = C0_STATUS() & ~1u;
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(status) : "memory");
    __asm__ volatile("cfc1 %0,$31; nop" : "=r"(saved_fcsr));
    previous_handler = register_exception_handler(capture_conversion);
    accu_on_cleanup(restore_conversion);

    uint32_t failed = 0;
    for (unsigned i = 0; i < test->count; ++i) {
        const struct conversion *c = &test->cases[i];
        struct sample *s = &test->samples[i];
        *s = (struct sample){0};
        active_sample = s;
        s->result = accu_convert_trunc(c->input, c->settings, &s->readback);
        active_sample = NULL;
        if (s->hits != c->traps ||
            (s->hits && (s->cause & 0x7c) != EXCEPTION_CODE_FLOATING_POINT << 2))
            s->failed |= BAD_TRAP;

        if ((s->hits ? s->trap_fcsr : s->readback.fcsr) != c->fcsr)
            s->failed |= BAD_FCSR;
        if (s->result != c->result)
            s->failed |= BAD_DESTINATION;
        if (s->readback.source != c->input)
            s->failed |= BAD_SOURCE;
        failed |= s->failed << (4 * i);
        if (c->traps && s->hits && !s->failed)
            accu_record_handled_exception();
        ++test->completed;
    }

    accu_exact(result, failed, 0);
}

static void bounds_conversion(struct accu_result *r) { run_conversions(r, 0); }
static void nonfinite_conversion(struct accu_result *r) { run_conversions(r, 1); }
static void inexact_conversion(struct accu_result *r) { run_conversions(r, 2); }

void accu_cop1_convert_report(unsigned, const struct accu_result *, struct text_chunk *, accu_text_line);

ACCU_TEST_TABLE(accu_cop1_convert_tests) = {
    {BOUNDS_ID, "COP1 signed word conversion bounds", bounds_conversion, .emit = accu_cop1_convert_report},
    {NONFINITE_ID, "COP1 NaN and infinity to word", nonfinite_conversion, .emit = accu_cop1_convert_report},
    {INEXACT_ID, "COP1 conversion inexact enable", inexact_conversion, .emit = accu_cop1_convert_report},
    {0},
};

void accu_cop1_convert_emit(unsigned id, struct text_chunk *chunk,
                           void (*emit)(struct text_chunk *, const char *, ...))
{
    if (id < BOUNDS_ID || id > INEXACT_ID)
        return;
    const struct conversion_test *test = &tests[id - BOUNDS_ID];
    for (unsigned i = 0; i < test->completed; ++i) {
        const struct conversion *c = &test->cases[i];
        const struct sample *s = &test->samples[i];
        emit(chunk, "ACCU64/1 COP1CONVERT %u %u %08x %08x %08x %08x %08x %u %08x %08x %08x %08x %x\n",
             id, i, c->input, c->settings, s->readback.source, s->result, s->readback.fcsr,
             s->hits, s->cause, s->epc, (uint32_t)(uintptr_t)accu_convert_site, s->trap_fcsr, s->failed);
    }
}

void accu_cop1_convert_report(unsigned id, const struct accu_result *r, struct text_chunk *chunk, accu_text_line line)
{
    if (r->kind == ACCU_SKIPPED || r->kind == ACCU_PENDING)
        return;
    accu_cop1_convert_emit(id, chunk, line);
}
