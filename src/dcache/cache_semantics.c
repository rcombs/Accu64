#include "cpu/semantic.h"
#include "rdram_fixtures.h"

enum { FIRST = 1660, ROWS = 5 };
static struct semantic_log logs[ROWS];
static uint32_t saved_taglo, saved_taghi;
static bool claimed;
static uint32_t *const target = (void *)(ACCU_SCRATCH_BASE + 0x8040);
static uint32_t *const alias = (void *)(ACCU_SCRATCH_BASE + 0xa040);
static void cleanup(void)
{
    if (!claimed)
        return;
    /* A C spill may have reused this index since the guest returned. Write
       back its current occupant before discarding tags. Any guest tag still
       present names only a private scratch page. */
    uint32_t invalid_tag = (PhysicalAddr(target) >> 12) << 8;
    __asm__ volatile("cache 0x01,0(%0); mtc0 %4,$28; nop; nop; nop; cache 0x09,0(%0); cache "
                     "0x09,0(%1); mtc0 %2,$28; "
                     "mtc0 %3,$29; nop; nop; nop" ::"r"(target),
                     "r"(alias), "r"(saved_taglo), "r"(saved_taghi), "r"(invalid_tag)
                     : "memory");
    uint32_t lo, hi;
    __asm__ volatile("mfc0 %0,$28; mfc0 %1,$29" : "=r"(lo), "=r"(hi));
    semantic_cleanup_check(0xff30, lo, saved_taglo);
    semantic_cleanup_check(0xff31, hi, saved_taghi);
    claimed = false;

    semantic_cpu_end();
}

/* A tag write changes metadata without filling a line from memory. Use the later
 * effect on RAM to expose dirty state that a tag read alone cannot settle. */
static void test(struct accu_result *r, unsigned row)
{
    struct semantic_log *l = &logs[row];
    semantic_reset(l, FIRST + (row));
    if (!semantic_cpu_begin(r))
        return;
    __asm__ volatile("mfc0 %0,$28; mfc0 %1,$29" : "=r"(saved_taglo), "=r"(saved_taghi));
    claimed = true;
    accu_on_cleanup(cleanup);

    for (unsigned dirty = 0; dirty < 2; ++dirty)
        for (unsigned invalid = 0; invalid < (row == 0 || row == 4 ? 1 : 2); ++invalid) {
            data_cache_hit_writeback_invalidate(target, 32);
            data_cache_hit_writeback_invalidate(alias, 32);
            volatile uint32_t *ram = UncachedAddr(target), *peer = UncachedAddr(alias);
            for (unsigned k = 0; k < 8; ++k) {
                ram[k] = 0xaabbccdd;
                peer[k] = 0x98765432;
            }
            struct semantic_cpu s = {.status = (C0_STATUS() | SEM_FR | 0x20000000u) & ~7u};
            s.gpr[0] = (int32_t)(uintptr_t)target;
            s.gpr[1] = (int32_t)(uintptr_t)ram;
            s.gpr[2] = (int32_t)(uintptr_t)alias;
            s.gpr[3] = ((PhysicalAddr(row == 4 ? alias : target) >> 12) << 8) | 0xc0;
            uint32_t c[80];
            unsigned n = 0;
#define W(x) (c[n++] = (x))
            W(SEM_I(15, 0, 12, 0x1234));
            W(SEM_I(13, 12, 12, 0x5678)); /* t4=data */
            W(SEM_I(0x23, 8, 14, 0));     /* fill clean, with a real destination */
            if (dirty)
                W(SEM_I(0x2b, 8, 12, 0));
            if (row == 0) {
                /* Store-dirty reference versus IndexStoreTag-only subject. */
                W(SEM_I(15, 0, 13, 0x5566));
                W(SEM_I(13, 13, 13, 0x7788));
                W(SEM_I(0x2b, 9, 13, 0)); /* change backing behind cache */
                W(0x408be000);
                W(0);
                W(0); /* MTC0 t3,TagLo */
                W(SEM_I(0x2f, 8, 9, 0));
                W(SEM_I(0x2f, 8, 1, 0));
                W(SEM_I(0x23, 9, 10, 0));
            } else if (row < 4) {
                if (invalid) {
                    /* Preserve the private PTag while clearing state bits. */
                    W(SEM_I(0x0e, 11, 13, 0xc0));
                    W(0x408de000); /* MTC0 t5,TagLo */
                    W(0);
                    W(0);
                    W(0);
                    W(SEM_I(0x2f, 8, 9, 0));
                }
                const unsigned op = row == 1 ? 0x11 : row == 2 ? 0x15 : 1;
                W(SEM_I(0x2f, 8, op, 0));
                W(SEM_I(0x2b, 9, 0, 0)); /* distinct backing */
                W(0x408be000);
                W(0);
                W(0);
                W(SEM_I(0x2f, 8, 9, 0));   /* valid+dirty tag, retains hidden dirty */
                W(SEM_I(0x23, 10, 14, 0)); /* conflict writes only truly dirty data */
                W(SEM_I(0x23, 9, 10, 0));
            } else {
                W(0x408be000);
                W(0);
                W(0);
                W(SEM_I(0x2f, 8, 9, 0));   /* retag data to the peer physical page */
                W(SEM_I(0x23, 10, 12, 0)); /* read moved line before writeback */
                W(SEM_I(0x2f, 8, 1, 0));
                W(SEM_R(12, 0, 10, 0, 0x25));
            }
            W(0);
            W(0);
            semantic_cpu_run(&s, c, n);
#undef W
            unsigned arm = dirty * 2 + invalid;
            semantic_check(l, arm, 0, semantic_cpu_trap()->hits, 0);
            uint32_t expected = row == 0  ? (dirty ? 0x12345678 : 0x55667788)
                                : row < 4 ? (dirty ? 0x12345678 : 0)
                                          : (dirty ? 0x12345678 : 0xaabbccdd);
            semantic_check(l, arm, 1, (uint32_t)s.gpr[2], expected);
            if (row == 0)
                semantic_check(l, arm, 2, ram[0], dirty ? 0x12345678 : 0x55667788);
            if (row == 4) {
                semantic_check(l, arm, 2, ram[0], 0xaabbccdd);
                semantic_check(l, arm, 3, peer[0], dirty ? 0x12345678 : 0x98765432);
            }
            for (unsigned k = 1; k < 8; ++k) {
                semantic_check(l, arm, 4 + k, ram[k], 0xaabbccdd);
                semantic_check(l, arm, 12 + k, peer[k],
                               row == 4 && dirty && k < 4 ? 0xaabbccdd : 0x98765432);
            }
        }
    cleanup();

    semantic_finish(r, l);
}

static void manufactured(struct accu_result *r) { test(r, 0); }
static void hit_inv(struct accu_result *r) { test(r, 1); }
static void hit_wb_inv(struct accu_result *r) { test(r, 2); }
static void index_wb_inv(struct accu_result *r) { test(r, 3); }
static void move(struct accu_result *r) { test(r, 4); }
void accu_cache_semantic_emit(unsigned id, const struct accu_result *r, struct text_chunk *c,
                              accu_text_line emit)
{
    if (r->kind != ACCU_SKIPPED && r->kind != ACCU_PENDING && id >= FIRST && id < FIRST + ROWS)
        semantic_emit(id, &logs[id - FIRST], c, emit);
}

#define ROW(id, name, fn) {id, name, fn, .emit = accu_cache_semantic_emit, .flags = ACCU_TEST_QUIET}
ACCU_TEST_TABLE(accu_cache_semantic_tests) = {
    ROW(1660, "cache.index-store-tag.hidden-dirty", manufactured),
    ROW(1661, "cache.hit-invalidate.retained-dirty", hit_inv),
    ROW(1662, "cache.hit-wbinv.retained-dirty", hit_wb_inv),
    ROW(1663, "cache.index-wbinv.retained-dirty", index_wb_inv),
    ROW(1664, "cache.retag.resident-data", move),
    {0},
};
