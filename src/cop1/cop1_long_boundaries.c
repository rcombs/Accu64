#include "cop1_corner.h"

/* VR4300 UM ch. 17 CVT and ROUND/TRUNC/CEIL/FLOOR; Appendix D restrictions.
 * Long integer inputs have range [-2^55,2^55); float-to-long rejects |x|>=2^53.
 * Check the input boundary independently of rounding: an allowed input can
 * round to a floating result equal to the rejected integer endpoint.
 * nemu64-test 4e5d72c cop1/mod.rs CvtS, CvtD and ConvertToL directed cases. */
struct long_boundary { uint64_t input, out[4]; unsigned char flags[4], unsupported; };
#include "cop1_long_vectors.inc"
enum { FIRST = 1810, ROWS = 4 };
static struct semantic_log logs[ROWS];

static void test(struct accu_result *r, unsigned row)
{
    struct semantic_log *l = &logs[row];
    semantic_reset(l, FIRST + row);
    if (!semantic_cpu_begin(r)) return;
    const bool d = row & 1, to_long = row >= 2;
    const struct long_boundary *v = to_long ? (d ? fp_to_long_64 : fp_to_long_32)
                                           : (d ? long_to_fp_64 : long_to_fp_32);
    const unsigned count = to_long ? sizeof fp_to_long_32 / sizeof *v
                                    : sizeof long_to_fp_32 / sizeof *v;
    unsigned arm = 0;
    for (unsigned i = 0; i < count; ++i)
        for (unsigned variant = 0; variant < (to_long ? 8 : 4); ++variant)
            for (unsigned enable = 0; enable < 2; ++enable)
                for (unsigned delay = 0; delay < 2; ++delay, ++arm) {
                    const unsigned fn = to_long ? (variant < 4 ? 37 : 8 + variant - 4)
                                                : (d ? 33 : 32);
                    const unsigned rm = variant & 3;
                    /* Fixed-rounding instructions ignore the opposite FCSR RM. */
                    const unsigned initial_rm = variant < 4 ? rm : 3 - rm;
                    const uint32_t initial = CORNER_CC | initial_rm |
                                              (enable ? CORNER_IX << 5 : 0);
                    cop1_corner_run(l, arm, to_long ? 16 + d : 21, fn, v[i].input,
                                     UINT64_C(0x0123456789abcdef), v[i].out[rm], initial,
                                     v[i].flags[rm], v[i].unsupported,
                                     delay | ((i + variant + enable) & 2));
                }
    semantic_cpu_end();
    semantic_finish(r, l);
}
static void s_from_l(struct accu_result *r) { test(r, 0); }
static void d_from_l(struct accu_result *r) { test(r, 1); }
static void l_from_s(struct accu_result *r) { test(r, 2); }
static void l_from_d(struct accu_result *r) { test(r, 3); }
static void report(unsigned id, const struct accu_result *r, struct text_chunk *c,
                    accu_text_line emit)
{
    if (r->kind != ACCU_SKIPPED && r->kind != ACCU_PENDING)
        semantic_emit(id, &logs[id - FIRST], c, emit);
}
#define ROW(id, name, fn) {id, name, fn, .emit = report, .flags = ACCU_TEST_QUIET}
ACCU_TEST_TABLE(accu_cop1_long_boundaries) = {
    ROW(1810, "cop1.boundary.cvt-s-l", s_from_l),
    ROW(1811, "cop1.boundary.cvt-d-l", d_from_l),
    ROW(1812, "cop1.boundary.long-from-single", l_from_s),
    ROW(1813, "cop1.boundary.long-from-double", l_from_d),
    {0},
};
