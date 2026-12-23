#include "semantic.h"
#include "cpu_identity.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"
#include "test_policy.h"
#include <string.h>

enum { FIRST = 1600, ROWS = 18 };
static struct semantic_log logs[ROWS];
static struct semantic_cpu s;

static void init(void)
{
    memset(&s, 0, sizeof s);
    s.status = (C0_STATUS() | SEM_FR | 0x20000000u) & ~7u;
    s.gpr[2] = s.gpr[3] = s.hi = s.lo = SEM_SENTINEL;
}

static void run(struct semantic_log *l, unsigned arm, const uint32_t *code, unsigned words,
                unsigned exception, bool delay)
{
    semantic_cpu_run(&s, code, words);
    const volatile struct semantic_trap *t = semantic_cpu_trap();
    unsigned before = l->failures;
    semantic_check(l, arm, 0, t->hits, exception != 0);
    semantic_check(l, arm, 1, s.normal, 1);
    if (t->hits) {
        semantic_check(l, arm, 2, (t->cause >> 2) & 31, exception);
        semantic_check(l, arm, 3, t->cause >> 31, delay);
        semantic_check(l, arm, 4, t->epc, SEM_CODE);
        semantic_check(l, arm, 5, t->status & 6, 2);
    }

    if (!before && l->failures) {
        l->cause = t->cause;
        l->epc = t->epc;
        l->status = t->status;
        l->fcsr = t->fcsr;
        l->badvaddr = t->badvaddr;
    }
}

/* Exercise DIV, DIVU, DDIV and DDIVU with a zero divisor. Compute the
 * expected HI/LO bits directly to avoid division by zero in C. HI retains
 * the dividend, sign-extended for word operations. LO is all ones except
 * for a signed negative dividend, which produces +1. */
static void division(struct accu_result *r, unsigned row)
{
    struct semantic_log *l = &logs[row];
    semantic_reset(l, FIRST + (row));
    if (!semantic_cpu_begin(r))
        return;
    const bool wide = row >= 2;
    const bool uns = row & 1;
    const uint32_t code[] = {SEM_R(8, 9, 0, 0, 0x1a + uns + (wide ? 4 : 0)), 0, 0};

    const uint64_t inputs[] = {0,
                               1,
                               UINT64_C(0x1234567),
                               UINT64_MAX,
                               UINT64_C(0xffffffff80000000),
                               UINT64_C(0x8000000000000000)};
    for (unsigned i = 0; i < sizeof inputs / sizeof *inputs; ++i) {
        init();
        s.gpr[0] = inputs[i];
        uint64_t dividend = wide ? inputs[i] : (uint64_t)(int64_t)(int32_t)inputs[i];
        uint64_t quotient = !uns && (int64_t)dividend < 0 ? 1 : UINT64_MAX;
        run(l, i, code, 3, 0, false);
        semantic_check(l, i, 6, s.lo, quotient);
        semantic_check(l, i, 7, s.hi, dividend);
    }

    semantic_cpu_end();
    semantic_finish(r, l);
}

static void divide_edges(struct accu_result *r)
{
    struct semantic_log *l = &logs[4];
    semantic_reset(l, FIRST + (4));
    if (!semantic_cpu_begin(r))
        return;
    for (unsigned wide = 0; wide < 2; ++wide) {
        init();
        const uint64_t minimum = wide ? UINT64_C(0x8000000000000000) : UINT64_C(0xffffffff80000000);
        s.gpr[0] = minimum;
        s.gpr[1] = UINT64_MAX;

        uint32_t code[] = {SEM_R(8, 9, 0, 0, wide ? 0x1e : 0x1a), 0, 0};
        run(l, wide, code, 3, 0, false);
        semantic_check(l, wide, 6, s.lo, minimum);
        semantic_check(l, wide, 7, s.hi, 0);
    }
    semantic_cpu_end();
    semantic_finish(r, l);
}

#include "cpu_semantic_shifts.inc"

static void shifts(struct accu_result *r, unsigned row)
{
    struct semantic_log *l = &logs[row];
    semantic_reset(l, FIRST + (row));
    if (!semantic_cpu_begin(r))
        return;
    const bool wide = row == 6;
    const unsigned fn[] = {wide ? 0x14 : 4, wide ? 0x16 : 6, wide ? 0x17 : 7};
    for (unsigned i = 0; i < sizeof shift_cases / sizeof *shift_cases; ++i)
        for (unsigned kind = 0; kind < 3; ++kind)
            for (unsigned alias = 0; alias < 4; ++alias) {
                init();
                s.gpr[0] = shift_cases[i].value;
                s.gpr[1] = shift_cases[i].shift;
                unsigned rd = alias == 1 ? 8 : alias == 2 ? 9 : alias == 3 ? 0 : 10;
                uint32_t code[] = {SEM_R(9, 8, rd, 0, fn[kind]), 0};
                unsigned arm = (i * 3 + kind) * 4 + alias;
                run(l, arm, code, 2, 0, false);
                semantic_check(l, arm, 6,
                               s.gpr[rd == 8   ? 0
                                     : rd == 9 ? 1
                                               : 2],
                               rd ? shift_cases[i].expected[wide][kind] : SEM_SENTINEL);
            }

    semantic_cpu_end();
    semantic_finish(r, l);
}

static void alu_alias(struct accu_result *r)
{
    struct semantic_log *l = &logs[7];
    semantic_reset(l, FIRST + (7));
    if (!semantic_cpu_begin(r))
        return;
    static const struct {
        unsigned fn;
        uint64_t expected;
    } ops[] = {
        {0x21, UINT64_C(0x44444444)},
        {0x23, UINT64_C(0xffffffffddddddde)},
        {0x2d, UINT64_C(0x4444444444444444)},
        {0x2f, UINT64_C(0xddddddddddddddde)},
        {0x24, UINT64_C(0x0147014701470147)},
        {0x25, UINT64_C(0x5777577757775777)},
        {0x26, UINT64_C(0x5630563056305630)},
        {0x27, UINT64_C(0xa888a888a888a888)},
        {0x2a, 1},
        {0x2b, 1},
    };

    for (unsigned i = 0; i < sizeof ops / sizeof *ops; ++i)
        for (unsigned alias = 0; alias < 4; ++alias) {
            init();
            s.gpr[0] = i >= 4 ? UINT64_C(0x1357135713571357) : UINT64_C(0x1111111111111111);
            s.gpr[1] = i >= 4 ? UINT64_C(0x4567456745674567) : UINT64_C(0x3333333333333333);
            unsigned rd = alias == 1 ? 8 : alias == 2 ? 9 : alias == 3 ? 0 : 10;
            uint32_t code[] = {SEM_R(8, 9, rd, 0, ops[i].fn), 0};
            unsigned arm = i * 4 + alias;
            run(l, arm, code, 2, 0, false);
            semantic_check(l, arm, 6,
                           s.gpr[rd == 8   ? 0
                                 : rd == 9 ? 1
                                           : 2],
                           rd ? ops[i].expected : SEM_SENTINEL);
        }

    semantic_cpu_end();
    semantic_finish(r, l);
}

static void likely(struct accu_result *r)
{
    struct semantic_log *l = &logs[8];
    semantic_reset(l, FIRST + (8));
    if (!semantic_cpu_begin(r))
        return;
    /* A taken branch executes the slot and skips the +2 marker. An untaken
       likely branch annuls its slot; an ordinary branch does not. */
    for (unsigned condition = 0; condition < 6; ++condition)
        for (unsigned taken = 0; taken < 2; ++taken)
            for (unsigned is_likely = 0; is_likely < 2; ++is_likely) {
                init();
                s.gpr[2] = s.gpr[3] = 0;
                s.gpr[0] = condition < 2 ? 7 : taken ? UINT64_MAX : 1;
                s.gpr[1] = (taken == (condition == 0)) ? 7 : 8;
                uint32_t branch;
                bool expected_taken;
                if (condition < 2) {
                    branch = SEM_I(4 + condition + is_likely * 16, 8, 9, 2);
                    expected_taken = taken;
                } else if (condition < 4) {
                    branch = SEM_I(6 + condition - 2 + is_likely * 16, 8, 0, 2);
                    expected_taken = condition == 2 ? taken : !taken;
                } else {
                    branch = SEM_I(1, 8, (condition - 4) + is_likely * 2, 2);
                    expected_taken = condition == 4 ? taken : !taken;
                }
                uint32_t code[] = {branch, SEM_I(9, 10, 10, 1), SEM_I(9, 11, 11, 2)};
                unsigned arm = condition * 4 + taken * 2 + is_likely;
                run(l, arm, code, 3, 0, false);
                semantic_check(l, arm, 6, s.gpr[2], expected_taken || !is_likely);
                semantic_check(l, arm, 7, s.gpr[3], expected_taken ? 0 : 2);
            }

    semantic_cpu_end();
    semantic_finish(r, l);
}

static void jump_links(struct accu_result *r)
{
    struct semantic_log *l = &logs[9];
    semantic_reset(l, FIRST + (9));
    if (!semantic_cpu_begin(r))
        return;
    for (unsigned alias = 0; alias < 3; ++alias) {
        init();
        s.gpr[0] = (int32_t)(SEM_CODE + 16);
        s.gpr[2] = s.gpr[3] = 0;

        unsigned rd = alias == 0 ? 9 : alias == 1 ? 8 : 0;
        uint32_t code[] = {SEM_R(8, 0, rd, 0, 9), SEM_R(rd, 0, 10, 0, 0x25), SEM_I(9, 11, 11, 1),
                           SEM_I(9, 11, 11, 2), SEM_I(9, 11, 11, 4)};
        run(l, alias, code, 5, 0, false);
        semantic_check(l, alias, 6, s.gpr[2], rd ? (uint64_t)(int64_t)(int32_t)(SEM_CODE + 8) : 0);
        semantic_check(l, alias, 7, s.gpr[3], 4);
    }
    semantic_cpu_end();
    semantic_finish(r, l);
}

#include "cpu_trapping_boundaries.inc"

static void overflow(struct accu_result *r)
{
    struct semantic_log *l = &logs[10];
    semantic_reset(l, FIRST + (10));
    if (!semantic_cpu_begin(r))
        return;
    for (unsigned op = 0; op < 6; ++op)
        for (unsigned delay = 0; delay < 2; ++delay)
            for (unsigned zero = 0; zero < 2; ++zero) {
                const bool wide = op & 1, sub = op >= 4;
                init();
                s.gpr[0] = wide ? UINT64_C(0x7fffffffffffffff) : 0x7fffffffu;
                s.gpr[1] = sub ? UINT64_MAX : 1;
                unsigned rd = zero ? 0 : 10;
                uint32_t insn = op < 2   ? SEM_R(8, 9, rd, 0, wide ? 0x2c : 0x20)
                                : op < 4 ? SEM_I(wide ? 0x18 : 8, 8, rd, 1)
                                         : SEM_R(8, 9, rd, 0, wide ? 0x2e : 0x22);
                uint32_t code[] = {delay ? SEM_I(4, 0, 0, 1) : insn, delay ? insn : 0};
                unsigned arm = op * 4 + delay * 2 + zero;
                run(l, arm, code, 2, 12, delay);
                semantic_check(l, arm, 6, s.gpr[2], SEM_SENTINEL);
            }

    overflow_boundary_arms(l);
    semantic_cpu_end();
    semantic_finish(r, l);
}

static void traps(struct accu_result *r)
{
    struct semantic_log *l = &logs[11];
    semantic_reset(l, FIRST + (11));
    if (!semantic_cpu_begin(r))
        return;
    static const unsigned funcs[] = {0x30, 0x31, 0x32, 0x33, 0x34, 0x36};
    static const unsigned immediate[] = {8, 9, 10, 11, 12, 14};
    for (unsigned kind = 0; kind < 6; ++kind)
        for (unsigned form = 0; form < 2; ++form)
            for (unsigned delay = 0; delay < 2; ++delay)
                for (unsigned value = 0; value < 4; ++value) {
                    init();
                    s.gpr[0] = value == 0 ? UINT64_MAX : value - 1;
                    s.gpr[1] = 1;
                    bool hit = kind == 0   ? value >= 2
                               : kind == 1 ? value != 1
                               : kind == 2 ? value < 2
                               : kind == 3 ? value == 1
                               : kind == 4 ? value == 2
                                           : value != 2;
                    uint32_t insn =
                        form ? SEM_I(1, 8, immediate[kind], 1) : SEM_R(8, 9, 0, 0, funcs[kind]);
                    uint32_t code[] = {delay ? SEM_I(4, 0, 0, 1) : insn, delay ? insn : 0};
                    unsigned arm = ((kind * 2 + form) * 2 + delay) * 4 + value;
                    run(l, arm, code, 2, hit ? 13 : 0, delay);
                    semantic_check(l, arm, 6, s.gpr[2], SEM_SENTINEL);
                }

    trap_boundary_arms(l);
    semantic_cpu_end();
    semantic_finish(r, l);
}

static void unaligned(struct accu_result *r)
{
    struct semantic_log *l = &logs[12];
    semantic_reset(l, FIRST + (12));
    if (!semantic_cpu_begin(r))
        return;
    volatile uint64_t *word = UncachedAddr(accu_scratch + 0x5000);
    data_cache_hit_writeback_invalidate(accu_scratch + 0x4ff0, 32);
    static const unsigned ops[] = {0x21, 0x23, 0x25, 0x27, 0x37, 0x29,
                                   0x2b, 0x3f, 0x31, 0x35, 0x39, 0x3d};

    for (unsigned i = 0; i < sizeof ops / sizeof *ops; ++i)
        for (unsigned delay = 0; delay < 2; ++delay) {
            init();
            s.gpr[0] = (int32_t)(uintptr_t)word;
            word[-1] = word[0] = word[1] = SEM_SENTINEL;
            s.fp[2] = SEM_SENTINEL;
            uint32_t insn = SEM_I(ops[i], 8, i >= 8 ? 4 : 10, 1);
            uint32_t code[] = {delay ? SEM_I(4, 0, 0, 1) : insn, delay ? insn : 0};
            bool store = (i >= 5 && i < 8) || i >= 10;
            unsigned arm = i * 2 + delay;
            run(l, arm, code, 2, store ? 5 : 4, delay);
            semantic_check(l, arm, 6, semantic_cpu_trap()->badvaddr,
                           (uint64_t)(int64_t)(int32_t)((uintptr_t)word + 1));
            semantic_check(l, arm, 7, s.gpr[2], SEM_SENTINEL);
            semantic_check(l, arm, 8, s.fp[2], SEM_SENTINEL);
            for (int g = -1; g <= 1; ++g)
                semantic_check(l, arm, 9 + g, word[g], SEM_SENTINEL);
        }

    semantic_cpu_end();
    semantic_finish(r, l);
}

static void hilo(struct accu_result *r)
{
    struct semantic_log *l = &logs[13];
    semantic_reset(l, FIRST + (13));
    if (!semantic_cpu_begin(r))
        return;
    static const struct {
        unsigned fn;
        uint64_t hi, lo;
    } cases[] = {
        {0x18, UINT64_MAX, UINT64_C(0xfffffffffffffff1)},
        {0x19, 2, UINT64_C(0xfffffffffffffff1)},
        {0x1c, UINT64_MAX, UINT64_C(0xfffffffffffffff1)},
        {0x1d, 2, UINT64_C(0xfffffffffffffff1)},
        {0x1a, 0, UINT64_MAX},
        {0x1b, 1, UINT64_C(0x33333332)},
        {0x1e, 0, UINT64_MAX},
        {0x1f, 1, UINT64_C(0x3333333333333332)},
    };

    for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
        init();
        s.gpr[0] = UINT64_C(0xfffffffffffffffb);
        s.gpr[1] = i < 4 ? 3 : 5;
        uint32_t code[] = {SEM_R(8, 9, 0, 0, cases[i].fn), SEM_R(0, 0, 10, 0, 0x10),
                           SEM_R(0, 0, 11, 0, 0x12)};
        run(l, i, code, 3, 0, false);
        semantic_check(l, i, 6, s.gpr[2], cases[i].hi);
        semantic_check(l, i, 7, s.gpr[3], cases[i].lo);
        semantic_check(l, i, 8, s.hi, cases[i].hi);
        semantic_check(l, i, 9, s.lo, cases[i].lo);
    }

    semantic_cpu_end();
    semantic_finish(r, l);
}

static void arithmetic_right_word(struct accu_result *r)
{
    struct semantic_log *l = &logs[14];
    semantic_reset(l, FIRST + 14);
    if (!semantic_cpu_begin(r))
        return;
    static const struct { uint64_t source, result; } cases[] = {
        {UINT64_C(0x0123456789abcdef), UINT64_C(0x00000000456789ab)},
        {UINT64_C(0xfedcba9876543210), UINT64_C(0xffffffffba987654)},
        {UINT64_C(0xffffffff89abcdef), UINT64_C(0xffffffffffff89ab)},
    };

    for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i)
        for (unsigned kx = 0; kx < 2; ++kx) {
            init();
            s.status = (s.status & ~0x80u) | (kx << 7);
            s.gpr[0] = cases[i].source;
            s.gpr[1] = 16;
            const uint32_t code[] = {SEM_R(0, 8, 10, 16, 3), SEM_R(9, 8, 11, 0, 7)};
            const unsigned arm = 2 * i + kx;
            run(l, arm, code, 2, 0, false);
            semantic_check(l, arm, 6, s.gpr[2], cases[i].result);
            semantic_check(l, arm, 7, s.gpr[3], cases[i].result);
        }

    semantic_cpu_end();
    semantic_finish(r, l);
}

static void multiply_word_width(struct accu_result *r)
{
    struct semantic_log *l = &logs[15];
    semantic_reset(l, FIRST + 15);
    if (!semantic_cpu_begin(r))
        return;
    static const struct { uint64_t rs, rt, product; } cases[] = {
        {UINT64_C(0xfffffffffffffffb), 3, UINT64_C(0xfffffffffffffff1)},
        {UINT64_C(0x0000000100000003), 5, UINT64_C(0x000000050000000f)},
        {5, UINT64_C(0x8000000100000003), UINT64_C(0x000000050000000f)},
        {5, UINT64_C(0x0000000400000003), UINT64_C(0xffffffec0000000f)},
        {UINT64_C(0x0000000100000003), UINT64_C(0x0000000400000003), UINT64_C(0xfffffff700000009)},
    };

    const uint32_t code[] = {SEM_R(8, 9, 0, 0, 0x18), 0, 0};
    for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
        init();
        s.gpr[0] = cases[i].rs;
        s.gpr[1] = cases[i].rt;
        run(l, i, code, 3, 0, false);
        semantic_check(l, i, 6, s.hi, (int64_t)(int32_t)(cases[i].product >> 32));
        semantic_check(l, i, 7, s.lo, (int64_t)(int32_t)cases[i].product);
    }

    semantic_cpu_end();
    semantic_finish(r, l);
}

struct divide_sample {
    uint64_t dividend, divisor, quotient, remainder;
};

struct divide_result { uint64_t lo, hi; };

static struct divide_result predict_divide(uint64_t rs, uint64_t rt)
{
    /* The two extra quantities are the three high bits of a 67-bit word
       and the carry out of its adder. Word DIV feeds in only 32 bits of rs. */
    const uint32_t numerator = rs & 0x80000000u ? -(uint32_t)rs : (uint32_t)rs;
    const uint64_t divisor = rt & 0x80000000u ? -rt : rt;
    const unsigned divisor_high = divisor >> 63 ? 7 : 0;
    uint64_t partial = 0;
    unsigned partial_high = 0, subtract = 1;
    uint32_t quotient = 0;
    for (unsigned bit = 32; bit--;) {
        const unsigned shifted_high = ((partial_high << 1) | (partial >> 63)) & 7;
        const uint64_t shifted = partial << 1 | ((numerator >> bit) & 1);

        const uint64_t addend = subtract ? ~divisor : divisor;
        const unsigned addend_high = subtract ? divisor_high ^ 7 : divisor_high;
        const uint64_t sum = shifted + addend;
        partial = sum + subtract;
        const unsigned high = shifted_high + addend_high + (sum < shifted) + (partial < sum);
        partial_high = high & 7;
        subtract = high >> 3;
        quotient = quotient << 1 | subtract;
    }

    if ((rs ^ rt) & 0x80000000u)
        quotient = -quotient;
    const uint32_t remainder = (uint32_t)rs - quotient * (uint32_t)rt;
    return (struct divide_result){(int64_t)(int32_t)quotient, (int64_t)(int32_t)remainder};
}

static void sample_divide(struct semantic_log *l, struct divide_sample *sample, unsigned arm)
{
    uint64_t lo, hi;
    __asm__ volatile(".set push; .set noreorder; .set nomacro; nop; nop;"
                     "div $zero,%2,%3; mflo %0; mfhi %1; .set pop"
                     : "=r"(lo), "=r"(hi) : "r"(sample->dividend), "r"(sample->divisor)
                     : "hi", "lo");
    sample->quotient = lo;
    sample->remainder = hi;

    const struct divide_result expected = predict_divide(sample->dividend, sample->divisor);
    semantic_check(l, arm, 6, lo, expected.lo);
    semantic_check(l, arm, 7, hi, expected.hi);
}

static uint32_t divide_random(uint32_t *state)
{
    uint32_t value = *state;
    value ^= value << 13;
    value ^= value >> 17;
    value ^= value << 5;
    return *state = value;
}

static void divide_holdout(struct semantic_log *l, struct divide_sample *samples, unsigned pairs)
{
    const uint32_t status = C0_STATUS();
    for (unsigned kx = 0; kx < 2; ++kx) {
        C0_WRITE_STATUS((status & ~0x80u) | (kx << 7));
        semantic_check(l, UINT32_MAX, 8, (C0_STATUS() >> 7) & 1, kx);
        uint32_t state = 0xa16f924d;
        for (unsigned i = 0; i < pairs; ++i) {
            const uint32_t dividend = divide_random(&state);
            const uint32_t dividend_high = divide_random(&state);
            const uint32_t divisor = divide_random(&state);
            const uint32_t divisor_high = divide_random(&state);
            const unsigned arm = kx * pairs + i;
            struct divide_sample *const sample = &samples[arm];
            sample->dividend = (uint64_t)dividend_high << 32 | dividend;
            switch (i & 3) {
            case 0:
                sample->divisor = (uint64_t)divisor_high << 32 | divisor;
                break;
            case 1:
                sample->divisor = (uint64_t)divisor_high << 32 | (uint32_t)((int)(divisor & 1023) - 512);
                break;
            case 2:
                sample->divisor = (UINT64_C(1) << (divisor_high & 63)) + (int)(divisor & 31) - 16;
                if (divisor_high >> 31)
                    sample->divisor = -sample->divisor;
                break;
            case 3:
                sample->divisor = (int64_t)(int32_t)divisor;
                break;
            }
            sample_divide(l, sample, arm);
            if (kx) {
                semantic_check(l, arm, 9, sample->quotient, samples[i].quotient);
                semantic_check(l, arm, 10, sample->remainder, samples[i].remainder);
            }
        }
    }

    C0_WRITE_STATUS(status);
    semantic_check(l, UINT32_MAX, 11, C0_STATUS(), status);
}

static void divide_survey(struct accu_result *r, struct semantic_log *l, unsigned profile)
{
    static const uint64_t dividends[] = {
        0, 1, 2, 3, 4, 101, 0x40000000, 0x7fffffff,
        UINT64_C(0xffffffff80000000), UINT64_C(0xffffffffaaaaaaab),
        UINT64_C(0xffffffffffffff9b), UINT64_C(0xfffffffffffffffd),
        UINT64_MAX, UINT64_C(0x8000000000000065), UINT64_C(0x5555555580000000),
    };
    static const uint32_t low[] = {
        0, 1, 2, 3, 4, 5, 7, 8, 31, 0x40000000, 0x7ffffffe, 0x7fffffff,
        0x80000000, 0x80000001, 0xaaaaaaab, 0xc0000000, 0xfffffff8, 0xfffffff9,
        0xfffffffb, 0xfffffffc, 0xfffffffd, 0xfffffffe, 0xffffffff,
    };
    static const uint32_t high[] = {
        0, 1, 2, 3, 4, 7, 8, 9, 0x40000000, 0x7fffffff, 0x80000000,
        0x80000001, 0x80000004, 0x80000007, 0x80000008, 0xfffffff7,
        0xfffffff8, 0xfffffffb, 0xfffffffe, 0xffffffff,
    };
    static const uint32_t walks[] = {3, 0x80000003, 0x7ffffffd, 0xfffffffd};
    enum {
        MATRIX = sizeof dividends / sizeof *dividends * (sizeof low / sizeof *low) * (sizeof high / sizeof *high),
        WALKS = 2 * 32 * (sizeof walks / sizeof *walks),
        HOLDOUT_PAIRS = 2048,
        SAMPLES = MATRIX + WALKS,
    };

    struct divide_survey_report {
        uint32_t magic, version, prid, status, samples, profile;
        struct semantic_log log;
        struct divide_sample sample[SAMPLES];
    };
    _Static_assert(2 * HOLDOUT_PAIRS <= SAMPLES &&
                   sizeof(struct divide_survey_report) <= ACCU_probe_packet_BYTES, "Division survey fits scratch");
    struct divide_survey_report *const report = (void *)ACCU_SCRATCH(probe_packet);
    report->magic = 0x44565331; /* DVS1 */
    report->version = 1;
    report->prid = accu_cpu_prid();
    report->status = C0_STATUS();
    report->samples = 0;
    report->profile = profile;
    if (profile == 2) {
        divide_holdout(l, report->sample, HOLDOUT_PAIRS);
        report->samples = 2 * HOLDOUT_PAIRS;
    } else {
        for (unsigned i = 0; i < sizeof high / sizeof *high; ++i)
            for (unsigned j = 0; j < sizeof low / sizeof *low; ++j)
                for (unsigned k = 0; k < sizeof dividends / sizeof *dividends; ++k) {
                    const unsigned arm = report->samples++;
                    struct divide_sample *const sample = &report->sample[arm];
                    sample->dividend = dividends[k];
                    sample->divisor = (uint64_t)high[i] << 32 | low[j];
                    sample_divide(l, sample, arm);
                }

        for (unsigned bit = 32; bit < 64; ++bit)
            for (unsigned clear = 0; clear < 2; ++clear)
                for (unsigned i = 0; i < sizeof walks / sizeof *walks; ++i) {
                    const unsigned arm = report->samples++;
                    struct divide_sample *const sample = &report->sample[arm];
                    const uint64_t upper = (UINT64_C(1) << bit) ^ (clear ? UINT64_C(0xffffffff00000000) : 0);
                    sample->dividend = 101;
                    sample->divisor = upper | walks[i];
                    sample_divide(l, sample, arm);
                }
    }

    semantic_finish(r, l);
    report->log = *l;
    accu_probe_capture(l->id, report, offsetof(struct divide_survey_report, sample) +
                                      report->samples * sizeof *report->sample);
}

/* Word division on a 64-bit register file has two width questions. Which operand
 * bits participate, and how are the quotient and remainder extended? */
static void divide_word_width(struct accu_result *r)
{
    struct semantic_log *l = &logs[16];
    semantic_reset(l, FIRST + 16);
    const unsigned profile = accu_test_argument();
    if (profile) {
        divide_survey(r, l, profile);
        return;
    }

    if (!semantic_cpu_begin(r))
        return;
    static const struct { uint64_t rs, rt; } cases[] = {
        {101, 3},
        {UINT64_C(0x8000000000000065), 3},
        {101, UINT64_C(0x0000000100000003)},
        {101, UINT64_C(0x7ffffff800000003)},
        {101, UINT64_C(0x80000007fffffffd)},
        {UINT64_C(0x00000000ffffff9b), UINT64_C(0xfffffff7fffffffd)},
        {101, UINT64_C(0x00000000fffffffd)},
        {101, UINT64_C(0xffffffff00000003)},
        {101, UINT64_C(0x8000000800000003)},
        {UINT64_C(0xffffffffffffff9b), UINT64_C(0x8000000800000003)},
        /* Both PAL captures vary these quotients beyond the alternating pattern. */
        {UINT64_C(0x1a79312058b39663), UINT64_C(0xbca10c145535098f)},
        {UINT64_C(0x39f1899f112d6bc4), UINT64_C(0xd6087d37490b4013)},
        {UINT64_C(0x80792f8c2e4b4f0c), UINT64_C(0x52e0215af8019a92)},
        {0, UINT64_C(0x0000000100000000)},
        {UINT64_C(0x80000000ffffff9b), 0},
        {UINT64_C(0xffffffff80000000), UINT64_MAX},
    };
    enum { CASES = sizeof cases / sizeof *cases };
    struct div_report {
        uint32_t magic, version;

        struct semantic_log log;
        struct { uint64_t quotient, remainder; } sample[CASES];
    };
    _Static_assert(sizeof(struct div_report) <= ACCU_probe_packet_BYTES, "Division capture fits scratch");
    struct div_report *const report = (void *)ACCU_SCRATCH(probe_packet);
    report->magic = 0x44565731; /* DVW1 */
    report->version = 1;
    const uint32_t code[] = {SEM_R(8, 9, 0, 0, 0x1a), 0, 0};
    for (unsigned i = 0; i < CASES; ++i) {
        init();
        s.gpr[0] = cases[i].rs;
        s.gpr[1] = cases[i].rt;
        run(l, i, code, 3, 0, false);
        report->sample[i].quotient = s.lo;
        report->sample[i].remainder = s.hi;

        const struct divide_result expected = predict_divide(cases[i].rs, cases[i].rt);
        semantic_check(l, i, 6, s.lo, expected.lo);
        semantic_check(l, i, 7, s.hi, expected.hi);
    }
    semantic_cpu_end();
    semantic_finish(r, l);
    report->log = *l;
    accu_probe_capture(l->id, report, sizeof *report);
}

static void load_interlock(struct accu_result *r)
{
    enum { REPEATS = 16, WARM_LINES = 12, VISITS = 2, BASE = (4 * REPEATS + 4) / 2 };
    enum { WORD0 = 0x31415926, WORD1 = 0x27182818, UPPER = 0x45670000 };
    static const struct { uint32_t first, follower, readback, value; bool stalls; } cases[] = {
        {SEM_I(35, 8, 9, 0), SEM_R(9, 0, 9, 0, 0x21), 0, WORD0, true}, /* LW / dependent ADDU */
        {SEM_I(35, 8, 9, 0), SEM_I(35, 8, 9, 4), 0, WORD1, true},      /* LW / LW with same rt */
        {SEM_I(35, 8, 9, 0), SEM_I(35, 8, 12, 4), SEM_R(12, 0, 9, 0, 0x25), WORD1, false},
        {SEM_I(35, 8, 9, 0), SEM_I(15, 0, 9, UPPER >> 16), 0, UPPER, true}, /* LUI rt */
        {SEM_I(35, 8, 9, 0), SEM_I(15, 9, 12, UPPER >> 16), SEM_R(12, 0, 9, 0, 0x25), UPPER, true}, /* LUI rs */
        {SEM_I(35, 8, 0, 0), SEM_I(15, 0, 9, UPPER >> 16), 0, UPPER, false}, /* LW $zero */
        {SEM_I(49, 8, 9, 0), SEM_I(49, 8, 9, 4), SEM_COP1(0, 9, 9, 0, 0), WORD1, true},
        {SEM_I(49, 8, 9, 0), SEM_I(49, 8, 12, 4), SEM_COP1(0, 9, 12, 0, 0), WORD1, false},
        {SEM_I(35, 8, 9, 0), SEM_I(49, 8, 9, 4), SEM_COP1(0, 9, 9, 0, 0), WORD1, false},
        {SEM_I(49, 8, 9, 0), SEM_I(35, 8, 9, 4), 0, WORD1, false},
    };
    enum { CASES = sizeof cases / sizeof *cases, WORDS = 1 + WARM_LINES + 2 + 4 + 4 * REPEATS + 1 + 2 };
    _Static_assert((WORDS + 2) * 4 <= WARM_LINES * 32, "Warm the complete load probe");
    struct load_report {
        uint32_t magic, version;

        struct semantic_log log;
        uint32_t count[VISITS][CASES][2];
    };
    _Static_assert(sizeof(struct load_report) <= ACCU_probe_packet_BYTES &&
                   ACCU_semantic_data_OFFSET % 32 == 0, "Load interlock scratch layout");
    uint32_t *const data = ACCU_SCRATCH_ARRAY(semantic_data, uint32_t);
    struct load_report *const report = (void *)ACCU_SCRATCH(probe_packet);
    struct semantic_log *l = &logs[17];
    semantic_reset(l, FIRST + 17);

    if (!semantic_cpu_begin(r))
        return;
    *report = (struct load_report){.magic = 0x4c444931, .version = 1}; /* LDI1 */
    data[0] = WORD0;
    data[1] = WORD1;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < CASES; ++i)
            for (unsigned pass = 0; pass < 2; ++pass) {
                const unsigned arm = visit ? CASES - 1 - i : i;
                const unsigned spaced = pass ^ visit;
                uint32_t code[WORDS];
                unsigned n = 0;
                code[n++] = SEM_I(15, 0, 12, SEM_CODE >> 16);
                for (unsigned line = 0; line < WARM_LINES; ++line)
                    code[n++] = SEM_I(0x2f, 12, 0x14, 32 * line); /* Fill I-cache line. */
                code[n++] = SEM_I(35, 8, 0, 0); /* Prime the D-cache line. */
                code[n++] = 0;
                code[n++] = 0x400a4800; /* MFC0 t2,Count */
                code[n++] = 0;
                code[n++] = 0;
                code[n++] = 0;
                for (unsigned j = 0; j < REPEATS; ++j) {
                    code[n++] = cases[arm].first;
                    code[n++] = spaced ? 0 : cases[arm].follower;
                    code[n++] = spaced ? cases[arm].follower : 0;
                    code[n++] = 0;
                }
                code[n++] = 0x400b4800; /* MFC0 t3,Count */
                code[n++] = cases[arm].readback;
                code[n++] = 0;
                init();
                s.gpr[0] = (int32_t)(uintptr_t)data;
                run(l, (visit * CASES + arm) * 2 + spaced, code, n, 0, false);
                semantic_check(l, (visit * CASES + arm) * 2 + spaced, 6, s.gpr[1], cases[arm].value);
                report->count[visit][arm][spaced] = (uint32_t)s.gpr[3] - (uint32_t)s.gpr[2];
            }
    semantic_cpu_end();

    semantic_finish(r, l);
    report->log = *l;
    accu_probe_capture(l->id, report, sizeof *report);
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned arm = 0; arm < CASES; ++arm) {
            const int32_t adjacent = report->count[visit][arm][0], spaced = report->count[visit][arm][1];
            const int32_t expected = cases[arm].stalls ? REPEATS / 2 : 0;
            accu_timing_check(r, spaced, BASE, BASE);
            accu_timing_check(r, adjacent - spaced, expected, expected);
        }
}

static void div_s(struct accu_result *r) { division(r, 0); }
static void div_u(struct accu_result *r) { division(r, 1); }
static void ddiv_s(struct accu_result *r) { division(r, 2); }
static void ddiv_u(struct accu_result *r) { division(r, 3); }
static void shift_w(struct accu_result *r) { shifts(r, 5); }
static void shift_d(struct accu_result *r) { shifts(r, 6); }
void accu_cpu_semantic_emit(unsigned id, const struct accu_result *r, struct text_chunk *c,
                            accu_text_line emit)
{
    if (r->kind != ACCU_SKIPPED && r->kind != ACCU_PENDING && id >= FIRST && id < FIRST + ROWS)
        semantic_emit(id, &logs[id - FIRST], c, emit);
}

#define ROW(id, name, fn) {id, name, fn, .emit = accu_cpu_semantic_emit, .flags = ACCU_TEST_QUIET}
static const struct accu_parameter_range divide_profiles[] = {
    {1, 1, 1, "Divisor and dividend sweep"}, {2, 2, 1, "Independent operands in both KX modes"},
};
static const struct accu_parameters divide_parameters = {.ranges = divide_profiles, .range_count = 2};
const struct accu_test_meta accu_divide_word_meta = {.parameters = &divide_parameters};
ACCU_TEST_TABLE(accu_cpu_semantic_tests) = {
    ROW(1600, "cpu.div.zero", div_s),
    ROW(1601, "cpu.divu.zero", div_u),
    ROW(1602, "cpu.ddiv.zero", ddiv_s),
    ROW(1603, "cpu.ddivu.zero", ddiv_u),
    ROW(1604, "cpu.div.signed-overflow", divide_edges),
    ROW(1605, "cpu.shift.word-aliases", shift_w),
    ROW(1606, "cpu.shift.doubleword-aliases", shift_d),
    ROW(1607, "cpu.alu.register-aliases", alu_alias),
    ROW(1608, "cpu.branch.likely-annul", likely),
    ROW(1609, "cpu.jalr.link-aliases", jump_links),
    ROW(1610, "cpu.overflow.frames", overflow),
    ROW(1611, "cpu.trap.predicates", traps),
    ROW(1612, "cpu.unaligned.frames", unaligned),
    ROW(1613, "cpu.hilo.immediate-read", hilo),
    ROW(1614, "cpu.sra.upper-word", arithmetic_right_word),
    ROW(1615, "cpu.mult.malformed-operands", multiply_word_width),
    {1616, "cpu.div.malformed-operands", divide_word_width, .emit = accu_cpu_semantic_emit,
     .flags = ACCU_TEST_QUIET, .meta = &accu_divide_word_meta},
    ROW(1617, "cpu.load.interlock-fields", load_interlock),
    {0},
};
