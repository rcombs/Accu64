enum {
    SFI_MAGIC = 0x53464931, /* SFI1 */
    SFI_FORWARD = 0x5c, SFI_REVERSE = 0x60,
    SFI_FOCUS_FORWARD = 0x64, SFI_FOCUS_REVERSE = 0x68,
    SFI_DMEM = SCS_DEST, SFI_IMEM = SCS_DEST + 0x1000, SFI_QUIET_AGE = 48,
};
static const uint8_t sfi_slots[] = {8, 162, 163, 164, 165, 166, 167, 168, 171};
enum {
    SFI_SLOTS = sizeof sfi_slots, SFI_ARMS = 1 + 2 * SFI_SLOTS,
    SFI_CROSSING_VISITS = LOCAL_STEPS * SFI_ARMS, SFI_VISITS = SFI_CROSSING_VISITS + 2 * SFI_ARMS,
    SFI_FOCUS_SLOT = 166, SFI_FOCUS_STEPS = 8,
    SFI_FOCUS_ROUNDS = 11, SFI_FOCUS_ARMS = 3,
    SFI_FOCUS_CROSSING = SFI_FOCUS_ROUNDS * SFI_FOCUS_STEPS * SFI_FOCUS_ARMS,
    SFI_FOCUS_VISITS = SFI_FOCUS_CROSSING + 2 * SFI_FOCUS_ARMS,
    SFI_PERIOD = ((REFRESH_NTSC_TOTAL + 1) * 963 + 500) / 1000,
};

struct sfi_visit {
    struct scr_sample s;
    struct strobe_edge after;
    uint32_t flags, lead, age, dest, slot, terminal, clocks, line;
    int32_t edge_lo, edge_hi;
    uint32_t words[2][3];
};
struct sfi_packet {
    uint32_t magic, version, profile, flags, elapsed, visits, markers, origin, fit_base, ri, period;
    uint32_t status[2], compare[2], horizontal_before[2], horizontal_after[2], vi, v_start;
    struct sfi_visit rows[SFI_VISITS];
    struct dsr_clock_marker shot[LOCAL_MARKERS];
};

#define SFI_PACKET (*(struct sfi_packet *)ACCU_SCRATCH(probe_packet))

extern const uint32_t sfi_body[];

_Static_assert(SFI_IMEM + 8 < SCR_IMEM && SCR_IMEM + 4 * SFI_WORDS <= 0xa4002000 &&
               SFI_DMEM + 8 < SCR_LEDGER && SFI_TERMINAL_SLOT > 171 &&
               SFI_FOCUS_VISITS <= SFI_VISITS &&
               sizeof SFI_PACKET + sizeof(struct local_fit) <= ACCU_probe_packet_BYTES &&
               sizeof(struct sfi_visit) == 148 && offsetof(struct sfi_packet, rows) == 84,
               "SFI1 disjoint code, destinations, ledger and packet");

static volatile uint32_t *const sfi_memory[2] = {
    (void *)(SFI_DMEM - 4), (void *)(SFI_IMEM - 4),
};

static uint32_t sfi_code(const struct sfi_visit *r, unsigned word)
{
    return r->slot && word == r->slot ? scs_slots[1] : sfi_body[word];
}

static void sfi_measure(struct sfi_visit *r, uint32_t origin, uint32_t ri)
{
    volatile uint32_t *const imem = (void *)SCR_IMEM;
    local_patch(r->lead, r->age);
    for (unsigned i = 0; i < SFI_WORDS; ++i)
        imem[i] = sfi_code(r, i);
    for (unsigned bank = 0; bank < 2; ++bank)
        for (unsigned i = 0; i < 3; ++i)
            sfi_memory[bank][i] = scs_word(3 * bank + i);
    *(volatile uint32_t *)UncachedAddr((void *)SCR_PRIME) = SCR_PRIME_WORD;
    scr_ledger[0] = SCR_SENTINEL;
    SCR_LIVE.sample = (struct scr_sample){.seed = r->dest};
    __asm__ volatile("sync" ::: "memory");
    const uint32_t cause = C0_CAUSE(), mi = refresh_read(0xa4300008u);
    const uint32_t sp = *cbi_sp_status, pi = *PI_STATUS;
    if (!cbi_halted(sp) || (pi & 15)) {
        r->flags = SCR_BAD_SETUP;
        return;
    }

    scs_launch(SCR_IMEM, origin, 0);
    const bool edge = strobe_edge(&r->after, false);
    r->s = SCR_LIVE.sample;
    r->terminal = SCR_LIVE.early_copy;
    const struct scr_sample *const s = &r->s;
    if (!s->done || !edge || r->after.hi - r->after.lo > 112 || ((r->after.value ^ ri) & ~RI_BANK)) {
        r->flags = SCR_BAD_EDGE;
        return;
    }
    const uint32_t stamps[] = {s->open[0], s->open[1], s->open[2], s->close[0], s->close[1], s->close[2]};
    const unsigned half = s->open[1] - s->open[0] - 1;
    if (!accu_count_phase_cycles(stamps, &r->clocks) ||
        2 * ((s->open[2] - origin) % 3) + half != r->lead % SCR_PHASES)
        r->flags |= SCR_BAD_PHASE;
    if (s->edge[1] - s->edge[0] > 96 || s->open[2] - s->edge[1] < r->age ||
        s->open[2] - s->edge[0] > r->age + LOCAL_BLOCK * 2 + 128 ||
        (s->ri[0] & (RI_ENABLE | RI_BANK)) != (RI_ENABLE | RI_BANK) ||
        ((s->ri[1] ^ s->ri[0]) & ~RI_BANK) || s->vi || s->prime != SCR_PRIME_WORD)
        r->flags |= SCR_BAD_EDGE;
    if (sp != *cbi_sp_status || pi != *PI_STATUS ||
        ((C0_CAUSE() ^ cause) & ~0x400u) || ((refresh_read(0xa4300008u) ^ mi) & ~8u))
        r->flags |= STROBE_CONTEXT_BAD;

    for (unsigned bank = 0; bank < 2; ++bank)
        for (unsigned i = 0; i < 3; ++i) {
            const uint32_t address = (bank ? SFI_IMEM : SFI_DMEM) - 4 + 4 * i;
            const uint32_t expected = r->slot && address == r->dest ? SCR_PRIME_WORD : scs_word(3 * bank + i);
            r->words[bank][i] = sfi_memory[bank][i];
            if (r->words[bank][i] != expected)
                r->flags |= SCR_BAD_WORD;
        }
    if (s->marker != SCR_TAG || s->early != SCR_SENTINEL)
        r->flags |= SCR_BAD_WORD;
    for (unsigned i = 0; i < SFI_WORDS; ++i)
        if (imem[i] != sfi_code(r, i))
            r->flags |= SCR_BAD_CODE;
}

static bool sfi_project(struct local_bound *edge, const struct local_fit *fit,
                        const struct sfi_visit *r, const struct sfi_packet *p, unsigned line)
{
    *edge = local_project(fit, line);
    if (edge->lo == INT32_MIN || edge->hi == INT32_MAX || edge->lo > edge->hi)
        return false;
    const struct scr_sample *const s = &r->s;
    const int32_t opening = 4 * (int32_t)(s->open[2] - p->fit_base) +
                            2 * (int32_t)(s->open[1] - s->open[0] - 1u);
    const int32_t shift = (int32_t)(4 * line * p->period) - opening;
    edge->lo += shift;
    edge->hi += shift;
    return true;
}

static bool sfi_fit(struct sfi_packet *p, unsigned visits)
{
    struct local_fit *const fit = (void *)(p + 1);
    p->fit_base = p->rows[0].s.edge[1];
    struct local_clock_cursor c = {.base = p->fit_base, .prior = p->fit_base, .period = p->period};
    for (unsigned i = 0; i < visits; ++i) {
        struct sfi_visit *const r = &p->rows[i];
        if (!local_label(r->s.edge[1], &c.prior, &c.line, c.period))
            return false;
        r->line = c.line + 1;
        if (!local_label(r->after.hi, &c.prior, &c.line, c.period) ||
            !local_label_markers(fit, &c, p->shot, (i + 1) * LOCAL_MARKERS / visits))
            return false;
    }
    if (!local_fit_training(fit))
        return false;

    for (unsigned i = 0; i < visits; ++i) {
        struct sfi_visit *const r = &p->rows[i];
        const struct scr_sample *const s = &r->s;
        struct local_bound before, edge;
        if (!sfi_project(&before, fit, r, p, r->line - 1) || !sfi_project(&edge, fit, r, p, r->line))
            return false;
        r->edge_lo = edge.lo;
        r->edge_hi = edge.hi;

        /* VR4300 UM §6.3.3 defines two PClocks per Count. The quiet
           SFI1 cuts retain SCS1's 30 PClocks per fetch and three-clock
           DMEM store cost. A store to the issuing IMEM bank takes
           nine extra clocks on the original console. */
        const unsigned phase = r->lead % SCR_PHASES;
        const unsigned high = phase == 0 || phase >= 4;
        const unsigned nominal_store = r->slot ? (r->dest == SFI_IMEM ? 9 : 3) : 0;
        const int32_t terminal = 4 * (int32_t)(r->terminal - s->open[2]);
        const int32_t landing = 4 * (int32_t)(s->late - s->open[2]);
        const bool quiet = r->age == SFI_QUIET_AGE;
        if (before.hi >= -8 || (quiet ? edge.lo <= 2 * (int32_t)r->clocks + 8
                                     : edge.lo <= landing + 8 || edge.hi >= terminal - 8 ||
                                       edge.lo + 4 * (SFI_PERIOD - 16) <= 2 * (int32_t)r->clocks + 8))
            r->flags |= LOCAL_BAD_FIT;
        const uint32_t padding_age = 2 * (s->gpr - s->open[2]);
        const uint32_t expected_padding = r->clocks - 3 + (s->open[1] - s->open[0] - 1);
        if (s->late - s->open[2] != (high ? 44u : 45u) || s->gpr - r->terminal != 150 ||
            expected_padding - padding_age > 1)
            r->flags |= CBI_BAD_TIMING;
        if (quiet && (r->clocks != 392 + 30 * SFI_TERMINAL_SLOT + nominal_store ||
                      r->terminal - s->late != 15 * SFI_TERMINAL_SLOT + (nominal_store + high) / 2 ||
                      s->close[0] - s->gpr != 1u + (high ^ (nominal_store & 1u))))
            r->flags |= CBI_BAD_TIMING;
        p->flags |= r->flags;
    }
    return true;
}

static void sfi_capture(struct accu_result *result)
{
    struct sfi_packet *const p = &SFI_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    p->status[1] = C0_STATUS();
    p->compare[1] = C0_COMPARE();
    p->horizontal_after[0] = refresh_read(0xa440001cu);
    p->horizontal_after[1] = refresh_read(0xa4400020u);
    if (p->status[0] != p->status[1] || p->compare[0] != p->compare[1] ||
        memcmp(p->horizontal_before, p->horizontal_after, sizeof p->horizontal_before))
        p->flags |= SCR_BAD_RESTORE;
    if (p->flags && result->kind != ACCU_FAULT)
        accu_exact_scored(result, p->flags, CBI_BAD_TIMING);
    accu_probe_capture(PROBE_ID, p, sizeof *p);
}

static void sfi_plan(struct sfi_visit *r, unsigned index, bool focused)
{
    if (focused) {
        const bool quiet = index >= SFI_FOCUS_CROSSING;
        const unsigned arm = index % SFI_FOCUS_ARMS;
        const unsigned block = index / SFI_FOCUS_ARMS;
        /* Rotate the leads each round relative to the interleaved markers. */
        const unsigned step = quiet ? block - SFI_FOCUS_CROSSING / SFI_FOCUS_ARMS :
            (block + block / SFI_FOCUS_STEPS) % SFI_FOCUS_STEPS;
        r->lead = SCR_STROBE_STEP * step;
        r->age = quiet ? SFI_QUIET_AGE : SCR_AGE;
        r->dest = (quiet ? arm == 2 : arm != 1) ? SFI_IMEM : SFI_DMEM;
        r->slot = quiet && arm == 0 ? 0 : SFI_FOCUS_SLOT;
        return;
    }
    const bool quiet = index >= SFI_CROSSING_VISITS;
    const unsigned treatment = index % SFI_ARMS;
    r->lead = SCR_STROBE_STEP * ((quiet ? index - SFI_CROSSING_VISITS : index) / SFI_ARMS);
    r->age = quiet ? SFI_QUIET_AGE : SCR_AGE;
    r->dest = treatment > SFI_SLOTS ? SFI_IMEM : SFI_DMEM;
    r->slot = treatment ? sfi_slots[(treatment - 1) % SFI_SLOTS] : 0;
}

static void sfi_run(struct accu_result *result, unsigned profile)
{
    struct accu_scope_selection selection;
    if (!accu_scope_read_selection(&selection) || selection.version != ACCU_SCOPE_CONFIG_VERSION ||
        selection.id != PROBE_ID || selection.parameter != profile || sys_reset_type() != RESET_COLD) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }

    const bool focused = profile == SFI_FOCUS_FORWARD || profile == SFI_FOCUS_REVERSE;
    const bool reverse = profile == SFI_REVERSE || profile == SFI_FOCUS_REVERSE;
    const unsigned visits = focused ? SFI_FOCUS_VISITS : SFI_VISITS;
    struct sfi_packet *const p = &SFI_PACKET;
    accu_probe_clear_buffers(p, sizeof *p);
    p->magic = SFI_MAGIC;
    p->version = focused ? 2 : 1;
    p->profile = profile;
    p->elapsed = TICKS_READ();
    p->period = SFI_PERIOD;
    p->status[0] = C0_STATUS();
    p->compare[0] = C0_COMPARE();
    p->horizontal_before[0] = refresh_read(0xa440001cu);
    p->horizontal_before[1] = refresh_read(0xa4400020u);
    accu_after_cleanup(sfi_capture);
    if (!accu_probe_claim_rdp_sp_video(result)) {
        p->flags = SCR_BAD_SETUP;
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!accu_probe_quiet_ntsc_video() || accu_refresh_devices_busy())
        goto bad_setup;
    p->vi = refresh_read(0xa4400000u);
    p->v_start = refresh_read(0xa4400028u);
    if (p->vi || p->v_start != 0x03ff0000u || refresh_read(0xa4400024u))
        goto bad_setup;
    struct refresh_vi_horizontal saved;
    refresh_vi_match_ntsc(&saved, REFRESH_NTSC_TOTAL);
    const uint32_t changed = TICKS_READ();
    while (TICKS_READ() - changed < TICKS_FROM_US(400)) {}
    p->ri = refresh_read(0xa4700010u);
    if (!(p->ri & RI_ENABLE) || refresh_read(0xa440001cu) != REFRESH_NTSC_TOTAL ||
        refresh_read(0xa4400020u) != (REFRESH_NTSC_TOTAL << 16 | REFRESH_NTSC_TOTAL) ||
        !accu_rdp_entry_phase(&p->origin))
        goto bad_setup;

    refresh_write(RBH_PRIME, SCR_PRIME_WORD);
    accu_install_code(LOCAL_CODE, ros_sampler, RCD_BYTES);
    accu_install_code((void *)SCR_RUNNER, scr_runner, SCR_RUN_BYTES);
    for (unsigned i = 0; i < visits; ++i) {
        const unsigned index = reverse ? visits - 1 - i : i;
        struct sfi_visit *const r = &p->rows[p->visits++];
        sfi_plan(r, index, focused);
        sfi_measure(r, p->origin, p->ri);
        p->flags |= r->flags;
        if (r->flags)
            break;
        const unsigned end = (i + 1) * LOCAL_MARKERS / visits;
        while (p->markers < end) {
            const unsigned marker = p->markers++;
            if (!local_mark(&p->shot[marker], marker, p->origin, p->period, p->ri)) {
                p->flags |= LOCAL_BAD_MARKER;
                break;
            }
        }
        if (p->flags)
            break;
    }
    if (!p->flags && !sfi_fit(p, visits))
        p->flags |= LOCAL_BAD_FIT;
    if (!accu_refresh_devices_busy()) {
        accu_exact_scored(result, p->flags, CBI_BAD_TIMING);
        return;
    }

bad_setup:
    p->flags |= SCR_BAD_SETUP;
    accu_exact_scored(result, p->flags, CBI_BAD_TIMING);
}
