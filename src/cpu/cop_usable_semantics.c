#include "rdram_fixtures.h"
#include "semantic.h"

enum { FIRST = 2240, ROWS = 4, VA = 0x04000000, DATA = ACCU_SCRATCH_BASE + 0x6000 };
static struct semantic_log logs[ROWS];

static void frame(struct semantic_log *l, unsigned arm, unsigned exception, unsigned ce,
                  uint32_t pc, bool delay, uint32_t status)
{
    const volatile struct semantic_trap *t = semantic_cpu_trap();
    unsigned before = l->failures;
    semantic_check(l, arm, 0, t->hits, exception != 0);
    if (exception) {
        semantic_check(l, arm, 1, (t->cause >> 2) & 31, exception);
        semantic_check(l, arm, 2, (t->cause >> 28) & 3, ce);
        semantic_check(l, arm, 3, t->epc, pc);
        semantic_check(l, arm, 4, t->cause >> 31, delay);
        semantic_check(l, arm, 5, t->status, status | 2);
    }

    if (!before && l->failures) {
        l->cause = t->cause;
        l->epc = t->epc;
        l->status = t->status;
        l->badvaddr = t->badvaddr;
    }
}

/* Give the access two reasons to fault. The exception frame tells us whether
 * coprocessor usability was checked before the address fault. */
static void memory(struct accu_result *r)
{
    struct semantic_log *l = &logs[0];
    semantic_reset(l, FIRST);
    if (!semantic_tlb_begin(r))
        return;
    unsigned arm = 0;
    volatile uint64_t *p = (void *)(DATA | 0x20000000u);
    for (unsigned enabled = 0; enabled < 2; ++enabled)
        for (unsigned kind = 0; kind < 6; ++kind)
            for (unsigned op = 0; op < 4; ++op)
                for (unsigned delay = 0; delay < 2; ++delay, ++arm) {
                    data_cache_hit_writeback_invalidate((void *)DATA, 32);
                    p[0] = UINT64_C(0x89abcdef76543210);
                    p[1] = SEM_SENTINEL;
                    bool store = op & 1, wide = op & 2, misalign = kind & 1;
                    unsigned fault = kind / 2; /* valid, missing, invalid */
                    semantic_tlb_write((struct semantic_tlb_entry){
                        .hi = VA,
                        .lo0 = (PhysicalAddr((void *)DATA) >> 6) | (fault == 2 ? 0x10 : 0x16),
                        .index = 31});
                    uint32_t address = VA + (fault == 1 ? 0x2000 : 0) + misalign;
                    struct semantic_cpu s = semantic_cpu_init();
                    if (!enabled)
                        s.status &= ~0x20000000u;
                    uint32_t status = s.status;
                    s.gpr[0] = address;
                    s.gpr[2] = SEM_SENTINEL;
                    s.fp[2] = SEM_SENTINEL;
                    uint32_t fcsr = s.fcsr = 0x00800004;
                    uint32_t instruction = SEM_I((store ? 0x39 : 0x31) + (wide ? 4 : 0), 8, 4, 0);
                    uint32_t code[] = {delay ? SEM_I(4, 0, 0, 1) : instruction,
                                       delay ? instruction : 0};
                    unsigned exception = !enabled   ? 11
                                         : misalign ? (store ? 5 : 4)
                                         : fault    ? (store ? 3 : 2)
                                                    : 0;
                    uint64_t badvaddr, context, xcontext;
                    __asm__ volatile("dmfc0 %0,$8; dmfc0 %1,$4; dmfc0 %2,$20"
                                     : "=r"(badvaddr), "=r"(context), "=r"(xcontext));
                    semantic_cpu_run(&s, code, 2);
                    frame(l, arm, exception, !enabled ? 1 : 0, SEM_CODE, delay, status);
                    const volatile struct semantic_trap *t = semantic_cpu_trap();
                    if (!enabled) {
                        semantic_check(l, arm, 6, t->badvaddr, badvaddr);
                        semantic_check(l, arm, 7, t->context, context);
                        semantic_check(l, arm, 8, t->xcontext, xcontext);
                    }
                    semantic_check(l, arm, 9, exception ? t->fcsr : s.fcsr, fcsr);
                    semantic_check(l, arm, 10, s.gpr[2], SEM_SENTINEL);
                    if (exception || store)
                        semantic_check(l, arm, 11, s.fp[2], SEM_SENTINEL);
                    else
                        semantic_check(l, arm, 11, wide ? s.fp[2] : (uint32_t)s.fp[2],
                                       wide ? UINT64_C(0x89abcdef76543210) : 0x89abcdef);
                    semantic_check(l, arm, 12, p[0],
                                   store && !exception
                                       ? wide ? SEM_SENTINEL : UINT64_C(0x2468ace076543210)
                                       : UINT64_C(0x89abcdef76543210));
                    semantic_check(l, arm, 13, p[1], SEM_SENTINEL);
                }
    semantic_tlb_end();

    semantic_finish(r, l);
}

static void instructions(struct accu_result *r)
{
    struct semantic_log *l = &logs[1];
    semantic_reset(l, FIRST + 1);
    if (!semantic_cpu_begin(r))
        return;
    const uint32_t ops[] = {0x440a0000, 0x442a0000, 0x444af800, 0x44882000,
                            0x44a82000, 0x44c8f800, 0x446a0000};
    unsigned arm = 0;

    for (unsigned enabled = 0; enabled < 2; ++enabled)
        for (unsigned op = 0; op < sizeof ops / 4; ++op)
            for (unsigned delay = 0; delay < 2; ++delay, ++arm) {
                struct semantic_cpu s = semantic_cpu_init();
                if (!enabled)
                    s.status &= ~0x20000000u;
                uint32_t status = s.status;
                s.fp[0] = UINT64_C(0x1234567889abcdef);
                s.fp[2] = SEM_SENTINEL;
                s.gpr[2] = SEM_SENTINEL;
                s.gpr[0] = 0; /* CTC1 has no enabled exceptions. */
                uint32_t code[] = {delay ? SEM_I(4, 0, 0, 1) : ops[op], delay ? ops[op] : 0};
                semantic_cpu_run(&s, code, 2);
                bool trap = !enabled || op == 6;
                frame(l, arm,
                      !enabled  ? 11
                      : op == 6 ? 15
                                : 0,
                      !enabled ? 1 : 0, SEM_CODE, delay, status);
                uint64_t out = trap || op >= 3 ? SEM_SENTINEL
                               : op == 0       ? UINT64_C(0xffffffff89abcdef)
                               : op == 1       ? UINT64_C(0x1234567889abcdef)
                                               : 0;
                semantic_check(l, arm, 10, s.gpr[2], out);
                if (trap || op < 3 || op > 4)
                    semantic_check(l, arm, 11, s.fp[2], SEM_SENTINEL);
                else
                    semantic_check(l, arm, 11, op == 3 ? (uint32_t)s.fp[2] : s.fp[2], 0);
                semantic_check(l, arm, 12, trap ? semantic_cpu_trap()->fcsr : s.fcsr,
                               enabled && op == 6 ? 0x20000 : 0);
            }

    semantic_cpu_end();
    semantic_finish(r, l);
}

static void cop2(struct accu_result *r)
{
    struct semantic_log *l = &logs[2];
    semantic_reset(l, FIRST + 2);
    if (!semantic_tlb_begin(r))
        return;
    static const uint64_t seeds[] = {SEM_SENTINEL, UINT64_C(0x0123456789abcdef),
                                     UINT64_C(0xfedcba9876543210)};
    const unsigned reads[] = {0, 1, 2}, writes[] = {4, 5, 6};

    volatile uint64_t *p = (void *)(DATA | 0x20000000u);
    unsigned arm = 0;
    for (unsigned seed = 0; seed < 3; ++seed) {
        data_cache_hit_writeback_invalidate((void *)DATA, 32);
        p[0] = seeds[seed];
        p[1] = SEM_SENTINEL;
        for (unsigned enabled = 0; enabled < 2; ++enabled)
            for (unsigned driver = 0; driver < 3; ++driver)
                for (unsigned write = 0; write < 3; ++write)
                    for (unsigned rd = 0; rd < 32; ++rd)
                        for (unsigned read = 0; read < 3; ++read, ++arm) {
                            struct semantic_cpu s = semantic_cpu_init();
                            if (enabled)
                                s.status |= 0x40000000;
                            else
                                s.status &= ~0x40000000u;
                            uint32_t status = s.status;
                            s.gpr[0] = ~seeds[seed]; /* COP2 operand differs from bus driver. */
                            s.gpr[1] = driver ? ~seeds[seed] : seeds[seed];
                            s.gpr[2] = UINT64_MAX;
                            s.gpr[3] = (int64_t)(int32_t)(DATA | (driver == 2 ? 0x20000000u : 0));
                            uint32_t code[] = {
                                driver ? SEM_I(0x37, 11, 9, 0) : 0x40898800, /* LD or MTC0 LLAddr */
                                0,
                                0,
                                0,
                                0x48000000u | (writes[write] << 21) | (8 << 16) | (rd << 11),
                                0,
                                0,
                                0,
                                0x48000000u | (reads[read] << 21) | (10 << 16) |
                                    (((rd + 17) & 31) << 11),
                                0,
                                0,
                                0,
                            };
                            semantic_cpu_run(&s, code, sizeof code / 4);
                            frame(l, arm, enabled ? 0 : 11, 2, SEM_CODE + 16, false, status);
                            /* COP2 transfers expose the CPU/CP0 read bus. The to-COP2
                               instructions do not replace the preceding driver's value. */
                            uint64_t expected = !enabled ? UINT64_MAX
                                                : read == 1
                                                    ? seeds[seed]
                                                    : (uint64_t)(int64_t)(int32_t)seeds[seed];
                            semantic_check(l, arm, 10, s.gpr[2], expected);
                            semantic_check(l, arm, 11, s.gpr[0], ~seeds[seed]);
                            semantic_check(l, arm, 12, s.gpr[1], seeds[seed]);
                        }
        semantic_check(l, arm, 13, p[0], seeds[seed]);
        semantic_check(l, arm, 14, p[1], SEM_SENTINEL);
    }
    semantic_tlb_end();

    semantic_finish(r, l);
}

static void privilege(struct accu_result *r)
{
    struct semantic_log *l = &logs[3];
    semantic_reset(l, FIRST + 3);
    if (!semantic_tlb_begin(r))
        return;
    semantic_tlb_write((struct semantic_tlb_entry){
        .hi = VA, .lo0 = (PhysicalAddr((void *)SEM_CODE) >> 6) | 0x1e, .index = 30});
    uint32_t prid;
    __asm__ volatile("mfc0 %0,$15" : "=r"(prid));

    unsigned arm = 0;
    for (unsigned mode = 0; mode < 3; ++mode)
        for (unsigned enabled = 0; enabled < 2; ++enabled)
            for (unsigned delay = 0; delay < 2; ++delay, ++arm) {
                struct semantic_cpu s = semantic_cpu_init();
                s.status = (s.status & ~0x10000018u) | (mode << 3) | (enabled << 28);
                uint32_t status = s.status;
                s.gpr[2] = SEM_SENTINEL;
                uint32_t code[] = {delay ? SEM_I(4, 0, 0, 1) : 0x400a7800, delay ? 0x400a7800 : 0};
                semantic_cpu_run_mapped(&s, code, 2, VA);
                bool usable = mode == 0 || enabled;
                frame(l, arm, usable ? 8 : 11, 0, usable ? VA + 8 : VA, !usable && delay, status);
                semantic_check(l, arm, 10, s.gpr[2], usable ? prid : SEM_SENTINEL);
            }
    semantic_tlb_end();

    semantic_finish(r, l);
}

void accu_cop_usable_emit(unsigned id, const struct accu_result *r, struct text_chunk *c,
                          accu_text_line emit)
{
    if (r->kind != ACCU_SKIPPED && r->kind != ACCU_PENDING && id >= FIRST && id < FIRST + ROWS)
        semantic_emit(id, &logs[id - FIRST], c, emit);
}

#define ROW(n, name, fn) {FIRST + n, name, fn, .emit = accu_cop_usable_emit, .flags = ACCU_TEST_QUIET}
ACCU_TEST_TABLE(accu_cop_usable_tests) = {
    ROW(0, "cop1.unusable-address-fault-priority", memory),
    ROW(1, "cop1.unusable-transfer-and-reserved", instructions),
    ROW(2, "cpu.cop2-shared-read-bus", cop2),
    ROW(3, "cp0.privilege-usability-matrix", privilege),
    {0},
};
