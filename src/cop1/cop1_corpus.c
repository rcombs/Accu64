#include "cpu/semantic.h"

struct cop1_corpus_vector {
    uint64_t a, b, out;
    uint32_t fcsr, trap;
};
#include "cop1_corpus_vectors.inc"
enum { FIRST = 2280, ROWS = 10 };
static struct semantic_log logs[ROWS];

/* Use the precomputed bit patterns for both inputs and reference results.
 * Computing the answer with the target FPU would reproduce the very rounding or
 * exception error this row should catch. */
static void test(struct accu_result *r, unsigned row)
{
    struct semantic_log *l = &logs[row];
    semantic_reset(l, FIRST + row);
    if (!semantic_cpu_begin(r))
        return;
    bool wide = row >= 5;
    for (unsigned arm = 0; arm < COP1_CORPUS_CASES; ++arm) {
        const struct cop1_corpus_vector *v = &cop1_corpus[row][arm];

        struct semantic_cpu s = semantic_cpu_init();
        s.fp[0] = v->a;
        s.fp[1] = v->b;
        s.fp[2] = SEM_SENTINEL;
        s.fcsr = arm & 3;
        bool delay = (arm >> 2) & 1;
        uint32_t op = SEM_COP1(16 + wide, 2, 0, 4, row % 5);
        uint32_t code[] = {delay ? SEM_I(4, 0, 0, 1) : op, delay ? op : 0};
        semantic_cpu_run(&s, code, 2);

        const volatile struct semantic_trap *t = semantic_cpu_trap();
        unsigned before = l->failures;
        semantic_check(l, arm, 0, t->hits, v->trap);
        if (v->trap) {
            semantic_check(l, arm, 1, (t->cause >> 2) & 31, 15);
            semantic_check(l, arm, 2, t->epc, SEM_CODE);
            semantic_check(l, arm, 3, t->cause >> 31, delay);
            semantic_check(l, arm, 4, s.fp[2], SEM_SENTINEL);
        } else
            semantic_check(l, arm, 4, wide ? s.fp[2] : (uint32_t)s.fp[2], v->out);
        semantic_check(l, arm, 5, v->trap ? t->fcsr : s.fcsr, v->fcsr);

        if (!before && l->failures) {
            l->cause = t->cause;
            l->epc = t->epc;
            l->status = t->status;
            l->fcsr = v->trap ? t->fcsr : s.fcsr;
        }
    }
    semantic_cpu_end();
    semantic_finish(r, l);
}

#define WRAP(n)                                                                                    \
    static void test##n(struct accu_result *r) { test(r, n); }
WRAP(0)
WRAP(1) WRAP(2) WRAP(3) WRAP(4) WRAP(5) WRAP(6) WRAP(7) WRAP(8)
    WRAP(9) void accu_cop1_corpus_emit(unsigned id, const struct accu_result *r,
                                       struct text_chunk *c, accu_text_line emit)
{
    if (r->kind != ACCU_SKIPPED && r->kind != ACCU_PENDING && id >= FIRST && id < FIRST + ROWS)
        semantic_emit(id, &logs[id - FIRST], c, emit);
}

#define ROW(n, name) {FIRST + n, "cop1.corpus." name, test##n, .emit = accu_cop1_corpus_emit, .flags = ACCU_TEST_QUIET}
ACCU_TEST_TABLE(accu_cop1_corpus_tests) = {
    ROW(0, "add-s"),
    ROW(1, "sub-s"),
    ROW(2, "mul-s"),
    ROW(3, "div-s"),
    ROW(4, "sqrt-s"),
    ROW(5, "add-d"),
    ROW(6, "sub-d"),
    ROW(7, "mul-d"),
    ROW(8, "div-d"),
    ROW(9, "sqrt-d"),
    {0},
};
