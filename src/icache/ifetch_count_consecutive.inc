/* CCR1 reuses the SCR1 entry and refresh gate. Its copied return path
 * spills the independent Count destinations after the closing triplet. */
#include "ifetch_count_consecutive_grade.h"

enum {
    CCR_FORWARD = 0x152, CCR_REVERSE,
    CCR_MAGIC = 0x43435231, /* CCR1 */
    CCR_COMPARE_IDLE = 0x70000000, CCR_COMPARE_WRITTEN = 0x60000000,
    CCR_DENSE = 48, CCR_THIRD_CASES = 6, CCR_AGES = 2,
    CCR_CASES = CCR_DENSE + 1 + CCR_THIRD_CASES + 3,
    CCR_ALIGNMENTS = 3, CCR_BANKS = 2,
    CCR_ROWS = CCR_CASES * CCR_ALIGNMENTS * CCR_BANKS * SCR_PHASES,
    CCR_ALT_AGE = 640, CCR_MIDDLE_ABSENT = 0x430,
};
enum { CCR_NO_WRITE, CCR_WRITE_COUNT, CCR_WRITE_COMPARE };
enum {
    CCR_PRE_READ, CCR_PRE_ALU, CCR_PRE2_READ, CCR_PRE2_ALU, CCR_COUNT_OP, CCR_COMPARE_OP,
    CCR_FIRST, CCR_MIDDLE, CCR_THIRD, CCR_LATE, CCR_RETURN, CCR_INIT_MIDDLE, CCR_SAVE_LATE, CCR_SAVE_PRE2,
};

struct ccr_plan {
    unsigned operation, prior, gap, age;
    bool middle, third;
};

struct ccr_row {
    uint32_t pc, case_id, phase, origin, flags;
    struct scr_sample sample;
    uint32_t third, compare, cause;
};

struct ccr_packet {
    uint32_t magic, version, profile, count, flags, stride;
    uint32_t ages[CCR_AGES], original[3], restored[3], sp[2], horizontal[2], boot[2];
    struct ccr_row rows[CCR_ROWS];
};

#define CCR_PACKET (*(struct ccr_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof CCR_PACKET + 64 <= ACCU_probe_packet_BYTES &&
               sizeof(struct ccr_row) == 104 && offsetof(struct ccr_packet, rows) == 80 &&
               28 + SCR_BODY_BYTES < SCR_LEDGER - SCR_DMEM,
               "CCR1 packet and guarded SP memory");
extern const uint32_t ccr_ops[], scr_entry_pad[], scr_ledger_capture[], scr_bank_age[];

static struct ccr_plan ccr_plan(unsigned index)
{
    static const unsigned gaps[] = {0, 1, 2, 8};
    if (index < CCR_DENSE)
        return (struct ccr_plan){.operation = index % 2, .gap = gaps[index / 4 % 4],
            .prior = index / 16, .middle = !(index & 2), .third = true};
    if (index == CCR_DENSE)
        return (struct ccr_plan){.operation = CCR_WRITE_COMPARE, .prior = 1, .middle = true, .third = true};
    index -= CCR_DENSE + 1;
    if (index < CCR_THIRD_CASES)
        return (struct ccr_plan){.operation = index % 2, .gap = index / 2, .prior = 1, .middle = true};
    return (struct ccr_plan){.operation = index - CCR_THIRD_CASES, .prior = 1, .age = 1,
        .middle = true, .third = true};
}

static unsigned ccr_offset(const uint32_t *label)
{
    return ((uintptr_t)label - (uintptr_t)scr_runner) / sizeof(uint32_t);
}

static void ccr_caller(unsigned age)
{
    uint32_t code[SCR_RUN_BYTES / sizeof(uint32_t)];
    memcpy(code, scr_runner, sizeof code);
    const unsigned bank = ccr_offset(scr_bank_age);
    code[bank] = (code[bank] & 0xffff0000u) | age;
    code[ccr_offset(scr_entry_pad)] = ccr_ops[CCR_INIT_MIDDLE];
    const unsigned spill = ccr_offset(scr_ledger_capture);
    code[spill] = ccr_ops[CCR_SAVE_LATE];
    code[spill + 1] = ccr_ops[CCR_SAVE_PRE2];
    accu_install_code((void *)SCR_RUNNER, code, sizeof code);
}

static void ccr_visit(struct ccr_row *r, struct ccr_plan plan, unsigned age)
{
    /* BFH1 has the first tap at 0x1c within its 32-byte I line.
     * Keep its three-slot prelude and move the whole body for the
     * other alignments. The short hazard is VR4300 UM §§6.3.3–4. */
    uint32_t code[SCR_BODY_BYTES / sizeof(uint32_t)] = {0};
    code[0] = ccr_ops[plan.prior ? CCR_PRE_READ : CCR_PRE_ALU];
    code[2] = plan.prior == 2 ? ccr_ops[CCR_PRE2_READ] : plan.prior ? 0 : ccr_ops[CCR_PRE2_ALU];
    if (plan.operation)
        code[3] = ccr_ops[plan.operation == CCR_WRITE_COUNT ? CCR_COUNT_OP : CCR_COMPARE_OP];
    const unsigned first = 4 + plan.gap;
    code[first] = ccr_ops[CCR_FIRST];
    code[first + 1] = plan.middle ? ccr_ops[CCR_MIDDLE] : 0;
    code[first + 2] = plan.third ? ccr_ops[CCR_THIRD] : 0;
    code[first + 5] = ccr_ops[CCR_LATE];
    code[first + 6] = ccr_ops[CCR_RETURN];

    volatile uint32_t *const body = (void *)(uintptr_t)r->pc;
    for (unsigned i = 0; i < sizeof code / sizeof *code; ++i)
        body[i] = code[i];
    *(volatile uint32_t *)UncachedAddr((void *)SCR_PRIME) = SCR_PRIME_WORD;
    scr_ledger[-1] = SCR_GUARD;
    scr_ledger[0] = SCR_SENTINEL;
    scr_ledger[1] = ~SCR_GUARD;
    SCR_LIVE.sample = (struct scr_sample){.seed = plan.operation == CCR_WRITE_COMPARE ? CCR_COMPARE_WRITTEN : 0};
    __asm__ volatile("sync" ::: "memory");
    C0_WRITE_COMPARE(CCR_COMPARE_IDLE);
    scr_write_count(SCR_OLD_COUNT);
    if (!accu_rdp_entry_phase(&r->origin)) {
        r->flags = SCR_BAD_PHASE;
        return;
    }
    ((void (*)(struct scr_live *, uintptr_t, uint32_t, unsigned))SCR_RUNNER)
        (&SCR_LIVE, r->pc, r->origin, r->phase);
    r->sample = SCR_LIVE.sample;
    r->third = SCR_LIVE.early_copy;
    r->compare = C0_COMPARE();
    r->cause = C0_CAUSE();

    const struct scr_sample *const s = &r->sample;
    if (!s->done) {
        r->flags = SCR_BAD_EDGE;
        return;
    }
    const unsigned open_half = s->open[1] - s->open[0] - 1;
    const unsigned close_half = s->close[1] - s->close[0] - 1;
    if (open_half > 1 || s->open[2] - s->open[0] != 4 ||
        2 * ((s->open[2] - r->origin) % 3) + open_half != r->phase ||
        close_half > 1 || s->close[2] - s->close[0] != 3)
        r->flags |= SCR_BAD_PHASE;
    if (s->edge[1] - s->edge[0] > 96 || s->open[2] - s->edge[1] < age ||
        s->open[2] - s->edge[0] > age + 128 ||
        (s->ri[0] & (RI_ENABLE | RI_BANK)) != (RI_ENABLE | RI_BANK) ||
        s->ri[1] != s->ri[0] || s->vi || s->prime != SCR_PRIME_WORD)
        r->flags |= SCR_BAD_EDGE;
    const unsigned expected_compare = plan.operation == CCR_WRITE_COMPARE ? CCR_COMPARE_WRITTEN : CCR_COMPARE_IDLE;
    if (r->compare != expected_compare || (r->cause & SCR_TIMER) ||
        (!plan.prior && (s->marker || s->seed)) ||
        (plan.prior == 1 && s->seed != r->origin) ||
        (!plan.middle && s->late != CCR_MIDDLE_ABSENT) ||
        (!plan.third && r->third != r->phase) ||
        scr_ledger[-1] != SCR_GUARD || scr_ledger[0] != SCR_SENTINEL || scr_ledger[1] != ~SCR_GUARD)
        r->flags |= SCR_BAD_WORD;
    for (unsigned i = 0; i < sizeof code / sizeof *code; ++i)
        if (body[i] != code[i])
            r->flags |= SCR_BAD_CODE;
}

static void ccr_restore(void)
{
    struct ccr_packet *const p = &CCR_PACKET;
    accu_probe_restore_rdp_sp_video();
    const volatile struct accu_ipl3_count *const boot = (void *)ACCU_IPL3_COUNT_ADDRESS;
    if (boot->magic != p->boot[0] || boot->after_reset != p->boot[1])
        p->flags |= SCR_BAD_RESTORE;
    C0_WRITE_COMPARE(p->original[1]);
    if (p->original[2] & SCR_TIMER) {
        scr_write_count(p->original[1] - 64);
        const unsigned start = C0_COUNT();
        while (!(C0_CAUSE() & SCR_TIMER) && C0_COUNT() - start < 128) {}
    }
    scr_write_count(p->original[0]);
    p->restored[0] = C0_COUNT();
    p->restored[1] = C0_COMPARE();
    p->restored[2] = C0_CAUSE();
}

static void ccr_score(struct accu_result *result, const struct ccr_row *r)
{
    const struct scr_sample *const s = &r->sample;
    const struct ccr_plan plan = ccr_plan(r->case_id);
    const bool writes_count = plan.operation == CCR_WRITE_COUNT;
    const uint32_t epoch = writes_count ? 0 : s->open[2];
    const unsigned open_half = writes_count ? 0 : s->open[1] - s->open[0] - 1;
    const unsigned close_half = s->close[1] - s->close[0] - 1;
    const struct ccr_timing expected = ccr_expected(writes_count, r->phase, plan.gap);
    const uint32_t prior[] = {s->marker, s->seed};
    const uint32_t values[] = {s->gpr, s->late, r->third, s->early};
    for (unsigned i = 0; i < plan.prior; ++i)
        accu_timing_check(result, prior[i] - s->open[2], expected.prior[i], expected.prior[i]);
    for (unsigned i = 0; i < 4; ++i) {
        if ((i == 1 && !plan.middle) || (i == 2 && !plan.third))
            continue;
        accu_timing_check(result, values[i] - epoch, expected.returned[i], expected.returned[i]);
    }
    const uint32_t close = 2 * (s->close[0] - epoch) + close_half - open_half;
    accu_timing_check(result, close, expected.close_clocks, expected.close_clocks);
}

static void ccr_capture(struct accu_result *result)
{
    struct ccr_packet *const p = &CCR_PACKET;
    if (p->count != CCR_ROWS || p->original[1] != p->restored[1] ||
        ((p->original[2] ^ p->restored[2]) & SCR_TIMER))
        p->flags |= SCR_BAD_RESTORE;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->flags, 0);
        for (unsigned i = 0; !p->flags && i < p->count; ++i)
            ccr_score(result, &p->rows[i]);
    }
    accu_probe_capture(PROBE_ID, p, offsetof(struct ccr_packet, rows) + p->count * sizeof p->rows[0]);
}

static void ccr_run(struct accu_result *result, unsigned profile)
{
    struct accu_scope_selection selection;
    if (!accu_scope_read_selection(&selection) || selection.version != ACCU_SCOPE_CONFIG_VERSION ||
        selection.id != PROBE_ID || selection.parameter != profile || sys_reset_type() != RESET_COLD) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }

    struct ccr_packet *const p = &CCR_PACKET;
    *p = (struct ccr_packet){.magic = CCR_MAGIC, .version = 1, .profile = profile,
        .stride = sizeof p->rows[0], .ages = {SCR_AGE, CCR_ALT_AGE}};
    if (!accu_probe_claim_rdp_sp_video(result)) {
        accu_probe_capture(PROBE_ID, p, offsetof(struct ccr_packet, rows));
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    p->original[0] = C0_COUNT();
    p->original[1] = C0_COMPARE();
    p->original[2] = C0_CAUSE();
    const volatile struct accu_ipl3_count *const boot = (void *)ACCU_IPL3_COUNT_ADDRESS;
    p->boot[0] = boot->magic;
    p->boot[1] = boot->after_reset;
    accu_on_cleanup(ccr_restore);
    accu_after_cleanup(ccr_capture);
    if (!accu_probe_quiet_ntsc_video() || accu_refresh_devices_busy()) {
        p->flags = SCR_BAD_SETUP;
        return;
    }
    volatile const uint32_t *const sp_status = (void *)0xa4040010;
    volatile const uint32_t *const horizontal = (void *)0xa440001c;
    p->sp[0] = *sp_status;
    p->horizontal[0] = horizontal[0];
    p->horizontal[1] = horizontal[1];
    if ((p->sp[0] & (SP_STATUS_HALTED | SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL)) != SP_STATUS_HALTED) {
        p->flags = SCR_BAD_SETUP;
        return;
    }

    unsigned age = CCR_AGES;
    static const unsigned alignments[] = {0, 12, 28};
    for (unsigned i = 0; i < CCR_ROWS; ++i) {
        const unsigned cell = profile == CCR_REVERSE ? CCR_ROWS - 1 - i : i;
        const unsigned index = cell / SCR_PHASES % CCR_CASES;
        const struct ccr_plan plan = ccr_plan(index);
        if (plan.age != age) {
            age = plan.age;
            ccr_caller(p->ages[age]);
        }
        const unsigned base = cell / (SCR_PHASES * CCR_CASES * CCR_ALIGNMENTS) ? SCR_IMEM : SCR_DMEM;
        const unsigned offset = alignments[cell / (SCR_PHASES * CCR_CASES) % CCR_ALIGNMENTS];
        struct ccr_row *const r = &p->rows[p->count++];
        *r = (struct ccr_row){.pc = base + offset, .case_id = index, .phase = cell % SCR_PHASES};
        ccr_visit(r, plan, p->ages[age]);
        p->flags |= r->flags;
    }
    p->sp[1] = *sp_status;
    if (p->sp[0] != p->sp[1] || p->horizontal[0] != horizontal[0] ||
        p->horizontal[1] != horizontal[1] || accu_refresh_devices_busy())
        p->flags |= SCR_BAD_SETUP;
}
