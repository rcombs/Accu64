#include "rdram_fixtures.h"
#include "semantic_cases.h"

enum { FIRST = 2340, ROWS = 3, WORDS = 48 };
static struct semantic_log logs[ROWS];
static const uint32_t old_word = SEM_I(13, 10, 10, 1), new_word = SEM_I(13, 10, 10, 2);

/* There are two independent witnesses to the patch. The instruction that executes
 * tells us what the fetch path saw. Reading the target word tells us whether the
 * store reached memory. */
static void check(struct semantic_log *l, unsigned arm, struct semantic_cpu *s, uint32_t *code,
                  unsigned target, uint32_t result, uint32_t backing)
{
    semantic_cpu_run(s, code, WORDS);
    semantic_frame(l, arm, s, 0, 0, SEM_CODE, false);
    semantic_check(l, arm, 8, s->gpr[2], result);
    semantic_check(l, arm, 9, s->gpr[3], backing);
    /* Publish any intentionally dirty code only after its in-guest uncached
     * witness. Then check all instruction words, return pad and untouched guards. */
    data_cache_hit_writeback_invalidate((void *)SEM_CODE, SEM_CODE_BYTES);
    const volatile uint32_t *ram = (void *)(SEM_CODE | 0x20000000u);
    for (unsigned i = 0; i < SEM_CODE_BYTES / 4; ++i) {
        uint32_t expected = i < WORDS ? code[i] : i == WORDS ? SEM_R(15, 0, 0, 0, 8) : 0;
        if (i == target)
            expected = new_word;
        semantic_check(l, arm, 16 + i, ram[i], expected);
    }
}

static void setup(struct semantic_cpu *s, uint32_t *code, unsigned target, bool cached)
{
    *s = semantic_cpu_init();
    s->gpr[0] = new_word;
    s->gpr[1] = (int32_t)(SEM_CODE + target * 4 + (cached ? 0 : 0x20000000));
    s->gpr[2] = 0;

    uint32_t alias = SEM_CODE + target * 4 + 0x20000000u;
    code[0] = SEM_I(15, 0, 12, alias >> 16);
    code[1] = SEM_I(13, 12, 12, alias);
    code[target] = old_word;
    code[42] = SEM_I(0x23, 12, 11, 0);
}

static void uncached(struct accu_result *r)
{
    struct semantic_log *l = &logs[0];
    semantic_reset(l, FIRST);

    if (!semantic_cpu_begin(r))
        return;
    unsigned arm = 0;
    for (unsigned t = 0; t < 2; ++t)
        for (unsigned writer = 3; writer <= 4; ++writer) {
            unsigned target = t ? 16 : 7;
            uint32_t code[WORDS] = {0};
            struct semantic_cpu s;
            setup(&s, code, target, false);
            code[writer] = SEM_I(0x2b, 9, 8, 0);
            check(l, arm++, &s, code, target, t ? 2 : 1, new_word);
        }

    semantic_cpu_end();
    semantic_finish(r, l);
}

static void writeback(struct accu_result *r)
{
    struct semantic_log *l = &logs[1];
    semantic_reset(l, FIRST + 1);
    if (!semantic_cpu_begin(r))
        return;

    unsigned arm = 0;
    for (unsigned mode = 0; mode < 6; ++mode)
        for (unsigned t = 0; t < 2; ++t) {
            unsigned target = t ? 16 : 7;
            uint32_t code[WORDS] = {0};
            struct semantic_cpu s;
            setup(&s, code, target, mode != 5);
            uint32_t conflict = SEM_CODE + target * 4 + 0x2000;
            data_cache_hit_writeback_invalidate((void *)(conflict & ~31u), 32);
            volatile uint32_t *p = (void *)((conflict & ~31u) | 0x20000000u);
            for (unsigned i = 0; i < 8; ++i)
                p[i] = 0x12345678;
            code[3] = SEM_I(0x2b, 9, 8, 0);
            if (mode == 1 || mode == 4)
                code[4] = SEM_I(0x2f, 9, 0x19, 0);
            if (mode == 2)
                code[4] = SEM_I(0x23, 9, 13, 0x2000);
            if (mode == 3)
                code[4] = SEM_I(0x2b, 9, 8, 0x2000);
            if (mode == 4)
                code[5] = SEM_I(0x2f, 9, 0, 0);
            if (mode == 5)
                code[4] = SEM_I(0x2f, 9, 0, 0);

            /* Modes 1 through 3 publish the new word but can leave the old
             * instruction cached. Modes 4 and 5 invalidate the instruction line.
             * In mode 5 the data line is still dirty, so the refill still finds
             * the old word. */
            uint32_t expected = mode >= 4 ? 2 : !t || !mode ? 1 : 2;
            check(l, arm++, &s, code, target, expected, mode ? new_word : old_word);
            data_cache_hit_writeback_invalidate((void *)(conflict & ~31u), 32);
        }
    semantic_cpu_end();
    semantic_finish(r, l);
}

static void branch_target(struct accu_result *r)
{
    struct semantic_log *l = &logs[2];
    semantic_reset(l, FIRST + 2);

    if (!semantic_cpu_begin(r))
        return;
    unsigned arm = 0;
    for (unsigned warm = 0; warm < 2; ++warm)
        for (unsigned delay = 0; delay < 2; ++delay)
            for (unsigned target = 16; target <= 24; target += 8)
                for (unsigned trampoline = 0; trampoline < 2; ++trampoline) {
                    uint32_t code[WORDS] = {0};
                    struct semantic_cpu s;
                    setup(&s, code, target, true);
                    s.gpr[3] = (int32_t)(SEM_CODE + target * 4);
                    if (trampoline)
                        s.gpr[1] -= 16;
                    if (warm)
                        code[2] = SEM_I(0x2f, 11, 0x14, 0);

                    /* Swap the store and JR to put the patch just before the jump
                     * or in its delay slot. A direct jump can fetch the old
                     * target before the delay-slot store reaches memory. The
                     * trampoline gives the store time to arrive. */
                    code[3] = delay ? SEM_R(9, 0, 0, 0, 8) : SEM_I(0x2b, 12, 8, 0);
                    code[4] = delay ? SEM_I(0x2b, 12, 8, 0) : SEM_R(9, 0, 0, 0, 8);
                    check(l, arm++, &s, code, target, warm || (delay && !trampoline) ? 1 : 2,
                          new_word);
                }
    semantic_cpu_end();
    semantic_finish(r, l);
}

void accu_cpu_smc_emit(unsigned id, const struct accu_result *r, struct text_chunk *c,
                       accu_text_line emit)
{
    if (r->kind != ACCU_SKIPPED && r->kind != ACCU_PENDING && id >= FIRST && id < FIRST + ROWS)
        semantic_emit(id, &logs[id - FIRST], c, emit);
}

#define ROW(n, name, fn)                                                                           \
    {FIRST + n, "cpu.smc." name, fn, .emit = accu_cpu_smc_emit, .flags = ACCU_TEST_QUIET}
ACCU_TEST_TABLE(accu_cpu_smc_tests) = {ROW(0, "uncached-same-block-patch", uncached),
                                       ROW(1, "writeback-eviction-invalidate", writeback),
                                       ROW(2, "branch-and-delay-patch", branch_target),
                                       {0}};
