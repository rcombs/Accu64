#include "cop1_corner.h"

/* VR4300 UM 7.4 and ch. 8: enabled IEEE exceptions suppress destination
 * writes and Flag accumulation but retain every raised Cause bit. Overflow
 * also raises IX, even when its directed result would be finite. UF's special
 * Unimplemented path is covered separately. Explicit finite inputs make the
 * same ordinary arithmetic operation pass masked and trap enabled. */
struct arithmetic_trap_boundary {
    unsigned fn;
    uint64_t a, b, out[4];
    unsigned char flags[4];
};
#include "cop1_trap_vectors.inc"
enum { FIRST = 1825, ROWS = 2 };
/* Retain reports outside the crowded resident fixture window. The existing
 * trace-state section precedes the fixed SP save area and trace archive. */
static struct semantic_log logs[ROWS]
    __attribute__((section(".accu64_trace_state.cop1_arithmetic_traps")));

static void test(struct accu_result *r, unsigned row)
{
    struct semantic_log *l = &logs[row];
    semantic_reset(l, FIRST + row);
    if (!semantic_cpu_begin(r))
        return;
    const bool d = row != 0;
    const uint64_t sign = d ? UINT64_C(0x8000000000000000) : 0x80000000u;
    const uint64_t one = d ? UINT64_C(0x3ff0000000000000) : 0x3f800000u;
    const uint64_t two = d ? UINT64_C(0x4000000000000000) : 0x40000000u;
    const uint64_t inf = d ? UINT64_C(0x7ff0000000000000) : 0x7f800000u;
    const unsigned enables[] = {0, CORNER_IX, CORNER_OF, CORNER_DZ, CORNER_IV, 0x7c};
    unsigned arm = 0;
    for (unsigned i = 0; i < 16; ++i)
        for (unsigned rm = 0; rm < 4; ++rm)
            for (unsigned en = 0; en < 6; ++en)
                for (unsigned delay = 0; delay < 2; ++delay, ++arm) {
                    unsigned fn, flags;
                    uint64_t a, b, out;
                    if (i < 10) {
                        const struct arithmetic_trap_boundary *v = &trap_vectors[row][i];
                        fn = v->fn;
                        a = v->a;
                        b = v->b;
                        out = v->out[rm];
                        flags = v->flags[rm];
                    } else {
                        const bool neg = i & 1, overflow = i < 12;
                        const uint64_t s = neg ? sign : 0;
                        fn = overflow ? 2 : 3;
                        a = (overflow ? inf - 1 : one) | s;
                        b = overflow ? two : i >= 14 ? sign : 0;
                        const bool round_inf = rm == 0 || rm == (neg ? 3 : 2);
                        out = (overflow && !round_inf ? inf - 1 : inf) |
                              (s ^ (!overflow && i >= 14 ? sign : 0));
                        flags = overflow ? CORNER_OF | CORNER_IX : CORNER_DZ;
                    }
                    cop1_corner_run(l, arm, 16 + d, fn, a, b, out,
                                    CORNER_CC | CORNER_UF | rm | (enables[en] << 5), flags, false,
                                    delay | ((i + rm + en) & 2));
                }
    semantic_cpu_end();
    semantic_finish(r, l);
}
static void single(struct accu_result *r) { test(r, 0); }
static void dbl(struct accu_result *r) { test(r, 1); }
static void report(unsigned id, const struct accu_result *r, struct text_chunk *c,
                   accu_text_line emit)
{
    if (r->kind != ACCU_SKIPPED && r->kind != ACCU_PENDING)
        semantic_emit(id, &logs[id - FIRST], c, emit);
}
ACCU_TEST_TABLE(accu_cop1_arithmetic_traps) = {
    {1825, "cop1.traps.single-arithmetic-enables", single, .emit = report,
     .flags = ACCU_TEST_QUIET},
    {1826, "cop1.traps.double-arithmetic-enables", dbl, .emit = report, .flags = ACCU_TEST_QUIET},
    {0},
};
