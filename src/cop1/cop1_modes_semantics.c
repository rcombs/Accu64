#include "rdram_fixtures.h"
#include "cpu/semantic_cases.h"
#include <string.h>

enum { FIRST = 2400, ROWS = 5 };
static struct semantic_log logs[ROWS];
static uint64_t original[8], expected[8];
static volatile uint64_t *const memory = (void *)(ACCU_SCRATCH_BASE + ACCU_semantic_data_OFFSET);
static void mode(uint32_t *code, unsigned *n, uint32_t status, bool fr)
{
    uint32_t value = fr ? status | SEM_FR : status & ~SEM_FR;
    code[(*n)++] = SEM_I(15, 0, 14, value >> 16);
    code[(*n)++] = SEM_I(13, 14, 14, value);
    code[(*n)++] = 0x408e6000;

    for (unsigned i = 0; i < 8; ++i)
        code[(*n)++] = 0;
}

static unsigned prepare(uint32_t *code, struct semantic_cpu *s)
{
    *s = semantic_cpu_init();
    s->gpr[0] = (int32_t)(uintptr_t)memory;
    for (unsigned i = 0; i < 32; ++i)
        memory[i] = SEM_SENTINEL;

    unsigned n = 0;
    for (unsigned i = 0; i < 8; ++i) {
        semantic_li64(code, &n, 12, original[i]);
        code[n++] = SEM_COP1(5, 12, i, 0, 0);
        expected[i] = original[i];
    }
    return n;
}

/* Switch back to FR=1 for the dump. Reading all eight physical registers in a
 * single mode lets the model detect a write to the wrong half or a change to a
 * neighboring register. */
static void finish(struct semantic_log *l, unsigned arm, struct semantic_cpu *s, uint32_t *code,
                   unsigned n)
{
    mode(code, &n, s->status, true);
    for (unsigned i = 0; i < 8; ++i)
        code[n++] = SEM_I(0x3d, 8, i, i * 8);
    semantic_cpu_run(s, code, n);
    semantic_frame(l, arm, s, 0, 0, SEM_CODE, false);
    for (unsigned i = 0; i < 8; ++i)
        semantic_check(l, arm, 16 + i, memory[i], expected[i]);

    for (unsigned i = 8; i < 32; ++i)
        if (i != 16)
            semantic_check(l, arm, 16 + i, memory[i], SEM_SENTINEL);
}

static void seeds(void)
{
    for (unsigned i = 0; i < 8; ++i)
        original[i] =
            UINT64_C(0x1122334455667788) ^ ((uint64_t)(i + 1) * UINT64_C(0x1010010100111001));
}

/* Cross load and store width with FR mode, register number and word position.
 * Model the register and memory changes separately. A symmetric routing error
 * could cancel in a simple load followed by a store. */
static void memory_modes(struct accu_result *r)
{
    struct semantic_log *l = &logs[0];
    semantic_reset(l, FIRST);
    if (!semantic_cpu_begin(r))
        return;
    const unsigned ops[] = {0x31, 0x35, 0x39, 0x3d};
    unsigned arm = 0;
    for (unsigned fr = 0; fr < 2; ++fr)
        for (unsigned op = 0; op < 4; ++op)
            for (unsigned reg = 0; reg < 8; ++reg)
                for (unsigned offset = 0; offset < (op & 1 ? 1 : 2); ++offset) {
                    seeds();
                    uint32_t code[128];
                    struct semantic_cpu s;
                    unsigned n = prepare(code, &s);
                    s.fcsr = 0x1004;
                    memory[16] = UINT64_C(0x89abcdef76543210);
                    mode(code, &n, s.status, fr);
                    code[n++] = SEM_I(ops[op], 8, reg, 128 + offset * 4);
                    unsigned physical = fr ? reg : reg & ~1u;
                    uint64_t data = memory[16], stored = data;
                    if (op == 0) {
                        unsigned shift = !fr && (reg & 1) ? 32 : 0;
                        uint64_t mask = UINT64_C(0xffffffff) << shift;
                        expected[physical] =
                            (expected[physical] & ~mask) |
                            ((uint64_t)(uint32_t)(data >> (offset ? 0 : 32)) << shift);
                    } else if (op == 1)
                        expected[physical] = data;
                    else if (op == 2) {
                        uint32_t word = original[physical] >> (!fr && (reg & 1) ? 32 : 0);
                        unsigned shift = offset ? 0 : 32;
                        stored =
                            (data & ~(UINT64_C(0xffffffff) << shift)) | ((uint64_t)word << shift);
                    } else
                        stored = original[physical];
                    finish(l, arm, &s, code, n);
                    semantic_check(l, arm, 48, memory[16], stored);
                    semantic_check(l, arm++, 49, s.fcsr, 0x1004);
                }

    semantic_cpu_end();
    semantic_finish(r, l);
}

/* Keep the source and destination patterns distinct so the converted value also
 * reveals which physical half was read and which half was overwritten. */
static void conversions(struct accu_result *r)
{
    struct semantic_log *l = &logs[1];
    semantic_reset(l, FIRST + 1);
    if (!semantic_cpu_begin(r))
        return;
    unsigned arm = 0;
    for (unsigned fr = 0; fr < 2; ++fr)
        for (unsigned fmt = 16; fmt <= 21; ++fmt) {
            if (fmt == 18 || fmt == 19)
                continue;
            for (unsigned fn = 0; fn < 38; ++fn) {
                bool valid = fmt >= 20 ? (fn == 32 || fn == 33)
                                       : fn == 36 || fn == 37 || (fn == 32 && fmt != 16) ||
                                             (fn == 33 && fmt != 17) || (fn >= 8 && fn <= 15);
                if (!valid)
                    continue;
                for (unsigned odd = 0; odd < 2; ++odd)
                    for (unsigned fd = 0; fd < 4; ++fd) {
                        seeds();
                        original[0] = fmt == 16   ? UINT64_C(0x1234567841800000)
                                      : fmt == 17 ? UINT64_C(0x4030000000000000)
                                                  : 16;
                        original[1] = fmt == 16   ? UINT64_C(0x87654321c1800000)
                                      : fmt == 17 ? UINT64_C(0xc030000000000000)
                                                  : UINT64_MAX - 15;
                        uint32_t code[128];
                        struct semantic_cpu s;
                        unsigned n = prepare(code, &s);
                        mode(code, &n, s.status, fr);
                        unsigned dest = fd < 2 ? fd : fd + 2;
                        code[n++] = SEM_COP1(fmt, 0, odd, dest, fn);
                        bool negative = fr && odd;
                        expected[dest] = fn == 32   ? (negative ? 0xc1800000u : 0x41800000u)
                                         : fn == 33 ? (negative ? UINT64_C(0xc030000000000000)
                                                                : UINT64_C(0x4030000000000000))
                                         : negative ? UINT64_MAX - 15
                                                    : 16;
                        finish(l, arm, &s, code, n);
                        semantic_check(l, arm++, 48, s.fcsr, 0);
                    }
            }
        }

    semantic_cpu_end();
    semantic_finish(r, l);
}

static void upper_bits(struct accu_result *r)
{
    struct semantic_log *l = &logs[2];
    semantic_reset(l, FIRST + 2);
    if (!semantic_cpu_begin(r))
        return;

    unsigned arm = 0;
    for (unsigned fr = 0; fr < 2; ++fr)
        for (unsigned fn = 0; fn < 8; ++fn)
            for (unsigned fs = 0; fs < 2; ++fs)
                for (unsigned ft = 0; ft < 2; ++ft)
                    for (unsigned odd = 0; odd < 2; ++odd) {
                        bool aneg = fr && fs, bneg = ft;
                        if (fn == 4 && aneg)
                            continue;
                        seeds();
                        original[0] = UINT64_C(0x1234567840800000);
                        original[1] = UINT64_C(0x87654321c0800000);
                        original[2] = UINT64_C(0x2345678940000000);
                        original[3] = UINT64_C(0x98765432c0000000);
                        uint32_t code[128];
                        struct semantic_cpu s;
                        unsigned n = prepare(code, &s);
                        mode(code, &n, s.status, fr);
                        code[n++] = SEM_COP1(16, 2 + ft, fs, 4 + odd, fn);
                        const uint32_t add[] = {0x40c00000, 0x40000000, 0xc0000000, 0xc0c00000};
                        const uint32_t sub[] = {0x40000000, 0x40c00000, 0xc0c00000, 0xc0000000};
                        uint32_t value = fn == 0   ? add[aneg * 2 + bneg]
                                         : fn == 1 ? sub[aneg * 2 + bneg]
                                         : fn == 2 ? (aneg != bneg ? 0xc1000000 : 0x41000000)
                                         : fn == 3 ? (aneg != bneg ? 0xc0000000 : 0x40000000)
                                         : fn == 4 ? 0x40000000
                                         : fn == 5 ? 0x40800000
                                         : fn == 6 ? (uint32_t)original[fr ? fs : 0]
                                         : aneg    ? 0x40800000
                                                   : 0xc0800000;
                        expected[4 + odd] = fn == 6 ? original[fr ? fs : 0] : value;
                        finish(l, arm, &s, code, n);
                        semantic_check(l, arm++, 48, s.fcsr, 0);
                    }

    semantic_cpu_end();
    semantic_finish(r, l);
}

/* A compare publishes its result in FCSR. Inspect the condition and exception
 * state as well as the register dump to catch unintended writes to the operands. */
static void comparisons(struct accu_result *r)
{
    struct semantic_log *l = &logs[3];
    semantic_reset(l, FIRST + 3);
    if (!semantic_cpu_begin(r))
        return;
    unsigned arm = 0;
    for (unsigned fr = 0; fr < 2; ++fr)
        for (unsigned wide = 0; wide < 2; ++wide)
            for (unsigned fs = 0; fs < 2; ++fs)
                for (unsigned ft = 0; ft < 2; ++ft)
                    for (unsigned pred = 0; pred < 16; ++pred)
                        for (unsigned prior = 0; prior < 2; ++prior) {
                            seeds();
                            original[0] = original[2] =
                                wide ? UINT64_C(0x4030000000000000) : UINT64_C(0x1234567841800000);
                            original[1] = original[3] =
                                wide ? UINT64_C(0xc030000000000000) : UINT64_C(0x87654321c1800000);
                            uint32_t code[128];
                            struct semantic_cpu s;
                            unsigned n = prepare(code, &s);
                            s.fcsr = prior ? 0x800000 : 0;
                            mode(code, &n, s.status, fr);
                            code[n++] = SEM_COP1(16 + wide, 2 + ft, fs, 0, 48 + pred);
                            bool a_negative = fr && fs, b_negative = ft;
                            bool condition = (a_negative == b_negative && (pred & 2)) ||
                                             (a_negative && !b_negative && (pred & 4));
                            finish(l, arm, &s, code, n);
                            semantic_check(l, arm++, 48, s.fcsr, condition ? 0x800000 : 0);
                        }

    semantic_cpu_end();
    semantic_finish(r, l);
}

static void mixed(struct accu_result *r)
{
    struct semantic_log *l = &logs[4];
    semantic_reset(l, FIRST + 4);
    if (!semantic_cpu_begin(r))
        return;

    unsigned arm = 0;
    for (unsigned first = 0; first < 2; ++first)
        for (unsigned wide = 0; wide < 2; ++wide) {
            seeds();
            uint32_t code[160];
            struct semantic_cpu s;
            unsigned n = prepare(code, &s);
            s.gpr[1] = UINT64_C(0x0123456789abcdef);
            s.gpr[2] = UINT64_C(0xfedcba9876543210);
            s.gpr[3] = UINT64_C(0x11223344aabbccdd);
            for (unsigned step = 0; step < 3; ++step) {
                bool fr = first ^ (step & 1);
                unsigned reg = step == 2 ? 3 : 1;
                mode(code, &n, s.status, fr);
                code[n++] = SEM_COP1(wide ? 5 : 4, 9 + step, reg, 0, 0);
                unsigned physical = fr ? reg : reg & ~1u;
                uint64_t data = s.gpr[1 + step];
                if (wide)
                    expected[physical] = data;
                else {
                    unsigned shift = !fr && (reg & 1) ? 32 : 0;
                    expected[physical] = (expected[physical] & ~(UINT64_C(0xffffffff) << shift)) |
                                         ((uint64_t)(uint32_t)data << shift);
                }
            }
            finish(l, arm, &s, code, n);
            semantic_check(l, arm++, 48, s.fcsr, 0);
        }

    semantic_cpu_end();
    semantic_finish(r, l);
}

void accu_cop1_modes_emit(unsigned id, const struct accu_result *r, struct text_chunk *c,
                          accu_text_line emit)
{
    if (r->kind != ACCU_SKIPPED && r->kind != ACCU_PENDING && id >= FIRST && id < FIRST + ROWS)
        semantic_emit(id, &logs[id - FIRST], c, emit);
}

#define ROW(n, name, fn)                                                                           \
    {FIRST + n, "cop1.modes." name, fn, .emit = accu_cop1_modes_emit, .flags = ACCU_TEST_QUIET}
ACCU_TEST_TABLE(accu_cop1_modes_tests) = {
    ROW(0, "memory-register-routing", memory_modes), ROW(1, "odd-conversions", conversions),
    ROW(2, "word-upper-bits", upper_bits),           ROW(3, "odd-comparisons", comparisons),
    ROW(4, "mixed-fr-transitions", mixed),           {0}};
