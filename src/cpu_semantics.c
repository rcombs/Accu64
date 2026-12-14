#include "semantic.h"
#include "rdram_fixtures.h"
#include <string.h>

enum { FIRST = 1600, ROWS = 14 };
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
    {0},
};
