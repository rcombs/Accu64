#include "rsp_semantic.h"
#include <string.h>

/* Behavioral references: nemu64-test 9a8b9f7 and the VR4300/RSP instruction
   descriptions. The scalar oracle uses architectural lanes and 48-bit values;
   it does not execute vector instructions or depend on an emulator library. */
static struct semantic_log logs[64];
static int64_t clip48(int64_t v)
{
    uint64_t b = (uint64_t)v & UINT64_C(0xffffffffffff);
    return (int64_t)(b << 16) >> 16;
}
static uint16_t sat(int64_t v) { return v > 32767 ? 32767 : v < -32768 ? 0x8000 : (uint16_t)v; }
static uint16_t low_sat(int64_t v)
{
    int64_t high = v >> 16;
    return high > 32767 ? 0xffff : high < -32768 ? 0 : (uint16_t)v;
}
static uint16_t unsigned_sat(int64_t v)
{
    return v < 0 ? 0 : (v >> 16) > 32767 ? 0xffff : (uint16_t)(v >> 16);
}

struct lane {
    uint16_t value;
    int64_t acc;
    bool co, ne, cc, ch, ce;
};
static void arithmetic_lane(unsigned fn, unsigned vs, unsigned e, uint16_t a, uint16_t b,
                            struct lane *s)
{
    int32_t x = (int16_t)a, y = (int16_t)b;
    int64_t v = s->acc;
    uint16_t out = 0, low = v;
    bool set_acc = false, whole = false;
    switch (fn) {
    case 0:
    case 1:
        v = (int64_t)x * y * 2 + 0x8000;
        whole = true;
        out = fn ? unsigned_sat(v) : sat(v >> 16);
        break;
    case 2:
    case 10:
        if ((fn == 2 && v >= 0) || (fn == 10 && v < 0))
            v = clip48(v + (int64_t)y * ((vs & 1) ? 65536 : 1));
        whole = true;
        out = sat(v >> 16);
        break;
    case 3: {
        int32_t p = x * y;
        if (p < 0)
            p += 31;
        v = (int64_t)p * 65536;
        whole = true;
        out = sat(p >> 1) & 0xfff0;
        break;
    }
    case 4:
        v = ((uint32_t)a * b) >> 16;
        whole = true;
        out = v;
        break;
    case 5:
        v = (int64_t)x * b;
        whole = true;
        out = v >> 16;
        break;
    case 6:
        v = (int64_t)a * y;
        whole = true;
        out = v;
        break;
    case 7:
        v = (int64_t)x * y * 65536;
        whole = true;
        out = sat(v >> 16);
        break;
    case 8:
    case 9:
        v = clip48(v + (int64_t)x * y * 2);
        whole = true;
        out = fn == 9 ? unsigned_sat(v) : sat(v >> 16);
        break;
    case 11: {
        int32_t p = (uint64_t)v >> 16;
        if (p < 0 && !(p & 32))
            p += 32;
        else if (p >= 32 && !(p & 32))
            p -= 32;
        v = clip48((int64_t)p * 65536 + (uint16_t)v);
        whole = true;
        out = sat(p >> 1) & 0xfff0;
        break;
    }
    case 12:
        v = clip48(v + (((uint32_t)a * b) >> 16));
        whole = true;
        out = low_sat(v);
        break;
    case 13:
        v = clip48(v + (int64_t)x * b);
        whole = true;
        out = sat(v >> 16);
        break;
    case 14:
        v = clip48(v + (int64_t)a * y);
        whole = true;
        out = low_sat(v);
        break;
    case 15:
        v = clip48(v + (int64_t)x * y * 65536);
        whole = true;
        out = sat(v >> 16);
        break;
    case 16:
    case 17: {
        int32_t z = fn == 16 ? x + y + s->co : x - y - s->co;
        low = z;
        out = sat(z);
        set_acc = true;
        s->co = s->ne = false;
        break;
    }
    case 19: {
        int32_t z = x < 0 ? -y : x > 0 ? y : 0;
        low = z;
        out = sat(z);
        set_acc = true;
        break;
    }
    case 20: {
        uint32_t z = (uint32_t)a + b;
        out = low = z;
        s->co = z > 65535;
        s->ne = false;
        set_acc = true;
        break;
    }
    case 21: {
        int32_t z = (int32_t)a - b;
        out = low = z;
        s->co = z < 0;
        s->ne = z != 0;
        set_acc = true;
        break;
    }
    case 29:
        out = e >= 8 && e <= 10 ? ((uint64_t)v >> (32 - (e - 8) * 16)) & 65535 : 0;
        break;
    case 32:
    case 33:
    case 34:
    case 35:
        s->cc = fn == 32   ? (x < y || (x == y && s->co && s->ne))
                : fn == 33 ? (a == b && !s->ne)
                : fn == 34 ? (a != b || s->ne)
                           : (x > y || (x == y && !(s->co && s->ne)));
        s->ch = false;
        s->co = s->ne = false;
        out = s->cc ? a : b;
        set_acc = true;
        break;
    case 36:
        if (s->co) {
            if (!s->ne) {
                unsigned sum = (unsigned)a + b;
                s->cc = s->ce ? (!(uint16_t)sum || sum <= 65535) : (!(uint16_t)sum && sum <= 65535);
            }
            out = s->cc ? (uint16_t)-b : a;
        } else {
            if (!s->ne)
                s->ch = a >= b;
            out = s->ch ? b : a;
        }
        s->co = s->ne = s->ce = false;
        set_acc = true;
        break;
    case 37:
        s->co = (x ^ y) < 0;
        if (s->co) {
            int z = x + y;
            s->cc = z <= 0;
            s->ch = y < 0;
            s->ce = z == -1;
            s->ne = z != 0 && a != (uint16_t)~b;
            out = s->cc ? (uint16_t)-b : a;
        } else {
            int z = x - y;
            s->cc = y < 0;
            s->ch = z >= 0;
            s->ce = false;
            s->ne = z != 0 && a != (uint16_t)~b;
            out = s->ch ? b : a;
        }
        set_acc = true;
        break;
    case 38:
        if ((x ^ y) < 0) {
            s->ch = y < 0;
            s->cc = x + y < 0;
            out = s->cc ? (uint16_t)~b : a;
        } else {
            s->cc = y < 0;
            s->ch = x >= y;
            out = s->ch ? b : a;
        }
        s->co = s->ne = s->ce = false;
        set_acc = true;
        break;
    case 39:
        out = s->cc ? a : b;
        s->co = s->ne = false;
        set_acc = true;
        break;
    case 40:
        out = a & b;
        set_acc = true;
        break;
    case 41:
        out = ~(a & b);
        set_acc = true;
        break;
    case 42:
        out = a | b;
        set_acc = true;
        break;
    case 43:
        out = ~(a | b);
        set_acc = true;
        break;
    case 44:
        out = a ^ b;
        set_acc = true;
        break;
    case 45:
        out = ~(a ^ b);
        set_acc = true;
        break;
    case 18:
    case 22:
    case 23:
    case 24:
    case 25:
    case 26:
    case 27:
    case 28:
    case 30:
    case 31:
    case 46:
    case 47:
    case 56:
    case 57:
    case 58:
    case 59:
    case 60:
    case 61:
    case 62:
        v = (s->acc & ~INT64_C(65535)) | (uint16_t)(a + b);
        whole = true;
        out = 0;
        break;
    case 55:
    case 63:
        return;
    default:
        assert(false);
    }
    if (whole)
        s->acc = clip48(v);
    else if (set_acc)
        s->acc = clip48((s->acc & ~INT64_C(65535)) |
                        (fn == 16 || fn == 17 || fn == 19 || fn == 20 || fn == 21 ? low : out));
    s->value = out;
}

/* Model all eight lanes from the original inputs. A destination can alias a
 * source, so calculating expected values from registers after execution would
 * lose operands needed by other lanes. */
static bool evaluate(struct semantic_log *l, unsigned fn, unsigned seed, unsigned flag, unsigned e,
                     unsigned alias, bool stress)
{
    const uint16_t values[] = {0,      1,      0x7fff, 0x8000, 0x8001, 0xffff,
                               0x7ffe, 0xfffe, 0x4000, 0xc000, 0x1234, 0xf234};
    const uint64_t acc_bits[] = {0,
                                 UINT64_C(0x7fffffffffff),
                                 UINT64_C(0x800000000000),
                                 UINT64_C(0xffffffffffff),
                                 UINT64_C(0x00007fffffff),
                                 UINT64_C(0xffff80000000),
                                 UINT64_C(0x000080000000),
                                 UINT64_C(0x00000000ffff)};
    _Alignas(4) uint16_t inputs[3][8];
    int64_t acc[8];

    struct lane expected[8];
    unsigned vs = (fn == 2 || fn == 10) ? seed : 1, vt = alias == 3 ? 1 : 2,
             vd = alias == 1   ? 1
                  : alias == 2 ? 2
                               : 3;
    uint32_t flags[3] = {0};
    for (unsigned i = 0; i < 8; ++i) {
        inputs[0][i] = stress ? (uint16_t)((seed >> 3) * 8 + i) : values[(i + seed * 3) % 12];
        inputs[1][i] = stress ? values[seed & 7] : values[(i * 5 + seed) % 12];
        inputs[2][i] = 0x5a00 + i;
        acc[i] = (int64_t)(acc_bits[(i + seed) % 8] << 16) >> 16;

        unsigned f = flag * 8 + i;
        expected[i] = (struct lane){.value = inputs[alias == 1   ? 0
                                                    : alias == 2 ? 1
                                                                 : 2][i],
                                    .acc = acc[i],
                                    .co = !!(f & 1),
                                    .ne = !!(f & 2),
                                    .cc = !!(f & 4),
                                    .ch = !!(f & 8),
                                    .ce = !!(f & 16)};
        flags[0] |= (expected[i].co << i) | (expected[i].ne << (8 + i));
        flags[1] |= (expected[i].cc << i) | (expected[i].ch << (8 + i));
        flags[2] |= expected[i].ce << i;
    }

    /* Install the same initial accumulator and condition bits used by the lane
     * model. Some operations consume earlier carry or comparison results even
     * when their explicit vector operands are identical. */
    rsp_semantic_write(0x100, inputs, sizeof inputs);
    unsigned n = 0;
    rsp_semantic_acc(&n, acc);
    rsp_code[n++] = SEM_I(13, 0, 1, 0x100);
    for (unsigned i = 0; i < 3; ++i)
        rsp_code[n++] = RSP_MEM(0, 4, 1 + i, 1, 0, i);
    for (unsigned f = 0; f < 3; ++f) {
        rsp_code[n++] = SEM_I(13, 0, 2, flags[f]);
        rsp_code[n++] = 0x48c20000u | (f << 11);
    }
    rsp_code[n++] = RSP_VEC(fn, vd, vs, vt, e);
    rsp_code[n++] = 0;
    rsp_code[n++] = 0;
    rsp_code[n++] = 0;
    rsp_code[n++] = SEM_I(13, 0, 1, 0x400);
    rsp_code[n++] = RSP_MEM(1, 4, vd, 1, 0, 0);
    rsp_code[n++] = RSP_MEM(1, 4, 1, 1, 0, 1);
    rsp_code[n++] = RSP_MEM(1, 4, 2, 1, 0, 2);

    for (unsigned a = 0; a < 3; ++a) {
        rsp_code[n++] = RSP_VEC(0x1d, 8 + a, 0, 0, 8 + a);
        rsp_code[n++] = RSP_MEM(1, 4, 8 + a, 1, 0, 3 + a);
    }
    for (unsigned f = 0; f < 3; ++f) {
        rsp_code[n++] = 0x48420000u | (f << 11);
        rsp_code[n++] = SEM_I(0x2b, 1, 2, 0x60 + f * 4);
    }
    unsigned arm = (((seed * 4 + flag) * 16 + e) * 4 + alias);

    bool done = rsp_semantic_run(n);
    semantic_check(l, arm, 0, done, 1);
    if (!done) {
        return false;
    }
    /* A correct destination can hide a faulty accumulator or a clobbered
     * source. The RSP spills the destination, both source registers and all
     * three accumulator slices. Rebuild the packed flags lane by lane, allowing
     * a source to change only when it aliases the destination. */
    _Alignas(4) uint16_t actual[6][8];
    uint32_t actual_flags[3];
    rsp_semantic_read(0x400, actual, sizeof actual);
    rsp_semantic_read(0x460, actual_flags, sizeof actual_flags);
    uint32_t ef[3] = {0};
    for (unsigned i = 0; i < 8; ++i) {

        /* The element field selects a lane of VT for each output lane. When VT
         * names the first input register, apply that selection to the first
         * vector too. */
        unsigned index = rsp_semantic_element(e, i);
        arithmetic_lane(fn, vs, e, inputs[0][i], inputs[vt == 1 ? 0 : 1][index], &expected[i]);
        struct lane *s = &expected[i];
        semantic_check(l, arm, 16 + i, actual[0][i], s->value);
        semantic_check(l, arm, 24 + i, actual[1][i], vd == 1 ? s->value : inputs[0][i]);
        semantic_check(l, arm, 32 + i, actual[2][i], vd == 2 ? s->value : inputs[1][i]);
        for (unsigned a = 0; a < 3; ++a)
            semantic_check(l, arm, 40 + a * 8 + i, actual[3 + a][i],
                           ((uint64_t)s->acc >> (32 - a * 16)) & 65535);

        /* Repack the predicted per-lane flags into VCO, VCC and VCE. The first
         * two are read back as sign-extended 16-bit values. */
        ef[0] |= (s->co << i) | (s->ne << (8 + i));
        ef[1] |= (s->cc << i) | (s->ch << (8 + i));
        ef[2] |= s->ce << i;
    }
    for (unsigned f = 0; f < 3; ++f)
        semantic_check(l, arm, 64 + f, actual_flags[f],
                       f == 2 ? ef[f] : (uint32_t)(int32_t)(int16_t)ef[f]);
    return true;
}

static void test(struct accu_result *r, unsigned fn)
{
    struct semantic_log *l = &logs[fn];
    semantic_reset(l, 1900 + fn);
    if (!rsp_semantic_begin(r))
        return;
    for (unsigned seed = 0; seed < 3; ++seed)
        for (unsigned flag = 0; flag < 4; ++flag)
            for (unsigned e = 0; e < 16; ++e)
                for (unsigned alias = 0; alias < 4; ++alias)
                    if (!evaluate(l, fn, seed, flag, e, alias, false))
                        goto done;
done:
    rsp_semantic_end();

    semantic_finish(r, l);
}

static struct semantic_log stress_logs[13];
static void stress_test(struct accu_result *r, unsigned index)
{
    static const unsigned functions[] = {0, 1, 3, 4, 5, 6, 7, 8, 9, 12, 13, 14, 15};
    struct semantic_log *l = &stress_logs[index];
    semantic_reset(l, 1970 + index);
    if (!rsp_semantic_begin(r))
        return;
    /* All 65,536 first-operand values against eight boundary second operands,
     * eight lanes per launch. Existing matrices separately cross every element,
     * flag state and register alias. No retry or majority grading. */
    for (unsigned seed = 0; seed < 65536; ++seed)
        if (!evaluate(l, functions[index], seed, (seed >> 7) & 3, (seed >> 3) & 15, (seed >> 4) % 3,
                      true))
            break;
    rsp_semantic_end();
    semantic_finish(r, l);
}

void accu_rsp_vector_semantic_emit(unsigned id, const struct accu_result *r, struct text_chunk *c,
                                   accu_text_line emit)
{
    if (r->kind != ACCU_SKIPPED && r->kind != ACCU_PENDING && id >= 1900 && id < 1964)
        semantic_emit(id, &logs[id - 1900], c, emit);
    else if (r->kind != ACCU_SKIPPED && r->kind != ACCU_PENDING && id >= 1970 && id < 1983)
        semantic_emit(id, &stress_logs[id - 1970], c, emit);
}

#define OPS(X)                                                                                     \
    X(0, vmulf)                                                                                    \
    X(1, vmulu)                                                                                    \
    X(2, vrndp)                                                                                    \
    X(3, vmulq)                                                                                    \
    X(4, vmudl)                                                                                    \
    X(5, vmudm)                                                                                    \
    X(6, vmudn)                                                                                    \
    X(7, vmudh)                                                                                    \
    X(8, vmacf)                                                                                    \
    X(9, vmacu)                                                                                    \
    X(10, vrndn)                                                                                   \
    X(11, vmacq)                                                                                   \
    X(12, vmadl)                                                                                   \
    X(13, vmadm)                                                                                   \
    X(14, vmadn)                                                                                   \
    X(15, vmadh)                                                                                   \
    X(16, vadd)                                                                                    \
    X(17, vsub)                                                                                    \
    X(19, vabs)                                                                                    \
    X(20, vaddc)                                                                                   \
    X(21, vsubc)                                                                                   \
    X(29, vsar)                                                                                    \
    X(32, vlt)                                                                                     \
    X(33, veq)                                                                                     \
    X(34, vne)                                                                                     \
    X(35, vge)                                                                                     \
    X(36, vcl)                                                                                     \
    X(37, vch)                                                                                     \
    X(38, vcr)                                                                                     \
    X(39, vmrg)                                                                                    \
    X(40, vand)                                                                                    \
    X(41, vnand)                                                                                   \
    X(42, vor)                                                                                     \
    X(43, vnor)                                                                                    \
    X(44, vxor)                                                                                    \
    X(45, vnxor)                                                                                   \
    X(55, vnop)                                                                                    \
    X(18, vsut)                                                                                    \
    X(22, vaddb)                                                                                   \
    X(23, vsubb)                                                                                   \
    X(24, vaccb)                                                                                   \
    X(25, vsucb)                                                                                   \
    X(26, vsad)                                                                                    \
    X(27, vsac)                                                                                    \
    X(28, vsum)                                                                                    \
    X(30, v30)                                                                                     \
    X(31, v31)                                                                                     \
    X(46, v46)                                                                                     \
    X(47, v47)                                                                                     \
    X(56, vextt)                                                                                   \
    X(57, vextq)                                                                                   \
    X(58, vextn)                                                                                   \
    X(59, v59)                                                                                     \
    X(60, vinst)                                                                                   \
    X(61, vinsq)                                                                                   \
    X(62, vinsn)                                                                                   \
    X(63, vnull)
#define WRAP(fn, name)                                                                             \
    static void name(struct accu_result *r) { test(r, fn); }
OPS(WRAP)
#define ROW(fn, name)                                                                              \
    {1900 + fn, "rsp.vector." #name, name, .emit = accu_rsp_vector_semantic_emit,                  \
     .flags = ACCU_TEST_QUIET},
#define STRESS(X)                                                                                  \
    X(0, vmulf)                                                                                    \
    X(1, vmulu) X(2, vmulq) X(3, vmudl) X(4, vmudm) X(5, vmudn) X(6, vmudh) X(7, vmacf)            \
        X(8, vmacu) X(9, vmadl) X(10, vmadm) X(11, vmadn) X(12, vmadh)
#define SWRAP(n, name)                                                                             \
    static void stress_##name(struct accu_result *r) { stress_test(r, n); }
STRESS(SWRAP)
#define SROW(n, name)                                                                              \
    ACCU_ON_DEMAND(1970 + n, "rsp.vector.stress-" #name, stress_##name,                            \
                   .emit = accu_rsp_vector_semantic_emit,                                          \
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW),
ACCU_TEST_TABLE(accu_rsp_vector_semantic_tests) = {OPS(ROW) STRESS(SROW){0}};
