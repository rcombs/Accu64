/* Reuse the exact TRF1 opening, warmed vector and local ERET path.
   The tested word stays at destination +4 in the straight and slot
   arms. Only the first destination word selects the branch. */
enum {
    HSR_SYSCALL_ID = 4190, HSR_BREAK_ID = 4191, HSR_RESERVED_ID = 4192,
    HSR_TRAP_ID = 4193, HSR_OVERFLOW_ID = 4194,
    HSR_MAGIC = 0x48535231, /* HSR1 */
    HSR_STRAIGHT = 0, HSR_BRANCH, HSR_FIRST, HSR_SECOND, HSR_SLOT,
    HSR_STRAIGHT_MARKED, HSR_BRANCH_MARKED, HSR_ARMS,
    HSR_BEQ = 0x10000002, /* beq zero,zero,destination + 12 */
    HSR_TEQ_FALSE = 0x00100034, /* teq zero,s0; the source prefix sets s0 */
    HSR_BODY_PREFIX = (1 << (UTRD_BODY_WORDS + 1)) - 1,
    HSR_FIRST_MARK = 1 << (UTRD_BODY_WORDS + 1),
    HSR_SLOT_MARK = HSR_FIRST_MARK << 1,
    HSR_FALLTHROUGH_MARK = HSR_SLOT_MARK << 1,
    HSR_TARGET_MARK = HSR_FALLTHROUGH_MARK << 1,
    HSR_RECOVERY_CLOCKS = 45,
};

struct sync_exception {
    uint32_t instruction;
    uint8_t code, first_entry;
};

static const struct sync_exception sync_sys = {0x0000000c, 8, 17}; /* syscall 0 */
static const struct sync_exception sync_break = {0x0000000d, 9, 17}; /* break 0 */
static const struct sync_exception sync_reserved = {0x00000001, 10, 17}; /* undefined SPECIAL function */
static const struct sync_exception sync_trap = {0x00000034, 13, 18}; /* teq zero,zero */
static const struct sync_exception sync_overflow = {0x02528820, 12, 18}; /* add s1,s2,s2; s2 is a KSEG0 PC */

static bool sync_slot(unsigned arm)
{
    return arm == HSR_BRANCH || arm == HSR_SLOT || arm == HSR_BRANCH_MARKED;
}

static bool sync_fault(unsigned arm)
{
    return arm >= HSR_FIRST && arm <= HSR_SLOT;
}

static bool sync_false_trap(const struct sync_exception *exception, unsigned arm)
{
    return exception->code == sync_trap.code && arm < HSR_FIRST;
}

static void sync_install(const struct sync_exception *exception, unsigned arm)
{
    uint32_t words[UTRD_TARGET_WORDS + 2];
    memcpy(words, utrf_image + UTRD_TARGET_OFFSET / 4, sizeof words);
    if (sync_slot(arm))
        words[0] = HSR_BEQ;
    if (sync_false_trap(exception, arm))
        words[1] = HSR_TEQ_FALSE;
    if (sync_fault(arm))
        words[arm == HSR_FIRST ? 0 : 1] = exception->instruction;
    accu_install_code((void *)(UTR_CODE + UTRD_TARGET_OFFSET), words, sizeof words);
}

static unsigned sync_work(const struct sync_exception *exception, unsigned arm)
{
    if (sync_fault(arm))
        return HSR_BODY_PREFIX | (arm == HSR_SECOND ? HSR_FIRST_MARK : 0);
    return HSR_BODY_PREFIX | HSR_TARGET_MARK | (sync_false_trap(exception, arm) ? 0 : HSR_SLOT_MARK) |
           (sync_slot(arm) ? 0 : HSR_FIRST_MARK | HSR_FALLTHROUGH_MARK);
}

static unsigned sync_inspect(const struct redirect_packet *p, const struct sync_exception *exception,
                             struct row *r, unsigned arm, unsigned lead)
{
    const struct sample *const s = &r->time;
    const uint32_t status = p->status & ~STATUS_IM_IE;
    const unsigned work = sync_work(exception, arm);
    const unsigned even = (work & EVEN_BITS) | (lead == 2 ? TRF_EXTRA_EVEN : 0);
    const unsigned odd = (work & ODD_BITS) | (lead ? TRF_EXTRA_ODD : 0);
    unsigned flags = redirect_opening(p, s, r->phase, r->ticks, &r->exit_clocks, false);
    r->retired = s->retire[0] | s->retire[1];
    if (s->done != 1 || s->final_work[0] != even || s->final_work[1] != odd ||
        s->final_status != status || ((s->final_cause | s->ack_cause) & UTR_IP7))
        flags |= BAD_RESUME;
    if (!sync_fault(arm))
        return flags | (s->hit || s->epc || s->cause || r->retired ? BAD_FRAME : 0);

    const uint32_t cause = (exception->code << 2) | (arm == HSR_SLOT ? TRD_BD : 0);
    const uint32_t pc = p->target + (arm == HSR_SECOND ? 4 : 0);
    if (s->hit != 1 || (s->cause & (TRD_BD | UTR_IP7 | 0x7c)) != cause ||
        s->status != (status | EXL) || !interval(s->open, s->entry, &r->entry_clocks))
        flags |= BAD_FRAME;
    if (s->epc != pc || s->retire[0] != even || s->retire[1] != odd)
        flags |= BAD_PREFIX;
    return flags;
}

static unsigned sync_timing(const struct sync_exception *exception, const struct row *r,
                            unsigned arm, unsigned lead)
{
    if (!sync_fault(arm)) {
        /* A taken branch skips the fallthrough marker. TEQ false and
           its marker control retain the same exit in each layout. */
        const unsigned exit = (sync_slot(arm) ? 18 : 19) + lead;
        return r->exit_clocks == exit ? 0 : BAD_CONTROL_CLOCK;
    }
    const unsigned entry = exception->first_entry + (arm != HSR_FIRST) + lead;
    return (r->entry_clocks == entry ? 0 : BAD_ENTRY_CLOCK) |
           (r->exit_clocks - r->entry_clocks == HSR_RECOVERY_CLOCKS ? 0 : BAD_CONTROL_CLOCK);
}

static void sync_run(struct accu_result *result, const struct sync_exception *exception, unsigned id)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }

    struct redirect_packet *const p = &REDIRECT_PACKET;
    memset(p, 0, offsetof(struct redirect_packet, row));
    p->magic = HSR_MAGIC;
    p->version = 1;
    p->id = id;
    p->profile = accu_test_argument();
    p->source = UTR_CODE + UTR_STREAM_OFFSET;
    p->target = UTR_CODE + UTRD_TARGET_OFFSET;
    const unsigned leads = p->profile ? TRF_LEADS : 1;
    const unsigned arms = exception->code == sync_trap.code ? HSR_ARMS : HSR_STRAIGHT_MARKED;
    p->expected = arms * leads * PHASES;
    if (!redirect_prepare(result, p, utrf_image, false, false, redirect_cleanup))
        return;

    /* Install a whole destination line outside the timed interval.
       The worker warms that line, the leading marks and the vector
       before taking the BANK bracket. No timed data accesses precede
       any of the three entry taps or the uninterrupted exit taps. */
    void (*const worker)(struct redirect_live *, uint32_t, uintptr_t, unsigned) = (void *)UTR_CODE;
    for (unsigned visit = 0; visit < arms; ++visit) {
        const unsigned arm = p->profile == 2 ? arms - 1 - visit : visit;
        sync_install(exception, arm);
        for (unsigned i = 0; i < leads * PHASES; ++i) {
            const unsigned cell = p->profile == 2 ? leads * PHASES - 1 - i : i;
            const unsigned lead = cell / PHASES;
            struct row *const r = &p->row[p->count++];
            *r = (struct row){.phase = cell % PHASES, .ticks = TRF_SYSCALL_COMPARE, .masked = 1};
            REDIRECT_LIVE.target = p->target;
            LIVE.origin = p->origin;
            LIVE.ticks = r->ticks;
            memset(&LIVE.sample, 0, sizeof LIVE.sample);
            const unsigned control = r->phase | UTR_MASKED | (p->profile == 2 ? UTR_LATE_BANK : 0);
            worker(&REDIRECT_LIVE, p->status & ~STATUS_IM_IE, p->source - 4 * lead, control);
            r->time = LIVE.sample;
            r->flags = sync_inspect(p, exception, r, arm, lead);
            if (!r->flags)
                r->flags = sync_timing(exception, r, arm, lead);
            p->flags |= r->flags;
        }
    }
}

static void sync_syscall(struct accu_result *r) { sync_run(r, &sync_sys, HSR_SYSCALL_ID); }
static void sync_breakpoint(struct accu_result *r) { sync_run(r, &sync_break, HSR_BREAK_ID); }
static void sync_undefined(struct accu_result *r) { sync_run(r, &sync_reserved, HSR_RESERVED_ID); }
static void sync_conditional(struct accu_result *r) { sync_run(r, &sync_trap, HSR_TRAP_ID); }
static void sync_integer_overflow(struct accu_result *r) { sync_run(r, &sync_overflow, HSR_OVERFLOW_ID); }

static const struct accu_parameter_range sync_ranges[] = {{1, 2, 1, "Expanded forward or reverse lead order"}};
static const struct accu_parameters sync_params = {.ranges = sync_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_4190 = {.parameters = &sync_params};

ACCU_TEST_TABLE(accu_hot_sync_redirect_tests) = {
    {HSR_SYSCALL_ID, "cpu.exception.hot-syscall", sync_syscall,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4190},
    {HSR_BREAK_ID, "cpu.exception.hot-break", sync_breakpoint,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4190},
    {HSR_RESERVED_ID, "cpu.exception.hot-reserved", sync_undefined,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4190},
    {HSR_TRAP_ID, "cpu.exception.hot-trap", sync_conditional,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4190},
    {HSR_OVERFLOW_ID, "cpu.exception.hot-overflow", sync_integer_overflow,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4190},
    {0},
};
