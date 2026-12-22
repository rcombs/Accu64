#include "rdram_fixtures.h"
#include "semantic_memory.h"

enum {
    FIRST = 2260,
    ROWS = 7,
    CODE = 0x04000000,
    VA = CODE + 0x2000,
    DATA = ACCU_SCRATCH_BASE + 0x6000
};
static struct semantic_log logs[ROWS];
ACCU_SCRATCH_CHECK(semantic_data, 0x2000, 4096);
ACCU_SCRATCH_BEFORE(semantic_trap, semantic_data);

static struct semantic_cpu setup(unsigned mode, unsigned ux, unsigned re, unsigned cached)
{
    semantic_tlb_write((struct semantic_tlb_entry){
        .hi = CODE, .lo0 = (PhysicalAddr((void *)SEM_CODE) >> 6) | 0x1e, .index = 30});
    semantic_tlb_write((struct semantic_tlb_entry){
        .hi = VA, .lo0 = (PhysicalAddr((void *)DATA) >> 6) | (cached ? 0x1e : 0x16), .index = 31});
    struct semantic_cpu s = semantic_cpu_init();
    s.status = (s.status & ~0x02000018u) | (mode << 3) | (ux ? 0xe0 : 0) | (re << 25);
    s.gpr[0] = VA + 16;
    s.gpr[1] = s.gpr[2] = s.gpr[3] = SEM_SENTINEL;
    s.fp[2] = SEM_SENTINEL;
    return s;
}

/* Make the byte lanes distinguishable. Reversing the address selection within a
 * word and reversing the bytes of a returned value give different answers for
 * narrow accesses. */
static void fill(uint8_t *expected)
{
    data_cache_hit_writeback_invalidate((void *)DATA, 64);
    volatile uint8_t *p = (void *)(DATA | 0x20000000u);
    for (unsigned i = 0; i < 64; ++i)
        p[i] = expected[i] = (i * 37 + 0x81) ^ (i >> 2);
}

static void guards(struct semantic_log *l, unsigned arm, uint8_t *expected)
{
    data_cache_hit_writeback_invalidate((void *)DATA, 64);
    volatile uint8_t *p = (void *)(DATA | 0x20000000u);
    for (unsigned i = 0; i < 64; ++i)
        semantic_check(l, arm, 32 + i, p[i], expected[i]);
}

/* Compare the completed access against the model for this privilege mode. The
 * same RE bit need not select the same byte lanes in kernel and user code. */
static void completed(struct semantic_log *l, unsigned arm, unsigned words, uint32_t status)
{
    const volatile struct semantic_trap *t = semantic_cpu_trap();
    semantic_check(l, arm, 0, t->hits, 1);
    semantic_check(l, arm, 1, (t->cause >> 2) & 31, 8);
    semantic_check(l, arm, 2, t->epc, CODE + words * 4);
    semantic_check(l, arm, 3, t->cause >> 31, 0);
    semantic_check(l, arm, 4, t->status, status | 2);
}

static void test(struct accu_result *r, unsigned row)
{
    struct semantic_log *l = &logs[row];
    semantic_reset(l, FIRST + row);
    if (!semantic_tlb_begin(r))
        return;
    unsigned arm = 0;
    for (unsigned mode = 0; mode < 3; ++mode)
        for (unsigned ux = 0; ux < 2; ++ux)
            for (unsigned re = 0; re < 2; ++re)
                for (unsigned cached = 0; cached < 2; ++cached) {

                    /* The expected effect of Status.RE depends on privilege. Only
                     * the user case (mode 2) reverses the lanes. Exercise both
                     * states of RE in the other modes as controls. */
                    bool reverse = re && mode == 2;
                    unsigned count = row == 0   ? 9
                                     : row == 1 ? 6
                                     : row <= 3 ? 4
                                     : row == 4 ? 2
                                     : row == 5 ? 1
                                                : 4;
                    for (unsigned op = 0; op < count; ++op) {
                        static const uint8_t load_op[] = {0x20, 0x24, 0x21, 0x25, 0x23,
                                                          0x27, 0x37, 0x31, 0x35};
                        static const uint8_t load_n[] = {1, 1, 2, 2, 4, 4, 8, 4, 8};
                        static const uint8_t store_op[] = {0x28, 0x29, 0x2b, 0x3f, 0x39, 0x3d};
                        static const uint8_t store_n[] = {1, 2, 4, 8, 4, 8};
                        static const uint8_t merge_op[] = {0x22, 0x26, 0x1a, 0x1b,
                                                           0x2a, 0x2e, 0x2c, 0x2d};
                        unsigned n = row == 0   ? load_n[op]
                                     : row == 1 ? store_n[op]
                                     : row <= 3 ? (op & 2 ? 8 : 4)
                                     : row == 4 ? (op ? 8 : 4)
                                                : 4;
                        bool wide_only = n == 8 || (row == 0 && op == 5);
                        if (wide_only && mode && !ux)
                            continue;

                        /* Ordinary accesses advance by the operand width to keep
                         * them aligned. Left/right merges need every possible
                         * byte offset within both doublewords. */
                        unsigned offsets = row <= 3 ? 16 : 1;
                        unsigned step = row <= 1 ? n : 1;
                        for (unsigned off = 0; off < offsets; off += step, ++arm) {
                            uint8_t expected[64];
                            fill(expected);
                            struct semantic_cpu s = setup(mode, ux, re, cached);
                            uint32_t status = s.status;
                            s.gpr[0] += off;
                            uint32_t code[16] = {0};
                            unsigned words = 2;
                            if (row == 0) {
                                bool fp = op >= 7;
                                code[0] = SEM_I(load_op[op], 8, fp ? 4 : 10, 0);

                                /* Reverse the choice of lane within an eight-byte
                                 * group. XOR by 7, 6, 4 or 0 for a byte,
                                 * halfword, word or doubleword, then read that
                                 * lane in big-endian order. */
                                unsigned at = (16 + off) ^ (reverse ? 8 - n : 0);
                                uint64_t value = semantic_read_be(expected + at, n);
                                if (op == 0)
                                    value = (int64_t)(int8_t)value;
                                if (op == 2)
                                    value = (int64_t)(int16_t)value;
                                if (op == 4)
                                    value = (int64_t)(int32_t)value;
                                semantic_cpu_run_mapped(&s, code, words, CODE);
                                semantic_check(
                                    l, arm, 10,
                                    fp ? (n == 4 ? (uint32_t)s.fp[2] : s.fp[2]) : s.gpr[2], value);
                            } else if (row == 1) {
                                code[0] = SEM_I(store_op[op], 8, op >= 4 ? 4 : 10, 0);
                                unsigned at = (16 + off) ^ (reverse ? 8 - n : 0);
                                for (unsigned i = 0; i < n; ++i)
                                    expected[at + i] = SEM_SENTINEL >> ((n - 1 - i) * 8);
                                semantic_cpu_run_mapped(&s, code, words, CODE);
                                semantic_check(l, arm, 10, s.gpr[2], SEM_SENTINEL);
                            } else if (row <= 3) {

                                /* Start with a sentinel in the register. A
                                 * partial load must preserve its unselected
                                 * bytes. A partial store instead preserves
                                 * unselected bytes of the memory image. */
                                bool store = row == 3;
                                code[0] = SEM_I(merge_op[op + store * 4], 8, 10, 0);
                                uint64_t result = SEM_SENTINEL;
                                if (store)
                                    semantic_merge_store(expected, 16 + off, n, op & 1, result,
                                                         reverse);
                                else
                                    result = semantic_merge_load(expected, 16 + off, n, op & 1,
                                                                 result, reverse);
                                semantic_cpu_run_mapped(&s, code, words, CODE);
                                semantic_check(l, arm, 10, s.gpr[2], result);
                            } else if (row == 4) {

                                /* Use separate locations for the linked load and
                                 * conditional store, 24 bytes apart. Check the
                                 * loaded value and SC success independently, then
                                 * check the store through the memory image. */
                                code[0] = SEM_I(op ? 0x34 : 0x30, 8, 10, 0);
                                code[1] = SEM_I(op ? 0x3c : 0x38, 8, 9, 24);
                                code[2] = 0;
                                words = 3;
                                uint64_t loaded =
                                    semantic_read_be(expected + (16 ^ (reverse ? 8 - n : 0)), n);
                                if (n == 4)
                                    loaded = (int64_t)(int32_t)loaded;
                                unsigned at = 40 ^ (reverse ? 8 - n : 0);
                                for (unsigned i = 0; i < n; ++i)
                                    expected[at + i] = SEM_SENTINEL >> ((n - 1 - i) * 8);
                                semantic_cpu_run_mapped(&s, code, words, CODE);
                                semantic_check(l, arm, 10, s.gpr[2], loaded);
                                semantic_check(l, arm, 11, s.gpr[1], 1);
                            } else if (row == 5) {
                                /* Both code cache modes, with distinguishable word pairs
                                   and a taken branch including its delay instruction. */
                                semantic_tlb_write((struct semantic_tlb_entry){
                                    .hi = CODE,
                                    .lo0 = (PhysicalAddr((void *)SEM_CODE) >> 6) |
                                           (cached ? 0x1e : 0x16),
                                    .index = 30});
                                code[0] = SEM_I(13, 0, 10, 1);
                                code[1] = SEM_I(9, 10, 10, 2);
                                code[2] = SEM_I(4, 0, 0, 2);
                                code[3] = SEM_I(9, 10, 10, 4);
                                code[4] = SEM_I(9, 10, 10, 64);
                                code[5] = SEM_I(9, 10, 10, 8);
                                code[6] = SEM_I(13, 0, 11, 0x1234);
                                code[7] = SEM_I(14, 11, 11, 0x5678);
                                words = 8;
                                semantic_cpu_run_mapped(&s, code, words, CODE);
                                semantic_check(l, arm, 10, s.gpr[2], 15);
                                semantic_check(l, arm, 11, s.gpr[3], 0x444c);
                            } else {
                                uint32_t address = VA + 0x2000 + (op & 1);
                                s.gpr[0] = address;
                                code[0] = SEM_I(op & 2 ? 0x2b : 0x23, 8, 10, 0);
                                semantic_cpu_run_mapped(&s, code, words, CODE);
                                const volatile struct semantic_trap *t = semantic_cpu_trap();
                                unsigned exception = op & 1 ? (op & 2 ? 5 : 4) : (op & 2 ? 3 : 2);
                                semantic_check(l, arm, 0, t->hits, 1);
                                semantic_check(l, arm, 1, (t->cause >> 2) & 31, exception);
                                semantic_check(l, arm, 2, t->epc, CODE);
                                semantic_check(l, arm, 3, t->cause >> 31, 0);
                                semantic_check(l, arm, 4, t->status, status | 2);
                                semantic_check(l, arm, 10, t->badvaddr, address);
                                semantic_check(l, arm, 11, s.gpr[2], SEM_SENTINEL);
                            }
                            if (row != 6)
                                completed(l, arm, words, status);
                            guards(l, arm, expected);
                        }
                    }
                }
    semantic_tlb_end();

    semantic_finish(r, l);
}

#define WRAP(n)                                                                                    \
    static void test##n(struct accu_result *r) { test(r, n); }
WRAP(0)
WRAP(1) WRAP(2) WRAP(3) WRAP(4) WRAP(5)
    WRAP(6) void accu_re_semantic_emit(unsigned id, const struct accu_result *r,
                                       struct text_chunk *c, accu_text_line emit)
{
    if (r->kind != ACCU_SKIPPED && r->kind != ACCU_PENDING && id >= FIRST && id < FIRST + ROWS)
        semantic_emit(id, &logs[id - FIRST], c, emit);
}

#define ROW(n, name) {FIRST + n, "cpu.reverse-endian." name, test##n, .emit = accu_re_semantic_emit, .flags = ACCU_TEST_QUIET}
ACCU_TEST_TABLE(accu_re_semantic_tests) = {
    ROW(0, "load-privilege-matrix"),  ROW(1, "store-privilege-matrix"),
    ROW(2, "merge-load-offsets"),     ROW(3, "merge-store-offsets"),
    ROW(4, "linked-store-widths"),    ROW(5, "instruction-fetch-cache-matrix"),
    ROW(6, "original-fault-address"), {0},
};
