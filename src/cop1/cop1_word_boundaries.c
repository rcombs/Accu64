#include "cop1_corner.h"

/* VR4300 UM ch. 17 conversion instructions and Appendix D. Rounding into
 * or out of signed-word range must be decided before integer overflow.
 * Word results are sign extended across the entire FPR. All fixed-rounding
 * encodings are checked with the opposing FCSR mode and IX enabled/masked.
 * This complements CVT.W.S 2291 and the long boundary rows. */
struct word_boundary {
    uint64_t input, out[4];
    unsigned char flags[4], unsupported[4];
};
#include "cop1_word_vectors.inc"
enum { FIRST = 1827, ROWS = 4 };
/* These reports must survive other tests, so use retained trace state rather
 * than the expiring test scratch or the crowded resident fixture window. */
static struct semantic_log logs[ROWS]
    __attribute__((section(".accu64_trace_state.cop1_word_boundaries")));
static void test(struct accu_result *r, unsigned row)
{
    struct semantic_log *l = &logs[row];
    semantic_reset(l, FIRST + row);
    if (!semantic_cpu_begin(r))
        return;
    const bool from_word = row == 2;
    const struct word_boundary *v = from_word ? single_from_word
                                    : row     ? word_from_64
                                              : word_from_32;
    const unsigned count = from_word ? sizeof single_from_word / sizeof *v
                           : row     ? sizeof word_from_64 / sizeof *v
                                     : sizeof word_from_32 / sizeof *v;
    unsigned arm = 0;
    for (unsigned i = 0; i < count; ++i)
        for (unsigned variant = 0; variant < (from_word ? 4 : 8); ++variant)
            for (unsigned enable = 0; enable < 2; ++enable)
                for (unsigned delay = 0; delay < 2; ++delay, ++arm) {
                    const unsigned rm = variant & 3;
                    const unsigned fn = from_word ? 32 : variant < 4 ? 36 : 12 + variant - 4;
                    const unsigned fs = (i + variant + enable) & 1;
                    cop1_corner_run(l, arm, from_word ? 20 : 16 + row, fn, v[i].input,
                                    UINT64_C(0x0123456789abcdef), v[i].out[rm],
                                    CORNER_CC | CORNER_UF | (variant < 4 ? rm : 3 - rm) |
                                        (fs ? CORNER_FS : 0) | (enable ? CORNER_IX << 5 : 0),
                                    v[i].flags[rm], v[i].unsupported[rm],
                                    delay | ((i + variant + enable) & 2));
                }
    semantic_cpu_end();
    semantic_finish(r, l);
}
static void word_s(struct accu_result *r) { test(r, 0); }
static void word_d(struct accu_result *r) { test(r, 1); }
static void single_w(struct accu_result *r) { test(r, 2); }
/* A normal source far below one is an inexact integer conversion, not an
 * FP underflow. Directed rounding still yields +1 or -1, even with FS set.
 * Subnormal sources instead take Unimplemented regardless of FS/enables.
 * nemu64-test ConvertToL includes these tiny-source cases. */
static void tiny_integer(struct accu_result *r)
{
    struct semantic_log *l = &logs[3];
    semantic_reset(l, FIRST + 3);
    if (!semantic_cpu_begin(r))
        return;
    unsigned arm = 0;
    for (unsigned d = 0; d < 2; ++d)
        for (unsigned kind = 0; kind < 2; ++kind)
            for (unsigned neg = 0; neg < 2; ++neg)
                for (unsigned variant = 0; variant < 16; ++variant)
                    for (unsigned fs = 0; fs < 2; ++fs)
                        for (unsigned enable = 0; enable < 2; ++enable)
                            for (unsigned delay = 0; delay < 2; ++delay, ++arm) {
                                const unsigned rm = variant & 3;
                                const unsigned fn = variant < 4    ? 36
                                                    : variant < 8  ? 37
                                                    : variant < 12 ? 12 + rm
                                                                   : 8 + rm;
                                const uint64_t tiny =
                                    d ? UINT64_C(0x0010000000000000) : 0x00800000u;
                                const uint64_t source = kind ? (variant & 1 ? tiny - 1 : 1) : tiny;
                                const uint64_t sign =
                                    d ? UINT64_C(0x8000000000000000) : 0x80000000u;
                                const uint64_t out =
                                    rm == (neg ? 3 : 2) ? (neg ? UINT64_MAX : 1) : 0;
                                cop1_corner_run(
                                    l, arm, 16 + d, fn, source | (neg ? sign : 0),
                                    UINT64_C(0x0123456789abcdef), out,
                                    CORNER_CC | CORNER_UF | (variant < 8 ? rm : 3 - rm) |
                                        (fs ? CORNER_FS : 0) | (enable ? CORNER_IX << 5 : 0),
                                    CORNER_IX, kind != 0, delay | ((variant + fs + neg) & 2));
                            }
    semantic_cpu_end();
    semantic_finish(r, l);
}
static void report(unsigned id, const struct accu_result *r, struct text_chunk *c,
                   accu_text_line emit)
{
    if (r->kind != ACCU_SKIPPED && r->kind != ACCU_PENDING)
        semantic_emit(id, &logs[id - FIRST], c, emit);
}
#define ROW(id, name, fn) {id, name, fn, .emit = report, .flags = ACCU_TEST_QUIET}
ACCU_TEST_TABLE(accu_cop1_word_boundaries) = {
    ROW(1827, "cop1.traps.word-from-single", word_s),
    ROW(1828, "cop1.traps.word-from-double", word_d),
    ROW(1829, "cop1.traps.single-from-word", single_w),
    ROW(1830, "cop1.traps.tiny-input-to-integer", tiny_integer),
    {0},
};
