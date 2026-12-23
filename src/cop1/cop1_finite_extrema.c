#include "cop1_corner.h"

/* VR4300 UM 7.5 finite encodings and ch. 17 MUL/ADD. The product of the
 * largest finite value and the smallest normal is exactly 4 - 2^(2-p),
 * despite the extreme input exponents. All enables may remain set.
 * Cancellation at the largest exponent independently checks signed zero. */
enum { ID = 1824 };
static struct semantic_log extrema_log;
static void test(struct accu_result *r)
{
    semantic_reset(&extrema_log, ID);
    if (!semantic_cpu_begin(r)) return;
    unsigned arm = 0;
    for (unsigned d = 0; d < 2; ++d) {
        const uint64_t sign = d ? UINT64_C(0x8000000000000000) : 0x80000000u;
        const uint64_t tiny = d ? UINT64_C(0x0010000000000000) : 0x00800000u;
        const uint64_t huge = d ? UINT64_C(0x7fefffffffffffff) : 0x7f7fffffu;
        const uint64_t product = d ? UINT64_C(0x400fffffffffffff) : 0x407fffffu;
        for (unsigned swap = 0; swap < 2; ++swap)
            for (unsigned signs = 0; signs < 4; ++signs)
                for (unsigned rm = 0; rm < 4; ++rm)
                    for (unsigned fs = 0; fs < 2; ++fs)
                        for (unsigned enable = 0; enable < 2; ++enable)
                            for (unsigned delay = 0; delay < 2; ++delay, ++arm) {
                                const uint64_t a = (swap ? tiny : huge) | (signs & 1 ? sign : 0);
                                const uint64_t b = (swap ? huge : tiny) | (signs & 2 ? sign : 0);
                                const uint64_t out = product | ((signs == 1 || signs == 2) ? sign : 0);
                                cop1_corner_run(&extrema_log, arm, 16 + d, 2, a, b, out,
                                                 CORNER_CC | rm | (fs ? CORNER_FS : 0) |
                                                     (enable ? 0x7c << 5 : 0),
                                                 0, false, delay | ((swap + signs + rm + enable) & 2));
                            }
        for (unsigned neg = 0; neg < 2; ++neg)
            for (unsigned rm = 0; rm < 4; ++rm)
                for (unsigned shape = 0; shape < 4; ++shape, ++arm)
                    cop1_corner_run(&extrema_log, arm, 16 + d, 0, huge | (neg ? sign : 0),
                                     huge | (neg ? 0 : sign), rm == 3 ? sign : 0,
                                     CORNER_CC | rm | (0x7c << 5), 0, false, shape);
    }
    semantic_cpu_end(); semantic_finish(r, &extrema_log);
}
static void report(unsigned id, const struct accu_result *r, struct text_chunk *c,
                    accu_text_line emit)
{
    if (r->kind != ACCU_SKIPPED && r->kind != ACCU_PENDING)
        semantic_emit(id, &extrema_log, c, emit);
}
ACCU_TEST_TABLE(accu_cop1_finite_extrema) = {
    {1824, "cop1.extrema.exact-product-cancellation", test, .emit = report, .flags = ACCU_TEST_QUIET},
    {0},
};
