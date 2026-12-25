/* Does changing the source row move the SI cursor or the status latch?
   Re-gate the offer after priming to keep its PIF age and PC fixed. */
#define WRB_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.302.si_wr64_first_beat")))

enum {
    WRB_MAGIC = 0x57524231, /* WRB1 */
    /* The adjacent ages deliberately exercise all three quiet residues. */
    WRB_FIRST = 18, WRB_LAST = 40, WRB_AGE = 16800, WRB_AGES = 3,
    WRB_TREATMENTS = 2, WRB_ROW_BYTES = 0x800, WRB_ROW_DELTA = 0x2000,
    WRB_GROUP_ROWS = 8 + 3 * (WRB_LAST - WRB_FIRST + 1),
    WRB_MAX_ROWS = 2 * WRB_AGES * WRB_TREATMENTS * WRB_GROUP_ROWS,
    ACCU_si_first_beat_primer_OFFSET = ACCU_si_scratch_OFFSET + 16 + WRB_ROW_DELTA,
    ACCU_si_first_beat_primer_BYTES = 3 * sizeof(uint32_t),
};
#define WRB_DISPLACED_WORD UINT32_C(0x57524250)
ACCU_SCRATCH_CHECK(si_first_beat_primer, 3 * sizeof(uint32_t), 4);
ACCU_SCRATCH_BEFORE(si_scratch, si_first_beat_primer);
ACCU_SCRATCH_BEFORE(si_first_beat_primer, grant_release_code);
_Static_assert((unsigned)WRB_MAX_ROWS <= WRF_ROWS, "WRB1 report capacity");
_Static_assert(WRF_GUARDS * sizeof(uint32_t) == 16 &&
               (ACCU_si_scratch_OFFSET & (WRB_ROW_BYTES - 1)) + ACCU_si_scratch_BYTES <= WRB_ROW_BYTES,
               "WRB1 source and guards stay in one row");

extern const uint32_t wrb_lead_slot[], wrb_stub_slot[], wrb_lead[], wrb_enter[];
extern const uint32_t wrb_stub[], wrb_stub_end[], wrb_record[], wrb_record_end[], wrb_witness[];

static inline unsigned wrb_rows(unsigned profile)
{
    return profile == WRB_COMPACT ? WRB_MAX_ROWS / 2 : WRB_MAX_ROWS;
}

static WRB_TEXT volatile struct wrf_row *wrb_visit(volatile struct wrf_report *p,
        volatile struct si_scratch *work, unsigned bank, unsigned treatment,
        int age, unsigned kind, int opening, const uint32_t *image)
{
    uint32_t *const offer = (uint32_t *)WRF_CODE + (wrf_offer - wrf_image);
    static const uint32_t nop = 0;
    const size_t bytes = 4 * (wrf_return_end - wrf_return_status);
    if (opening)
        accu_install_code(offer, wrf_sham(kind) ? &nop : wrf_offer, sizeof(uint32_t));
    accu_install_code(offer + opening, image, bytes);

    volatile struct wrf_row *const r = &p->row[p->count++];
    r->offset = -WRF_QUIET_OFFSET;
    r->tap = opening - 1;
    r->phase = 0;
    r->bank = bank;
    r->kind = kind;
    volatile uint32_t *const source = work->left + WRF_GUARDS;
    volatile uint32_t *const displaced = UncachedAddr(ACCU_SCRATCH(si_first_beat_primer));
    const bool conflict = treatment || p->profile >= WRM_FORWARD;
    volatile uint32_t *const primer = conflict ? displaced : source;
    r->trace.mark_address = (uintptr_t)primer;
    r->trace.mark_value = (uintptr_t)source;
    r->flags = wrf_visit(r, work, p->ri, p->origin, NULL, age - WRF_SERIAL_AGE * 2, false);
    /* Retain the physical primer address and treatment after the gate
       inputs are consumed. The worker records the close and loaded word. */
    r->trace.goal = physical(primer);
    r->trace.goal_half = treatment;
    if (!r->flags) {
        const int elapsed = (int32_t)(r->trace.offer[0] - r->trace.mark_address);
        if (elapsed < 10 || elapsed > WRB_PRIME_LEAD / 2 ||
            r->trace.mark_value != (conflict ? WRB_DISPLACED_WORD : wrf_word(0)))
            r->flags |= WRF_SETUP_BAD;
        r->flags |= wrf_grade(r);
    }
    p->flags |= r->flags;
    accu_install_code(offer + opening, wrf_offer + opening, bytes);
    return r;
}

static inline int wrb_source_clocks(bool displaced, unsigned quiet)
{
    return displaced ? 42 + (quiet == 0) : 35 - (quiet == 2);
}

static WRB_TEXT void wrb_pair(volatile struct wrf_report *p, volatile struct wrf_row *r,
                            unsigned phase, int opening, unsigned quiet)
{
    if (r->flags)
        return;
    if (wrf_return_phase(&r->trace, p->origin) != phase)
        wrh_check(p, r, WRF_OPEN_BAD);
    if (r->kind == WRB_CLOCK || r->kind == WRB_SHAM_CLOCK) {
        if (wrh_time(r) != opening)
            wrh_check(p, r, WRF_OPEN_BAD);
        return;
    }
    const bool displaced = r->trace.goal_half;
    if (r->kind == WRB_WITNESS) {
        if (r->trace.value != wrf_word(0))
            wrh_check(p, r, WRF_WORD_BAD);
        /* The CPU source read occupies exactly the offer slot in this
           visit. Require the absolute hit and conflict returns. */
        if (wrh_time(r) != wrb_source_clocks(displaced, quiet))
            wrh_check(p, r, WRF_SETUP_BAD);
        return;
    }
    const int clocks = wrh_time(r) - opening;
    if (clocks != 24 + (opening % 3 == quiet))
        wrh_check(p, r, WRF_TIMING_BAD);
    const int pch6 = displaced ? 30 + (quiet == 2) : 22 + (quiet != 1);
    const int pch7 = displaced ? 31 + (quiet != 1) : 24 + (quiet == 2);
    const uint32_t value = r->trace.value;
    if (r->kind == WRB_CURSOR) {
        if (value != p->source + (opening < pch7 ? 0 : 8))
            wrh_check(p, r, WRF_STATE_BAD);
    } else {
        /* Both treatments use the phase-four serial aperture retained
           by WRL1. The row hit can make an earlier aperture eligible. */
        const int first = displaced ? WRL_PCH8_FIRST : 25;
        const int residue = (r->trace.age + first) % WRL_PCH8_PERIOD;
        const int pch8 = first + (WRL_PCH8_RESIDUE + WRL_PCH8_PERIOD - residue) % WRL_PCH8_PERIOD;
        const uint32_t status = r->kind == WRB_SHAM_STATUS ? 0 : opening < pch6 ? 0x561 :
            opening < pch7 ? 0x661 : opening < pch8 ? 0x671 : 0x681;
        if (value != (status | (r->pre_status & SI_ERROR)))
            wrh_check(p, r, WRF_STATE_BAD);
    }
}

static WRB_TEXT volatile struct wrf_row *wrb_group(volatile struct wrf_report *p,
        volatile struct si_scratch *work, unsigned bank, unsigned treatment,
        int age, bool reverse, unsigned *quiet_phase)
{
    volatile struct wrf_row *const clock =
        wrb_visit(p, work, bank, treatment, age, WRB_SHAM_CLOCK, 0, wrf_return_clock);
    volatile struct wrf_row *const witness =
        wrb_visit(p, work, bank, treatment, age, WRB_WITNESS, 0, wrb_witness);
    const unsigned phase = wrf_return_phase(&clock->trace, p->origin);
    volatile struct wrf_row *const quiet_rows = &p->row[p->count];
    for (int opening = 29; opening <= 31; ++opening) {
        wrb_visit(p, work, bank, treatment, age, WRB_SHAM_CLOCK, opening, wrf_return_clock);
        wrb_visit(p, work, bank, treatment, age, WRB_SHAM_STATUS, opening, wrf_return_status);
    }
    const unsigned quiet = wrf_quiet_phase(quiet_rows, 6);
    *quiet_phase = quiet;
    if (quiet == WRF_UNQUALIFIED)
        wrh_check(p, witness, WRF_TIMING_BAD);
    wrb_pair(p, clock, phase, 0, quiet);
    wrb_pair(p, witness, phase, 0, quiet);
    for (int i = 0; i < 6; ++i)
        wrb_pair(p, &quiet_rows[i], phase, 29 + i / 2, quiet);
    for (int gap = WRB_FIRST; gap <= WRB_LAST; ++gap) {
        const int opening = reverse ? WRB_FIRST + WRB_LAST - gap : gap;
        volatile struct wrf_row *const stamp =
            wrb_visit(p, work, bank, treatment, age, WRB_CLOCK, opening, wrf_return_clock);
        volatile struct wrf_row *const status =
            wrb_visit(p, work, bank, treatment, age, WRB_STATUS, opening, wrf_return_status);
        volatile struct wrf_row *const cursor =
            wrb_visit(p, work, bank, treatment, age, WRB_CURSOR, opening, wrf_return_cursor);
        wrb_pair(p, stamp, phase, opening, quiet);
        wrb_pair(p, status, phase, opening, quiet);
        wrb_pair(p, cursor, phase, opening, quiet);
    }
    return witness;
}

static WRB_TEXT void wrb_collect(volatile struct wrf_report *p, volatile struct si_scratch *work)
{
    const bool reverse = p->profile == WRB_REVERSE;
    const unsigned banks = p->profile == WRB_COMPACT ? 1 : 2;
    uint32_t *const code = (uint32_t *)WRF_CODE;
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(si_first_beat_primer), sizeof(uint32_t));
    *(volatile uint32_t *)UncachedAddr(ACCU_SCRATCH(si_first_beat_primer)) = WRB_DISPLACED_WORD;
    accu_install_code(code + (wrb_lead_slot - wrf_image), wrb_lead, sizeof(uint32_t));
    accu_install_code(code + (wrf_runway - wrf_image), wrb_enter, sizeof(uint32_t));
    accu_install_code(code + (wrb_stub_slot - wrf_image), wrb_stub, 4 * (wrb_stub_end - wrb_stub));
    accu_install_code(code + (wrh_record_slot - wrf_image), wrb_record, 4 * (wrb_record_end - wrb_record));
    unsigned phases[2] = {0};
    for (unsigned i = 0; i < WRB_AGES * banks; ++i) {
        const unsigned slot = reverse ? WRB_AGES * banks - 1 - i : i;
        const unsigned bank = slot % banks;
        const int age = WRB_AGE + slot / banks;
        volatile struct wrf_row *witness[WRB_TREATMENTS];
        unsigned quiet[WRB_TREATMENTS];
        for (unsigned j = 0; j < WRB_TREATMENTS; ++j) {
            const unsigned arm = reverse ? WRB_TREATMENTS - 1 - j : j;
            witness[arm] = wrb_group(p, work, bank, arm, age, reverse, &quiet[arm]);
        }
        if (quiet[0] != quiet[1] || wrf_return_phase(&witness[0]->trace, p->origin) !=
                                    wrf_return_phase(&witness[1]->trace, p->origin))
            wrh_check(p, witness[1], WRF_OPEN_BAD);
        const int contrast = wrb_source_clocks(true, quiet[0]) - wrb_source_clocks(false, quiet[0]);
        if (wrh_time(witness[1]) - wrh_time(witness[0]) != contrast)
            wrh_check(p, witness[1], WRF_SETUP_BAD);
        phases[bank] |= 1u << quiet[0];
    }
    for (unsigned bank = 0; bank < banks; ++bank)
        if (phases[bank] != 7)
            p->flags |= WRF_OPEN_BAD;
}

#include "si_wr64_modified_row.inc"

#undef WRB_DISPLACED_WORD
#undef WRB_TEXT
