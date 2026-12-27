/* Halted-SP Count delivery and return with one movable instruction gap. */
enum {
    CSS_MAGIC = 0x43535331, /* CSS1 */
    CSS_FORWARD = 0x34, CSS_REVERSE = 0x38,
    CSS_FIRST_TO_COUNT = 0, CSS_COUNT_TO_USE, CSS_USE_TO_RETURN, CSS_GAPS,
    CSS_MAX_GAP = 3, CSS_CASES = 1 + CSS_GAPS * CSS_MAX_GAP,
    CSS_ROWS = CBI_BANKS * SCR_PHASES * CSS_CASES * 2 * 2,
};

struct css_row {
    uint32_t pc, phase, position, gap, first_store, final_store, flags, clocks;
    struct scr_sample s;
    uint32_t final_word, consumer_copy, sp_before, sp_after;
};
struct css_packet {
    uint32_t magic, version, profile, expected, complete, flags, stride;
    uint32_t runner, ledger, origin, busy[2], compare[2];
    struct css_row rows[CSS_ROWS];
};
#define CSS_PACKET (*(struct css_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof CSS_PACKET <= ACCU_probe_packet_BYTES &&
               offsetof(struct css_packet, rows) == 56 && sizeof(struct css_row) == 120 &&
               SCR_DMEM + SCR_BODY_BYTES <= SCR_LEDGER - 12,
               "CSS1 export and disjoint SP body and ledger");

static bool css_prepare(const struct css_row *r, uint32_t *code)
{
    const unsigned first = cbi_offset(cbi_open_store);
    const unsigned words = cbi_offset(cbi_body_end);
    if (words != first + 6 || words + CSS_MAX_GAP > SCR_BODY_BYTES / sizeof *code)
        return false;

    /* Copy CBI1's no-spin opening at the same PCs. The triplets recover
       CPU clocks from the half-rate Count (VR4300 User's Manual §6.3.3).
       Add 0–3 independent fetch slots after exactly one operation. */
    memcpy(code, cbi_body, (first + 1) * sizeof *code);
    if (!r->first_store)
        code[first] = cbi_consumers[CBI_ALU];
    unsigned next = first + 1;
    if (r->position == CSS_FIRST_TO_COUNT)
        next += r->gap;
    code[next++] = cbi_body[first + 1];
    if (r->position == CSS_COUNT_TO_USE)
        next += r->gap;
    code[next++] = r->final_store ? cbi_body[first + 2] : scr_body_ops[4];
    if (r->position == CSS_USE_TO_RETURN)
        next += r->gap;
    /* In the register consumer arm, preserve its value in a3 for the
       unchanged wrapper. The return has the same independent ALU slot. */
    code[next++] = r->final_store ? cbi_body[first + 3] : cbi_consumers[CBI_ALU];
    code[next++] = cbi_body[first + 4];
    code[next] = cbi_body[first + 5];
    return true;
}

static void css_measure(struct css_row *r, uint32_t origin)
{
    uint32_t code[SCR_BODY_BYTES / sizeof(uint32_t)] = {0};
    if (!css_prepare(r, code)) {
        r->flags = SCR_BAD_CODE;
        return;
    }
    r->sp_before = *cbi_sp_status;
    if (!cbi_halted(r->sp_before)) {
        r->flags = SCR_BAD_SETUP;
        return;
    }
    volatile uint32_t *const body = (void *)(uintptr_t)r->pc;
    for (unsigned i = 0; i < sizeof code / sizeof *code; ++i)
        body[i] = code[i];
    *(volatile uint32_t *)UncachedAddr((void *)SCR_PRIME) = SCR_PRIME_WORD;
    scr_ledger[-3] = ~SCR_GUARD;
    scr_ledger[-2] = SCR_SENTINEL;
    scr_ledger[-1] = SCR_GUARD;
    scr_ledger[0] = SCR_SENTINEL;
    scr_ledger[1] = ~SCR_GUARD;
    SCR_LIVE.sample = (struct scr_sample){0};
    __asm__ volatile("sync" ::: "memory");
    ((void (*)(struct scr_live *, uintptr_t, uint32_t, unsigned))SCR_RUNNER)
        (&SCR_LIVE, r->pc, origin, r->phase);

    r->s = SCR_LIVE.sample;
    r->final_word = scr_ledger[-2];
    r->consumer_copy = SCR_LIVE.early_copy;
    r->sp_after = *cbi_sp_status;
    const struct scr_sample *const s = &r->s;
    if (!s->done) {
        r->flags = SCR_BAD_EDGE;
        return;
    }

    const uint32_t stamps[] = {s->open[0], s->open[1], s->open[2], s->close[0], s->close[1], s->close[2]};
    const unsigned half = s->open[1] - s->open[0] - 1;
    if (!accu_count_phase_cycles(stamps, &r->clocks) ||
        2 * ((s->open[2] - origin) % 3) + half != r->phase)
        r->flags |= SCR_BAD_PHASE;
    if (s->edge[1] - s->edge[0] > 96 || s->open[2] - s->edge[1] < SCR_AGE ||
        s->open[2] - s->edge[0] > SCR_AGE + 128 ||
        (s->ri[0] & (RI_ENABLE | RI_BANK)) != (RI_ENABLE | RI_BANK) ||
        s->ri[1] != s->ri[0] || s->vi || s->prime != SCR_PRIME_WORD)
        r->flags |= SCR_BAD_EDGE;
    if (!cbi_halted(r->sp_after) || r->sp_before != r->sp_after)
        r->flags |= SCR_BAD_SETUP;

    if (s->marker != SCR_TAG || s->early != (r->first_store ? s->late : SCR_SENTINEL) ||
        (r->final_store ? r->consumer_copy != s->late || r->final_word == SCR_SENTINEL
                        : r->final_word != SCR_SENTINEL) ||
        scr_ledger[-3] != ~SCR_GUARD || scr_ledger[-1] != SCR_GUARD || scr_ledger[1] != ~SCR_GUARD)
        r->flags |= SCR_BAD_WORD;
    for (unsigned i = 0; i < sizeof code / sizeof *code; ++i)
        if (body[i] != code[i])
            r->flags |= SCR_BAD_CODE;
}

static bool css_timing(const struct css_row *r)
{
    /* The no-gap pair reproduces CBI1. Move the final Count sample by
       half a 30-clock SP fetch slot for each earlier instruction.
       The consumer only sees the late value after a post-MFC0 slot. */
    static const uint8_t opening[SCR_PHASES] = {119, 121, 120, 120, 120, 120};
    static const uint16_t close[3] = {429, 431, 430};
    const unsigned phase = r->phase;
    const unsigned front = r->position == CSS_FIRST_TO_COUNT ? r->gap : 0;
    unsigned consumer = 45 + (phase == 0 || phase >= 4);
    unsigned late = 60 + 2 * r->first_store;
    if (r->first_store && front) {
        consumer = front == 1 ? consumer + 2 : 47;
        late -= front >= 2 && phase >= 1 && phase <= 3;
    }
    if (r->position == CSS_COUNT_TO_USE)
        consumer = late;

    /* The first SW still costs three clocks in every gap treatment.
       One independent fetch after the final SW absorbs one clock of
       its separate four-clock cost before return. */
    const bool tail_gap = r->position == CSS_USE_TO_RETURN && r->gap;
    const unsigned final_cost = r->final_store * (tail_gap ? 3 : 4);
    const unsigned outer = close[phase % 3] - 4 + final_cost -
                           3 * !r->first_store + 30 * r->gap;
    const uint32_t stamp = r->final_store ? r->final_word : r->consumer_copy;
    return r->s.late - r->s.open[2] == opening[phase] &&
           stamp - r->s.late == consumer + 15 * front &&
           r->s.gpr - r->s.late == late + 15 * front &&
           r->clocks == outer;
}

static void css_capture(struct accu_result *result)
{
    struct css_packet *const p = &CSS_PACKET;
    p->compare[1] = C0_COMPARE();
    if (p->compare[0] != p->compare[1]) {
        p->flags |= SCR_BAD_RESTORE;
        if (result->kind != ACCU_FAULT)
            accu_exact(result, p->flags, 0);
    }
    accu_probe_capture(PROBE_ID, p, offsetof(struct css_packet, rows) + p->complete * sizeof(struct css_row));
}

static void css_run(struct accu_result *result, unsigned profile)
{
    struct accu_scope_selection selection;
    if (!accu_scope_read_selection(&selection) || selection.version != ACCU_SCOPE_CONFIG_VERSION ||
        selection.id != PROBE_ID || selection.parameter != profile || sys_reset_type() != RESET_COLD) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    struct css_packet *const p = &CSS_PACKET;
    memset(p, 0, offsetof(struct css_packet, rows));
    p->magic = CSS_MAGIC;
    p->version = 1;
    p->profile = profile;
    p->expected = CSS_ROWS;
    p->stride = sizeof(struct css_row);
    p->runner = SCR_RUNNER;
    p->ledger = SCR_LEDGER;
    if (!accu_probe_claim_rdp_sp_video(result)) {
        accu_probe_capture(PROBE_ID, p, offsetof(struct css_packet, rows));
        return;
    }
    p->compare[0] = C0_COMPARE();
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_after_cleanup(css_capture);
    if (!accu_probe_quiet_ntsc_video()) {
        p->flags = SCR_BAD_SETUP;
    } else {
        p->busy[0] = accu_refresh_devices_busy();
        if (!p->busy[0] && accu_rdp_entry_phase(&p->origin)) {
            accu_install_code((void *)SCR_RUNNER, scr_runner, SCR_RUN_BYTES);
            for (unsigned i = 0; i < CSS_ROWS; ++i) {
                const unsigned k = profile == CSS_REVERSE ? CSS_ROWS - 1 - i : i;
                const unsigned scenario = k / 4 % CSS_CASES;
                struct css_row row = {
                    .pc = k / (4 * CSS_CASES * SCR_PHASES) ? SCR_IMEM : SCR_DMEM,
                    .phase = k / (4 * CSS_CASES) % SCR_PHASES,
                    .position = scenario ? (scenario - 1) / CSS_MAX_GAP : CSS_FIRST_TO_COUNT,
                    .gap = scenario ? (scenario - 1) % CSS_MAX_GAP + 1 : 0,
                    .first_store = (k >> 1) & 1, .final_store = k & 1,
                };
                css_measure(&row, p->origin);
                p->flags |= row.flags;
                p->rows[p->complete++] = row;
            }
        } else {
            p->flags = SCR_BAD_SETUP;
        }
        p->busy[1] = accu_refresh_devices_busy();
        if (p->busy[1])
            p->flags |= SCR_BAD_SETUP;
    }
    for (unsigned i = 0; i < p->complete; ++i) {
        struct css_row *const row = &p->rows[i];
        if (!row->flags && !css_timing(row)) {
            row->flags |= CBI_BAD_TIMING;
            p->flags |= CBI_BAD_TIMING;
        }
    }
    accu_exact(result, p->flags, 0);
}
