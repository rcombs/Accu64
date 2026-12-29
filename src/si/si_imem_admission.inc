#define IFA_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.480.si_imem_admission")))

enum {
    IFA_MAGIC = 0x49464131, /* IFA1 */
};
enum {
    IFA_CACHED_LW, IFA_IMEM_LW, IFA_IMEM_SHAM,
    IFA_FINE = 15, IFA_SWEEP = IFA_FINE + 2, IFA_ROWS = 6 * IFA_SWEEP,
    IFA_VI_H_TOTAL = 2047,
    IFA_LAST_ELIGIBLE_ENTRY = 1019,
    IFA_CACHED_DISPATCH = 16, IFA_IMEM_DISPATCH = 101, IFA_SHAM_TAIL = 63,
};

struct ifa_live {
    struct dlh_live train;
    uint32_t bank_old[2], bank_now[3], store_close, tag_before, tag_after;
    uint32_t entry, use, worker, padding;
};

struct ifa_row {
    uint32_t arm, position, age, error, flags, phase;
    struct dlh_bus before, after;
    struct ifa_live live;
    uint32_t entry_age, reference_slot, expected[DLH_READS];
};

struct ifa_packet {
    uint32_t magic, version, profile, stride, count, flags, elapsed, htotal;
    uint32_t pif[2][WORDS];
    struct prb_group witness;
    struct ifa_row rows[IFA_ROWS];
};

_Static_assert(offsetof(struct ifa_live, bank_old) == IFA_BANK &&
               offsetof(struct ifa_live, entry) == IFA_ENTRY &&
               offsetof(struct ifa_live, worker) == IFA_WORKER &&
               sizeof(struct ifa_live) == IFA_LIVE_BYTES && !(IFA_LIVE_BYTES & 15) &&
               sizeof(struct ifa_packet) <= IFA_LIVE - (ACCU_SCRATCH_BASE + ACCU_PROBE_PACKET_OFFSET) &&
               IFA_LIVE + IFA_LIVE_BYTES <= IFA_CODE &&
               IFA_CODE + DLH_CODE_BYTES <= ACCU_SCRATCH_BASE + ACCU_PROBE_PACKET_OFFSET + ACCU_probe_packet_BYTES,
               "IFA1 captures must leave the hot scratch code and record intact");

extern const uint32_t ifa_image[], ifa_image_end[], ifa_dispatch[];
typedef unsigned ifa_runner(struct ifa_live *, unsigned, uint32_t, uint32_t);

static IFA_TEXT bool ifa_restore_sp(void)
{
    volatile struct pfr_sp_save *const saved = pfr_saved_sp();
    if (!saved->active)
        return true;
    volatile uint32_t *const imem = (void *)PFR_IMEM;
    for (unsigned i = 0; i < 8; ++i)
        imem[i] = saved->words[1][i];
    fence();
    for (unsigned i = 0; i < 8; ++i)
        if (imem[i] != saved->words[1][i])
            return false;
    saved->active = false;
    return true;
}

static IFA_TEXT void ifa_cleanup(void)
{
    struct accu_result refresh = {0};
    accu_refresh_fault();
    ifa_restore_sp();
    accu_refresh_cleanup(&refresh);
    accu_probe_restore_video();
}

static IFA_TEXT bool ifa_grade_slots(struct ifa_row *r, const uint32_t reference[3])
{
    const struct dlh_sample *const samples = r->live.train.sample;
    const bool cached = r->arm == IFA_CACHED_LW;
    const unsigned dispatch = cached ? IFA_CACHED_DISPATCH :
        IFA_IMEM_DISPATCH + (3 - r->phase % 3) % 3;
    const unsigned opening_half = puc_half(samples[0].open);
    r->entry_age = puc_clocks(reference, samples[0].open) + dispatch;

    /* The register-copy control measures dispatch plus a 63-clock
       entry-to-close tail (PFR1). Each IMEM dispatch lands on the
       next three-clock entry. Check the independently captured entry
       Count against that placement before grading the PIF timeline. */
    if (r->live.entry - samples[0].open[0] != (opening_half + dispatch) / 2)
        return false;
    if (r->arm == IFA_IMEM_SHAM) {
        r->expected[0] = r->entry_age + IFA_SHAM_TAIL;
        return puc_clocks(reference, samples[0].close) == (int)r->expected[0];
    }

    /* The cutoff is an observed worker-entry age from the preceding
       guard reply. A DRAM instruction can step across it by one CPU
       clock. The IMEM path advances in steps of three CPU clocks.
       Advance the nominal offer independently of the observed close. */
    const int guard = (int)r->position - DLH_SLOT_ZERO;
    const int delta = (int)r->entry_age - IFA_LAST_ELIGIBLE_ENTRY;
    if (delta <= -DLH_PERIOD || delta > 4 * DLH_PERIOD)
        return false;
    int slot = pxs_next(guard + 1 + (delta + DLH_PERIOD - 1) / DLH_PERIOD);
    if (!cached && r->reference_slot == 1)
        return true; /* This absolute IMEM return phase is still observational. */
    const int tail = cached ? 2 : 59 - (int)r->reference_slot + (r->reference_slot ? 3 : 0);
    bool matched = true;
    for (unsigned i = 0; i < DLH_READS; ++i) {
        r->expected[i] = DLH_PERIOD * (DLH_SERVICE * (i + 1) + slot - guard) + (i == 0 ? tail : 0);
        matched &= puc_clocks(reference, samples[i].close) == (int)r->expected[i];
        slot = pxs_next(slot + 1);
    }
    return matched;
}

static IFA_TEXT unsigned ifa_grade(struct ifa_row *r, const struct prb_group *w)
{
    const struct ifa_live *const t = &r->live;
    const struct dlh_live *const h = &t->train;
    if (r->error)
        return r->error == DLH_PAYLOAD_ERROR ? DLH_DATA_ERROR : DLH_ACQUIRE;
    if (h->steps >= IFA_LIMIT)
        return DLH_ACQUIRE;
    const uint32_t *const reference = dlh_reference(h, r->position - DLH_CONTROL_HISTORY);
    if (!reference)
        return DLH_ACQUIRE;

    /* The first read is from the original PFR1 entry. The warmed
       caller captures the closing triplet even for the copy sham. */
    const struct dlh_sample *const first = &h->sample[0];
    if (!puc_taps(first->open) || !puc_taps(first->close))
        return DLH_PHASE;
    const int age = puc_clocks(reference, first->open);
    const uint32_t tag = ((IFA_RETURN_PC & 0x1ffff000u) >> 4) | 0x80;
    r->phase = (2 * ((first->open[0] - w->origin) % 3) + puc_half(first->open)) % 6;
    r->reference_slot = (2 * ((reference[0] - w->origin) % 3) + puc_half(reference)) % 3;
    unsigned flags = 0;
    if (age != (int)r->age || t->entry - first->open[2] > 128 ||
        first->close[0] - t->entry > 4096 ||
        (t->tag_before & 0xffffffc0u) != tag || (t->tag_after & 0xffffffc0u) != tag ||
        (t->bank_old[1] ^ t->bank_now[2]) != DLH_RI_BANK ||
        t->bank_now[1] - t->bank_old[0] >= IFA_BANK_DEADLINE ||
        h->pause_start - t->bank_now[1] < IFA_BANK_SETTLE ||
        t->store_close - t->bank_old[0] >= IFA_BANK_DEADLINE + 48 ||
        (h->ri_before ^ h->ri_paused) != DLH_RI_ENABLE ||
        first->open[0] - t->store_close < 224 ||
        h->pause_end - h->pause_start > 10000)
        flags |= DLH_PHASE;
    if (t->use != h->payload)
        flags |= DLH_DATA_ERROR;
    const uint32_t *prior = reference;
    for (unsigned i = 0; i < DLH_READS; ++i) {
        const struct dlh_sample *const s = &h->sample[i];
        if (s->data != h->payload)
            flags |= DLH_DATA_ERROR;
        if (!puc_taps(s->open) || !puc_taps(s->close) ||
            puc_clocks(s->open, s->close) <= 0 ||
            (i && (puc_clocks(prior, s->open) < 8 || puc_clocks(prior, s->open) >= DLH_PERIOD)))
            flags |= DLH_PHASE;
        prior = s->close;
    }
    if (!(flags & DLH_PHASE) && !ifa_grade_slots(r, reference))
        flags |= DLH_PATH;
    return flags;
}

static IFA_TEXT void si_imem_admission(struct accu_result *result, unsigned profile)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_probe_save_video();
    volatile struct pfr_sp_save *const saved = pfr_saved_sp();
    saved->active = false;
    accu_on_cleanup(ifa_cleanup);
    struct ifa_packet *const p = UncachedAddr(ACCU_SCRATCH(probe_packet));
    struct ifa_live *const live = (void *)IFA_LIVE;
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(probe_packet), sizeof *p);
    memset(p, 0, sizeof *p);
    p->magic = IFA_MAGIC;
    p->version = 2;
    p->profile = profile;
    p->stride = sizeof(struct ifa_row);
    const uint32_t start = count_now();
    struct accu_result refresh = {0};
    struct accu_refresh_edge edge;
    const size_t bytes = 4 * (ifa_image_end - ifa_image);
    const size_t witness_bytes = 4 * (si_parser_bridge_end - si_parser_bridge_image);
    if (bytes > DLH_CODE_BYTES || witness_bytes > PRB_CODE_BYTES ||
        !accu_probe_quiet_ntsc_video() ||
        !accu_refresh_begin_horizontal(&refresh, IFA_VI_H_TOTAL) ||
        !accu_refresh_rising_window(&refresh, true, &edge) || !accu_refresh_resume(&refresh)) {
        p->flags = DLH_SETUP;
        goto finish;
    }
    p->htotal = *(volatile const uint32_t *)0xa440001cu;
    for (unsigned i = 0; i < WORDS; ++i)
        p->pif[0][i] = pif_ram[i];
    if (p->pif[0][WORDS - 1] & 0xff || p->htotal != IFA_VI_H_TOTAL) {
        p->flags = DLH_SETUP;
        goto finish;
    }
    accu_install_code((void *)PRB_CODE, si_parser_bridge_image, witness_bytes);
    prb_group_witness(&p->witness);
    if (p->witness.flags || p->witness.status & (SI_BUSY | SI_ERROR | SI_INTERRUPT)) {
        p->flags = DLH_SETUP;
        goto finish;
    }
    accu_install_code((void *)IFA_CODE, ifa_image, bytes);
    accu_install_code((void *)IFA_DISPATCH, ifa_dispatch, 0x80);
    pfr_install(0, 9);
    const volatile uint32_t *const imem = (void *)PFR_IMEM;
    for (unsigned i = 0; i < 8; ++i)
        saved->words[1][i] = imem[i];
    saved->active = true;

    for (unsigned i = 0; i < IFA_ROWS; ++i) {
        const unsigned cell = profile == IFA_REVERSE ? IFA_ROWS - 1 - i : i;
        struct ifa_row *const r = &p->rows[p->count++];
        r->arm = cell % 3;
        r->position = DLH_CONTROL_HISTORY + cell / (3 * IFA_SWEEP);
        const unsigned cut = cell / 3 % IFA_SWEEP;
        /* Change the dispatch opening by a CPU clock. The observed
           IMEM entry can repeat across those distinct openings.
           The blocked and later unblocked controls share position 81
           from the position-76 history. */
        const unsigned first_cut = r->arm == IFA_CACHED_LW ? 994 : 909;
        const unsigned blocked = r->arm == IFA_CACHED_LW ? 1144 : 1060;
        r->age = cut < IFA_FINE ? first_cut + cut : blocked + (cut - IFA_FINE) * 2 * DLH_PERIOD;
        dlh_bus(&r->before);
        if (!dlh_quiet(&r->before) ||
            (r->arm != IFA_CACHED_LW && !pfr_install(2, r->arm == IFA_IMEM_LW ? 9 : 8))) {
            p->flags |= r->flags = DLH_SETUP;
            break;
        }
        memset(live, 0, sizeof *live);
        live->train.payload = p->pif[0][(DLH_PIF - 0xbfc007c0u) / 4];
        live->train.origin = p->witness.origin;
        live->worker = r->arm == IFA_CACHED_LW ? IFA_CACHED : PFR_IMEM;
        const unsigned entry = r->position - DLH_CONTROL_HISTORY;
        r->error = ((ifa_runner *)IFA_CODE)(live, r->age, pxs_history[entry][0], pxs_history[entry][1]);
        r->live = *live;
        dlh_bus(&r->after);
        r->flags = ifa_grade(r, &p->witness);
        if (!dlh_quiet(&r->after) || r->before.si != r->after.si ||
            ((r->before.mi ^ r->after.mi) & MI_SI) || r->before.dram != r->after.dram ||
            r->before.mask != r->after.mask || r->before.sp_pc != r->after.sp_pc ||
            ((r->before.ri ^ r->after.ri) & ~DLH_RI_BANK)) {
            p->flags |= r->flags |= DLH_SETUP;
            break;
        }
        p->flags |= r->flags;
    }
    for (unsigned i = 0; i < WORDS; ++i) {
        p->pif[1][i] = pif_ram[i];
        if (p->pif[1][i] != p->pif[0][i])
            p->flags |= DLH_DATA_ERROR;
    }

finish:
    if (!ifa_restore_sp())
        p->flags |= DLH_SETUP;
    accu_refresh_cleanup(&refresh);
    if (refresh.kind == ACCU_DIFFERENT)
        p->flags |= DLH_SETUP;
    data_cache_hit_writeback_invalidate(live, sizeof *live);
    p->elapsed = count_now() - start;
    accu_exact(result, p->flags, 0);
    accu_probe_capture(SI_COMPLETION_OWNER, p,
                       offsetof(struct ifa_packet, rows) + p->count * sizeof(struct ifa_row));
}

#undef IFA_TEXT
