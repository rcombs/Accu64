#include "semantic.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"

enum { FIRST = 1700, ROWS = 10, SLOT = 31, VA = 0x04000000 };
static struct semantic_log logs[ROWS];
struct entry {
    uint64_t hi;
    uint32_t lo0, lo1, mask, index;
};
static struct entry saved[32], caller;
static bool borrowed;

static struct entry read_regs(void)
{
    struct entry e;
    __asm__ volatile("dmfc0 %0,$10; mfc0 %1,$2; mfc0 %2,$3; mfc0 %3,$5; mfc0 %4,$0"
                     : "=r"(e.hi), "=r"(e.lo0), "=r"(e.lo1), "=r"(e.mask), "=r"(e.index));
    return e;
}

static void regs(struct entry e)
{
    __asm__ volatile("dmtc0 %0,$10; nop; nop; nop; mtc0 %1,$2; nop; nop; nop; mtc0 %2,$3; nop; "
                     "nop; nop; mtc0 %3,$5; nop; nop; nop; mtc0 %4,$0; nop; nop; nop" ::"r"(e.hi),
                     "r"(e.lo0), "r"(e.lo1), "r"(e.mask), "r"(e.index)
                     : "memory");
}

static void write_entry(struct entry e)
{
    regs(e);
    __asm__ volatile("tlbwi; nop; nop; nop" ::: "memory");
}

static void cleanup(void)
{
    if (borrowed) {
        for (unsigned i = 0; i < 32; ++i) {
            write_entry(saved[i]);
            __asm__ volatile("tlbr; nop; nop; nop" ::: "memory");
            struct entry actual = read_regs();
            semantic_cleanup_check(0xfe00 + i * 4, actual.hi,
                                   saved[i].hi & ~(uint64_t)saved[i].mask);
            semantic_cleanup_check(0xfe01 + i * 4, actual.lo0, saved[i].lo0);
            semantic_cleanup_check(0xfe02 + i * 4, actual.lo1, saved[i].lo1);
            semantic_cleanup_check(0xfe03 + i * 4, actual.mask, saved[i].mask);
        }
        regs(caller);
        borrowed = false;
    }

    semantic_cpu_end();
}

static bool begin(struct accu_result *r)
{
    if (!semantic_cpu_begin(r))
        return false;
    caller = read_regs();
    for (unsigned i = 0; i < 32; ++i) {
        C0_WRITE_INDEX(i);
        __asm__ volatile("tlbr; nop; nop; nop" ::: "memory");
        saved[i] = read_regs();
        saved[i].index = i;
    }
    borrowed = true;
    accu_on_cleanup(cleanup);
    /* Removing all matches permits deliberate misses and ASID changes without
       depending on the launcher's TLB contents or creating duplicate matches. */
    for (unsigned i = 0; i < 32; ++i)
        write_entry((struct entry){.hi = 0x40000000u + i * 0x2000, .index = i});
    return true;
}

static struct semantic_cpu init(uint64_t address)
{
    struct semantic_cpu s = {.status = (C0_STATUS() | SEM_FR | 0x20000000u) & ~0x87u};
    s.gpr[0] = address;
    s.gpr[2] = SEM_SENTINEL;
    s.fp[2] = SEM_SENTINEL;
    return s;
}

static void check_fault(struct semantic_log *l, unsigned arm, struct semantic_cpu *s, unsigned code,
                        uint64_t address, uint32_t epc, bool bd, unsigned vector)
{
    const volatile struct semantic_trap *t = semantic_cpu_trap();

    unsigned before = l->failures;
    semantic_check(l, arm, 0, t->hits, code != 0);
    semantic_check(l, arm, 1, s->normal, 1);
    if (code) {
        semantic_check(l, arm, 2, (t->cause >> 2) & 31, code);
        semantic_check(l, arm, 3, t->epc, epc);
        semantic_check(l, arm, 4, t->cause >> 31, bd);
        semantic_check(l, arm, 5, t->badvaddr, address);
        semantic_check(l, arm, 6, t->vector, vector);
        semantic_check(l, arm, 7, t->context & 0x7fffff, (address >> 9) & 0x7ffff0);
        uint64_t xc = ((address >> 9) & UINT64_C(0x7ffffff0)) | ((address >> 62) << 31);
        semantic_check(l, arm, 8, t->xcontext & UINT64_C(0x1ffffffff), xc);

        if (code <= 3)
            semantic_check(l, arm, 9, t->entryhi & UINT64_C(0xc00000ffffffe000),
                           address & UINT64_C(0xc00000ffffffe000));
    }
    if (!before && l->failures) {
        l->cause = t->cause;
        l->epc = t->epc;
        l->status = t->status;
        l->badvaddr = t->badvaddr;
    }
}

static void masks(struct accu_result *r)
{
    struct semantic_log *l = &logs[0];
    semantic_reset(l, FIRST + (0));
    if (!begin(r))
        return;
    const uint32_t values[] = {0, UINT32_MAX, 0xfedcba97, 0x12345678};
    for (unsigned i = 0; i < 4; ++i) {
        uint32_t v = values[i];

        struct entry e = {.hi = (uint64_t)v << 32 | v, .lo0 = v, .lo1 = v, .mask = v, .index = v};
        regs(e);
        struct entry a = read_regs();
        semantic_check(l, i, 0, a.lo0, v & 0x3fffffffu);
        semantic_check(l, i, 1, a.lo1, v & 0x3fffffffu);
        semantic_check(l, i, 2, a.mask, v & 0x01ffe000u);
        semantic_check(l, i, 3, a.index, v & 0x8000003fu);
        semantic_check(l, i, 4, a.hi, e.hi & UINT64_C(0xc00000ffffffe0ff));
    }
    /* Context and XContext share PTEBase storage. Both writes transfer
       the same 41 base bits; XContext reads expose only the upper 31. */
    const uint64_t bases[] = {0, UINT64_C(0x123456789abcdef0), UINT64_C(0xfffffffffffffffe),
                              UINT64_C(0x412000000)};
    for (unsigned order = 0; order < 2; ++order)
        for (unsigned i = 0; i < 4; ++i) {
            uint64_t c = bases[i], x = ~c;
            if (order)
                __asm__ volatile("dmtc0 %1,$20; nop; nop; nop; dmtc0 %0,$4; nop; nop; nop" ::"r"(c),
                                 "r"(x));
            else
                __asm__ volatile("dmtc0 %0,$4; nop; nop; nop; dmtc0 %1,$20; nop; nop; nop" ::"r"(c),
                                 "r"(x));
            uint64_t actual_c, actual_x;
            __asm__ volatile("dmfc0 %0,$4; dmfc0 %1,$20" : "=r"(actual_c), "=r"(actual_x));
            uint64_t base = (order ? c : x) & ~UINT64_C(0x7fffff);
            semantic_check(l, 4 + order * 4 + i, 5, actual_c & ~UINT64_C(0x7fffff), base);
            semantic_check(l, 4 + order * 4 + i, 6, actual_x & ~UINT64_C(0x1ffffffff),
                           base & ~UINT64_C(0x1ffffffff));
        }
    cleanup();

    semantic_finish(r, l);
}

static void matching(struct accu_result *r)
{
    struct semantic_log *l = &logs[1];
    semantic_reset(l, FIRST + (1));
    if (!begin(r))
        return;
    volatile uint32_t *a = (void *)(ACCU_SCRATCH_BASE + 0x6000),
                      *b = (void *)(ACCU_SCRATCH_BASE + 0x7000);
    *a = 0x12345678;
    *b = 0x76543210;

    data_cache_hit_writeback_invalidate((void *)a, 16);
    data_cache_hit_writeback_invalidate((void *)b, 16);
    unsigned arm = 0;
    for (unsigned bits = 12; bits <= 24; bits += 2)
        for (unsigned global = 0; global < 4; ++global)
            for (unsigned asid = 0; asid < 2; ++asid)
                for (unsigned odd = 0; odd < 2; ++odd, ++arm) {
                    uint32_t bytes = 1u << bits;
                    uint32_t physical = PhysicalAddr(odd ? b : a);
                    struct entry e = {
                        .hi = VA | 0x35, .mask = (bytes * 2 - 1) & ~0x1fffu, .index = SLOT};
                    e.lo0 = ((PhysicalAddr(a) & ~(bytes - 1)) >> 6) | 0x16 | (global & 1);
                    e.lo1 = ((PhysicalAddr(b) & ~(bytes - 1)) >> 6) | 0x16 | ((global >> 1) & 1);
                    write_entry(e);
                    e.hi = VA | (asid ? 0x36 : 0x35);
                    regs(e);
                    __asm__ volatile("tlbp; nop; nop; nop" ::: "memory");
                    bool match = !asid || global == 3;
                    semantic_check(l, arm, 10, C0_INDEX(), match ? SLOT : 0x80000000u);
                    uint64_t address = VA + (odd ? bytes : 0) + (physical & (bytes - 1));
                    struct semantic_cpu s = init(address);
                    const uint32_t code[] = {SEM_I(0x23, 8, 10, 0), 0};
                    /* Seed PTE-base fields so exception updates must preserve them. */
                    __asm__ volatile(
                        "dmtc0 %1,$20; nop; nop; nop; dmtc0 %0,$4; nop; nop; nop" ::"r"(
                            UINT64_C(0x412000000)),
                        "r"(UINT64_C(0x400000000)));
                    uint64_t context, xcontext;
                    __asm__ volatile("dmfc0 %0,$4; dmfc0 %1,$20" : "=r"(context), "=r"(xcontext));
                    semantic_check(l, arm, 14, context & ~UINT64_C(0x7fffff),
                                   UINT64_C(0x412000000));
                    semantic_check(l, arm, 15, xcontext & ~UINT64_C(0x1ffffffff),
                                   UINT64_C(0x400000000));
                    semantic_cpu_run(&s, code, 2);
                    check_fault(l, arm, &s, match ? 0 : 2, address, SEM_CODE, false, 0);
                    semantic_check(l, arm, 11, s.gpr[2],
                                   match ? (odd ? 0x76543210 : 0x12345678) : SEM_SENTINEL);
                    if (!match) {
                        semantic_check(l, arm, 12, semantic_cpu_trap()->entryhi & 255, 0x36);
                        semantic_check(l, arm, 13,
                                       semantic_cpu_trap()->context & ~UINT64_C(0x7fffff),
                                       UINT64_C(0x412000000));
                    }
                }
    cleanup();

    semantic_finish(r, l);
}

static void permissions(struct accu_result *r)
{
    struct semantic_log *l = &logs[2];
    semantic_reset(l, FIRST + (2));
    if (!begin(r))
        return;
    volatile uint32_t *const p = (void *)(ACCU_SCRATCH_BASE + 0x6000);
    unsigned arm = 0;
    for (unsigned valid = 0; valid < 2; ++valid)
        for (unsigned dirty = 0; dirty < 2; ++dirty)
            for (unsigned store = 0; store < 2; ++store)
                for (unsigned delay = 0; delay < 2; ++delay, ++arm) {
                    *p = 0x12345678;
                    data_cache_hit_writeback_invalidate((void *)p, 16);
                    struct entry e = {.hi = VA,
                                      .index = SLOT,
                                      .lo0 = (PhysicalAddr(p) >> 6) | 0x10 | valid * 2 | dirty * 4};
                    write_entry(e);
                    struct semantic_cpu s = init(VA);
                    s.gpr[2] = 0x2468ace0;
                    uint32_t op = SEM_I(store ? 0x2b : 0x23, 8, 10, 0);
                    uint32_t code[] = {delay ? SEM_I(4, 0, 0, 1) : op, delay ? op : 0};
                    unsigned exception = !valid ? (store ? 3 : 2) : store && !dirty ? 1 : 0;
                    semantic_cpu_run(&s, code, 2);
                    check_fault(l, arm, &s, exception, VA, SEM_CODE, delay, 2);
                    semantic_check(l, arm, 10, *p, store && !exception ? 0x2468ace0 : 0x12345678);
                    semantic_check(l, arm, 11, s.gpr[2],
                                   !store && !exception ? 0x12345678 : 0x2468ace0);
                }
    cleanup();

    semantic_finish(r, l);
}

static void page_bounds(struct accu_result *r)
{
    struct semantic_log *l = &logs[3];
    semantic_reset(l, FIRST + (3));
    if (!begin(r))
        return;
    for (unsigned bits = 12; bits <= 24; bits += 2)
        for (unsigned store = 0; store < 2; ++store) {
            uint32_t bytes = 1u << bits;
            write_entry((struct entry){.hi = VA,
                                       .lo0 = 0x16,
                                       .lo1 = 0x16,
                                       .mask = (bytes * 2 - 1) & ~0x1fffu,
                                       .index = SLOT});
            uint64_t address = VA + 2 * bytes;
            struct semantic_cpu s = init(address);
            uint32_t code[] = {SEM_I(store ? 0x2b : 0x23, 8, 10, 0), 0};
            semantic_cpu_run(&s, code, 2);
            unsigned arm = (bits - 12) + store;
            check_fault(l, arm, &s, store ? 3 : 2, address, SEM_CODE, false, 0);
            semantic_check(l, arm, 10, s.gpr[2], SEM_SENTINEL);
        }
    cleanup();

    semantic_finish(r, l);
}

static void cop1_fault(struct accu_result *r)
{
    struct semantic_log *l = &logs[4];
    semantic_reset(l, FIRST + (4));
    if (!begin(r))
        return;
    for (unsigned miss = 0; miss < 2; ++miss)
        for (unsigned store = 0; store < 2; ++store)
            for (unsigned wide = 0; wide < 2; ++wide) {
                write_entry((struct entry){.hi = miss ? VA + 0x2000 : VA, .index = SLOT});
                regs((struct entry){.hi = VA, .index = SLOT});
                struct semantic_cpu s = init(VA);
                unsigned op = (store ? 0x39 : 0x31) + wide * 4;
                uint32_t code[] = {SEM_I(4, 0, 0, 1), SEM_I(op, 8, 4, 0)};
                semantic_cpu_run(&s, code, 2);
                unsigned arm = miss * 4 + store * 2 + wide;
                check_fault(l, arm, &s, store ? 3 : 2, VA, SEM_CODE, true, miss ? 0 : 2);
                semantic_check(l, arm, 10, s.fp[2], SEM_SENTINEL);
            }
    cleanup();

    semantic_finish(r, l);
}

static void fetch_fault(struct accu_result *r)
{
    struct semantic_log *l = &logs[5];
    semantic_reset(l, FIRST + (5));
    if (!begin(r))
        return;
    for (unsigned slot = 0; slot < 2; ++slot) {
        /* End a valid even page with JR t7. Its delay instruction is on an
           invalid odd page, so EPC must name the branch and BD must be set. */
        volatile uint32_t *physical = (void *)(ACCU_SCRATCH_BASE + 0x10000 + 0xffc);
        *physical = SEM_R(15, 0, 0, 0, 8);
        data_cache_hit_writeback_invalidate((void *)physical, 4);
        inst_cache_hit_invalidate((void *)physical, 4);
        write_entry(
            (struct entry){.hi = slot ? VA : VA + 0x2000,
                           .index = SLOT,
                           .lo0 = slot ? ((PhysicalAddr(physical) & ~0xfffu) >> 6) | 0x1e : 0});
        regs((struct entry){.hi = VA, .index = SLOT});

        struct semantic_cpu s = init(slot ? VA + 0xffc : VA);
        uint32_t code[] = {SEM_R(8, 0, 0, 0, 8), 0};
        semantic_cpu_run(&s, code, 2);
        check_fault(l, slot, &s, 2, slot ? VA + 0x1000 : VA, slot ? VA + 0xffc : VA, slot,
                    slot ? 2 : 0);
    }
    cleanup();
    semantic_finish(r, l);
}

static void address64(struct accu_result *r)
{
    struct semantic_log *l = &logs[6];
    semantic_reset(l, FIRST + (6));
    if (!begin(r))
        return;
    volatile uint32_t *p = (void *)(ACCU_SCRATCH_BASE + 0x6000);
    *p = 0x12345678;
    data_cache_hit_writeback_invalidate((void *)p, 16);

    const uint64_t bases[] = {UINT64_C(0x9000000000000000), UINT64_C(0x9800000000000000),
                              UINT64_C(0x0000000204000000), UINT64_C(0x4000000204000000),
                              UINT64_C(0xc000000204000000)};
    for (unsigned i = 0; i < 5; ++i) {
        uint64_t address = i < 2 ? bases[i] + PhysicalAddr(p) : bases[i];
        if (i >= 2)
            write_entry(
                (struct entry){.hi = address, .lo0 = (PhysicalAddr(p) >> 6) | 0x16, .index = SLOT});
        struct semantic_cpu s = init(address);
        s.status |= 0x80;

        uint32_t code[] = {SEM_I(0x23, 8, 10, 0), 0};
        semantic_cpu_run(&s, code, 2);
        check_fault(l, i, &s, 0, address, 0, false, 0);
        semantic_check(l, i, 10, s.gpr[2], 0x12345678);
    }
    cleanup();
    semantic_finish(r, l);
}

static void readback(struct accu_result *r)
{
    struct semantic_log *l = &logs[7];
    semantic_reset(l, FIRST + (7));
    if (!begin(r))
        return;
    for (unsigned bits = 12; bits <= 24; bits += 2)
        for (unsigned index = 0; index < 32; ++index) {
            struct entry e = {.hi = UINT64_C(0xc000000004000035),
                              .lo0 = 0x1234567,
                              .lo1 = 0x2345678,
                              .mask = ((2u << bits) - 1) & ~0x1fffu,
                              .index = index};
            write_entry(e);
            __asm__ volatile("tlbr; nop; nop; nop" ::: "memory");
            struct entry a = read_regs();
            unsigned arm = (bits - 12) * 16 + index;
            semantic_check(l, arm, 0, a.mask, e.mask);
            semantic_check(l, arm, 1, a.hi, e.hi & ~(uint64_t)e.mask);
            semantic_check(l, arm, 2, a.lo0, e.lo0 & ~1u); /* G readback is AND of both G bits */
            semantic_check(l, arm, 3, a.lo1, e.lo1 & ~1u);
            /* Do not leave overlapping matches when exercising another slot. */
            write_entry((struct entry){.hi = 0x40000000u + index * 0x2000, .index = index});
        }
    cleanup();
    semantic_finish(r, l);
}

static void wide_faults(struct accu_result *r)
{
    struct semantic_log *l = &logs[8];
    semantic_reset(l, FIRST + 8);

    if (!begin(r))
        return;
    const uint64_t addresses[] = {UINT64_C(0x0000000204000000), UINT64_C(0x4000000204000000),
                                  UINT64_C(0xc000000204000000), UINT64_C(0x00000000801a6000),
                                  UINT64_C(0x0000010004000000)};
    for (unsigned i = 0; i < 5; ++i)
        for (unsigned store = 0; store < 2; ++store)
            for (unsigned delay = 0; delay < 2; ++delay) {
                regs((struct entry){.hi = 0, .index = SLOT});
                __asm__ volatile("dmtc0 $zero,$4; nop; nop; nop; dmtc0 $zero,$20; nop; nop; nop" ::
                                     : "memory");
                struct semantic_cpu s = init(addresses[i]);
                s.status |= 0x80;
                uint32_t op = SEM_I(store ? 0x2b : 0x23, 8, 10, 0);
                uint32_t code[] = {delay ? SEM_I(4, 0, 0, 1) : op, delay ? op : 0};
                semantic_cpu_run(&s, code, 2);
                unsigned arm = i * 4 + store * 2 + delay;
                check_fault(l, arm, &s, i == 4 ? (store ? 5 : 4) : (store ? 3 : 2), addresses[i],
                            SEM_CODE, delay, i == 4 ? 2 : 1);
                semantic_check(l, arm, 10, s.gpr[2], SEM_SENTINEL);
            }
    cleanup();

    semantic_finish(r, l);
}

/* Vary the bits supplied to PageMask and inspect the bits retained by the TLB.
 * Different input masks can describe the same effective page size. */
static void mask_normalization(struct accu_result *r)
{
    struct semantic_log *l = &logs[9];
    semantic_reset(l, FIRST + 9);
    if (!begin(r))
        return;
    for (unsigned i = 0; i < 13; ++i) {
        uint32_t mask = i == 12 ? 0x017fc000u : 1u << (13 + i);
        write_entry((struct entry){.hi = VA, .mask = mask, .index = SLOT});
        __asm__ volatile("tlbr; nop; nop; nop" ::: "memory");

        uint32_t high = mask & 0x01554000u;
        semantic_check(l, i, 0, C0_PAGEMASK(), high | (high >> 1));
    }
    cleanup();
    semantic_finish(r, l);
}

void accu_tlb_semantic_emit(unsigned id, const struct accu_result *r, struct text_chunk *c,
                            accu_text_line emit)
{
    if (r->kind != ACCU_SKIPPED && r->kind != ACCU_PENDING && id >= FIRST && id < FIRST + ROWS)
        semantic_emit(id, &logs[id - FIRST], c, emit);
}

#define ROW(id, name, fn) {id, name, fn, .emit = accu_tlb_semantic_emit, .flags = ACCU_TEST_QUIET}
#include "tlb_probe_timing.inc"
ACCU_TEST_TABLE(accu_tlb_semantic_tests) = {
    ROW(1700, "tlb.register-write-masks", masks),
    ROW(1701, "tlb.asid-global-page-matrix", matching),
    ROW(1702, "tlb.valid-dirty-fault-priority", permissions),
    ROW(1703, "tlb.page-size-miss-boundaries", page_bounds),
    ROW(1704, "tlb.cop1-delay-slot-faults", cop1_fault),
    ROW(1705, "tlb.fetch-and-slot-faults", fetch_fault),
    ROW(1706, "tlb.64-bit-address-regions", address64),
    ROW(1707, "tlb.indexed-entry-readback", readback),
    ROW(1708, "tlb.64-bit-refill-and-address-faults", wide_faults),
    ROW(1709, "tlb.page-mask-pair-normalization", mask_normalization),
    {TLB_CLOCK_ID, "tlb.probe-branch-return (CPU clocks)", probe_timing, .flags = ACCU_TEST_QUIET},
    {0},
};
