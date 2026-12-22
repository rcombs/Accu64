#include "cpu/semantic.h"
#include "cpu_identity.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"

enum {
    FIRST = 1800,
    ROWS = 10,
    IX = 4,
    UF = 8,
    OF = 16,
    DZ = 32,
    IV = 64,
    UNIMPL = 0x20000,
    FS = 0x1000000,
    CC = 0x800000
};
static struct semantic_log logs[ROWS];
static uint64_t pick(bool d, uint32_t single, uint64_t dbl) { return d ? dbl : single; }
static struct semantic_cpu init(void)
{
    struct semantic_cpu s = {.status = (C0_STATUS() | SEM_FR | 0x20000000u) & ~7u};
    s.fp[2] = SEM_SENTINEL;
    return s;
}

static void execute(struct semantic_log *l, unsigned arm, struct semantic_cpu *s, uint32_t op,
                    uint64_t expected, uint32_t fcsr, bool trap, bool delay, bool compare)
{
    uint64_t a = s->fp[0], b = s->fp[1];

    uint32_t code[] = {delay ? SEM_I(4, 0, 0, 1) : op, delay ? op : 0, 0, 0};
    semantic_cpu_run(s, code, 4);
    const volatile struct semantic_trap *t = semantic_cpu_trap();
    unsigned before = l->failures;
    semantic_check(l, arm, 0, t->hits, trap);
    if (trap) {
        semantic_check(l, arm, 1, (t->cause >> 2) & 31, 15);
        semantic_check(l, arm, 2, t->epc, SEM_CODE);
        semantic_check(l, arm, 3, t->cause >> 31, delay);
    }
    semantic_check(l, arm, 4, trap ? t->fcsr : s->fcsr, fcsr);

    if (!compare)
        semantic_check(l, arm, 5, s->fp[2], trap ? SEM_SENTINEL : expected);
    semantic_check(l, arm, 6, s->fp[0], a);
    semantic_check(l, arm, 7, s->fp[1], b);
    semantic_check(l, arm, 8, s->normal, 1);
    if (!before && l->failures) {
        l->cause = t->cause;
        l->epc = t->epc;
        l->status = t->status;
        l->fcsr = trap ? t->fcsr : s->fcsr;
    }
}

/* Run the operation under the selected rounding mode. The output bits and FCSR
 * answer different questions, especially when an inexact result rounds back to an
 * operand. */
static void arithmetic(struct accu_result *r, unsigned row)
{
    struct semantic_log *l = &logs[row];
    semantic_reset(l, FIRST + (row));
    if (!semantic_cpu_begin(r))
        return;
    bool d = row & 1;
    static const struct {
        unsigned fn;

        uint32_t a, b, out;
        uint64_t ad, bd, outd;
    } cases[] = {
        {0, 0x3fc00000, 0x40100000, 0x40700000, UINT64_C(0x3ff8000000000000),
         UINT64_C(0x4002000000000000), UINT64_C(0x400e000000000000)},
        {1, 0x3fc00000, 0x40100000, 0xbf400000, UINT64_C(0x3ff8000000000000),
         UINT64_C(0x4002000000000000), UINT64_C(0xbfe8000000000000)},
        {2, 0x3fc00000, 0x40100000, 0x40580000, UINT64_C(0x3ff8000000000000),
         UINT64_C(0x4002000000000000), UINT64_C(0x400b000000000000)},
        {3, 0x3f800000, 0x41200000, 0x3dcccccd, UINT64_C(0x3ff0000000000000),
         UINT64_C(0x4024000000000000), UINT64_C(0x3fb999999999999a)},
        {4, 0x40100000, 0, 0x3fc00000, UINT64_C(0x4002000000000000), 0,
         UINT64_C(0x3ff8000000000000)},
        {5, 0xbfc00000, 0, 0x3fc00000, UINT64_C(0xbff8000000000000), 0,
         UINT64_C(0x3ff8000000000000)},
        {6, 0xbfc00000, 0, 0xbfc00000, UINT64_C(0xbff8000000000000), 0,
         UINT64_C(0xbff8000000000000)},
        {7, 0xbfc00000, 0, 0x3fc00000, UINT64_C(0xbff8000000000000), 0,
         UINT64_C(0x3ff8000000000000)},
    };

    for (unsigned i = 0; i < 8; ++i)
        for (unsigned mode = 0; mode < 4; ++mode)
            for (unsigned delay = 0; delay < 2; ++delay) {
                struct semantic_cpu s = init();
                s.fp[0] = pick(d, cases[i].a, cases[i].ad);
                s.fp[1] = pick(d, cases[i].b, cases[i].bd);
                if (!d)
                    s.fp[0] |= UINT64_C(0x0123456700000000);
                s.fcsr = mode;
                uint64_t expected = pick(d, cases[i].out, cases[i].outd);
                uint32_t flags = i == 3 ? IX : 0;
                if (i == 3 && (mode == 1 || mode == 3))
                    --expected;
                if (!d && i == 6)
                    expected |= UINT64_C(0x0123456700000000);
                execute(l, (i * 4 + mode) * 2 + delay, &s, SEM_COP1(16 + d, 2, 0, 4, cases[i].fn),
                        expected, mode | flags | (flags << 10), false, delay, false);
            }

    semantic_cpu_end();
    semantic_finish(r, l);
}

static void exceptional(struct accu_result *r, unsigned row)
{
    struct semantic_log *l = &logs[row];
    semantic_reset(l, FIRST + (row));
    if (!semantic_cpu_begin(r))
        return;
    bool d = row & 1;
    for (unsigned kind = 0; kind < 8; ++kind)
        for (unsigned flush = 0; flush < 2; ++flush)
            for (unsigned enable = 0; enable < 2; ++enable)
                for (unsigned delay = 0; delay < 2; ++delay) {
                    struct semantic_cpu s = init();
                    uint64_t one = pick(d, 0x3f800000, UINT64_C(0x3ff0000000000000));
                    uint64_t infinity = pick(d, 0x7f800000, UINT64_C(0x7ff0000000000000));
                    uint64_t nan = pick(d, 0x7fbfffff, UINT64_C(0x7ff7ffffffffffff));
                    unsigned fn = kind == 1 || kind == 6 ? 2 : kind == 3 ? 4 : kind >= 4 ? 0 : 3;
                    uint32_t flags = kind == 0   ? DZ
                                     : kind == 1 ? (OF | IX)
                                     : kind == 6 ? (UF | IX)
                                                 : IV;
                    uint64_t out = nan;
                    s.fp[0] = one;
                    s.fp[1] = 0;
                    switch (kind) {
                    case 0:
                        out = infinity;
                        break;
                    case 1:
                        s.fp[0] = infinity - 1;
                        s.fp[1] = pick(d, 0x40000000, UINT64_C(0x4000000000000000));
                        out = infinity;
                        break;
                    case 2:
                        s.fp[0] = 0;
                        break;
                    case 3:
                        s.fp[0] = one | pick(d, 0x80000000, UINT64_C(0x8000000000000000));
                        break;
                    case 4:
                        s.fp[0] = pick(d, 0x7fc00000, UINT64_C(0x7ff8000000000000));
                        s.fp[1] = one;
                        break;
                    case 5:
                        s.fp[0] = pick(d, 0x7f800001, UINT64_C(0x7ff0000000000001));
                        s.fp[1] = one;
                        break;
                    case 6:
                        s.fp[0] = pick(d, 0x00800000, UINT64_C(0x0010000000000000));
                        s.fp[1] = pick(d, 0x3f000000, UINT64_C(0x3fe0000000000000));
                        out = 0;
                        break;
                    case 7:
                        s.fp[0] = 1;
                        s.fp[1] = one;
                        break;
                    }
                    uint32_t enabled = enable ? ((kind == 1   ? OF
                                                  : kind == 6 ? UF
                                                              : flags)
                                                 << 5)
                                              : 0;
                    s.fcsr = (flush ? FS : 0) | enabled;
                    bool unimplemented =
                        kind == 5 || kind == 7 || (kind == 6 && (!flush || enable));
                    bool trap = unimplemented || enable;
                    uint32_t expected =
                        s.fcsr | (unimplemented ? UNIMPL : (flags << 10)) | (trap ? 0 : flags);
                    unsigned arm = (((kind * 2 + flush) * 2 + enable) * 2 + delay);
                    execute(l, arm, &s, SEM_COP1(16 + d, 2, 0, 4, fn), out, expected, trap, delay,
                            false);
                }

    semantic_cpu_end();
    semantic_finish(r, l);
}

static void compares(struct accu_result *r)
{
    struct semantic_log *l = &logs[4];
    semantic_reset(l, FIRST + (4));
    if (!semantic_cpu_begin(r))
        return;
    for (unsigned d = 0; d < 2; ++d)
        for (unsigned pred = 0; pred < 16; ++pred)
            for (unsigned kind = 0; kind < 7; ++kind)
                for (unsigned enable = 0; enable < 2; ++enable) {
                    struct semantic_cpu s = init();
                    uint64_t one = pick(d, 0x3f800000, UINT64_C(0x3ff0000000000000));
                    s.fp[0] = kind == 0   ? one
                              : kind == 1 ? 2 * one
                              : kind == 2 ? 0
                              : kind == 3 ? pick(d, 0x7fbfffff, UINT64_C(0x7ff7ffffffffffff))
                              : kind == 4 ? pick(d, 0x7fc00000, UINT64_C(0x7ff8000000000000))
                              : kind == 5 ? 1
                                          : one;
                    s.fp[1] = kind == 0   ? one + pick(d, 0x00800000, UINT64_C(0x0010000000000000))
                              : kind == 1 ? one
                              : kind == 2 ? pick(d, 0x80000000, UINT64_C(0x8000000000000000))
                              : kind == 5 ? 0
                                          : one;
                    if (kind == 6)
                        s.fp[1] = s.fp[0];
                    bool unordered = kind == 3 || kind == 4;
                    bool less = kind == 0, equal = kind == 2 || kind == 6;
                    bool condition =
                        (unordered && (pred & 1)) || (equal && (pred & 2)) || (less && (pred & 4));
                    bool invalid = kind == 4 || (unordered && (pred & 8));
                    bool trap = invalid && enable;
                    /* Alternate the incoming condition to verify that an enabled
                       exception preserves it and a completed compare replaces it. */
                    bool prior = pred & 1;
                    s.fcsr = (prior ? CC : 0) | (enable ? IV << 5 : 0);
                    uint32_t fcsr = (enable ? IV << 5 : 0) | ((trap ? prior : condition) ? CC : 0) |
                                    (invalid ? IV << 10 : 0) | (invalid && !trap ? IV : 0);
                    unsigned arm = (((d * 16 + pred) * 7 + kind) * 2 + enable);
                    execute(l, arm, &s, SEM_COP1(16 + d, 2, 0, 0, 0x30 + pred), 0, fcsr, trap,
                            false, true);
                }
    semantic_cpu_end();

    semantic_finish(r, l);
}

static void conversions(struct accu_result *r)
{
    struct semantic_log *l = &logs[5];
    semantic_reset(l, FIRST + (5));
    if (!semantic_cpu_begin(r))
        return;
    static const struct {
        uint32_t s;
        uint64_t d;
        int result[4];
    } values[] = {
        {0x40900000, UINT64_C(0x4012000000000000), {4, 4, 5, 4}},
        {0xc0900000, UINT64_C(0xc012000000000000), {-4, -4, -4, -5}},
        {0x40b00000, UINT64_C(0x4016000000000000), {6, 5, 6, 5}},
        {0xc0b00000, UINT64_C(0xc016000000000000), {-6, -5, -5, -6}},
    };

    unsigned arm = 0;
    for (unsigned d = 0; d < 2; ++d)
        for (unsigned wide = 0; wide < 2; ++wide)
            for (unsigned mode = 0; mode < 4; ++mode)
                for (unsigned form = 0; form < 5; ++form)
                    for (unsigned i = 0; i < 4; ++i, ++arm) {
                        struct semantic_cpu s = init();
                        s.fcsr = mode;
                        s.fp[0] = pick(d, values[i].s, values[i].d);
                        unsigned fn = form == 0 ? (wide ? 0x25 : 0x24) : (wide ? 8 : 12) + form - 1;
                        unsigned rounding = form ? form - 1 : mode;
                        /* Both W and L conversions sign-extend their integer result. */
                        uint64_t expected = (uint64_t)(int64_t)values[i].result[rounding];
                        execute(l, arm, &s, SEM_COP1(16 + d, 0, 0, 4, fn), expected,
                                mode | IX | (IX << 10), false, false, false);
                    }
    /* Float-to-float and integer-to-float conversions use exact operands. */
    const struct {
        unsigned fmt, fn;
        uint64_t in, out;
    } exact[] = {
        {16, 0x21, 0x3fc00000, UINT64_C(0x3ff8000000000000)},
        {17, 0x20, UINT64_C(0x3ff8000000000000), 0x3fc00000},
        {20, 0x20, 37, 0x42140000},
        {20, 0x21, 37, UINT64_C(0x4042800000000000)},
        {21, 0x20, 37, 0x42140000},
        {21, 0x21, 37, UINT64_C(0x4042800000000000)},
    };

    for (unsigned i = 0; i < 6; ++i, ++arm) {
        struct semantic_cpu s = init();
        s.fp[0] = exact[i].in;
        execute(l, arm, &s, SEM_COP1(exact[i].fmt, 0, 0, 4, exact[i].fn), exact[i].out, 0, false,
                false, false);
    }
    semantic_cpu_end();
    semantic_finish(r, l);
}

static void moves(struct accu_result *r)
{
    struct semantic_log *l = &logs[6];
    semantic_reset(l, FIRST + (6));
    if (!semantic_cpu_begin(r))
        return;
    for (unsigned fr = 0; fr < 2; ++fr)
        for (unsigned odd = 0; odd < 2; ++odd) {
            struct semantic_cpu s = init();
            if (!fr)
                s.status &= ~SEM_FR;
            s.fp[0] = UINT64_C(0x1122334489abcdef);
            s.gpr[0] = 0x76543210;
            uint32_t code[] = {SEM_COP1(4, 8, odd, 0, 0),  0, 0, SEM_COP1(1, 9, 0, 0, 0),
                               SEM_COP1(0, 10, odd, 0, 0), 0};
            semantic_cpu_run(&s, code, 6);
            unsigned arm = fr * 2 + odd;
            uint64_t expected = odd && !fr ? UINT64_C(0x7654321089abcdef)
                                : !odd     ? UINT64_C(0x1122334476543210)
                                           : UINT64_C(0x1122334489abcdef);
            semantic_check(l, arm, 0, semantic_cpu_trap()->hits, 0);
            semantic_check(l, arm, 1, s.gpr[1], expected);
            semantic_check(l, arm, 2, s.gpr[2], 0x76543210);
            semantic_check(l, arm, 3, s.fp[0], expected);
        }

    semantic_cpu_end();
    semantic_finish(r, l);
}

static void odd_registers(struct accu_result *r)
{
    struct semantic_log *l = &logs[7];
    semantic_reset(l, FIRST + (7));
    if (!semantic_cpu_begin(r))
        return;
    for (unsigned arm = 0; arm < 8; ++arm) {
        unsigned fs = arm & 1, ft = (arm >> 1) & 1, fd = arm >> 2;
        struct semantic_cpu s = init();
        s.fp[0] = UINT64_C(0x3ff8000000000000);
        s.fp[1] = UINT64_C(0x4002000000000000);
        s.gpr[0] = s.status & ~SEM_FR;
        s.gpr[1] = s.status;
        s.gpr[3] = UINT64_C(0xc030000000000000);

        uint32_t code[40];
        unsigned n = 0;
        code[n++] = SEM_COP1(5, 11, 1, 0, 0);
        code[n++] = SEM_COP1(5, 11, 3, 0, 0);
        code[n++] = 0x40886000;
        for (unsigned i = 0; i < 8; ++i)
            code[n++] = 0;
        code[n++] = SEM_COP1(17, 2 + ft, fs, 4 + fd, 0);
        code[n++] = 0;
        code[n++] = 0;
        code[n++] = 0x40896000;

        for (unsigned i = 0; i < 8; ++i)
            code[n++] = 0;
        code[n++] = SEM_COP1(1, 10, 4 + fd, 0, 0);
        code[n++] = 0;
        semantic_cpu_run(&s, code, n);
        uint64_t expected = ft ? UINT64_C(0xc02d000000000000) : UINT64_C(0x400e000000000000);
        semantic_check(l, arm, 0, semantic_cpu_trap()->hits, 0);
        semantic_check(l, arm, 1, s.gpr[2], expected);
        semantic_check(l, arm, 2, s.fp[2], fd ? SEM_SENTINEL : expected);
    }

    semantic_cpu_end();
    semantic_finish(r, l);
}

static void fcsr_writes(struct accu_result *r)
{
    struct semantic_log *l = &logs[8];
    semantic_reset(l, FIRST + (8));
    if (!semantic_cpu_begin(r))
        return;
    const uint32_t values[] = {0, 0x01800f83, 0x0181f07f, 0x00000800 | 0x10000, UNIMPL};
    for (unsigned i = 0; i < 5; ++i) {
        struct semantic_cpu s = init();
        s.gpr[0] = values[i];

        uint32_t code[] = {0x44c8f800, 0, 0, 0}; /* CTC1 t0,FCSR */
        semantic_cpu_run(&s, code, 4);
        bool trap = i >= 3;
        const volatile struct semantic_trap *t = semantic_cpu_trap();
        semantic_check(l, i, 0, t->hits, trap);
        semantic_check(l, i, 1, trap ? t->fcsr : s.fcsr, values[i]);
        if (trap) {
            semantic_check(l, i, 2, t->epc, SEM_CODE);
            semantic_check(l, i, 3, (t->cause >> 2) & 31, 15);
        }
    }

    semantic_cpu_end();
    semantic_finish(r, l);
}

enum multiply_shape { MUL_SPACED, MUL_ADJACENT, MUL_BRANCH, MUL_SHAPES };

static const struct multiply_operand {
    uint64_t input[2], product[2];
} multiply_operands[] = {
    {{0x3fc00000, UINT64_C(0x3ff8000000000000)}, {0x40100000, UINT64_C(0x4002000000000000)}},
    {{0, 0}, {0, 0}},
    {{0x7f800000, UINT64_C(0x7ff0000000000000)}, {0x7f800000, UINT64_C(0x7ff0000000000000)}},
    {{0x7fc00000, UINT64_C(0x7ff8000000000000)}, {0x7fbfffff, UINT64_C(0x7ff7ffffffffffff)}},
};
enum {
    MUL_INPUTS = sizeof multiply_operands / sizeof *multiply_operands,
    MUL_CONSUMERS = 6,
    MUL_ARMS = 2 * MUL_INPUTS * 2 * MUL_CONSUMERS * MUL_SHAPES,
};

struct multiply_sample {
    uint64_t result, hi;
    uint32_t fcsr, traps;
};

struct multiply_report {
    uint32_t magic, version, prid, corrupt;
    struct semantic_log log;
    struct multiply_sample sample[MUL_ARMS];
};

_Static_assert(sizeof(struct multiply_report) <= ACCU_probe_packet_BYTES, "Multiply capture fits scratch");

static bool multiply_pair(struct semantic_log *l, struct multiply_sample *sample, unsigned arm,
                          bool d, unsigned kind, unsigned swap, unsigned consumer,
                          enum multiply_shape shape, bool may_corrupt)
{
    const struct multiply_operand *operand = &multiply_operands[kind];
    const bool integer = consumer >= 2, wide_fp = consumer == 1, wide_integer = consumer >= 4;
    struct semantic_cpu s = init();
    s.fp[swap] = operand->input[d];
    s.fp[1 - swap] = multiply_operands[0].input[d];
    s.fp[2] = multiply_operands[0].input[wide_fp];
    s.fp[3] = pick(wide_fp, 0xc0200000, UINT64_C(0xc004000000000000));
    s.gpr[0] = 0x12345678;
    s.gpr[1] = 55;
    s.hi = s.lo = SEM_SENTINEL;

    const uint32_t first = SEM_COP1(16 + d, 2, 0, 0, 2);
    const uint32_t second = integer ? SEM_R(8, 9, 0, 0, (wide_integer ? 0x1c : 0x18) + (consumer & 1))
                                    : SEM_COP1(16 + wide_fp, 6, 4, 4, 2);
    const uint32_t code[][6] = {
        [MUL_SPACED] = {first, 0, second},
        [MUL_ADJACENT] = {first, second},
        [MUL_BRANCH] = {SEM_I(4, 0, 0, 2), first, 13, second}, /* Skip BREAK after the delay slot. */
    };
    semantic_cpu_run(&s, code[shape], 6);
    *sample = (struct multiply_sample){
        .result = integer ? s.lo : pick(wide_fp, (uint32_t)s.fp[2], s.fp[2]),
        .hi = integer ? s.hi : 0,
        .fcsr = s.fcsr,
        .traps = semantic_cpu_trap()->hits,
    };
    semantic_check(l, arm, 0, sample->traps, 0);
    semantic_check(l, arm, 1, s.normal, 1);
    semantic_check(l, arm, 2, pick(d, (uint32_t)s.fp[0], s.fp[0]), operand->product[d]);

    const uint64_t product = UINT64_C(0x12345678) * 55;
    const uint64_t lo = wide_integer ? product : (uint64_t)(int64_t)(int32_t)product;
    const uint64_t expected = integer ? lo : pick(wide_fp, 0xc0700000, UINT64_C(0xc00e000000000000));
    const uint64_t hi = integer && !wide_integer ? product >> 32 : 0;
    if (may_corrupt)
        return !sample->traps && s.normal && (sample->result != expected || sample->hi != hi);
    semantic_check(l, arm, 3, sample->result, expected);
    semantic_check(l, arm, 4, sample->hi, hi);
    return false;
}

static void adjacent_multiply(struct accu_result *r)
{
    struct semantic_log *l = &logs[9];
    semantic_reset(l, FIRST + 9);
    if (!semantic_cpu_begin(r))
        return;
    struct multiply_report *const report = (void *)ACCU_SCRATCH(probe_packet);
    report->magic = 0x4d554c31; /* MUL1 */
    report->version = 1;
    report->prid = accu_cpu_prid();
    report->corrupt = 0;
    const bool early = report->prid == 0x00000b10;
    unsigned arm = 0;
    for (unsigned d = 0; d < 2; ++d)
        for (unsigned kind = 0; kind < MUL_INPUTS; ++kind)
            for (unsigned swap = 0; swap < 2; ++swap)
                for (unsigned consumer = 0; consumer < MUL_CONSUMERS; ++consumer)
                    for (unsigned shape = 0; shape < MUL_SHAPES; ++shape, ++arm) {
                        const bool may_corrupt = early && kind && shape != MUL_SPACED;
                        report->corrupt += multiply_pair(l, &report->sample[arm], arm, d, kind,
                                                         swap, consumer, shape, may_corrupt);
                    }

    if (early)
        semantic_check(l, MUL_ARMS, 3, report->corrupt != 0, 1);
    semantic_cpu_end();
    semantic_finish(r, l);
    report->log = *l;
    accu_probe_capture(l->id, report, sizeof *report);
}

static void single(struct accu_result *r) { arithmetic(r, 0); }
static void dbl(struct accu_result *r) { arithmetic(r, 1); }
static void single_ex(struct accu_result *r) { exceptional(r, 2); }
static void double_ex(struct accu_result *r) { exceptional(r, 3); }
void accu_cop1_semantic_emit(unsigned id, const struct accu_result *r, struct text_chunk *c,
                             accu_text_line emit)
{
    if (r->kind != ACCU_SKIPPED && r->kind != ACCU_PENDING && id >= FIRST && id < FIRST + ROWS)
        semantic_emit(id, &logs[id - FIRST], c, emit);
}

#define ROW(id, name, fn) {id, name, fn, .emit = accu_cop1_semantic_emit, .flags = ACCU_TEST_QUIET}
ACCU_TEST_TABLE(accu_cop1_semantic_tests) = {
    ROW(1800, "cop1.single.rounding-and-results", single),
    ROW(1801, "cop1.double.rounding-and-results", dbl),
    ROW(1802, "cop1.single.exception-matrix", single_ex),
    ROW(1803, "cop1.double.exception-matrix", double_ex),
    ROW(1804, "cop1.compare.all-predicates", compares),
    ROW(1805, "cop1.convert.rounding-and-widths", conversions),
    ROW(1806, "cop1.fr.word-and-doubleword-moves", moves),
    ROW(1807, "cop1.fr0.odd-arithmetic-registers", odd_registers),
    ROW(1808, "cop1.fcsr.software-exceptions", fcsr_writes),
    ROW(1809, "cop1.multiply.early-stepping", adjacent_multiply),
    {0},
};
