enum {
    IMC_FORWARD = 2, IMC_REVERSE = 3, IMC_MAGIC = 0x494d4331,
    IMC_FIRST = 6, IMC_ADJACENT = 7, IMC_LATE = 8, IMC_SPACED = 12, IMC_MAX_WRITES = 6,
    IMC_BAD_TIMING = 64,
};
enum { IMC_INDEX = 0, IMC_LO0 = 2, IMC_LO1 = 3, IMC_MASK = 5, IMC_HI = 10, IMC_STATUS = 12, IMC_TAGLO = 28 };
enum { IMC_ZERO = 0, IMC_MASK_SEED = 8, IMC_ALTERNATE = 9, IMC_VALUE = 10, IMC_LIVE_STATUS = 17 };

struct imc_plan {
    uint32_t value, op[IMC_MAX_WRITES];
};

/* Each descriptor records the instruction slot, GPR source and CP0
 * destination. Only the listed NOPs in the copied resident body change. */
#define IMC_OP(slot, source, dest) ((slot) << 16 | (source) << 8 | (dest))
#define IMC_ONE(slot, source, dest, value) {(value), {IMC_OP(slot, source, dest)}}
#define IMC_BOTH(source, dest, value) \
    IMC_ONE(IMC_FIRST, source, dest, value), IMC_ONE(IMC_LATE, source, dest, value)
#define IMC_PAIR(slot, src0, dst0, src1, dst1) \
    {0x0d, {IMC_OP(IMC_FIRST, src0, dst0), IMC_OP(slot, src1, dst1)}}
#define IMC_PAIRS(src0, dst0, src1, dst1) \
    IMC_PAIR(IMC_ADJACENT, src0, dst0, src1, dst1), IMC_PAIR(IMC_SPACED, src0, dst0, src1, dst1)

static const struct imc_plan imc_plans[] = {
    {0},
    IMC_BOTH(IMC_VALUE, IMC_INDEX, 0x0d),
    IMC_BOTH(IMC_VALUE, IMC_MASK, 0x1e000),
    IMC_BOTH(IMC_VALUE, IMC_HI, 0x0d),
    IMC_BOTH(IMC_VALUE, IMC_LO0, 0x0d),
    IMC_BOTH(IMC_VALUE, IMC_LO1, 0x0d),
    IMC_BOTH(IMC_LIVE_STATUS, IMC_STATUS, 0),
    IMC_BOTH(IMC_VALUE, IMC_TAGLO, 0x1000),
    IMC_ONE(IMC_FIRST, IMC_ZERO, IMC_INDEX, 0),
    IMC_ONE(IMC_FIRST, IMC_ZERO, IMC_MASK, 0),
    IMC_ONE(IMC_FIRST, IMC_ZERO, IMC_HI, 0),
    IMC_ONE(IMC_FIRST, IMC_ZERO, IMC_LO0, 0),
    IMC_ONE(IMC_FIRST, IMC_ZERO, IMC_LO1, 0),
    IMC_ONE(IMC_FIRST, IMC_ZERO, IMC_TAGLO, 0),
    IMC_ONE(IMC_FIRST, IMC_VALUE, IMC_HI, 0x0c),
    IMC_ONE(IMC_FIRST, IMC_MASK_SEED, IMC_MASK, 0x0d),
    IMC_PAIRS(IMC_VALUE, IMC_INDEX, IMC_VALUE, IMC_INDEX),
    IMC_PAIRS(IMC_ZERO, IMC_MASK, IMC_ZERO, IMC_MASK),
    IMC_PAIRS(IMC_VALUE, IMC_HI, IMC_VALUE, IMC_HI),
    IMC_PAIRS(IMC_VALUE, IMC_HI, IMC_ALTERNATE, IMC_HI),
    IMC_PAIRS(IMC_VALUE, IMC_LO0, IMC_VALUE, IMC_LO0),
    IMC_PAIRS(IMC_VALUE, IMC_LO1, IMC_VALUE, IMC_LO1),
    IMC_PAIRS(IMC_LIVE_STATUS, IMC_STATUS, IMC_LIVE_STATUS, IMC_STATUS),
    IMC_PAIRS(IMC_ZERO, IMC_TAGLO, IMC_ZERO, IMC_TAGLO),
    IMC_PAIRS(IMC_VALUE, IMC_INDEX, IMC_VALUE, IMC_HI),
    IMC_PAIRS(IMC_VALUE, IMC_HI, IMC_VALUE, IMC_INDEX),
    IMC_PAIRS(IMC_ZERO, IMC_MASK, IMC_VALUE, IMC_HI),
    IMC_PAIRS(IMC_VALUE, IMC_HI, IMC_ZERO, IMC_MASK),
    IMC_PAIRS(IMC_VALUE, IMC_LO0, IMC_VALUE, IMC_LO1),
    IMC_PAIRS(IMC_VALUE, IMC_LO1, IMC_VALUE, IMC_LO0),
    {0x0d, {IMC_OP(6, IMC_VALUE, IMC_INDEX), IMC_OP(7, IMC_ZERO, IMC_MASK),
            IMC_OP(8, IMC_VALUE, IMC_HI), IMC_OP(9, IMC_VALUE, IMC_LO0),
            IMC_OP(10, IMC_VALUE, IMC_LO1), IMC_OP(18, IMC_ALTERNATE, IMC_HI)}},
    {0x0d, {IMC_OP(6, IMC_LIVE_STATUS, IMC_STATUS), IMC_OP(8, IMC_VALUE, IMC_HI),
            IMC_OP(12, IMC_ZERO, IMC_TAGLO)}},
};
static const struct entry imc_seed = {.hi = 0x0c, .lo0 = 0x1c, .lo1 = 0x2c, .mask = 0x6000, .index = 2};
enum { IMC_ARMS = sizeof imc_plans / sizeof *imc_plans, IMC_ROWS = IMC_ARMS * PHASES };

struct imc_row {
    uint32_t arm, phase, ri_before, flags, status;
    int32_t to_entry, in_body, to_close, entry_slot;
    uint32_t planned_tag;
    struct entry staged;
    struct work work;
    struct imc_plan plan;
};

struct imc_packet {
    uint32_t magic, version, profile, expected, count, flags, restored, origin;
    uint32_t runner, body, close, elapsed, ri_before, ri_after, status_before, status_after;
    uint32_t compare_before, compare_after, taglo_before, taghi_before, taglo_after, taghi_after, arms;
    struct entry before, after;
    struct imc_row row[IMC_ROWS];
};

#define IMC_PACKET (*(struct imc_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct imc_row) == 216 && offsetof(struct imc_packet, row) == 144 &&
               sizeof IMC_PACKET <= ACCU_probe_packet_BYTES, "IMC1 packet layout");
extern const uint32_t accu_imr_issue[];
static bool imc_owned;

static void imc_tags(uint32_t *lo, uint32_t *hi)
{
    __asm__ volatile("mfc0 %0,$28; mfc0 %1,$29" : "=r"(*lo), "=r"(*hi));
}

static uint32_t imc_compare(void)
{
    uint32_t compare;
    __asm__ volatile("mfc0 %0,$11" : "=r"(compare));
    return compare;
}

static void imc_restore(void)
{
    if (!imc_owned)
        return;
    imc_owned = false;
    struct imc_packet *const p = &IMC_PACKET;
    regs(&p->before);
    __asm__ volatile("mtc0 %0,$28; mtc0 %1,$29; nop; nop; nop"
                     :: "r"(p->taglo_before), "r"(p->taghi_before) : "memory");
    if (C0_STATUS() != p->status_before)
        C0_WRITE_STATUS(p->status_before);
    p->after = read_regs();
    p->status_after = C0_STATUS();
    p->compare_after = imc_compare();
    imc_tags(&p->taglo_after, &p->taghi_after);
    p->restored = same_entry(&p->before, &p->after) && p->status_before == p->status_after &&
                  p->compare_before == p->compare_after && p->taglo_before == p->taglo_after &&
                  p->taghi_before == p->taghi_after;
    if (!p->restored)
        p->flags |= BAD_RESTORE;
    if (video_saved) {
        video_saved = false;
        accu_probe_restore_video();
    }
}

static void imc_capture(struct accu_result *result)
{
    (void)result;
    struct imc_packet *const p = &IMC_PACKET;
    p->ri_after = *ri;
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(ID, p, offsetof(struct imc_packet, row) + p->count * sizeof *p->row);
}

static void imc_install(const struct imc_plan *plan)
{
    uint32_t body[IMR_BODY_BYTES / sizeof(uint32_t)];
    memcpy(body, accu_imr_issue, sizeof body);
    for (unsigned i = 0; i < IMC_MAX_WRITES && plan->op[i]; ++i) {
        const uint32_t op = plan->op[i];
        body[op >> 16] = 0x40800000u | ((op >> 8 & 31) << 16) | ((op & 31) << 11);
    }
    accu_install_code((void *)IMR_SAME, body, sizeof body);
}

static uint32_t imc_operand(const struct imc_plan *plan, unsigned source, uint32_t status)
{
    switch (source) {
    case IMC_VALUE: return plan->value;
    case IMC_ALTERNATE: return plan->value ^ 1;
    case IMC_MASK_SEED: return imc_seed.mask;
    case IMC_LIVE_STATUS: return status;
    default: return 0;
    }
}

static void imc_measure(struct imc_row *r, uint32_t origin)
{
    struct row timed = {.phase = r->phase, .state = RESIDENT};
    regs(&imc_seed);
    r->ri_before = timed.ri_before = *ri;
    const uint32_t status = C0_STATUS();
    WORK = (struct work){.origin = origin, .hi = r->plan.value, .restore_hi = status};
    ((void (*)(struct work *, uint32_t, uint32_t, uint32_t))IMR_RUNNER)(&WORK, IMR_SAME, warm[RESIDENT], r->phase);
    r->work = timed.work = WORK;
    r->flags = grade(&timed, true);
    r->to_entry = timed.to_entry;
    r->in_body = timed.in_body;
    r->to_close = timed.to_close;
    r->entry_slot = timed.entry_slot;
    r->status = C0_STATUS();
    r->staged = read_regs();

    struct entry expected = imc_seed;
    r->planned_tag = r->work.before[3];
    for (unsigned i = 0; i < IMC_MAX_WRITES && r->plan.op[i]; ++i) {
        const uint32_t op = r->plan.op[i];
        const uint32_t value = imc_operand(&r->plan, op >> 8 & 31, status);
        switch (op & 31) {
        case IMC_INDEX: expected.index = value; break;
        case IMC_MASK: expected.mask = value; break;
        case IMC_HI: expected.hi = value; break;
        case IMC_LO0: expected.lo0 = value; break;
        case IMC_LO1: expected.lo1 = value; break;
        case IMC_TAGLO: r->planned_tag = value; break;
        }
    }
    if (!same_entry(&expected, &r->staged) || r->status != status || r->work.leave[2] != r->planned_tag)
        r->flags |= BAD_CP0;
}

static void imc_score(struct accu_result *result, struct imc_packet *p)
{
    for (unsigned i = 0; i < p->count; ++i) {
        const struct imc_row *const r = &p->row[i];
        unsigned writes = 0;
        while (writes < IMC_MAX_WRITES && r->plan.op[writes])
            ++writes;

        /* The resident scout measured 23 clocks in NOP and one extra
           clock per write at all six phases, including adjacent pairs. */
        const unsigned clocks = 23 + writes;
        accu_timing_check(result, r->to_entry, 1, 1);
        accu_timing_check(result, r->in_body, clocks, clocks);
        accu_timing_check(result, r->to_close, 1, 1);
        accu_timing_check(result, 2 * r->entry_slot, 0, 0);
    }
    if (accu_outside(result))
        p->flags |= IMC_BAD_TIMING;
}

static void imc_test(struct accu_result *result, unsigned profile)
{
    const uint32_t started = TICKS_READ();
    struct imc_packet *const p = &IMC_PACKET;
    memset(p, 0, sizeof *p);
    p->magic = IMC_MAGIC;
    p->version = 1;
    p->profile = profile;
    p->expected = IMC_ROWS;
    p->arms = IMC_ARMS;
    p->runner = IMR_RUNNER;
    p->body = IMR_SAME;
    p->close = IMR_RUNNER + IMR_CLOSE_OFF;
    p->elapsed = started;
    p->ri_before = *ri;
    p->before = read_regs();
    p->status_before = C0_STATUS();
    p->compare_before = imc_compare();
    imc_tags(&p->taglo_before, &p->taghi_before);
    imc_owned = true;
    accu_on_cleanup(imc_restore);
    accu_after_cleanup(imc_capture);
    accu_probe_save_video();
    video_saved = true;
    if (!accu_guard_rcp_origin(&p->origin) || !accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
    } else {
        accu_install_code((void *)IMR_RUNNER, accu_imr_runner, IMR_RUNNER_BYTES);
        *(volatile uint32_t *)UncachedAddr(IMR_SAME - IMR_PRIME_OFFSET) = IMR_PRIME;
        for (unsigned i = 0; i < IMC_ROWS; ++i) {
            const unsigned cell = profile == IMC_REVERSE ? IMC_ROWS - 1 - i : i;
            struct imc_row *const r = &p->row[p->count++];
            r->arm = cell / PHASES;
            r->phase = cell % PHASES;
            r->plan = imc_plans[r->arm];
            if (i % PHASES == 0)
                imc_install(&r->plan);
            imc_measure(r, p->origin);
            p->flags |= r->flags;
        }
    }
    imc_restore();
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        imc_score(result, p);
}

#undef IMC_PACKET
#undef IMC_PAIRS
#undef IMC_PAIR
#undef IMC_BOTH
#undef IMC_ONE
#undef IMC_OP
