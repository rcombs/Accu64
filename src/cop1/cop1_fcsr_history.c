#include "cop1_corner.h"

/* VR4300 UM 7.4: Cause describes the latest computation, Flags accumulate,
 * and MOV preserves both. Seed every masked Cause combination with independent
 * sticky Flags and complementary enables, then run an exact operation.
 * Also observe DIV -> MOV -> exact ADD within one guest, without resetting
 * FCSR between operations. CFC1 snapshots expose each intermediate state. */
enum { FIRST = 1822, ROWS = 2 };
static struct semantic_log logs[ROWS];

static void sequence(struct semantic_log *l, unsigned arm, bool d, unsigned rm,
                       bool flush, bool delay)
{
    const uint64_t one = d ? UINT64_C(0x3ff0000000000000) : 0x3f800000u;
    const uint64_t two = d ? UINT64_C(0x4000000000000000) : 0x40000000u;
    const uint64_t inf = d ? UINT64_C(0x7ff0000000000000) : 0x7f800000u;
    const uint32_t initial = CORNER_CC | CORNER_IV | (CORNER_IX << 10) |
                              (CORNER_IV << 5) | rm | (flush ? CORNER_FS : 0);
    const uint32_t after_div = (initial & ~0x3f000u) | CORNER_DZ | (CORNER_DZ << 10);
    const uint32_t after_add = after_div & ~0x3f000u;
    struct semantic_cpu s = semantic_cpu_init();
    s.fp[0] = one; s.fp[1] = 0; s.fp[2] = SEM_SENTINEL;
    s.fp[3] = UINT64_C(0x0123456789abcdef);
    s.fcsr = initial;
    s.hi = SEM_SENTINEL; s.lo = ~SEM_SENTINEL;
    const uint32_t mov = SEM_COP1(16 + d, 0, 4, 6, 6);
    const uint32_t code[] = {
        SEM_COP1(16 + d, 2, 0, 4, 3), /* masked DZ */
        SEM_COP1(2, 8, 31, 0, 0),    /* CFC1 t0,FCSR */
        delay ? SEM_I(4, 0, 0, 1) : mov, delay ? mov : 0,
        SEM_COP1(2, 9, 31, 0, 0),
        SEM_COP1(16 + d, 0, 0, 4, 0), /* exact ADD */
        SEM_COP1(2, 10, 31, 0, 0), SEM_I(9, 0, 11, 1),
    };
    semantic_cpu_run(&s, code, sizeof code / sizeof *code);
    const unsigned before = l->failures;
    semantic_frame(l, arm, &s, 0, 0, SEM_CODE, false);
    semantic_check(l, arm, 8, s.gpr[0], after_div);
    semantic_check(l, arm, 9, s.gpr[1], after_div);
    semantic_check(l, arm, 10, s.gpr[2], after_add);
    semantic_check(l, arm, 11, s.fcsr, after_add);
    semantic_check(l, arm, 12, s.fp[0], one);
    semantic_check(l, arm, 13, s.fp[1], 0);
    semantic_check(l, arm, 14, s.fp[2], two);
    semantic_check(l, arm, 15, s.fp[3], inf);
    semantic_check(l, arm, 16, s.gpr[3], 1);
    semantic_check(l, arm, 17, s.hi, SEM_SENTINEL);
    semantic_check(l, arm, 18, s.lo, ~SEM_SENTINEL);
    if (!before && l->failures) {
        const struct semantic_trap t = *semantic_cpu_trap();
        l->cause = t.cause; l->epc = t.epc; l->status = t.status;
        l->fcsr = t.hits ? t.fcsr : s.fcsr;
    }
}

static void test(struct accu_result *r, unsigned row)
{
    struct semantic_log *l = &logs[row];
    semantic_reset(l, FIRST + row);
    if (!semantic_cpu_begin(r)) return;
    const bool d = row != 0;
    const uint64_t one = d ? UINT64_C(0x3ff0000000000000) : 0x3f800000u;
    const uint64_t four = d ? UINT64_C(0x4010000000000000) : 0x40800000u;
    const uint64_t two = d ? UINT64_C(0x4000000000000000) : 0x40000000u;
    const uint64_t sign = d ? UINT64_C(0x8000000000000000) : 0x80000000u;
    unsigned arm = 0;
    for (unsigned seed = 0; seed < 32; ++seed)
        for (unsigned op = 0; op < 6; ++op)
            for (unsigned delay = 0; delay < 2; ++delay, ++arm) {
                const unsigned causes = seed << 2;
                const unsigned flags = ((seed * 13) & 31) << 2;
                const uint32_t initial = (causes << 10) | flags | ((0x7c ^ causes) << 5) |
                    (seed & 3) | (seed & 4 ? CORNER_CC : 0) | (seed & 8 ? CORNER_FS : 0);
                const unsigned fmt = op == 5 ? 20 : 16 + d;
                const unsigned fn = op == 0 ? 0 : op == 1 ? 4 : op == 2 ? 5 :
                                      op == 3 ? 7 : op == 4 ? 6 : 32 + d;
                const uint64_t a = op == 1 ? four : op == 2 ? one | sign : op == 5 ? 1 : one;
                const uint64_t out = op < 2 ? two : op == 3 ? one | sign : one;
                cop1_corner_run(l, arm, fmt, fn, a, one, out, initial, 0, false,
                                 delay | ((seed + op) & 2));
            }
    for (unsigned rm = 0; rm < 4; ++rm)
        for (unsigned fs = 0; fs < 2; ++fs)
            for (unsigned delay = 0; delay < 2; ++delay, ++arm)
                sequence(l, arm, d, rm, fs, delay);
    semantic_cpu_end(); semantic_finish(r, l);
}
static void single(struct accu_result *r) { test(r, 0); }
static void dbl(struct accu_result *r) { test(r, 1); }
static void report(unsigned id, const struct accu_result *r, struct text_chunk *c,
                    accu_text_line emit)
{
    if (r->kind != ACCU_SKIPPED && r->kind != ACCU_PENDING)
        semantic_emit(id, &logs[id - FIRST], c, emit);
}
ACCU_TEST_TABLE(accu_cop1_fcsr_history) = {
    {1822, "cop1.fcsr.single-history", single, .emit = report, .flags = ACCU_TEST_QUIET},
    {1823, "cop1.fcsr.double-history", dbl, .emit = report, .flags = ACCU_TEST_QUIET},
    {0},
};
