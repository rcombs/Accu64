#include "semantic.h"

enum { FIRST = 2220, ROWS = 4 };
static struct semantic_log logs[ROWS];

/* Model the Random sequence instruction by instruction. Wired bounds the
 * replacement range, so a read after wrapping can distinguish an incorrect lower
 * bound from a one-step timing error. */
static unsigned simulate(unsigned wired, unsigned cycles)
{
    unsigned random = 31;
    while (cycles--)
        random = random == wired ? 31 : (random - 1) & 63;
    return random;
}

static void masks(struct accu_result *r)
{
    struct semantic_log *l = &logs[0];
    semantic_reset(l, FIRST);
    if (!semantic_tlb_begin(r))
        return;
    const uint32_t values[] = {0, 31, 32, 63, 64, 0x12345678, UINT32_MAX};
    for (unsigned i = 0; i < sizeof values / sizeof *values; ++i) {
        struct semantic_cpu s = semantic_cpu_init();
        s.gpr[0] = values[i];
        /* Wired masks to six bits; Random ignores writes. */
        uint32_t code[] = {0x40883000, 0, 0, 0x40093000, 0x40800800, 0, 0, 0x400a0800};
        semantic_cpu_run(&s, code, sizeof code / 4);
        semantic_check(l, i, 0, semantic_cpu_trap()->hits, 0);
        semantic_check(l, i, 1, s.gpr[1], values[i] & 63);
        semantic_check(l, i, 2, s.gpr[2], simulate(values[i] & 63, 5));
    }
    semantic_tlb_end();
    semantic_finish(r, l);
}

static void decrement(struct accu_result *r)
{
    struct semantic_log *l = &logs[1];
    semantic_reset(l, FIRST + 1);
    if (!semantic_tlb_begin(r))
        return;
    for (unsigned wired = 0; wired < 64; ++wired) {
        uint32_t code[160] = {SEM_I(9, 0, 12, 2)};
        unsigned count = 1;

        unsigned loop = count;
        code[count++] = SEM_I(13, 0, 8, wired);
        code[count++] = 0x40883000; /* MTC0 t0,Wired */
        code[count++] = 0;
        code[count++] = 0;
        const unsigned cycles[] = {1, 16, 31, 100};
        for (unsigned sample = 0; sample < 4; ++sample) {
            if (sample)
                for (unsigned i = 1; i < cycles[sample] - cycles[sample - 1]; ++i)
                    code[count++] = 0;
            code[count++] = 0x40000800u | ((sample == 3 ? 8 : 9 + sample) << 16);
        }
        code[count++] = SEM_I(9, 12, 12, -1);
        code[count] = SEM_I(5, 12, 0, (int)loop - (int)count - 1);
        ++count;
        code[count++] = 0;
        /* The first iteration warms the complete measurement path. The
           second contains no call, load, or store before the final sample. */
        struct semantic_cpu s = semantic_cpu_init();
        semantic_cpu_run(&s, code, count);
        semantic_check(l, wired, 0, semantic_cpu_trap()->hits, 0);
        for (unsigned i = 0; i < 4; ++i)
            semantic_check(l, wired, i + 1, s.gpr[i == 3 ? 0 : i + 1], simulate(wired, cycles[i]));
    }
    semantic_tlb_end();
    semantic_finish(r, l);
}

static void early(struct accu_result *r)
{
    struct semantic_log *l = &logs[2];
    semantic_reset(l, FIRST + 2);
    if (!semantic_tlb_begin(r))
        return;
    for (unsigned gap = 0; gap <= 3; ++gap) {
        uint32_t code[64] = {SEM_I(9, 0, 12, 2)};
        unsigned count = 1, loop = count;
        code[count++] = SEM_I(13, 0, 8, 20);
        code[count++] = SEM_I(13, 0, 11, 5);
        code[count++] = 0x40883000;

        for (unsigned i = 0; i < 11; ++i)
            code[count++] = 0;
        code[count++] = 0x40090800; /* Random = 21 */
        code[count++] = 0;
        code[count++] = 0;
        code[count++] = 0x408b3000;
        for (unsigned i = 0; i < gap; ++i)
            code[count++] = 0;
        code[count++] = 0x400a0800;
        code[count++] = SEM_I(9, 12, 12, -1);
        code[count] = SEM_I(5, 12, 0, (int)loop - (int)count - 1);
        ++count;
        code[count++] = 0;

        struct semantic_cpu s = semantic_cpu_init();
        semantic_cpu_run(&s, code, count);
        semantic_check(l, gap, 0, semantic_cpu_trap()->hits, 0);
        semantic_check(l, gap, 1, s.gpr[1], 21);
        semantic_check(l, gap, 2, s.gpr[2], gap ? 32 - gap : 29);
    }
    semantic_tlb_end();
    semantic_finish(r, l);
}

static void write_random(struct accu_result *r)
{
    struct semantic_log *l = &logs[3];
    semantic_reset(l, FIRST + 3);
    if (!semantic_tlb_begin(r))
        return;
    unsigned arm = 0;
    for (unsigned wired = 0; wired < 32; ++wired)
        for (unsigned trial = 0; trial < 8; ++trial, ++arm) {
            for (unsigned i = 0; i < 32; ++i)
                semantic_tlb_write(
                    (struct semantic_tlb_entry){.hi = 0x60000000u + i * 0x2000, .index = i});
            struct semantic_tlb_entry target = {.hi = 0x04000035, .lo0 = 0x123456, .lo1 = 0x234566};
            semantic_tlb_regs(target);
            __asm__ volatile("mtc0 %0,$6; nop; nop; nop" ::"r"(wired) : "memory");
            struct semantic_cpu s = semantic_cpu_init();
            uint32_t code[40] = {0};
            code[trial + 1] = 0x42000006; /* TLBWR */
            semantic_cpu_run(&s, code, trial + 3);
            semantic_check(l, arm, 0, semantic_cpu_trap()->hits, 0);
            unsigned changed = 0;
            for (unsigned i = 0; i < 32; ++i) {
                struct semantic_tlb_entry e = semantic_tlb_read(i);
                bool selected = e.hi == target.hi;
                changed += selected;
                semantic_check(l, arm, 1 + i * 4, e.hi,
                               selected && i >= wired ? target.hi : 0x60000000u + i * 0x2000);
                semantic_check(l, arm, 2 + i * 4, e.lo0, selected ? target.lo0 : 0);
                semantic_check(l, arm, 3 + i * 4, e.lo1, selected ? target.lo1 : 0);
                semantic_check(l, arm, 4 + i * 4, e.mask, 0);
            }
            semantic_check(l, arm, 130, changed, 1);
        }
    semantic_tlb_end();

    semantic_finish(r, l);
}

void accu_cp0_random_emit(unsigned id, const struct accu_result *r, struct text_chunk *c,
                          accu_text_line emit)
{
    if (r->kind != ACCU_SKIPPED && r->kind != ACCU_PENDING && id >= FIRST && id < FIRST + ROWS)
        semantic_emit(id, &logs[id - FIRST], c, emit);
}

#define ROW(n, name, fn) {FIRST + n, "cp0." name, fn, .emit = accu_cp0_random_emit, .flags = ACCU_TEST_QUIET}
ACCU_TEST_TABLE(accu_cp0_random_tests) = {
    ROW(0, "wired-random-write-masks", masks),
    ROW(1, "random-decrement-wrap-matrix", decrement),
    ROW(2, "wired-random-read-hazards", early),
    ROW(3, "tlbwr-wired-slot-protection", write_random),
    {0},
};
