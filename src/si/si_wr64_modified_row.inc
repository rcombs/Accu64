/* Qualify a physical row write while the SI source and dependent
   primer stay fixed. A second-bank store is the negative control. */
enum {
    WRM_MAGIC = 0x57524d31, /* WRM1 */
    WRM_CLEAN = 0, WRM_DIRTY, WRM_REMOTE,
    WRM_FIRST = 29, WRM_LAST = 42,
    WRM_GROUP_ROWS = 2 + 4 * (WRM_LAST - WRM_FIRST + 1),
    ACCU_si_modified_other_OFFSET = (WRM_OTHER & 0x007fffff) - (ACCU_SCRATCH_BASE & 0x007fffff),
    ACCU_si_modified_other_BYTES = sizeof(uint32_t),
};
ACCU_SCRATCH_CHECK(si_modified_other, sizeof(uint32_t), 4);
ACCU_SCRATCH_BEFORE(si_modified_other, si_scratch);
_Static_assert(((WRM_OTHER ^ (ACCU_SCRATCH_BASE + ACCU_si_first_beat_primer_OFFSET)) & 0x100000) != 0,
               "WRM1 control uses the other bank");
_Static_assert(3 * WRB_AGES * WRM_GROUP_ROWS <= (unsigned)WRF_ROWS, "WRM1 report capacity");

extern const uint32_t wrm_lead[], wrm_stub[], wrm_stub_end[], wrm_target[], wrm_write[];
extern const uint32_t wrm_remote[], wrm_clean[];

static inline unsigned wrm_rows(unsigned profile)
{
    return WRB_AGES * (profile == WRM_COMPACT ? 2 : 3) * WRM_GROUP_ROWS;
}

static WRB_TEXT volatile struct wrf_row *wrm_visit(volatile struct wrf_report *p,
        volatile struct si_scratch *work, unsigned bank, unsigned arm, int age,
        unsigned kind, int opening, const uint32_t *image)
{
    volatile struct wrf_row *const r = wrb_visit(p, work, bank, arm, age, kind, opening, image);
    volatile uint32_t *const local = (volatile uint32_t *)UncachedAddr(ACCU_SCRATCH(si_first_beat_primer)) + 2;
    volatile uint32_t *const remote = UncachedAddr(ACCU_SCRATCH(si_modified_other));
    if (*local != (arm == WRM_DIRTY ? WRM_NEW_WORD : WRM_OLD_WORD) ||
        *remote != (arm == WRM_REMOTE ? WRM_NEW_WORD : WRM_OLD_WORD))
        wrh_check(p, r, WRF_WORD_BAD);
    if (arm == WRM_DIRTY)
        *local = WRM_OLD_WORD;
    if (arm == WRM_REMOTE)
        *remote = WRM_OLD_WORD;
    fence();
    return r;
}

static WRB_TEXT void wrm_grade(volatile struct wrf_report *p, volatile struct wrf_row *row,
                              unsigned phase, unsigned quiet, unsigned primer_close)
{
    if (row->flags)
        return;
    const int open = row->tap + 1;
    const int stamp = wrh_time(row);
    if (quiet == WRF_UNQUALIFIED || wrf_return_phase(&row->trace, p->origin) != phase ||
        row->trace.offer[0] - row->trace.mark_address != primer_close)
        wrh_check(p, row, WRF_OPEN_BAD);
    if (row->kind == WRB_CLOCK || row->kind == WRB_SHAM_CLOCK) {
        if (stamp != open)
            wrh_check(p, row, WRF_OPEN_BAD);
        return;
    }
    const uint32_t value = row->trace.value;
    const int turn = row->trace.goal_half == WRM_DIRTY ? 3 : 0;
    if (row->kind == WRB_WITNESS) {
        if (value != wrf_word(0))
            wrh_check(p, row, WRF_WORD_BAD);
        if (stamp != wrb_source_clocks(true, quiet) + turn)
            wrh_check(p, row, WRF_TIMING_BAD);
        return;
    }
    if (stamp - open != 24 + (open % 3 == quiet))
        wrh_check(p, row, WRF_TIMING_BAD);
    const int pch6 = 30 + (quiet == 2) + turn;
    const int pch7 = 31 + (quiet != 1) + turn;
    if (row->kind == WRB_CURSOR) {
        if (value != p->source + (open < pch7 ? 0 : 8))
            wrh_check(p, row, WRF_STATE_BAD);
        return;
    }
    /* The measured row turn moves the first two edges by three clocks.
       PCH 8 still uses the phase-four serial aperture. */
    const int earliest = WRL_PCH8_FIRST + turn;
    const int residue = (row->trace.age + earliest) % WRL_PCH8_PERIOD;
    const int pch8 = earliest + (WRL_PCH8_RESIDUE + WRL_PCH8_PERIOD - residue) % WRL_PCH8_PERIOD;
    const uint32_t status = row->kind == WRB_SHAM_STATUS ? 0 : open < pch6 ? 0x561 :
                            open < pch7 ? 0x661 : open < pch8 ? 0x671 : 0x681;
    if (value != (status | (row->pre_status & SI_ERROR)))
        wrh_check(p, row, WRF_STATE_BAD);
}

static WRB_TEXT void wrm_collect(volatile struct wrf_report *p, volatile struct si_scratch *work)
{
    const bool reverse = p->profile == WRM_REVERSE;
    const unsigned arms = p->profile == WRM_COMPACT ? 2 : 3;
    uint32_t *const code = (uint32_t *)WRF_CODE;
    void *const primer_cache = ACCU_SCRATCH(si_first_beat_primer);
    void *const other_cache = ACCU_SCRATCH(si_modified_other);
    volatile uint32_t *const primer = UncachedAddr(primer_cache);
    volatile uint32_t *const remote = UncachedAddr(other_cache);
    data_cache_hit_writeback_invalidate(primer_cache, ACCU_si_first_beat_primer_BYTES);
    data_cache_hit_writeback_invalidate(other_cache, sizeof(uint32_t));
    const uint32_t saved_primer = primer[0], saved_local = primer[2], saved_remote = *remote;
    primer[0] = WRB_DISPLACED_WORD;
    primer[2] = WRM_OLD_WORD;
    *remote = WRM_OLD_WORD;
    fence();

    uint32_t *const stub = code + (wrb_stub_slot - wrf_image);
    accu_install_code(code + (wrb_lead_slot - wrf_image), wrm_lead, sizeof(uint32_t));
    accu_install_code(code + (wrf_runway - wrf_image), wrb_enter, sizeof(uint32_t));
    accu_install_code(code + (wrh_record_slot - wrf_image), wrb_record, 4 * (wrb_record_end - wrb_record));
    unsigned phases = 0;
    for (unsigned i = 0; i < WRB_AGES; ++i) {
        const int age = WRB_AGE + (reverse ? WRB_AGES - 1 - i : i);
        unsigned matched_quiet = WRF_UNQUALIFIED;
        unsigned matched_phase = 0;
        unsigned matched_primer = 0;
        for (unsigned j = 0; j < arms; ++j) {
            const unsigned arm = reverse ? arms - 1 - j : j;
            accu_install_code(stub, wrm_stub, 4 * (wrm_stub_end - wrm_stub));
            if (arm == WRM_CLEAN)
                accu_install_code(stub + (wrm_write - wrm_stub), wrm_clean, 8);
            else if (arm == WRM_REMOTE)
                accu_install_code(stub + (wrm_target - wrm_stub), wrm_remote, 8);
            volatile struct wrf_row *const group = &p->row[p->count];
            wrm_visit(p, work, reverse, arm, age, WRB_SHAM_CLOCK, 0, wrf_return_clock);
            wrm_visit(p, work, reverse, arm, age, WRB_WITNESS, 0, wrb_witness);
            for (int gap = WRM_FIRST; gap <= WRM_LAST; ++gap) {
                const int open = reverse ? WRM_FIRST + WRM_LAST - gap : gap;
                wrm_visit(p, work, reverse, arm, age, WRB_CLOCK, open, wrf_return_clock);
                wrm_visit(p, work, reverse, arm, age, WRB_SHAM_STATUS, open, wrf_return_status);
                wrm_visit(p, work, reverse, arm, age, WRB_STATUS, open, wrf_return_status);
                wrm_visit(p, work, reverse, arm, age, WRB_CURSOR, open, wrf_return_cursor);
            }
            const unsigned phase = wrf_return_phase(&group[0].trace, p->origin);
            const unsigned quiet = wrf_quiet_phase(group, WRM_GROUP_ROWS);
            const unsigned primer_close = group[0].trace.offer[0] - group[0].trace.mark_address;
            if (j == 0) {
                matched_phase = phase;
                matched_quiet = quiet;
                matched_primer = primer_close;
                phases |= 1u << quiet;
            }
            if (phase != matched_phase || quiet != matched_quiet || primer_close != matched_primer ||
                primer_close < 33 || primer_close > 34)
                p->flags |= WRF_OPEN_BAD;
            for (unsigned n = 0; n < WRM_GROUP_ROWS; ++n)
                wrm_grade(p, &group[n], phase, quiet, primer_close);
        }
    }
    if (phases != 7)
        p->flags |= WRF_OPEN_BAD;
    primer[0] = saved_primer;
    primer[2] = saved_local;
    *remote = saved_remote;
    fence();
    if (primer[0] != saved_primer || primer[2] != saved_local || *remote != saved_remote)
        p->flags |= WRF_RESTORE_BAD;
}
