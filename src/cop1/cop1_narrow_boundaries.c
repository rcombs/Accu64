#include "cop1_corner.h"

/* VR4300 UM 7.4, 8.4, ch. 17 CVT.S and Appendix D. Values just above
 * FLT_MAX may round to FLT_MAX with IX only, or overflow, depending on RM.
 * Tininess and overflow are assessed after significand rounding; exact
 * single endpoints and neighboring doubles distinguish these paths. */
struct narrow_boundary {
    uint64_t input;
    uint32_t out[2][4];
    unsigned char flags[2][4], unsupported[2][4];
};
#include "cop1_narrow_vectors.inc"
enum { FIRST = 1816, ROWS = 2 };
static struct semantic_log logs[ROWS];

static void test(struct accu_result *r, unsigned row)
{
    struct semantic_log *l = &logs[row];
    semantic_reset(l, FIRST + row);
    if (!semantic_cpu_begin(r)) return;
    const struct narrow_boundary *v = row ? narrow_low : narrow_high;
    const unsigned count = row ? sizeof narrow_low / sizeof *v : sizeof narrow_high / sizeof *v;
    const unsigned enables[] = {0, CORNER_IX, row ? CORNER_UF : CORNER_OF};
    unsigned arm = 0;
    for (unsigned i = 0; i < count; ++i)
        for (unsigned rm = 0; rm < 4; ++rm)
            for (unsigned fs = 0; fs < (row ? 2 : 1); ++fs)
                for (unsigned en = 0; en < 3; ++en)
                    for (unsigned delay = 0; delay < 2; ++delay, ++arm) {
                        const unsigned flags = v[i].flags[fs][rm];
                        const bool unsupported = v[i].unsupported[fs][rm] ||
                            ((flags & CORNER_UF) && (enables[en] & (CORNER_UF | CORNER_IX)));
                        cop1_corner_run(l, arm, 17, 32, v[i].input,
                                         UINT64_C(0x0123456789abcdef), v[i].out[fs][rm],
                                         CORNER_CC | rm | (fs ? CORNER_FS : 0) | (enables[en] << 5),
                                         flags, unsupported, delay | ((i + rm + en) & 2));
                    }
    semantic_cpu_end();
    semantic_finish(r, l);
}
static void high(struct accu_result *r) { test(r, 0); }
static void low(struct accu_result *r) { test(r, 1); }
static void report(unsigned id, const struct accu_result *r, struct text_chunk *c,
                    accu_text_line emit)
{
    if (r->kind != ACCU_SKIPPED && r->kind != ACCU_PENDING)
        semantic_emit(id, &logs[id - FIRST], c, emit);
}
ACCU_TEST_TABLE(accu_cop1_narrow_boundaries) = {
    {1816, "cop1.boundary.double-to-single-high", high, .emit = report, .flags = ACCU_TEST_QUIET},
    {1817, "cop1.boundary.double-to-single-low", low, .emit = report, .flags = ACCU_TEST_QUIET},
    {0},
};
