#include "cop1_corner.h"

/* VR4300 UM 7.4 table 7-2 and 8.4: flushed underflow is UF+IX, even
 * for an exact mathematical subnormal. Directed rounding away from zero
 * produces the signed minimum normal. Enabling UF or IX changes this to
 * Unimplemented Operation, not an ordinary enabled UF/IX exception.
 * All operands are normal: tiny-result and subnormal-input paths differ. */
enum { FIRST = 1814, ROWS = 2 };
static struct semantic_log logs[ROWS];

static void test(struct accu_result *r, unsigned row)
{
    struct semantic_log *l = &logs[row];
    semantic_reset(l, FIRST + row);
    if (!semantic_cpu_begin(r)) return;
    const bool d = row != 0;
    const uint64_t sign = d ? UINT64_C(0x8000000000000000) : 0x80000000u;
    const uint64_t tiny = d ? UINT64_C(0x0010000000000000) : 0x00800000u;
    const uint64_t one = d ? UINT64_C(0x3ff0000000000000) : 0x3f800000u;
    const uint64_t half = d ? UINT64_C(0x3fe0000000000000) : 0x3f000000u;
    const uint64_t two = d ? UINT64_C(0x4000000000000000) : 0x40000000u;
    const unsigned enables[] = {0, CORNER_UF, CORNER_IX, CORNER_UF | CORNER_IX, CORNER_IV};
    unsigned arm = 0;
    for (unsigned op = 0; op < 5; ++op)
        for (unsigned neg = 0; neg < 2; ++neg)
            for (unsigned rm = 0; rm < 4; ++rm)
                for (unsigned flush = 0; flush < 2; ++flush)
                    for (unsigned en = 0; en < 5; ++en)
                        for (unsigned delay = 0; delay < 2; ++delay, ++arm) {
                            const uint64_t s = neg ? sign : 0;
                            const unsigned fn = op == 0 || op == 4 ? 2 : op == 1 ? 3 : op == 2 ? 0 : 1;
                            const uint64_t a = (op == 2 || op == 3 ? tiny + 1 : tiny) | s;
                            const uint64_t b = op == 0 ? half : op == 1 ? two :
                                               op == 2 ? tiny | (s ^ sign) : op == 3 ? tiny | s : one;
                            const bool underflow = op != 4;
                            const bool unsupported = underflow &&
                                (!flush || (enables[en] & (CORNER_UF | CORNER_IX)));
                            const uint64_t out = s | (!underflow || rm == (neg ? 3 : 2) ? tiny : 0);
                            cop1_corner_run(l, arm, 16 + d, fn, a, b, out,
                                             CORNER_CC | rm | (flush ? CORNER_FS : 0) |
                                                 (enables[en] << 5),
                                             underflow ? CORNER_UF | CORNER_IX : 0,
                                             unsupported, delay | ((op + neg + rm + en) & 2));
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
ACCU_TEST_TABLE(accu_cop1_underflow_corners) = {
    {1814, "cop1.underflow.single-rounding-enables", single, .emit = report, .flags = ACCU_TEST_QUIET},
    {1815, "cop1.underflow.double-rounding-enables", dbl, .emit = report, .flags = ACCU_TEST_QUIET},
    {0},
};
