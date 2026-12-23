#include "semantic.h"
#include "scratch_code.h"
#include "rdram_fixtures.h"
#include <string.h>

enum { FIRST = 1640, ROWS = 5 };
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

static bool begin(struct accu_result *r, struct semantic_log *l, unsigned id)
{
    semantic_reset(l, id);
    if (!semantic_cpu_begin(r))
        return false;
    __asm__ volatile("mfc0 %0,$17" : "=r"(saved_lladdr));
    claimed = true;
    accu_on_cleanup(cleanup);
    return true;
}

/* VR4300 manual, ERET. Resume at the next emitted instruction with
 * LLBit clear. Leave eight NOPs for the EPC write to take effect. */
static unsigned emit_eret(uint32_t *code, unsigned n, unsigned scratch)
{
    const unsigned load = n;
    n += 2;
    code[n++] = SEM_I(0x10, 4, scratch, 14 << 11); /* MTC0 scratch,EPC */
    n += 8; /* Both callers provide a zero-filled instruction image. */
    code[n++] = 0x42000018;
    code[n++] = 0; /* ERET has no delay slot. Skip this word. */

    const unsigned target = SEM_CODE + 4 * n;
    code[load] = SEM_I(15, 0, scratch, target >> 16);
    code[load + 1] = SEM_I(13, scratch, scratch, target);
    return n;
}

/* The success flag from SC describes the reservation. The memory image tells us
 * where and at what width the conditional store actually wrote. */
static void test(struct accu_result *r, unsigned row)
{
    struct semantic_log *l = &logs[row];
    if (!begin(r, l, FIRST + row))
        return;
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
            if (row >= 3)
                n = emit_eret(code, n, 11);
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

enum path { ADJACENT, STORE, BREAK_JR, ERET_ONLY, BREAK_ERET, PATHS };

/* The VR4300 manual (SC, SCD and ERET entries) describes the LLBit
 * success test and the clear at ERET. Probe what happens after the first
 * successful store, with no intervening linked load. */
static void consecutive_arm(struct semantic_log *l, bool wide, unsigned offset, enum path path)
{
    const bool trap = path == BREAK_JR || path == BREAK_ERET;
    const bool returns = path == ERET_ONLY || path == BREAK_ERET;
    const unsigned arm = (wide * 2 + (offset != 0)) * PATHS + path;
    const unsigned sc = wide ? 0x3c : 0x38;
    uint64_t *const arena = (void *)(accu_scratch + 0x6000);
    volatile uint64_t *const backing = UncachedAddr(arena);
    data_cache_hit_writeback_invalidate(arena, 256);
    for (unsigned i = 0; i < 32; ++i)
        backing[i] = SEM_SENTINEL;

    /* t0 points at the linked word. Separate store operands let us
     * observe both success flags even for back-to-back instructions. */
    struct semantic_cpu s = semantic_cpu_init();
    s.gpr[0] = (int32_t)(uintptr_t)(arena + 2);
    s.gpr[1] = 0x1337;
    s.gpr[3] = 0x5a21;
    uint32_t code[32] = {0};
    /* BREAK arms need two slots to load the handler return PC into t4. */
    unsigned n = trap ? 2 : 0;
    code[n++] = SEM_I(wide ? 0x34 : 0x30, 8, 10, 0);
    code[n++] = SEM_I(sc, 8, 9, 0);

    unsigned break_pc = 0;
    if (path == STORE) {
        /* Overwrite the linked word with the first SC's success flag. */
        code[n++] = SEM_I(0x2b, 8, 9, 0);
    } else if (trap) {
        /* Like #1533, save the flag and take BREAK. The vector below
         * returns by JR with EXL set. Save Cause and EPC before any ERET. */
        code[n++] = SEM_I(0x2b, 8, 9, 32);
        break_pc = SEM_CODE + 4 * n;
        code[n++] = 0x0d;
        code[0] = SEM_I(15, 0, 12, (break_pc + 4) >> 16);
        code[1] = SEM_I(13, 12, 12, break_pc + 4);
        code[n++] = SEM_R(15, 0, 12, 0, 0x25); /* Route a second trap to recovery. */
        code[n++] = 0x400e7000; /* MFC0 t6,EPC */
        code[n++] = SEM_R(13, 0, 0, 0, 0x13); /* MTLO t5 */
        code[n++] = SEM_R(14, 0, 0, 0, 0x11); /* MTHI t6 */
    }

    if (returns) {
        /* Both ERET controls resume at the second SC. One takes BREAK
         * first, the other executes ERET without any exception. */
        n = emit_eret(code, n, 14);
    }
    code[n++] = SEM_I(sc, 8, 11, offset);
    code[n++] = 0;
    code[n++] = 0x400a8800; /* MFC0 t2,LLAddr */
    code[n++] = 0;

    /* The normal semantic handler exits through ERET, which would
     * erase the distinction under test. Borrow only its two entry words
     * for BREAK, with interrupts masked by semantic_cpu_begin. */
    void *const vector = (void *)0x80000180u;
    uint32_t saved[2];
    if (trap) {
        const uint32_t handler[] = {SEM_R(12, 0, 0, 0, 8), 0x400d6800}; /* JR t4 / MFC0 t5,Cause */
        memcpy(saved, UncachedAddr(vector), sizeof saved);
        accu_install_code(vector, handler, sizeof handler);
    }
    semantic_cpu_run(&s, code, n);
    if (trap)
        accu_install_code(vector, saved, sizeof saved);

    semantic_check(l, arm, 0, s.gpr[1], 1);
    semantic_check(l, arm, 1, s.gpr[3], !returns);
    semantic_check(l, arm, 2, s.gpr[2], PhysicalAddr(arena + 2) >> 4);
    semantic_check(l, arm, 3, s.status & 2, path == BREAK_JR ? 2 : 0);
    semantic_check(l, arm, 4, semantic_cpu_trap()->hits, 0);
    if (trap) {
        semantic_check(l, arm, 5, s.lo & 0x8000007c, 9 << 2);
        semantic_check(l, arm, 6, (uint32_t)s.hi, break_pc);
        if (!l->failures)
            accu_record_handled_exception();
    }

    /* Check both destinations and all guards. A word store replaces
     * only the upper half of a big-endian doubleword. A failed second
     * SC must leave even the first store's data intact. */
    data_cache_hit_writeback_invalidate(arena, 256);
    for (unsigned i = 0; i < 32; ++i) {
        uint64_t expected = SEM_SENTINEL;
        if (i == 2)
            expected = wide ? 0x1337 : UINT64_C(0x000013372468ace0);
        if ((trap && i == 6) || (path == STORE && i == 2))
            expected = UINT64_C(1) << 32 | (uint32_t)expected;
        if (!returns && i == 2 + offset / 8)
            expected = wide ? 0x5a21 : UINT64_C(0x00005a212468ace0);
        semantic_check(l, arm, 16 + i, backing[i], expected);
    }
}

static void consecutive(struct accu_result *r)
{
    struct semantic_log *l = &logs[4];
    if (!begin(r, l, FIRST + 4))
        return;

    /* Cross both widths with a repeat at the linked address and a
     * second store four cache lines away. Each arm starts with LL/LLD. */
    for (unsigned wide = 0; wide < 2; ++wide)
        for (unsigned offset = 0; offset <= 64; offset += 64)
            for (enum path path = ADJACENT; path < PATHS; ++path)
                consecutive_arm(l, wide, offset, path);

    cleanup();
    semantic_finish(r, l);
}

static void linked(struct accu_result *r) { test(r, 0); }
static void otherline(struct accu_result *r) { test(r, 1); }
static void doubleword(struct accu_result *r) { test(r, 2); }
#include "llsc_failure.inc"

static void eret(struct accu_result *r)
{
    test(r, 3);
    if (r->kind == ACCU_EQUAL)
        scf_test(r, accu_test_argument());
}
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
    {1643, "cpu.llsc.eret-lladdr-retention", eret, .emit = accu_llsc_semantic_emit,
     .flags = ACCU_TEST_QUIET, .meta = &accu_meta_1643},
    ROW(1644, "cpu.llsc.consecutive-stores", consecutive),
    {0},
};
