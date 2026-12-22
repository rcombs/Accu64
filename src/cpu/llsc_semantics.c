#include "semantic.h"
#include "rdram_fixtures.h"
#include <string.h>

enum { FIRST = 1640, ROWS = 4 };
static struct semantic_log logs[ROWS];
static uint32_t saved_lladdr;
static bool claimed;

static void cleanup(void)
{
    if (!claimed)
        return;
    __asm__ volatile("mtc0 %0,$17; nop; nop; nop" ::"r"(saved_lladdr) : "memory");
    uint32_t restored;
    __asm__ volatile("mfc0 %0,$17" : "=r"(restored));
    semantic_cleanup_check(0xff20, restored, saved_lladdr);
    claimed = false;

    semantic_cpu_end();
}

/* The success flag from SC describes the reservation. The memory image tells us
 * where and at what width the conditional store actually wrote. */
static void test(struct accu_result *r, unsigned row)
{
    struct semantic_log *l = &logs[row];
    semantic_reset(l, FIRST + (row));
    if (!semantic_cpu_begin(r))
        return;
    __asm__ volatile("mfc0 %0,$17" : "=r"(saved_lladdr));
    claimed = true;
    accu_on_cleanup(cleanup);
    uint64_t *const arena = (void *)(accu_scratch + 0x6000);

    volatile uint64_t *const backing = UncachedAddr(arena);
    for (unsigned wide = row == 2 ? 1 : 0; wide < (row == 0 ? 1 : 2); ++wide)
        for (unsigned place = 0; place < 3; ++place) {
            data_cache_hit_writeback_invalidate(arena, 256);
            for (unsigned i = 0; i < 32; ++i)
                backing[i] = SEM_SENTINEL;
            uint64_t *const source = arena + 2;
            unsigned offset = row == 1 ? 64 : place * 8;
            struct semantic_cpu s = {.status = (C0_STATUS() | SEM_FR | 0x20000000u) & ~7u};
            s.gpr[0] = (int32_t)(uintptr_t)source;
            s.gpr[1] = wide ? UINT64_C(0x89abcdef01234567) : UINT64_C(0x5aa59669);
            uint32_t code[32] = {0};
            unsigned n = 0;
            /* Each arm establishes its own reservation. Both widths read a
               word with bit 31 set, independently of the stored replacement. */
            backing[2] = UINT64_C(0x89abcdef76543210);
            code[n++] = SEM_I(wide ? 0x34 : 0x30, 8, 10, 0);
            if (row >= 3) {
                unsigned target = SEM_CODE + (n + 13) * 4;
                code[n++] = SEM_I(15, 0, 11, target >> 16);
                code[n++] = SEM_I(13, 11, 11, target);
                code[n++] = 0x408b7000; /* MTC0 t3,EPC */
                for (unsigned k = 0; k < 8; ++k)
                    code[n++] = 0;
                code[n++] = 0x42000018; /* ERET clears LLBit, retains LLAddr */
                code[n++] = 0;
                /* ERET has no delay slot. This is its explicit target. */
            }
            code[n++] = SEM_I(wide ? 0x3c : 0x38, 8, 9, offset);
            code[n++] = 0;
            code[n++] = 0x400b8800; /* MFC0 t3,LLAddr */
            semantic_cpu_run(&s, code, n);
            unsigned arm = wide * 3 + place;
            semantic_check(l, arm, 0, semantic_cpu_trap()->hits, 0);
            semantic_check(l, arm, 1, s.gpr[2],
                           wide ? UINT64_C(0x89abcdef76543210) : UINT64_C(0xffffffff89abcdef));
            semantic_check(l, arm, 2, s.gpr[1], row >= 3 ? 0 : 1);
            semantic_check(l, arm, 3, s.gpr[3], PhysicalAddr(source) >> 4);
            data_cache_hit_writeback_invalidate(arena, 256);
            unsigned written = 2 + offset / 8;
            for (unsigned i = 0; i < 32; ++i) {
                uint64_t expected = i == 2 ? UINT64_C(0x89abcdef76543210) : SEM_SENTINEL;
                if (row < 3 && i == written)
                    expected = wide ? UINT64_C(0x89abcdef01234567)
                                    : (UINT64_C(0x5aa5966900000000) | (uint32_t)expected);
                semantic_check(l, arm, 4 + i, backing[i], expected);
            }
        }
    cleanup();

    semantic_finish(r, l);
}

static void linked(struct accu_result *r) { test(r, 0); }
static void otherline(struct accu_result *r) { test(r, 1); }
static void doubleword(struct accu_result *r) { test(r, 2); }
static void eret(struct accu_result *r) { test(r, 3); }
void accu_llsc_semantic_emit(unsigned id, const struct accu_result *r, struct text_chunk *c,
                             accu_text_line emit)
{
    if (r->kind != ACCU_SKIPPED && r->kind != ACCU_PENDING && id >= FIRST && id < FIRST + ROWS)
        semantic_emit(id, &logs[id - FIRST], c, emit);
}

#define ROW(id, name, fn) {id, name, fn, .emit = accu_llsc_semantic_emit, .flags = ACCU_TEST_QUIET}
ACCU_TEST_TABLE(accu_llsc_semantic_tests) = {
    ROW(1640, "cpu.llsc.width-and-address", linked),
    ROW(1641, "cpu.llsc.different-physical-line", otherline),
    ROW(1642, "cpu.lld-scd.guarded-stores", doubleword),
    ROW(1643, "cpu.llsc.eret-lladdr-retention", eret),
    {0},
};
