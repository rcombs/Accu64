#include "cpu_decode_model.h"
#include "semantic_cases.h"

enum { FIRST = 2300, ROWS = 5 };
static struct semantic_log logs[ROWS];
static void instruction(struct semantic_log *l, unsigned arm, uint32_t op, unsigned exception,
                        unsigned ce, bool delay, bool cu1)
{
    struct semantic_cpu s = semantic_cpu_init();
    if (!cu1)
        s.status &= ~0x20000000u;
    s.gpr[2] = SEM_SENTINEL;
    s.fp[2] = SEM_SENTINEL;

    uint32_t code[] = {delay ? SEM_I(4, 0, 0, 1) : op, delay ? op : 0, SEM_I(13, 0, 11, 0x1234)};
    semantic_cpu_run(&s, code, 3);
    semantic_frame(l, arm, &s, exception, ce, SEM_CODE, delay);
    semantic_check(l, arm, 8, s.gpr[2], SEM_SENTINEL);
    semantic_check(l, arm, 9, s.fp[2], SEM_SENTINEL);
    semantic_check(l, arm, 10, s.gpr[3], exception ? 0 : 0x1234);
    if (cu1 && exception == 15)
        semantic_check(l, arm, 11, semantic_cpu_trap()->fcsr, 0x20000);
}

static void reserved_integer(struct accu_result *r)
{
    struct semantic_log *l = &logs[0];
    semantic_reset(l, FIRST);

    if (!semantic_cpu_begin(r))
        return;
    const unsigned major[] = {0x13, 0x1c, 0x1d, 0x1e, 0x1f, 0x33, 0x3b};
    const unsigned special[] = {1, 5, 10, 11, 14, 21, 40, 41, 53, 55, 57, 61};
    const unsigned regimm[] = {4, 5, 6, 7, 13, 15, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31};
    const unsigned cp0rs[] = {3, 7, 9, 10, 11, 12, 13, 14, 15};
    unsigned arm = 0;
    for (unsigned delay = 0; delay < 2; ++delay) {
        for (unsigned i = 0; i < sizeof major / sizeof *major; ++i)
            instruction(l, arm++, major[i] << 26, 10, 0, delay, true);

        for (unsigned i = 0; i < sizeof special / sizeof *special; ++i)
            instruction(l, arm++, special[i], 10, 0, delay, true);
        for (unsigned i = 0; i < sizeof regimm / sizeof *regimm; ++i)
            instruction(l, arm++, SEM_I(1, 0, regimm[i], 0), 10, 0, delay, true);
        for (unsigned i = 0; i < sizeof cp0rs / sizeof *cp0rs; ++i)
            instruction(l, arm++, 0x40000000u | cp0rs[i] << 21, 10, 0, delay, true);
        instruction(l, arm++, 0x42000010, 10, 0, delay, true);
        const unsigned idle[] = {2, 6, 8};
        for (unsigned i = 0; i < 3; ++i)
            instruction(l, arm++, 0x40000000u | idle[i] << 21, 0, 0, delay, true);
    }

    semantic_cpu_end();
    semantic_finish(r, l);
}

static void cop0_nops(struct accu_result *r)
{
    struct semantic_log *l = &logs[1];
    semantic_reset(l, FIRST + 1);
    if (!semantic_tlb_begin(r))
        return;

    unsigned arm = 0;
    for (unsigned operand = 0; operand < 3; ++operand)
        for (unsigned fn = 0; fn < 64; ++fn) {
            if (fn == 1 || fn == 2 || fn == 6 || fn == 8 || fn == 24 || fn == 16)
                continue;
            for (unsigned delay = 0; delay < 2; ++delay) {
                struct semantic_tlb_entry expected = {
                    .hi = 0x06742000, .lo0 = 0x6801e, .lo1 = 0x6901e, .index = 7};
                semantic_tlb_regs(expected);
                uint32_t bits = operand == 1 ? 0x01ffffc0u : operand == 2 ? 0x01555540u : 0;
                instruction(l, arm, 0x42000000u | bits | fn, 0, 0, delay, true);
                uint64_t hi;
                uint32_t lo0, lo1, index, mask;
                __asm__ volatile("dmfc0 %0,$10; mfc0 %1,$2; mfc0 %2,$3; mfc0 %3,$0; mfc0 %4,$5"
                                 : "=r"(hi), "=r"(lo0), "=r"(lo1), "=r"(index), "=r"(mask));
                semantic_check(l, arm, 16, hi, expected.hi);
                semantic_check(l, arm, 17, lo0, expected.lo0);
                semantic_check(l, arm, 18, lo1, expected.lo1);
                semantic_check(l, arm, 19, index, expected.index);
                semantic_check(l, arm++, 20, mask, expected.mask);
            }
        }
    semantic_tlb_end();

    semantic_finish(r, l);
}

static void cop1_reserved(struct accu_result *r)
{
    struct semantic_log *l = &logs[2];
    semantic_reset(l, FIRST + 2);
    if (!semantic_cpu_begin(r))
        return;
    const unsigned formats[] = {16, 17, 20, 21};
    /* Unsupported arithmetic and transfer encodings; no memory accesses. */
    const unsigned reserved_rs[] = {3,  7,  9,  10, 11, 12, 13, 14, 15, 18, 19,
                                    22, 23, 24, 25, 26, 27, 28, 29, 30, 31};
    unsigned arm = 0;
    for (unsigned usable = 0; usable < 2; ++usable)
        for (unsigned delay = 0; delay < 2; ++delay) {
            for (unsigned f = 0; f < 4; ++f)
                for (unsigned fn = 0; fn < 64; ++fn) {
                    bool defined = semantic_cop1_defined(formats[f], fn);
                    if (!defined)
                        instruction(l, arm++, SEM_COP1(formats[f], 2, 0, 4, fn), usable ? 15 : 11,
                                    usable ? 0 : 1, delay, usable);
                }
            for (unsigned i = 0; i < sizeof reserved_rs / sizeof *reserved_rs; ++i)
                instruction(l, arm++, 0x44000000u | reserved_rs[i] << 21 | 10 << 16,
                            usable ? 15 : 11, usable ? 0 : 1, delay, usable);
            for (unsigned rt = 4; rt < 32; ++rt)
                instruction(l, arm++, 0x45000000u | rt << 16, usable ? 15 : 11, usable ? 0 : 1,
                            delay, usable);
        }

    semantic_cpu_end();
    semantic_finish(r, l);
}

/* Vary the operand fields while keeping the operation recognizable. This
 * separates encodings the CPU accepts with ignored bits from ones that raise an
 * exception. */
static void cop0_operands(struct accu_result *r)
{
    struct semantic_log *l = &logs[3];
    semantic_reset(l, FIRST + 3);
    if (!semantic_tlb_begin(r))
        return;
    const uint32_t operands[] = {0, 0x00012340, 0x01555540, 0x01ffffc0};
    unsigned arm = 0;
    for (unsigned p = 0; p < 4; ++p) {
        struct semantic_tlb_entry entry = {
            .hi = 0x04566037, .lo0 = 0x6801e, .lo1 = 0x6901e, .index = 7};
        semantic_tlb_write(entry);
        semantic_tlb_regs((struct semantic_tlb_entry){.index = 7});

        struct semantic_cpu s = semantic_cpu_init();
        uint32_t code[] = {0x42000001u | operands[p], 0, 0, 0x402a5000, 0x400b1000, 0, 0};
        semantic_cpu_run(&s, code, 7);
        semantic_frame(l, arm, &s, 0, 0, SEM_CODE, false);
        semantic_check(l, arm, 8, s.gpr[2], entry.hi);
        semantic_check(l, arm++, 9, s.gpr[3], entry.lo0);
        semantic_tlb_regs(entry);
        s = semantic_cpu_init();
        code[0] = 0x42000008u | operands[p];
        code[3] = 0x400a0000;
        semantic_cpu_run(&s, code, 7);
        semantic_frame(l, arm, &s, 0, 0, SEM_CODE, false);
        semantic_check(l, arm++, 8, s.gpr[2], 7);
        instruction(l, arm++, 0x42000010u | operands[p], 10, 0, false, true);
        /* Enter ERET with EXL set, an explicit return address and a marker
         * beyond the fallthrough. All operand bits must be ignored. */
        s = semantic_cpu_init();
        s.gpr[0] = (int32_t)(SEM_CODE + 64);
        s.gpr[1] = s.status | 2;
        s.gpr[2] = 0;
        uint32_t jump[20] = {0x40887000, 0x40896000};
        jump[10] = 0x42000018u | operands[p];
        jump[11] = SEM_I(13, 10, 10, 1);
        jump[12] = SEM_R(15, 0, 0, 0, 8);
        jump[16] = SEM_I(13, 10, 10, 4);
        semantic_cpu_run(&s, jump, 20);
        semantic_frame(l, arm, &s, 0, 0, SEM_CODE, false);
        semantic_check(l, arm, 8, s.gpr[2], 4);
        semantic_check(l, arm++, 9, s.status & 6, 0);
    }
    semantic_tlb_end();

    semantic_finish(r, l);
}

static void cop3(struct accu_result *r)
{
    struct semantic_log *l = &logs[4];
    semantic_reset(l, FIRST + 4);
    if (!semantic_cpu_begin(r))
        return;
    unsigned arm = 0;

    for (unsigned enabled = 0; enabled < 2; ++enabled)
        for (unsigned delay = 0; delay < 2; ++delay)
            for (unsigned form = 0; form < 8; ++form) {
                struct semantic_cpu s = semantic_cpu_init();
                if (enabled)
                    s.status |= 0x80000000u;
                uint32_t op = 0x4c000000u | form << 21 | 10 << 16;
                uint32_t code[] = {delay ? SEM_I(4, 0, 0, 1) : op, delay ? op : 0};
                semantic_cpu_run(&s, code, 2);
                semantic_frame(l, arm++, &s, 10, 0, SEM_CODE, delay);
            }

    semantic_cpu_end();
    semantic_finish(r, l);
}

void accu_cpu_decode_emit(unsigned id, const struct accu_result *r, struct text_chunk *c,
                          accu_text_line emit)
{
    if (r->kind != ACCU_SKIPPED && r->kind != ACCU_PENDING && id >= FIRST && id < FIRST + ROWS)
        semantic_emit(id, &logs[id - FIRST], c, emit);
}

#define ROW(n, name, fn)                                                                           \
    {FIRST + n, "cpu.decode." name, fn, .emit = accu_cpu_decode_emit, .flags = ACCU_TEST_QUIET}
ACCU_TEST_TABLE(accu_cpu_decode_tests) = {ROW(0, "reserved-integer", reserved_integer),
                                          ROW(1, "cop0-reserved-nops", cop0_nops),
                                          ROW(2, "cop1-reserved-priority", cop1_reserved),
                                          ROW(3, "cop0-ignored-operands", cop0_operands),
                                          ROW(4, "cop3-reserved", cop3),
                                          {0}};
