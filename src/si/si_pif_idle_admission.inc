#define PUI_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.482.si_pif_idle_admission")))
#define PUI_DATA __attribute__((section(".rodata.accu64.after_scopes.final.482.si_pif_idle_admission")))

enum {
    PUI_MAGIC = 0x50554931, /* PUI1 */
    PUI_LANES = 4, PUI_ROWS = 2 * PUI_LANES, PUI_IDLE_AT = 1792,
    PUI_GUARD_WORDS = 30, PUI_UPLOAD_WORDS = 64,
    PUI_INCOMPLETE = 0x100,
};

/* The 28 bits immediately before each eligible guard. These three
   suffixes lie inside an exchange. Position 76 uses the PXS1 pair. */
static const uint32_t pui_exchange[PUI_LANES - 1] PUI_DATA = {0x250204a, 0x4a04094, 0x9408128};

struct pui_suffix {
    uint32_t target[2], period_q8, start, previous, history, steps, breaks;
    uint32_t hits, last_phase, compact_double, padding;
    struct puc_recovery recovery;
};

struct pui_trace {
    struct puc_trace timed;
    struct pui_suffix suffix;
};

struct pui_row {
    uint32_t position, clear, horizontal, flags, fault;
    uint32_t upload_mask, candidate, read_shift, recovered;
    struct refresh_pause post;
    uint32_t post_ri, projected[3], following[2];
    struct puc_row puc;
    struct pui_suffix suffix;
};

struct pui_packet {
    uint32_t magic, version, profile, stride, count, flags, elapsed;
    uint32_t ri_before, ri_after, store_pc, read_pc;
    struct pui_row row[PUI_ROWS];
};

extern const uint32_t puc_guard[], pui_guard_patch[];

_Static_assert(sizeof(struct pui_trace) == PUI_TRACE_BYTES &&
               offsetof(struct pui_trace, suffix.target) == PUI_TARGET &&
               offsetof(struct pui_trace, suffix.breaks) == PUI_BREAKS &&
               offsetof(struct pui_trace, suffix.recovery) == PUI_RECOVERY &&
               sizeof(struct pui_row) == 632 && sizeof(struct pui_packet) <= ACCU_probe_packet_BYTES &&
               PUC_CODE + PUC_CODE_BYTES + PUI_TRACE_BYTES <= PUI_CODE &&
               PUI_CODE + 0x700 <= ACCU_SCRATCH_BASE + ACCU_probe_packet_OFFSET,
               "PUI1 copied helpers and trace do not overlap");

static PUI_TEXT bool pui_project(struct pui_row *row)
{
    const unsigned period = row->clear ? PUC_COMPACT_LINE : 2979;
    const unsigned bank_lines = row->clear ? PUC_COMPACT_LINES : 4;
    const struct puc_trace *const t = &row->puc.trace;
    /* Use the independent post-visit bracket to avoid extrapolating
       through the long history search. Over at most 24 lines the
       parked NTSC cadence fits within four Count of its Q8 projection. */
    const uint32_t end = row->post.lower + (row->post.upper - row->post.lower) / 2;
    const unsigned lines = (end - t->reference[0] + (PUI_GUARD_MIN + PUI_GUARD_MAX) / 2 + period / 2) / period;
    if (lines <= bank_lines + 1 || lines > 24)
        return false;
    const unsigned until_post = lines - (bank_lines + 1);
    const unsigned near = until_post * row->suffix.period_q8;
    const unsigned far = lines * row->suffix.period_q8;
    row->following[0] = row->post.lower - (near + 255) / 256 - 4;
    row->following[1] = row->post.upper - near / 256 + 4;
    row->projected[0] = row->post.lower - (far + 255) / 256 - 4;
    row->projected[1] = row->post.upper - far / 256 + 4;
    row->projected[2] = row->post_ri;
    if (row->clear)
        return (int32_t)(row->following[0] - t->read_close[2]) >= PUC_COMPACT_END_MARGIN;
    return (int32_t)(row->following[0] - t->read_open[2]) > 0 &&
           (int32_t)(t->read_close[0] - row->following[1]) > 0;
}

static PUI_TEXT bool pui_post_bank(struct pui_row *row)
{
    const uintptr_t refresh = 0xa4700010u;
    const uint32_t start = count_now();
    uint32_t previous = refresh_read(refresh), lower = start;
    /* Only observe the rising edge. No refresh reprogramming or
       quiet-write aperture is needed after the whole recovery train. */
    while (count_now() - start < 4 * PUC_COMPACT_LINE) {
        const uint32_t before = count_now();
        const uint32_t state = refresh_read(refresh);
        const uint32_t after = count_now();
        if (!(state & SIR_RI_ENABLE))
            return false;
        if ((state & SIR_RI_BANK) && !(previous & SIR_RI_BANK)) {
            row->post = (struct refresh_pause){lower, after, before, after};
            row->post_ri = state;
            return true;
        }
        lower = before;
        previous = state;
    }
    return false;
}

static PUI_TEXT unsigned pui_grade(struct pui_row *row)
{
    const struct puc_trace *const t = &row->puc.trace;
    unsigned flags = 0;
    row->upload_mask = puc_wr_admission(t);
    if (!row->upload_mask)
        flags |= OWNER_TIMING;
    /* VR4300 UM §6.3.3: the exact gate retains both Count halves.
       Count 30 foreground words for the guard and 64 for WR64B.
       Deferral runs background words, so it must not be subtracted. */
    const int nominal = puc_clocks(t->reference, t->read_open) + 2 * PUC_IDLE_1792_NOMINAL;
    row->candidate = row->position + nominal / (2 * PUC_EPOCH) - PUI_GUARD_WORDS - PUI_UPLOAD_WORDS;
    const int shift = puc_word_deferral(puc_clocks(t->reference, t->read_close) - nominal);
    row->read_shift = shift;
    if (shift < 0 || nominal % (2 * PUC_EPOCH) || puc_clocks(t->open, t->close) != 9)
        flags |= OWNER_TIMING;
    row->recovered = PUI_READS;
    return flags | puc_recovery_flags(t->read_close, &row->suffix.recovery);
}

static PUI_TEXT void pui_measure(struct pui_row *row)
{
    volatile struct si_scratch *const work = uncached_scratch();
    struct pui_trace *const live = (void *)ACCU_SCRATCH(si_upload_trace);
    struct puc_row *const r = &row->puc;
    const uint32_t inherited_error = si[SI_STATUS] & SI_ERROR;
    if (!upload_packet()) {
        row->flags = OWNER_SETUP;
        return;
    }
    si[SI_DRAM] = physical(work->packet);
    fence();
    memset(live, 0, sizeof *live);
    const unsigned position = row->position;
    live->suffix.target[0] = position == 76 ? pxs_history[1][0] : pui_exchange[position - 44];
    live->suffix.target[1] = position == 76 ? pxs_history[1][1] : live->suffix.target[0];
    /* NTSC line cadence in 1/256 Count. Used for selection only. */
    live->suffix.period_q8 = row->clear ? 1009658 : 762667;
    r->gap = PUC_SETTLED;
    r->phase = PUC_EPOCH / 2;
    r->arm = PUC_IDLE_1792;
    const unsigned schedule = (PUC_BANK_DWELL << PUC_BANK_DWELL_SHIFT) | r->phase;
    row->fault = ((puc_runner *)PUC_CODE)(&live->timed, r->gap, schedule, PUI_IDLE_AT);
    r->trace = live->timed;
    row->suffix = live->suffix;
    if (row->fault) {
        row->flags = row->fault == PUI_MISSING ? PUI_INCOMPLETE : OWNER_DIRECT;
        return;
    }
    acknowledge();
    r->ack_status = si[SI_STATUS];
    r->ack_mi = *mi_irq;
    const bool bank = pui_post_bank(row);
    for (unsigned i = 0; i < WORDS; ++i) {
        const uint32_t actual = pif_ram[i];
        if (i == 1)
            r->word = actual;
        if (i == 2)
            r->neighbor = actual;
        if (actual != work->packet[i])
            row->flags |= OWNER_WORDS;
    }
    r->settled_status = si[SI_STATUS];
    r->settled_mi = *mi_irq;
    const unsigned mask = row->suffix.history & 0xfffffff;
    if (row->suffix.steps < 28 || row->suffix.steps >= PUI_LIMIT ||
        (mask != row->suffix.target[0] && mask != row->suffix.target[1]))
        row->flags |= OWNER_SETUP;
    if (!bank || !pui_project(row) ||
        !puc_bank_ok(&r->trace, row->clear, row->projected[0], row->projected[1], row->post_ri, true))
        row->flags |= PUI_INCOMPLETE;
    row->flags |= puc_check(r, inherited_error) | pui_grade(row);
    if (!row->flags && row->clear)
        row->suffix.compact_double = puc_read_double_deferral(&r->trace, &row->suffix.recovery);
}

static PUI_TEXT void si_pif_idle_admission(struct accu_result *result, unsigned profile)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!claim_si(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_probe_save_video();
    accu_on_cleanup(release_si_and_restore_video);
    struct pui_packet *const p = UncachedAddr(ACCU_SCRATCH(probe_packet));
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(probe_packet), sizeof *p);
    memset(p, 0, sizeof *p);
    p->magic = PUI_MAGIC;
    p->version = 3;
    p->profile = profile;
    p->stride = sizeof p->row[0];
    p->ri_before = refresh_read(0xa4700010u);
    p->store_pc = PUC_CODE + 4 * (puc_store - puc_image);
    p->read_pc = PUC_CODE + 4 * (puc_read - puc_image);
    const uint32_t start = count_now();
    const size_t helper = 4 * (pui_end - pui_image);
    struct puc_header installed;
    if (helper > 0x700 || !accu_probe_quiet_ntsc_video() || !puc_install(&installed, profile, PUI_ROWS)) {
        p->flags = OWNER_SETUP;
        goto finish;
    }
    accu_install_code((void *)PUI_CODE, pui_image, helper);
    accu_install_code((void *)(PUC_CODE + 4 * (puc_guard - puc_image)), pui_guard_patch, 8);
    accu_install_code((void *)(PUC_CODE + 4 * (puc_read_exit - puc_image)), pui_recovery_patch, 4);
    for (unsigned i = 0; i < PUI_ROWS; ++i) {
        const unsigned cell = profile == PUI_REVERSE ? PUI_ROWS - 1 - i : i;
        struct pui_row *const row = &p->row[p->count++];
        row->position = cell / 2 < 3 ? 44 + cell / 2 : 76;
        row->clear = cell & 1;
        const unsigned total = row->clear ? SOW_GUARD_TOTAL : REFRESH_NTSC_TOTAL;
        struct refresh_vi_horizontal saved;
        refresh_vi_match_ntsc(&saved, total);
        const uint32_t changed = refresh_count();
        while (refresh_count() - changed < TICKS_FROM_US(180)) {}
        row->horizontal = refresh_read(0xa440001cu);
        if (row->horizontal == total && !refresh_read(0xa4400000u) &&
            refresh_read(0xa4400020u) == (total << 16 | total))
            pui_measure(row);
        else
            row->flags = OWNER_SETUP;
        refresh_vi_restore_horizontal(&saved);
        p->flags |= row->flags;
    }
    p->flags |= puc_restore();
finish:
    p->ri_after = refresh_read(0xa4700010u);
    p->elapsed = count_now() - start;
    if ((p->ri_before ^ p->ri_after) & ~SIR_RI_BANK)
        p->flags |= OWNER_SETUP;
    if (p->flags == PUI_INCOMPLETE)
        accu_observe(result, PUI_INCOMPLETE);
    else
        accu_exact(result, p->flags, 0);
    accu_probe_capture(SI_COMPLETION_OWNER, p, offsetof(struct pui_packet, row) + p->count * p->stride);
}

#undef PUI_TEXT
#undef PUI_DATA
