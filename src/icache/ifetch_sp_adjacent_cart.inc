enum {
    SAC_MAGIC = 0x53414331, /* SAC1 */
    SAC_FORWARD = 0x74, SAC_REVERSE = 0x78,
};
enum {
    SAC_IMEM_0, SAC_IMEM_1, SAC_IMEM_2, SAC_BRANCH, SAC_DMEM_0, SAC_DMEM_1,
};
enum {
    SAC_IMEM_CASES = 4, SAC_DMEM_CASES = 2, SAC_COUNTS = 2,
    SAC_IMEM_ARMS = SCS_COPY,
    SAC_IMEM_ROWS = SAC_IMEM_CASES * SAC_COUNTS * SCR_PHASES * SAC_IMEM_ARMS,
    SAC_ROWS = SAC_IMEM_ROWS + SAC_DMEM_CASES * SAC_COUNTS * SCR_PHASES * SCS_ARMS,
};
struct sac_row {
    struct scs_row run;
    uint32_t geometry;
    struct strobe_edge before[3], held;
    uint32_t ordinals, period[2];
};
struct sac_packet {
    uint32_t magic, version, profile, expected, complete, flags, stride;
    uint32_t runner, origin, hsync, ri, status[2], compare[2], busy[2];
    struct scs_cart_timing pi;
    struct accu_cart_identity identity;
    uint32_t cart_scored;
    struct sac_row rows[SAC_ROWS];
};
#define SAC_PACKET (*(struct sac_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof SAC_PACKET <= ACCU_probe_packet_BYTES &&
               sizeof(struct sac_row) == 184 && offsetof(struct sac_packet, rows) == 156,
               "SAC1 packet layout");

extern const uint32_t sac_body[], sac_branch[], sac_taps[], scr_ledger_capture[];

static void sac_case(struct sac_row *r, unsigned index, uint32_t cart)
{
    const bool dmem = index >= SAC_IMEM_ROWS;
    const unsigned arms = dmem ? SCS_ARMS : SAC_IMEM_ARMS;
    const unsigned local = index - (dmem ? SAC_IMEM_ROWS : 0);
    const unsigned cell = local / arms;
    *r = (struct sac_row){
        .run = {.pc = dmem ? SCR_DMEM : SCR_IMEM, .source = cart,
                .phase = cell % SCR_PHASES, .count = cell / SCR_PHASES % SAC_COUNTS ? 4 : 1,
                .arm = local % arms},
        .geometry = (dmem ? SAC_DMEM_0 : SAC_IMEM_0) + cell / (SCR_PHASES * SAC_COUNTS),
    };
}

static void sac_prepare_code(const struct sac_row *r, uint32_t code[])
{
    memcpy(code, sac_body, SCR_BODY_BYTES);
    scs_source_address(code, r->run.source);
    unsigned store;
    switch (r->geometry) {
    case SAC_IMEM_0: store = SAC_BEFORE_0_OFF; break;
    case SAC_IMEM_1: store = SAC_BEFORE_1_OFF; break;
    case SAC_IMEM_2: store = SAC_BEFORE_2_OFF; break;
    case SAC_BRANCH:
        code[SAC_BEFORE_2_OFF / 4] = sac_branch[0];
        store = SAC_BEFORE_1_OFF;
        break;
    case SAC_DMEM_0: store = SAC_AFTER_0_OFF; break;
    default: store = SAC_AFTER_1_OFF; break;
    }
    if (scs_loads(r->run.arm))
        code[SAC_LOAD_OFF / 4] = scs_slots[0];
    if (scs_stores(r->run.arm))
        code[store / 4] = scs_slots[r->run.arm == SCS_COPY ? 2 : 1];
}

static bool sac_ordered(const struct scs_row *r)
{
    const struct scr_sample *const s = &r->s;
    const uint32_t stamps[] = {s->open[2], s->late, s->seed, s->early, r->terminal, s->gpr, s->close[0]};
    for (unsigned i = 1; i < sizeof stamps / sizeof *stamps; ++i)
        if (stamps[i] - stamps[i - 1] > 2048)
            return false;
    return true;
}

static void sac_measure_body(struct sac_row *r, const uint32_t code[], uint32_t origin,
                             unsigned cart_first, uint32_t hsync, uint32_t ri)
{
    struct scs_row *const run = &r->run;
    if (!scs_stage(run, code))
        return;
    if (!strobe_edge(&r->before[0], true) ||
        !strobe_edge(&r->before[1], false) || !strobe_edge(&r->before[2], false)) {
        run->flags = SCR_BAD_EDGE;
        return;
    }

    scs_launch(run->pc, origin, run->phase);
    const bool held = strobe_edge(&r->held, false);
    if (!scs_collect_timing(run, origin, SCR_AGE))
        return;
    scs_verify(run, cart_first, code);
    if (*scr_ledger != SCR_SENTINEL)
        run->flags |= SCR_BAD_WORD;
    const struct scr_sample *const s = &run->s;
    /* The retained fit excludes the post-run edge. The earliest next
       opportunity must clear the complete closing triplet. */
    if (!held || !strobe_fit_window(s, r->before, r->held, hsync, ri, &r->ordinals, r->period) ||
        s->ri[0] != s->ri[1] || !scs_prefix_quiet(4 * ((int32_t)(r->period[0] / STROBE_Q) - 1),
                                                  s->close[2] - s->edge[0]) || !sac_ordered(run))
        run->flags |= SCR_BAD_EDGE;
}

static void sac_measure(const struct sac_packet *p, struct sac_row *r)
{
    uint32_t code[SCR_BODY_BYTES / sizeof(uint32_t)];
    sac_prepare_code(r, code);
    sac_measure_body(r, code, p->origin, p->pi.first, p->hsync, p->ri);
}

static bool sac_matched(const struct sac_row *rows, unsigned arms)
{
    uint32_t lower = 0, upper = UINT32_MAX;
    for (unsigned i = 0; i < arms; ++i) {
        const struct scr_sample *const s = &rows[i].run.s;
        if (rows[i].run.flags || s->ri[0] != rows[0].run.s.ri[0])
            return false;
        const uint32_t lo = s->open[2] - s->edge[1], hi = s->open[2] - s->edge[0];
        if (lo > lower)
            lower = lo;
        if (hi < upper)
            upper = hi;
    }
    return lower <= upper;
}

static bool sac_timing(const struct sac_row *r, bool cart_scored, unsigned load_extra,
                       struct accu_result *result)
{
    static const uint8_t entry[] = {44, 46, 45, 45, 45, 45};
    static const uint8_t phase_bias[] = {0, 2, 1};
    const struct scs_row *const run = &r->run;
    const struct scr_sample *const s = &run->s;
    const bool load = scs_loads(run->arm), store = scs_stores(run->arm);
    if (result)
        accu_timing_check(result, s->late - s->open[2], entry[run->phase], entry[run->phase]);
    bool match = s->late - s->open[2] == entry[run->phase];
    if (load && !cart_scored)
        return match;

    /* Original NTSC console, with fetches from halted SP memory.
       The delay-slot branch skips one 30-clock SP fetch per trip.
       Only an immediately preceding SW adds another three clocks
       beyond the individual costs of 213 for PI LW and 3 for SW. */
    const unsigned skipped = r->geometry == SAC_BRANCH ? 30 : 0;
    const bool adjacent_sw_first = r->geometry == SAC_IMEM_0 || r->geometry == SAC_BRANCH;
    const unsigned excess = (213 + load_extra) * load + 3 * store + 3 * (load && store && adjacent_sw_first);
    const unsigned trip = 390 - skipped + excess;
    const unsigned before = 240 + (run->count - 1) * trip;
    const unsigned after = before + 240 - skipped + excess;
    /* Count advances every two CPU clocks. Quantize both boundaries
       from entry so the final trip inherits the correct Count half. */
    const unsigned high = run->phase == 0 || run->phase >= 4;
    const uint32_t measured[] = {run->clocks, s->seed - s->late, s->early - s->late,
                                 run->terminal - s->early, s->gpr - run->terminal, s->close[0] - s->gpr};
    const uint32_t expected[] = {512 + run->count * trip + phase_bias[run->phase % 3],
                                 (before + high) / 2, (after + high) / 2, 75, 90,
                                 1 + (high ^ ((run->count * excess) & 1))};
    for (unsigned i = 0; i < sizeof measured / sizeof *measured; ++i) {
        if (result)
            accu_timing_check(result, measured[i], expected[i], expected[i]);
        match &= measured[i] == expected[i];
    }
    return match;
}

static void sac_restore(void)
{
    scs_restore_pi(&SAC_PACKET.pi);
    accu_probe_restore_rdp_sp_video();
}

static void sac_capture(struct accu_result *result)
{
    struct sac_packet *const p = &SAC_PACKET;
    p->status[1] = C0_STATUS();
    p->compare[1] = C0_COMPARE();
    const bool pi_restored = scs_check_pi_restore(&p->pi);
    if (p->status[1] != p->status[0] || p->compare[1] != p->compare[0] || !pi_restored)
        p->flags |= SCR_BAD_RESTORE;
    if (p->flags && result->kind != ACCU_FAULT)
        accu_exact(result, p->flags, 0);
    accu_probe_capture(PROBE_ID, p, offsetof(struct sac_packet, rows) + p->complete * sizeof *p->rows);
}

static void sac_run(struct accu_result *result, unsigned profile)
{
    struct accu_scope_selection selection;
    if (!accu_scope_read_selection(&selection) || selection.version != ACCU_SCOPE_CONFIG_VERSION ||
        selection.id != PROBE_ID || selection.parameter != profile || sys_reset_type() != RESET_COLD) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    struct sac_packet *const p = &SAC_PACKET;
    memset(p, 0, offsetof(struct sac_packet, rows));
    p->magic = SAC_MAGIC;
    p->version = 1;
    p->profile = profile;
    p->expected = SAC_ROWS;
    p->stride = sizeof *p->rows;
    p->runner = SCR_RUNNER;
    p->pi.page = SCS_PI_PAGE;
    p->status[0] = C0_STATUS();
    p->compare[0] = C0_COMPARE();
    accu_after_cleanup(sac_capture);
    if (!accu_probe_claim_rdp_sp_video(result)) {
        p->flags = SCR_BAD_SETUP;
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_on_cleanup(sac_restore);
    if (!accu_probe_quiet_ntsc_video() || !scs_prepare_cart(&p->pi) ||
        (p->busy[0] = accu_refresh_devices_busy()) || !accu_rdp_entry_phase(&p->origin)) {
        p->flags = SCR_BAD_SETUP;
        return;
    }
    p->hsync = refresh_read(0xa440001cu);
    p->ri = refresh_read(0xa4700010u);
    if (p->hsync != REFRESH_NTSC_TOTAL || !(p->ri & RI_ENABLE)) {
        p->flags = SCR_BAD_SETUP;
        return;
    }
    p->identity = *accu_boot_cart_identity();
    p->cart_scored = scs_known_cart(p->identity);
    accu_install_code((void *)SCR_RUNNER, scr_runner, SCR_RUN_BYTES);
    accu_install_code((void *)(SCR_RUNNER + (scr_ledger_capture - scr_runner) * sizeof(uint32_t)),
                      sac_taps, 2 * sizeof *sac_taps);
    for (unsigned i = 0; i < SAC_ROWS; ++i) {
        struct sac_row *const r = &p->rows[p->complete++];
        sac_case(r, profile == SAC_REVERSE ? SAC_ROWS - 1 - i : i, p->pi.cart);
        sac_measure(p, r);
        p->flags |= r->run.flags;
    }
    for (unsigned i = 0; i < p->complete;) {
        const unsigned arms = p->rows[i].run.pc == SCR_DMEM ? SCS_ARMS : SAC_IMEM_ARMS;
        if (!sac_matched(p->rows + i, arms))
            p->flags |= SCR_BAD_MATCH;
        i += arms;
    }
    for (unsigned i = 0; i < p->complete; ++i) {
        struct sac_row *const r = &p->rows[i];
        if (!r->run.flags && !sac_timing(r, p->cart_scored, 0, NULL)) {
            r->run.flags |= CBI_BAD_TIMING;
            p->flags |= CBI_BAD_TIMING;
        }
    }
    p->busy[1] = accu_refresh_devices_busy();
    if (p->busy[1])
        p->flags |= SCR_BAD_SETUP;
    accu_exact(result, p->flags, 0);
}
