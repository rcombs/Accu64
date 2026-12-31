/* Keep the uncached instruction train fixed while moving a store
   across its supplied slots. SCE1 brackets it with same-PC DPC reads. */
enum {
    SOA_FORWARD = 0x16e, SOA_REVERSE, SOA_HOT_FORWARD, SOA_HOT_REVERSE,
    SOA_SINK_FORWARD, SOA_SINK_REVERSE, SOA_CUT_FORWARD, SOA_CUT_REVERSE,
    SOA_MAGIC = 0x534f4131,
};
enum { SOA_ALU, SOA_COUNT, SOA_PRID, SOA_NOP, SOA_CONTROLS };
enum { SOA_SHAM, SOA_WORD, SOA_SECOND, SOA_PAIR, SOA_DOUBLE };
enum { SOA_DMEM, SOA_IMEM, SOA_RAM, SOA_PC, SOA_SINKS };
enum { SOA_OR, SOA_CP0, SOA_SW, SOA_SD, SOA_SW8, SOA_SW0, SOA_JR, SOA_TAG };
enum {
    SOA_SLOTS = 9, SOA_WORDS = 5, SOA_MATRIX_SLOTS = 4, SOA_CUT_OFFSETS = 5,
    SOA_PRIMARY = 2,
    SOA_INITIAL_PC = 0x124, SOA_PC_MASK = 0xffc,
    SOA_RAM_SINK = (SCR_BODY | 0x20000000u) + 0x180,
    SOA_LIVE_ADDR = ACCU_SCRATCH_BASE + ACCU_sce_live_OFFSET,
    SOA_MAIN_CELLS = SOA_SLOTS * SOA_CONTROLS * 2,
    SOA_MATRIX_SW = SOA_SINKS * SOA_MATRIX_SLOTS * 2 * 4,
    SOA_MATRIX_SD = SOA_PC * SOA_MATRIX_SLOTS * 2,
    SOA_MATRIX_HOT = 2 * 2 * 2,
    SOA_MATRIX_CELLS = SOA_MATRIX_SW + SOA_MATRIX_SD + SOA_MATRIX_HOT,
    SOA_CUT_CELLS = 5 * SOA_CUT_OFFSETS * 2 * 2,
    SOA_ROWS = SOA_MATRIX_CELLS * SCR_PHASES,
};

struct soa_plan {
    uint32_t slot, control_slot, control, form, sink, hot, cut;
};
struct soa_row {
    struct sce_row witness;
    struct soa_plan plan;
    uint32_t data[SOA_WORDS];
};
struct soa_packet {
    uint32_t magic, version, profile, count, expected, stride, flags, prid;
    uint32_t original[3], restored[3], sp[2], dpc[2], saved;
    uint32_t before[SOA_SINKS][SOA_WORDS], after[SOA_SINKS][SOA_WORDS], ledger[3];
    struct soa_row rows[SOA_ROWS];
};

#define SOA_PACKET (*(struct soa_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof SOA_PACKET + 64 <= ACCU_probe_packet_BYTES &&
               sizeof(struct soa_row) == 228 &&
               ((SOA_RAM_SINK ^ (SCR_BODY | 0x20000000u)) & ~0x7ffu) == 0 &&
               SOA_RAM_SINK >= (SCR_PRIME | 0x20000000u) + 16,
               "SOA1 packet and same-row uncached RAM sink");

extern const uint32_t soa_ops[];
static const uintptr_t soa_sinks[SOA_SINKS] = {0xa4000c20u, 0xa4001c20u, SOA_RAM_SINK, 0xa4080000u};

static struct soa_plan soa_coordinates(unsigned profile, unsigned cell)
{
    struct soa_plan plan = {.control_slot = SOA_PRIMARY, .sink = SOA_DMEM};
    if (profile < SOA_SINK_FORWARD) {
        plan.form = cell % 2;
        plan.slot = cell / 2 % SOA_SLOTS;
        plan.control = cell / (2 * SOA_SLOTS);
        plan.hot = profile >= SOA_HOT_FORWARD;
        /* The complementary slot-2 pair moves its control to slot 1. */
        plan.control_slot -= plan.slot == SOA_PRIMARY;
    } else if (profile < SOA_CUT_FORWARD) {
        static const unsigned spots[] = {0, 3, 4, 6};
        if (cell < SOA_MATRIX_SW) {
            plan.form = cell % 4;
            plan.control = cell / 4 % 2;
            plan.slot = spots[cell / 8 % SOA_MATRIX_SLOTS];
            plan.sink = cell / (8 * SOA_MATRIX_SLOTS);
        } else if ((cell -= SOA_MATRIX_SW) < SOA_MATRIX_SD) {
            plan.form = SOA_DOUBLE;
            plan.control = cell % 2;
            plan.slot = spots[cell / 2 % SOA_MATRIX_SLOTS];
            plan.sink = cell / (2 * SOA_MATRIX_SLOTS);
        } else {
            cell -= SOA_MATRIX_SD;
            plan.hot = true;
            plan.form = cell % 2;
            plan.slot = 3 + cell / 2 % 2;
            plan.sink = cell / 4 ? SOA_RAM : SOA_DMEM;
        }
    } else {
        static const unsigned slots[] = {0, 1, 3, 4, 5};
        plan.form = cell % 2;
        plan.control = cell / 2 % 2;
        plan.slot = slots[cell / (4 * SOA_CUT_OFFSETS)];
        const unsigned after = cell / 4 % SOA_CUT_OFFSETS;
        plan.cut = plan.slot + after + !plan.slot;
    }
    return plan;
}

static unsigned soa_second(const struct soa_plan *plan)
{
    const unsigned next = plan->slot + 1;
    return next + (next == plan->control_slot);
}

static bool soa_first_executes(const struct soa_plan *plan)
{
    return (plan->form == SOA_WORD || plan->form == SOA_PAIR || plan->form == SOA_DOUBLE) &&
           (!plan->cut || plan->slot < plan->cut);
}

static bool soa_second_executes(const struct soa_plan *plan)
{
    return (plan->form == SOA_SECOND || plan->form == SOA_PAIR) &&
           (!plan->cut || soa_second(plan) < plan->cut);
}

static uint32_t soa_initial(unsigned sink, unsigned index)
{
    return sink == SOA_PC ? SOA_INITIAL_PC : 0x56b2c8e1u ^ (0x1b25u * index);
}

static uint32_t soa_expected_data(const struct soa_plan *plan, unsigned index)
{
    const bool first = soa_first_executes(plan), second = soa_second_executes(plan);
    const uint32_t later = SOA_LIVE_ADDR;
    if (plan->sink == SOA_PC) {
        if (second)
            return later & SOA_PC_MASK;
        if (first)
            return SCR_PRIME_WORD & SOA_PC_MASK;
    } else {
        if (first && index == 1)
            return plan->form == SOA_DOUBLE ? UINT32_MAX : SCR_PRIME_WORD;
        /* A doubleword transfer changes both RDRAM words. The SP
           local memories accept its leading word. */
        if (first && index == 2 && plan->form == SOA_DOUBLE && plan->sink == SOA_RAM)
            return SCR_PRIME_WORD;
        if (second && index == 3)
            return later;
    }
    return soa_initial(plan->sink, index);
}

static volatile uint32_t *soa_data(unsigned sink, unsigned index)
{
    volatile uint32_t *const target = (void *)soa_sinks[sink];
    return target + (sink == SOA_PC ? 0 : (int)index - 1);
}

static unsigned soa_words(unsigned sink)
{
    return sink == SOA_PC ? 1 : SOA_WORDS;
}

static bool soa_data_matches(const struct soa_row *r)
{
    for (unsigned i = 0; i < soa_words(r->plan.sink); ++i)
        if (r->data[i] != soa_expected_data(&r->plan, i))
            return false;
    return true;
}

static void soa_stage(const struct soa_plan *plan, uint32_t code[SCR_BODY_BYTES / sizeof(uint32_t)])
{
    memcpy(code, scr_body, SCR_BODY_BYTES);
    const uint32_t controls[] = {soa_ops[SOA_OR], scr_body_ops[1], soa_ops[SOA_CP0], 0};
    code[plan->control_slot] = controls[plan->control];
    if (soa_first_executes(plan))
        code[plan->slot] = soa_ops[plan->form == SOA_DOUBLE ? SOA_SD : SOA_SW];
    if (soa_second_executes(plan))
        code[soa_second(plan)] = soa_ops[plan->sink == SOA_PC ? SOA_SW0 : SOA_SW8];
    if (plan->cut) {
        /* The cut changes the first instruction after the copied
           prefix, in a separate run from the full instruction train. */
        code[plan->cut] = soa_ops[SOA_JR];
        code[plan->cut + 1] = soa_ops[SOA_TAG];
    }
    scr_stage(code, SCR_RAM);
    for (unsigned i = 0; i < soa_words(plan->sink); ++i)
        *soa_data(plan->sink, i) = soa_initial(plan->sink, i);
    __asm__ volatile("sync" ::: "memory");
}

static void soa_measure(struct soa_row *r, uint32_t prid)
{
    const struct soa_plan *const plan = &r->plan;
    struct sce_row *const v = &r->witness;
    struct scr_row *const w = &v->scr;
    uint32_t code[SCR_BODY_BYTES / sizeof(uint32_t)];
    soa_stage(plan, code);
    const uintptr_t target = scr_targets[w->target];
    sce_observe_seed(v, target, soa_sinks[plan->sink]);
    if (!w->s.done)
        return;
    if (w->s.marker != SCR_TAG || w->s.early != SCR_SENTINEL ||
        (!plan->cut && w->s.gpr != w->s.late))
        w->flags |= SCR_BAD_WORD;
    if (plan->control == SOA_PRID && w->s.gpr != prid)
        w->flags |= SCR_BAD_WORD;
    if (plan->control == SOA_ALU && (!plan->cut || plan->cut > plan->control_slot) &&
        w->s.gpr != SCR_PRIME_WORD)
        w->flags |= SCR_BAD_WORD;
    for (unsigned i = 0; i < soa_words(plan->sink); ++i)
        r->data[i] = *soa_data(plan->sink, i);
    if (!soa_data_matches(r))
        w->flags |= SCR_BAD_WORD;
    sce_check_image(w, target, code);
}

static int soa_store_cost(const struct soa_plan *plan)
{
    return plan->sink == SOA_RAM ? 12 : 6;
}

static int soa_elapsed_expected(const struct soa_plan *plan, unsigned phase)
{
    if (plan->hot)
        return 23;

    const int bias = phase % 3;
    if (!plan->cut)
        return 633 - bias + soa_store_cost(plan) * (soa_first_executes(plan) + soa_second_executes(plan));

    /* A cut before the store or directly after it closes like the
       sham. One surviving successor exposes five clocks, and the
       second exposes the remaining clock. This includes the return. */
    const int prefix = 72 + 33 * plan->cut - bias;
    const int slots = (int)plan->cut - (int)plan->slot;
    if (plan->form != SOA_WORD || slots < 2)
        return prefix;
    return prefix + (slots == 2 ? 5 : 6);
}

static int soa_count_expected(const struct soa_plan *plan, unsigned phase)
{
    int clocks = 4 + plan->control_slot;
    if (!plan->hot) {
        clocks = 102 + 33 * plan->control_slot - phase % 3;
        const int cost = soa_store_cost(plan);
        const unsigned first = plan->slot, second = soa_second(plan);
        if (soa_first_executes(plan) && first < plan->control_slot)
            clocks += cost - (first + 1 == plan->control_slot);
        if (soa_second_executes(plan) && second < plan->control_slot)
            clocks += cost - (second + 1 == plan->control_slot);
    }
    return (clocks + (phase & 1)) / 2;
}

static void soa_score(struct accu_result *result, const struct soa_row *r)
{
    const struct sce_row *const v = &r->witness;
    const struct soa_plan *const plan = &r->plan;
    const int expected = soa_elapsed_expected(plan, v->scr.phase);
    sce_exact_clocks(result, v->elapsed, expected);
    sce_exact_clocks(result, sce_close(v), expected);
    if (plan->control == SOA_COUNT && (!plan->cut || plan->control_slot < plan->cut)) {
        const int ticks = soa_count_expected(plan, v->scr.phase);
        sce_exact_clocks(result, sce_cpu_clocks(v->scr.s.gpr - v->scr.s.open[2], 0), 2 * ticks);
    }
}

static void soa_restore(void)
{
    struct soa_packet *const p = &SOA_PACKET;
    if (p->saved) {
        for (unsigned sink = 0; sink < SOA_SINKS; ++sink)
            for (unsigned i = 0; i < soa_words(sink); ++i)
                *soa_data(sink, i) = p->before[sink][i];
        for (unsigned i = 0; i < 3; ++i)
            scr_ledger[(int)i - 1] = p->ledger[i];
        __asm__ volatile("sync" ::: "memory");
        for (unsigned sink = 0; sink < SOA_SINKS; ++sink)
            for (unsigned i = 0; i < soa_words(sink); ++i) {
                p->after[sink][i] = *soa_data(sink, i);
                if (p->after[sink][i] != p->before[sink][i])
                    p->flags |= SCR_BAD_RESTORE;
            }
        for (unsigned i = 0; i < 3; ++i)
            if (scr_ledger[(int)i - 1] != p->ledger[i])
                p->flags |= SCR_BAD_RESTORE;
    }
    accu_probe_restore_rdp_sp_video();
    sce_restore_count(p->original, p->restored);
}

static void soa_capture(struct accu_result *result)
{
    struct soa_packet *const p = &SOA_PACKET;
    if (p->count != p->expected || p->original[1] != p->restored[1] ||
        ((p->original[2] ^ p->restored[2]) & SCR_TIMER))
        p->flags |= SCR_BAD_RESTORE;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->flags, 0);
        for (unsigned i = 0; !p->flags && i < p->count; ++i)
            soa_score(result, &p->rows[i]);
    }
    accu_probe_capture(PROBE_ID, p, offsetof(struct soa_packet, rows) + p->count * p->stride);
}

static void soa_run(struct accu_result *result, unsigned profile)
{
    struct accu_scope_selection selection;
    if (!accu_scope_read_selection(&selection) || selection.version != ACCU_SCOPE_CONFIG_VERSION ||
        selection.id != PROBE_ID || selection.parameter != profile || sys_reset_type() != RESET_COLD) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }

    struct soa_packet *const p = &SOA_PACKET;
    const unsigned cells = profile < SOA_SINK_FORWARD ? SOA_MAIN_CELLS :
                           profile < SOA_CUT_FORWARD ? SOA_MATRIX_CELLS : SOA_CUT_CELLS;
    memset(p, 0, offsetof(struct soa_packet, rows));
    p->magic = SOA_MAGIC;
    p->version = 1;
    p->profile = profile;
    p->expected = cells * SCR_PHASES;
    p->stride = sizeof p->rows[0];
    if (!accu_probe_claim_rdp_sp_video(result))
        return;

    p->original[0] = C0_COUNT();
    p->original[1] = C0_COMPARE();
    p->original[2] = C0_CAUSE();
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_on_cleanup(soa_restore);
    accu_after_cleanup(soa_capture);
    if (!accu_probe_quiet_ntsc_video() || accu_refresh_devices_busy()) {
        p->flags = SCR_BAD_SETUP;
        return;
    }

    p->sp[0] = *sp_status;
    p->dpc[0] = dpc[DPC_STATUS];
    if ((p->sp[0] & (SP_STATUS_HALTED | SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL)) != SP_STATUS_HALTED || vi[0]) {
        p->flags = SCR_BAD_SETUP;
        return;
    }
    __asm__ volatile("mfc0 %0,$15" : "=r"(p->prid));
    for (unsigned sink = 0; sink < SOA_SINKS; ++sink)
        for (unsigned i = 0; i < soa_words(sink); ++i)
            p->before[sink][i] = *soa_data(sink, i);
    for (unsigned i = 0; i < 3; ++i)
        p->ledger[i] = scr_ledger[(int)i - 1];
    p->saved = true;

    unsigned previous = SCE_PADS;
    for (unsigned i = 0; i < p->expected; ++i) {
        const unsigned ordinal = profile & 1 ? p->expected - 1 - i : i;
        const unsigned phase = ordinal % SCR_PHASES;
        const unsigned pad = ordinal / SCR_PHASES % SCE_PADS;
        if (pad != previous) {
            sce_caller(pad, SCR_PRIME | 0x20000000u);
            previous = pad;
        }
        struct soa_row *const r = &p->rows[p->count++];
        *r = (struct soa_row){.plan = soa_coordinates(profile, ordinal / SCR_PHASES)};
        r->witness.scr = (struct scr_row){.visit = pad, .phase = phase,
                                         .target = r->plan.hot ? SCR_WARM : SCR_RAM};
        soa_measure(r, p->prid);
        p->flags |= r->witness.scr.flags;
    }
    p->sp[1] = *sp_status;
    p->dpc[1] = dpc[DPC_STATUS];
    if (p->sp[0] != p->sp[1] || p->dpc[0] != p->dpc[1] || vi[0] || accu_refresh_devices_busy())
        p->flags |= SCR_BAD_SETUP;
}
