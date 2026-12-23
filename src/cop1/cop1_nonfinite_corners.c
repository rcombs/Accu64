#include "cop1_corner.h"

/* VR4300 UM ch. 8, ch. 17 and Appendix D. Legacy NaN class bits differ
 * from modern host conventions. A subnormal or unsupported NaN operand
 * takes Unimplemented even when the other operand would raise Invalid.
 * MOV is a full FPR bit copy, including the upper half of a single value;
 * ABS/NEG, SQRT and conversions classify operands and update exception state. */
enum { FIRST = 1818, ROWS = 4 };
static struct semantic_log logs[ROWS];

static void binary(struct accu_result *r, unsigned row)
{
    struct semantic_log *l = &logs[row];
    semantic_reset(l, FIRST + row);
    if (!semantic_cpu_begin(r)) return;
    const bool d = row & 1;
    const uint64_t sign = d ? UINT64_C(0x8000000000000000) : 0x80000000u;
    const uint64_t one = d ? UINT64_C(0x3ff0000000000000) : 0x3f800000u;
    const uint64_t inf = d ? UINT64_C(0x7ff0000000000000) : 0x7f800000u;
    const uint64_t iv_nan = inf | (d ? UINT64_C(0x0008000000001234) : 0x00401234u);
    const uint64_t e_nan = inf | 0x1234;
    const uint64_t canonical = d ? UINT64_C(0x7ff7ffffffffffff) : 0x7fbfffffu;
    unsigned arm = 0;
    for (unsigned fn = 0; fn < 4; ++fn)
        for (unsigned kind = 0; kind < 15; ++kind)
            for (unsigned neg = 0; neg < 2; ++neg)
                for (unsigned fs = 0; fs < 2; ++fs)
                    for (unsigned enable = 0; enable < 2; ++enable)
                        for (unsigned delay = 0; delay < 2; ++delay, ++arm) {
                            uint64_t a = one, b = one, out = canonical;
                            const uint64_t s = neg ? sign : 0;
                            switch (kind) {
                            case 0: a = inf; b = fn == 0 ? inf | sign : fn == 2 ? 0 : inf; break;
                            case 1:
                                a = fn == 0 || fn == 3 ? inf | sign : fn == 2 ? 0 : inf;
                                b = fn == 1 ? inf | sign : inf;
                                if (fn == 1) out = inf | s;
                                break;
                            case 2: a = iv_nan; break;
                            case 3: b = iv_nan; break;
                            case 4: a = e_nan; break;
                            case 5: b = e_nan; break;
                            case 6: a = iv_nan; b = e_nan; break;
                            case 7: a = e_nan; b = iv_nan; break;
                            case 8: a = iv_nan; b = 1; break;
                            case 9: a = 1; b = iv_nan; break;
                            case 10: a = inf; out = fn < 2 ? inf | s : inf; break;
                            case 11: b = inf; out = fn == 0 ? inf | s : fn == 1 ? inf | (s ^ sign) : fn == 2 ? inf : 0; break;
                            case 12: a = 1; b = 0; break;
                            case 13: a = inf; b = 0; out = fn == 2 ? canonical : fn < 2 ? inf | s : inf; break;
                            case 14:
                                b = inf | sign;
                                out = fn == 0 ? inf | (s ^ sign) : fn == 1 ? inf | s : fn == 2 ? inf | sign : sign;
                                break;
                            }
                            a ^= s; b ^= s;
                            const bool unsupported = (kind >= 4 && kind <= 9) || kind == 12;
                            const unsigned flags = (kind < 4 && !(kind == 1 && fn == 1)) ||
                                                   (kind == 13 && fn == 2) ? CORNER_IV : 0;
                            const unsigned enabled = kind >= 12 && fn == 3 ? CORNER_DZ : CORNER_IV;
                            cop1_corner_run(l, arm, 16 + d, fn, a, b, out,
                                             CORNER_CC | ((kind + fn) & 3) |
                                                 (fs ? CORNER_FS : 0) |
                                                 (enable ? enabled << 5 : 0),
                                             flags, unsupported, delay | ((kind + fn + fs + enable) & 2));
                        }
    semantic_cpu_end(); semantic_finish(r, l);
}

static void unary(struct accu_result *r, unsigned row)
{
    struct semantic_log *l = &logs[row];
    semantic_reset(l, FIRST + row);
    if (!semantic_cpu_begin(r)) return;
    const bool d = row & 1;
    const uint64_t sign = d ? UINT64_C(0x8000000000000000) : 0x80000000u;
    const uint64_t one = d ? UINT64_C(0x3ff0000000000000) : 0x3f800000u;
    const uint64_t inf = d ? UINT64_C(0x7ff0000000000000) : 0x7f800000u;
    const uint64_t values[] = {0, one, inf,
        inf | (d ? UINT64_C(0x0008000000001234) : 0x00401234u),
        inf | (d ? UINT64_C(0x000fffffffffffff) : 0x007fffffu),
        inf | 0x1234, d ? UINT64_C(0x7ff7ffffffffffff) : 0x7fbfffffu,
        1, d ? UINT64_C(0x000fffffffffffff) : 0x007fffffu};
    unsigned arm = 0;
    for (unsigned op = 0; op < 5; ++op)
        for (unsigned kind = 0; kind < 9; ++kind)
            for (unsigned neg = 0; neg < 2; ++neg)
                for (unsigned fs = 0; fs < 2; ++fs)
                    for (unsigned enable = 0; enable < 2; ++enable)
                        for (unsigned delay = 0; delay < 2; ++delay, ++arm) {
                            const unsigned fn = op < 3 ? 5 + op : op == 3 ? (d ? 32 : 33) : 4;
                            uint64_t a = values[kind] | (neg ? sign : 0), out = a;
                            if (!d) a |= UINT64_C(0x1234567800000000);
                            if (op == 0) out &= ~sign;
                            if (op == 1) out = a;
                            if (op == 2) out ^= sign;
                            if (op == 3) {
                                out = kind == 1 ? (d ? 0x3f800000u : UINT64_C(0x3ff0000000000000)) :
                                      kind == 2 ? (d ? 0x7f800000u : UINT64_C(0x7ff0000000000000)) : 0;
                                if (neg) out |= d ? 0x80000000u : UINT64_C(0x8000000000000000);
                            }
                            const bool invalid = kind == 3 || kind == 4 ||
                                (op == 4 && neg && (kind == 1 || kind == 2));
                            const bool unsupported = op != 1 && kind >= 5;
                            if (op != 1 && invalid)
                                out = (op == 3 ? !d : d) ? UINT64_C(0x7ff7ffffffffffff) : 0x7fbfffffu;
                            const uint32_t initial = CORNER_CC | CORNER_OF | (CORNER_DZ << 10) |
                                ((kind + op) & 3) | (fs ? CORNER_FS : 0) |
                                (enable ? CORNER_IV << 5 : 0);
                            cop1_corner_run(l, arm, 16 + d, fn, a, UINT64_C(0x0123456789abcdef), out,
                                             initial, op != 1 && invalid ? CORNER_IV : 0,
                                             unsupported, delay | ((kind + op + fs + enable) & 2));
                        }
    semantic_cpu_end(); semantic_finish(r, l);
}

static void binary_s(struct accu_result *r) { binary(r, 0); }
static void binary_d(struct accu_result *r) { binary(r, 1); }
static void unary_s(struct accu_result *r) { unary(r, 2); }
static void unary_d(struct accu_result *r) { unary(r, 3); }
static void report(unsigned id, const struct accu_result *r, struct text_chunk *c,
                    accu_text_line emit)
{
    if (r->kind != ACCU_SKIPPED && r->kind != ACCU_PENDING)
        semantic_emit(id, &logs[id - FIRST], c, emit);
}
#define ROW(id, name, fn) {id, name, fn, .emit = report, .flags = ACCU_TEST_QUIET}
ACCU_TEST_TABLE(accu_cop1_nonfinite_corners) = {
    ROW(1818, "cop1.nonfinite.single-binary-priority", binary_s),
    ROW(1819, "cop1.nonfinite.double-binary-priority", binary_d),
    ROW(1820, "cop1.nonfinite.single-unary-move", unary_s),
    ROW(1821, "cop1.nonfinite.double-unary-move", unary_d),
    {0},
};
