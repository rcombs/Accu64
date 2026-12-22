#include "rdram_fixtures.h"
#include "semantic_memory.h"
#include <string.h>

enum { FIRST = 2200, ROWS = 12, VA = 0x04000000, DATA = ACCU_SCRATCH_BASE + 0x6000 };
static struct semantic_log logs[ROWS];
static const unsigned ops[] = {0x22, 0x26, 0x1a, 0x1b, 0x2a, 0x2e, 0x2c, 0x2d};
ACCU_SCRATCH_CHECK(semantic_data, 0x2000, 4096);
ACCU_SCRATCH_BEFORE(semantic_trap, semantic_data);

static void fill(uint8_t *expected, void *base)
{
    data_cache_hit_writeback_invalidate(base, 64);
    volatile uint8_t *p = UncachedAddr(base);
    for (unsigned i = 0; i < 64; ++i)
        p[i] = expected[i] = (i * 53 + 0x89) ^ (i >> 1);
}

static void compare(struct semantic_log *l, unsigned arm, void *base, const uint8_t *expected)
{
    data_cache_hit_writeback_invalidate(base, 64);
    const volatile uint8_t *p = UncachedAddr(base);
    for (unsigned i = 0; i < 64; ++i)
        semantic_check(l, arm, 16 + i, p[i], expected[i]);
}

/* Each partial load must preserve some bytes of the destination. Vary the offset
 * and register aliasing to expose both the merge mask and which value supplied
 * the effective address. */
static void one(struct accu_result *r, unsigned row)
{
    struct semantic_log *l = &logs[row];
    semantic_reset(l, FIRST + row);
    if (!semantic_cpu_begin(r))
        return;
    unsigned n = row & 2 ? 8 : 4;
    bool store = row >= 4, right = row & 1;
    unsigned arm = 0;

    for (unsigned cached = 0; cached < 2; ++cached)
        for (unsigned seed = 0; seed < 2; ++seed)
            for (unsigned alias = 0; alias < 3; ++alias)
                for (unsigned offset = 0; offset < 16; ++offset, ++arm) {
                    uint8_t expected[64];
                    fill(expected, (void *)DATA);
                    uint32_t address = (cached ? DATA : (DATA | 0x20000000u)) + 16 + offset;
                    uint64_t value = alias == 1   ? (int64_t)(int32_t)address
                                     : alias == 2 ? 0
                                     : seed       ? SEM_SENTINEL
                                                  : 0;
                    struct semantic_cpu s = semantic_cpu_init();
                    s.gpr[0] = (int64_t)(int32_t)address;
                    s.gpr[2] = value;
                    unsigned rt = alias == 1 ? 8 : alias == 2 ? 0 : 10;
                    uint32_t code[] = {SEM_I(ops[row], 8, rt, 0), 0, SEM_R(0, 0, 11, 0, 0x25)};
                    uint64_t result = value;
                    if (store)
                        semantic_merge_store(expected, 16 + offset, n, right, value, false);
                    else
                        result = semantic_merge_load(expected, 16 + offset, n, right, value, false);
                    semantic_cpu_run(&s, code, 3);
                    semantic_check(l, arm, 0, semantic_cpu_trap()->hits, 0);
                    semantic_check(l, arm, 1, s.gpr[alias == 1 ? 0 : 2],
                                   alias == 2 || store ? value : result);
                    semantic_check(l, arm, 2, s.gpr[3], 0);
                    compare(l, arm, (void *)DATA, expected);
                }

    semantic_cpu_end();
    semantic_finish(r, l);
}

/* The two halves together reconstruct an unaligned access. Test them as a
 * sequence so the second merge has to consume the first result. */
static void pairs(struct accu_result *r, unsigned row)
{
    struct semantic_log *l = &logs[row];
    semantic_reset(l, FIRST + row);
    if (!semantic_cpu_begin(r))
        return;
    bool store = row == 9;
    unsigned arm = 0;
    /* The starting doubleword straddles a 4 KiB page after offset 7. */
    void *base = (void *)(DATA + 0xfe0);
    for (unsigned cached = 0; cached < 2; ++cached)
        for (unsigned wide = 0; wide < 2; ++wide)
            for (unsigned order = 0; order < 2; ++order)
                for (unsigned off = 0; off < 16; ++off, ++arm) {
                    uint8_t expected[64];
                    fill(expected, base);
                    unsigned n = wide ? 8 : 4, at = 24 + off;
                    struct semantic_cpu s = semantic_cpu_init();
                    s.gpr[0] =
                        (int64_t)(int32_t)((uintptr_t)base + at + (cached ? 0 : 0x20000000u));
                    s.gpr[2] = SEM_SENTINEL;
                    unsigned left = ops[(store ? 4 : 0) + wide * 2];
                    unsigned right = ops[(store ? 5 : 1) + wide * 2];
                    uint32_t code[] = {SEM_I(order ? right : left, 8, 10, order ? n - 1 : 0),
                                       SEM_I(order ? left : right, 8, 10, order ? 0 : n - 1), 0};
                    uint64_t value = semantic_read_be(expected + at, n);
                    if (n == 4)
                        value = (int64_t)(int32_t)value;
                    if (store)
                        for (unsigned i = 0; i < n; ++i)
                            expected[at + i] = SEM_SENTINEL >> ((n - 1 - i) * 8);
                    semantic_cpu_run(&s, code, 3);
                    semantic_check(l, arm, 0, semantic_cpu_trap()->hits, 0);
                    semantic_check(l, arm, 1, s.gpr[2], store ? SEM_SENTINEL : value);
                    compare(l, arm, base, expected);
                }

    semantic_cpu_end();
    semantic_finish(r, l);
}

static void faults(struct accu_result *r, unsigned row)
{
    struct semantic_log *l = &logs[row];
    semantic_reset(l, FIRST + row);
    if (!semantic_tlb_begin(r))
        return;
    bool store = row == 11;
    unsigned arm = 0;
    for (unsigned op = store ? 4 : 0; op < (store ? 8 : 4); ++op)
        for (unsigned miss = 0; miss < 2; ++miss)
            for (unsigned zero = 0; zero < 2; ++zero)
                for (unsigned delay = 0; delay < 2; ++delay, ++arm) {
                    uint8_t expected[64];
                    void *base = (void *)(DATA + 0xfe0);
                    fill(expected, base);
                    semantic_tlb_write((struct semantic_tlb_entry){
                        .hi = VA, .lo0 = (PhysicalAddr((void *)DATA) >> 6) | 0x16, .index = 31});
                    uint32_t address = VA + (miss ? 0x2001 : 0x1001);
                    struct semantic_cpu s = semantic_cpu_init();
                    s.gpr[0] = address;
                    s.gpr[2] = SEM_SENTINEL;
                    uint32_t instruction = SEM_I(ops[op], 8, zero ? 0 : 10, 0);
                    uint32_t code[] = {delay ? SEM_I(4, 0, 0, 1) : instruction,
                                       delay ? instruction : 0};
                    semantic_cpu_run(&s, code, 2);
                    const volatile struct semantic_trap *t = semantic_cpu_trap();
                    semantic_check(l, arm, 0, t->hits, 1);
                    semantic_check(l, arm, 1, (t->cause >> 2) & 31, store ? 3 : 2);
                    semantic_check(l, arm, 2, t->cause >> 31, delay);
                    semantic_check(l, arm, 3, t->epc, SEM_CODE);
                    semantic_check(l, arm, 4, t->badvaddr, address);
                    semantic_check(l, arm, 5, t->vector, miss ? 0 : 2);
                    semantic_check(l, arm, 6, s.gpr[2], SEM_SENTINEL);
                    compare(l, arm, base, expected);
                }
    /* A pair is two instructions, not an atomic access. If the valid-page
       half executes first, its merge or partial store survives the second
       instruction's fault; reversing the order must leave everything alone. */
    for (unsigned wide = 0; wide < 2; ++wide)
        for (unsigned order = 0; order < 2; ++order, ++arm) {
            void *base = (void *)(DATA + 0xfc0);
            uint8_t expected[64];
            fill(expected, base);
            unsigned n = wide ? 8 : 4, at = 64 - (n - 1);
            semantic_tlb_write((struct semantic_tlb_entry){
                .hi = VA, .lo0 = (PhysicalAddr((void *)DATA) >> 6) | 0x16, .index = 31});
            struct semantic_cpu s = semantic_cpu_init();
            s.gpr[0] = VA + 0x1000 - (n - 1);
            s.gpr[2] = SEM_SENTINEL;
            unsigned left = ops[(store ? 4 : 0) + wide * 2];
            unsigned right = ops[(store ? 5 : 1) + wide * 2];
            uint32_t code[] = {SEM_I(order ? right : left, 8, 10, order ? n - 1 : 0),
                               SEM_I(order ? left : right, 8, 10, order ? 0 : n - 1), 0};
            uint64_t value = SEM_SENTINEL;
            if (!order) {
                if (store)
                    semantic_merge_store(expected, at, n, false, value, false);
                else
                    value = semantic_merge_load(expected, at, n, false, value, false);
            }
            semantic_cpu_run(&s, code, 3);
            const volatile struct semantic_trap *t = semantic_cpu_trap();
            semantic_check(l, arm, 0, t->hits, 1);
            semantic_check(l, arm, 1, (t->cause >> 2) & 31, store ? 3 : 2);
            semantic_check(l, arm, 2, t->epc, SEM_CODE + (order ? 0 : 4));
            semantic_check(l, arm, 3, t->badvaddr, VA + 0x1000);
            semantic_check(l, arm, 4, s.gpr[2], value);
            compare(l, arm, base, expected);
        }
    semantic_tlb_end();

    semantic_finish(r, l);
}

#define WRAP(n)                                                                                    \
    static void test##n(struct accu_result *r) { one(r, n); }
WRAP(0)
WRAP(1) WRAP(2) WRAP(3) WRAP(4) WRAP(5) WRAP(6) WRAP(7) static void test8(struct accu_result *r)
{
    pairs(r, 8);
}

static void test9(struct accu_result *r) { pairs(r, 9); }
static void test10(struct accu_result *r) { faults(r, 10); }
static void test11(struct accu_result *r) { faults(r, 11); }
void accu_cpu_merge_emit(unsigned id, const struct accu_result *r, struct text_chunk *c,
                         accu_text_line emit)
{
    if (r->kind != ACCU_SKIPPED && r->kind != ACCU_PENDING && id >= FIRST && id < FIRST + ROWS)
        semantic_emit(id, &logs[id - FIRST], c, emit);
}

#define ROW(n, name) {FIRST + n, "cpu.merge." name, test##n, .emit = accu_cpu_merge_emit, .flags = ACCU_TEST_QUIET}
ACCU_TEST_TABLE(accu_cpu_merge_tests) = {
    ROW(0, "lwl-offset-alias"),
    ROW(1, "lwr-offset-alias"),
    ROW(2, "ldl-offset-alias"),
    ROW(3, "ldr-offset-alias"),
    ROW(4, "swl-offset-alias"),
    ROW(5, "swr-offset-alias"),
    ROW(6, "sdl-offset-alias"),
    ROW(7, "sdr-offset-alias"),
    ROW(8, "load-pairs-page-crossing"),
    ROW(9, "store-pairs-page-crossing"),
    ROW(10, "load-fault-no-touch"),
    ROW(11, "store-fault-no-touch"),
    {0},
};
