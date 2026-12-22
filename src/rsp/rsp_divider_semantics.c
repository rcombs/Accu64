#include "rsp_semantic.h"
#include <string.h>
#include "rsp_divider_tables.inc"

enum { FIRST = 2140, ROWS = 10 };
static struct semantic_log logs[ROWS];
static uint32_t divide(uint32_t input, bool root)
{
    if (!input)
        return 0x7fffffffu;
    if (input == 0xffff8000u)
        return 0xffff0000u;
    bool negative = (int32_t)input < 0;

    uint32_t magnitude = negative ? ~input : input;
    if (negative && (int32_t)input > -32768)
        ++magnitude;
    unsigned shift = __builtin_clz(magnitude) + 1;
    unsigned index = (magnitude << (shift & 31)) >> (root ? 24 : 23);
    if (root)
        index |= (shift & 1) << 8;
    uint32_t value =
        0x40000000u | ((uint32_t)(root ? rsqrt_table[index] : reciprocal_table[index]) << 14);
    value >>= root ? (32 - shift) / 2 : 32 - shift;
    return negative ? ~value : value;
}

static bool batch(struct semantic_log *l, unsigned arm, const uint32_t *inputs, unsigned count,
                  bool root, bool wide)
{
    /* Sixteen independent calculations fit in IMEM. The high-half read is
       deliberately separated from the producer; this is a functional check.
       Inputs live in DMEM so exhaustive sweeps reuse the same guest program. */
    rsp_semantic_write(0x100, inputs, count * sizeof *inputs);
    unsigned n = 0;
    rsp_code[n++] = SEM_I(13, 0, 1, 0x400);
    for (unsigned i = 0; i < count; ++i) {
        if (wide) {
            rsp_code[n++] = SEM_I(0x23, 0, 2, 0x100 + i * 4);
            rsp_code[n++] = 0;
            rsp_code[n++] = SEM_R(0, 2, 2, 16, 2);
            rsp_code[n++] = 0x48820800u; /* MTC2 r2,v1[0] */
            rsp_code[n++] = RSP_VEC(root ? 0x36 : 0x32, 2, 0, 1, 8);
            rsp_code[n++] = 0;
            rsp_code[n++] = 0;
            rsp_code[n++] = 0;
        }
        rsp_code[n++] = SEM_I(0x23, 0, 2, 0x100 + i * 4);
        rsp_code[n++] = 0;
        rsp_code[n++] = 0x48820800u;
        rsp_code[n++] = RSP_VEC(root ? (wide ? 0x35 : 0x34) : (wide ? 0x31 : 0x30), 2, 0, 1, 8);
        rsp_code[n++] = 0;
        rsp_code[n++] = 0;
        rsp_code[n++] = 0;
        rsp_code[n++] = RSP_VEC(root ? 0x36 : 0x32, 2, 1, 1, 8);
        rsp_code[n++] = 0;
        rsp_code[n++] = 0;
        rsp_code[n++] = 0;
        rsp_code[n++] = RSP_MEM(1, 4, 2, 1, 0, i);
    }

    bool done = rsp_semantic_run(n);
    semantic_check(l, arm, 0, done, 1);
    if (!done)
        return false;
    for (unsigned i = 0; i < count; ++i) {
        uint32_t pair = semantic_dmem[0x100 + i * 4];
        uint32_t actual = (pair << 16) | (pair >> 16);
        uint32_t input = wide ? inputs[i] : (uint32_t)(int32_t)(int16_t)inputs[i];
        semantic_check(l, arm + i, 1, actual, divide(input, root));
    }
    return true;
}

static void values16(struct accu_result *r, unsigned row)
{
    struct semantic_log *l = &logs[row];
    semantic_reset(l, FIRST + (row));

    if (!rsp_semantic_begin(r))
        return;
    for (unsigned base = 0; base < 65536; base += 16) {
        uint32_t values[16];
        for (unsigned i = 0; i < 16; ++i)
            values[i] = base + i;
        if (!batch(l, base, values, 16, row == 2, false)) {
            semantic_finish(r, l);
            return;
        }
    }
    rsp_semantic_end();

    semantic_finish(r, l);
}

static void values32(struct accu_result *r, unsigned row)
{
    struct semantic_log *l = &logs[row];
    semantic_reset(l, FIRST + (row));
    if (!rsp_semantic_begin(r))
        return;
    const uint32_t edges[] = {0,          1,          2,          0x7fff,     0x8000,
                              0x8001,     0xffff,     0x10000,    0x7fffffff, 0x80000000,
                              0x80000001, 0xc0000000, 0xfffeffff, 0xffff0000, 0xffff7fff,
                              0xffff8000, 0xffff8001, 0xfffffffe, 0xffffffff};

    unsigned arm = 0;
    for (unsigned i = 0; i < sizeof edges / sizeof *edges; i += 8) {
        unsigned count = sizeof edges / sizeof *edges - i;
        if (count > 8)
            count = 8;
        if (!batch(l, arm, edges + i, count, row == 5, true)) {
            semantic_finish(r, l);
            return;
        }
        arm += count;
    }
    /* Every lookup index at two exponent parities and both signs, with each
       input assembled by the real shared high/low divider registers. */
    for (unsigned exponent = 0; exponent < 2; ++exponent)
        for (unsigned sign = 0; sign < 2; ++sign)
            for (unsigned base = 0; base < 512; base += 8) {
                uint32_t values[8];
                for (unsigned i = 0; i < 8; ++i) {
                    uint32_t x = (0x40000000u | ((base + i) << 21)) >> exponent;
                    values[i] = sign ? ~x : x;
                }
                if (!batch(l, arm, values, 8, row == 5, true)) {
                    semantic_finish(r, l);
                    return;
                }
                arm += 8;
            }
    rsp_semantic_end();

    semantic_finish(r, l);
}

static void stress32(struct accu_result *r, unsigned row)
{
    struct semantic_log *l = &logs[row];
    semantic_reset(l, FIRST + row);
    if (!rsp_semantic_begin(r))
        return;
    uint32_t state = 0x6d2b79f5u;
    for (unsigned arm = 0; arm < 262144; arm += 8) {
        uint32_t values[8];

        for (unsigned i = 0; i < 8; ++i) {
            state ^= state << 13;
            state ^= state >> 17;
            state ^= state << 5;
            values[i] = state;
            if (!((arm + i) & 31)) {
                unsigned bit = ((arm + i) >> 5) & 31;
                uint32_t edge = UINT32_C(1) << bit;
                values[i] = (arm & 0x400) ? ~edge : edge + ((arm >> 11) % 3) - 1;
            }
        }

        if (!batch(l, arm, values, 8, row == 9, true))
            break;
    }
    rsp_semantic_end();
    semantic_finish(r, l);
}

static void reciprocal_stress(struct accu_result *r) { stress32(r, 8); }
static void root_stress(struct accu_result *r) { stress32(r, 9); }

static void moves(struct accu_result *r, unsigned row)
{
    struct semantic_log *l = &logs[row];
    semantic_reset(l, FIRST + (row));
    if (!rsp_semantic_begin(r))
        return;
    const unsigned functions[] = {0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36};
    unsigned arm = 0;
    for (unsigned f = 0; f < (row == 0 ? 1 : 7); ++f)
        for (unsigned e = 0; e < 16; ++e)
            for (unsigned de = 0; de < 32; ++de)
                for (unsigned alias = 0; alias < 2; ++alias, ++arm) {
                    unsigned fn = row == 0 ? 0x33 : functions[f], vd = alias ? 1 : 2;
                    _Alignas(4) uint16_t inputs[2][8];
                    int64_t acc[8];
                    for (unsigned i = 0; i < 8; ++i) {
                        inputs[0][i] = 0x8001 + i * 0x1234;
                        inputs[1][i] = 0x5000 + i;
                        acc[i] = UINT64_C(0x1234567889ab) + i;
                    }
                    rsp_semantic_write(0x100, inputs, sizeof inputs);
                    unsigned n = 0;
                    rsp_semantic_acc(&n, acc);
                    rsp_code[n++] = SEM_I(13, 0, 1, 0x100);
                    rsp_code[n++] = RSP_MEM(0, 4, 1, 1, 0, 0);
                    rsp_code[n++] = RSP_MEM(0, 4, 2, 1, 0, 1);
                    /* Establish a known DIVOUT using +1. The tested producer
                       then sees a clear high-input flag. */
                    rsp_code[n++] = SEM_I(13, 0, 2, 1);
                    rsp_code[n++] = 0x48821800u;
                    rsp_code[n++] = RSP_VEC(0x30, 3, 0, 3, 8);
                    rsp_code[n++] = 0;
                    rsp_code[n++] = 0;
                    rsp_code[n++] = 0;
                    rsp_code[n++] = RSP_VEC(fn, vd, de, 1, e);
                    rsp_code[n++] = 0;
                    rsp_code[n++] = 0;
                    rsp_code[n++] = 0;
                    rsp_code[n++] = SEM_I(13, 0, 1, 0x400);
                    rsp_code[n++] = RSP_MEM(1, 4, vd, 1, 0, 0);
                    for (unsigned a = 0; a < 3; ++a) {
                        rsp_code[n++] = RSP_VEC(0x1d, 8 + a, 0, 0, 8 + a);
                        rsp_code[n++] = RSP_MEM(1, 4, 8 + a, 1, 0, 1 + a);
                    }
                    bool done = rsp_semantic_run(n);
                    semantic_check(l, arm, 0, done, 1);
                    if (!done) {
                        semantic_finish(r, l);
                        return;
                    }
                    _Alignas(4) uint16_t result[4][8];
                    rsp_semantic_read(0x400, result, sizeof result);
                    unsigned dest = de & 7,
                             index = fn == 0x33 ? rsp_semantic_element(e, dest) : (e & 7);
                    uint16_t value = inputs[0][index], output;
                    if (fn == 0x33)
                        output = value;
                    else if (fn == 0x32 || fn == 0x36)
                        output = divide(1, false) >> 16;
                    else
                        output = divide((uint32_t)(int32_t)(int16_t)value, fn >= 0x34);
                    for (unsigned i = 0; i < 8; ++i) {
                        semantic_check(l, arm, 8 + i, result[0][i],
                                       i == dest ? output : inputs[alias ? 0 : 1][i]);
                        semantic_check(l, arm, 16 + i, result[1][i], (uint64_t)acc[i] >> 32);
                        semantic_check(l, arm, 24 + i, result[2][i],
                                       ((uint64_t)acc[i] >> 16) & 65535);
                        semantic_check(l, arm, 32 + i, result[3][i],
                                       inputs[0][rsp_semantic_element(e, i)]);
                    }
                }
    rsp_semantic_end();

    semantic_finish(r, l);
}

/* The high and low divider instructions communicate through state outside the
 * vector registers. Interpose other operations to expose which parts of that
 * state survive. */
static void hidden(struct accu_result *r)
{
    struct semantic_log *l = &logs[6];
    semantic_reset(l, FIRST + (6));
    if (!rsp_semantic_begin(r))
        return;
    const unsigned middles[] = {0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37};
    const unsigned ends[] = {0x30, 0x31, 0x32, 0x34, 0x35, 0x36};
    unsigned arm = 0;

    for (unsigned high = 0; high < 2; ++high)
        for (unsigned mid = 0; mid < 8; ++mid)
            for (unsigned end = 0; end < 6; ++end)
                for (unsigned seed = 0; seed < 4; ++seed, ++arm) {
                    const unsigned ops[] = {0x30, high ? 0x36 : 0x32, middles[mid], ends[end]};
                    const uint16_t values[] = {1, (uint16_t)(0x8000 + seed),
                                               (uint16_t)(0x7fff + seed),
                                               (uint16_t)(0xfffe + seed)};
                    uint32_t expected[4];
                    bool pending = false;
                    uint16_t input_hi = 0, output_hi = 0;
                    unsigned n = 0;
                    rsp_code[n++] = SEM_I(13, 0, 1, 0x400);
                    for (unsigned i = 0; i < 4; ++i) {
                        unsigned fn = ops[i];
                        uint16_t value = values[i], out = 0x5a5a;
                        if (fn == 0x32 || fn == 0x36) {
                            out = output_hi;
                            input_hi = value;
                            pending = true;
                        } else if (fn == 0x33)
                            out = value;
                        else if (fn != 0x37) {
                            uint32_t input = (fn == 0x31 || fn == 0x35) && pending
                                                 ? ((uint32_t)input_hi << 16) | value
                                                 : (uint32_t)(int32_t)(int16_t)value;
                            uint32_t result = divide(input, fn >= 0x34);
                            output_hi = result >> 16;
                            out = result;
                            pending = false;
                        }
                        expected[i] = out;
                        rsp_code[n++] = SEM_I(13, 0, 2, value);
                        rsp_code[n++] = 0x48820800u;
                        rsp_code[n++] = SEM_I(13, 0, 2, 0x5a5a);
                        rsp_code[n++] = 0x48821000u;
                        rsp_code[n++] = RSP_VEC(fn, 2, 0, 1, 8);
                        rsp_code[n++] = 0;
                        rsp_code[n++] = 0;
                        rsp_code[n++] = 0;
                        rsp_code[n++] = RSP_MEM(1, 4, 2, 1, 0, i);
                    }
                    bool done = rsp_semantic_run(n);
                    semantic_check(l, arm, 0, done, 1);
                    if (!done) {
                        semantic_finish(r, l);
                        return;
                    }
                    for (unsigned i = 0; i < 4; ++i)
                        semantic_check(l, arm, 1 + i, semantic_dmem[0x100 + i * 4] >> 16,
                                       expected[i]);
                }
    rsp_semantic_end();

    semantic_finish(r, l);
}

static void transfers(struct accu_result *r)
{
    struct semantic_log *l = &logs[7];
    semantic_reset(l, FIRST + (7));
    if (!rsp_semantic_begin(r))
        return;
    for (unsigned e = 0; e < 16; ++e) {
        uint32_t words[4] = {0x11223344, 0x55667788, 0x98877665, 0x54433221};
        rsp_semantic_write(0x100, words, sizeof words);

        unsigned n = 0;
        rsp_code[n++] = SEM_I(13, 0, 1, 0x100);
        rsp_code[n++] = RSP_MEM(0, 4, 1, 1, 0, 0);
        rsp_code[n++] = 0x48020800u | (e << 7); /* MFC2 r2,v1[e] */
        rsp_code[n++] = SEM_I(0x2b, 0, 2, 0x200);
        rsp_code[n++] = SEM_I(15, 0, 2, 0x1234);
        rsp_code[n++] = SEM_I(13, 2, 2, 0x89ab);
        rsp_code[n++] = 0x48820800u | (e << 7); /* MTC2 does not wrap at e=15 */
        rsp_code[n++] = 0;
        rsp_code[n++] = 0;
        rsp_code[n++] = 0;
        rsp_code[n++] = RSP_MEM(1, 4, 1, 1, 0, 0);
        bool done = rsp_semantic_run(n);
        semantic_check(l, e, 0, done, 1);
        if (!done) {
            semantic_finish(r, l);
            return;
        }
        uint8_t *bytes = (void *)words;

        uint32_t value = (uint32_t)(int32_t)(int16_t)((bytes[e] << 8) | bytes[(e + 1) & 15]);
        semantic_check(l, e, 1, semantic_dmem[0x80], value);
        bytes[e] = 0x89;
        if (e != 15)
            bytes[e + 1] = 0xab;
        for (unsigned i = 0; i < 4; ++i)
            semantic_check(l, e, 2 + i, semantic_dmem[0x40 + i], words[i]);
    }
    for (unsigned reg = 0; reg < 32; ++reg)
        for (unsigned seed = 0; seed < 4; ++seed)
            for (unsigned gap = 0; gap < 2; ++gap) {
                const uint32_t values[] = {0, 0x12345678, 0xffff8001, 0xffffffff};
                uint32_t value = values[seed];
                unsigned n = 0;
                /* Give every canonical register an independent incoming value. */
                for (unsigned f = 0; f < 3; ++f) {
                    rsp_code[n++] = SEM_I(13, 0, 2, 0x1111 * (f + 1));
                    rsp_code[n++] = 0x48c20000u | (f << 11);
                }
                rsp_code[n++] = SEM_I(15, 0, 2, value >> 16);
                rsp_code[n++] = SEM_I(13, 2, 2, value);
                rsp_code[n++] = 0x48c20000u | (reg << 11);
                for (unsigned i = 0; i < gap * 3; ++i)
                    rsp_code[n++] = 0;
                rsp_code[n++] = 0x48430000u | (reg << 11);
                rsp_code[n++] = SEM_I(0x2b, 0, 3, 0x200);
                for (unsigned f = 0; f < 3; ++f) {
                    rsp_code[n++] = 0x48430000u | (f << 11);
                    rsp_code[n++] = SEM_I(0x2b, 0, 3, 0x204 + f * 8);
                    rsp_code[n++] = 0x48431800u; /* selector 3 reads the control bus */
                    rsp_code[n++] = SEM_I(0x2b, 0, 3, 0x208 + f * 8);
                }
                bool done = rsp_semantic_run(n);
                unsigned arm = 16 + (reg * 4 + seed) * 2 + gap;
                semantic_check(l, arm, 0, done, 1);
                if (!done) {
                    semantic_finish(r, l);
                    return;
                }
                uint32_t narrow = (uint32_t)(int32_t)(int16_t)value;
                semantic_check(l, arm, 1, semantic_dmem[0x80],
                               (reg & 3) == 2 ? value & 255 : narrow);
                unsigned target = reg & 3;
                for (unsigned f = 0; f < 3; ++f) {
                    uint32_t expected = f == target ? value : 0x1111 * (f + 1);
                    expected = f == 2 ? expected & 255 : (uint32_t)(int32_t)(int16_t)expected;
                    semantic_check(l, arm, 2 + f * 2, semantic_dmem[0x81 + f * 2], expected);
                    semantic_check(l, arm, 3 + f * 2, semantic_dmem[0x82 + f * 2], expected);
                }
            }
    rsp_semantic_end();

    semantic_finish(r, l);
}

static void mov(struct accu_result *r) { moves(r, 0); }
static void rcp16(struct accu_result *r) { values16(r, 1); }
static void rsq16(struct accu_result *r) { values16(r, 2); }
static void register_matrix(struct accu_result *r) { moves(r, 3); }
static void rcp32(struct accu_result *r) { values32(r, 4); }
static void rsq32(struct accu_result *r) { values32(r, 5); }
void accu_rsp_divider_semantic_emit(unsigned id, const struct accu_result *r, struct text_chunk *c,
                                    accu_text_line emit)
{
    if (r->kind != ACCU_SKIPPED && r->kind != ACCU_PENDING && id >= FIRST && id < FIRST + ROWS)
        semantic_emit(id, &logs[id - FIRST], c, emit);
}

#define ROW(id, name, fn) {id, name, fn, .emit = accu_rsp_divider_semantic_emit, .flags = ACCU_TEST_QUIET}
ACCU_TEST_TABLE(accu_rsp_divider_semantic_tests) = {
    ROW(2140, "rsp.vector.vmov.element-and-accumulator", mov),
    ROW(2141, "rsp.divider.vrcp.all-16-bit-values", rcp16),
    ROW(2142, "rsp.divider.vrsq.all-16-bit-values", rsq16),
    ROW(2143, "rsp.divider.register-element-matrix", register_matrix),
    ROW(2144, "rsp.divider.vrcp.32-bit-tables", rcp32),
    ROW(2145, "rsp.divider.vrsq.32-bit-tables", rsq32),
    ROW(2146, "rsp.divider.shared-hidden-state", hidden),
    ROW(2147, "rsp.cop2.scalar-and-flag-transfers", transfers),
    ACCU_ON_DEMAND(2148, "rsp.vrcp32.stress", reciprocal_stress,
                   .emit=accu_rsp_divider_semantic_emit,.flags=ACCU_TEST_QUIET|ACCU_TEST_SLOW),
    ACCU_ON_DEMAND(2149, "rsp.vrsq32.stress", root_stress,
                   .emit=accu_rsp_divider_semantic_emit,.flags=ACCU_TEST_QUIET|ACCU_TEST_SLOW),
    {0},
};
