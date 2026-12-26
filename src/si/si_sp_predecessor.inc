/* Change one predecessor word ahead of an aligned SP load. For the
   spacing contrast swap the OR and its neighboring NOP. All arms enter
   at the same PC and execute the same number of SP instructions. */
#define SPP_CODE __attribute__((noinline, section(".text.accu64.after_scopes.final.211.si_sp_predecessor")))

extern const uint32_t spp_body[SPP_WORDS], spp_copy[], spp_status[], spp_alu[];
extern const uint32_t scw_read[];

static SPP_CODE bool spp_visit(volatile struct srt_packet *p, volatile struct srt_row *r)
{
    uint32_t image[SPP_WORDS];
    memcpy(image, spp_body, sizeof image);
    const unsigned read = SPP_READ_WORD;
    if (r->mode == SPP_ALU)
        image[read - 1] = *spp_alu;
    else if (r->mode == SPP_COUNT || r->mode == SPP_COUNT_EARLY)
        image[read - (r->mode == SPP_COUNT ? 1 : 2)] = *scw_read;
    if (r->load == SPP_COPY)
        image[read] = *spp_copy;
    else if (r->load == SPP_STATUS)
        image[read] = *spp_status;
    if (r->control) {
        image[read + 2] = image[read + 1];
        image[read + 1] = 0;
    }

    const unsigned address = srt_destination[r->bank];
    if (!srt_write(address, image, SPP_WORDS)) {
        p->flags |= SRT_BAD_SETUP;
        return false;
    }
    volatile const uint32_t *const ri = (const void *)0xa4700010u;
    r->sample.origin = p->origin;
    r->sample.worker = address;
    r->sample.status = si[SI_STATUS];
    r->mi[0] = *mi_irq;
    r->ri[0] = *ri;

    /* The installed SRT1 caller warms the return and cached PIF read,
       brackets rising BANK, then gates entry in the same Count epoch.
       The SP body returns directly through its filled JR delay slot. */
    const unsigned incomplete = ((srt_worker *)(uintptr_t)SRT_CALLER)(
        &r->sample, address, p->original, r->phase);
    r->ri[1] = *ri;
    r->si_after = si[SI_STATUS];
    r->mi[1] = *mi_irq;
    r->flags = incomplete ? SRT_BAD_SETUP : srt_check(p, r, false);
    p->flags |= r->flags;
    ++p->count;
    return !incomplete;
}

static SPP_CODE void spp_collect(volatile struct srt_packet *p, bool reverse)
{
    for (unsigned i = 0; i < SPP_ROWS; ++i) {
        const unsigned cell = reverse ? SPP_ROWS - 1 - i : i;
        const unsigned group = cell / SPP_ARMS;
        const unsigned arm = cell % SPP_ARMS;
        volatile struct srt_row *const r = &p->rows[i];
        r->bank = group / SRT_PHASES;
        r->phase = group % SRT_PHASES;
        r->mode = arm / (SPP_GAPS * SPP_ACCESSES);
        r->control = arm / SPP_ACCESSES % SPP_GAPS;
        r->load = arm % SPP_ACCESSES;
        if (!spp_visit(p, r))
            return;
    }
}

static SPP_CODE void spp_grade_pair(struct accu_result *result, volatile struct srt_packet *p,
                                    const volatile struct srt_row *row, unsigned mode,
                                    unsigned gap, unsigned access, int expected)
{
    const unsigned group = row->bank * SRT_PHASES + row->phase;
    const unsigned arm = (mode * SPP_GAPS + gap) * SPP_ACCESSES + access;
    const unsigned cell = group * SPP_ARMS + arm;
    const volatile struct srt_sample *const control =
        &p->rows[p->profile == SPP_REVERSE ? SPP_ROWS - 1 - cell : cell].sample;
    const volatile struct srt_sample *const trial = &row->sample;
    if (srt_span(trial->reference, trial->open) != srt_span(control->reference, control->open) ||
        srt_slot(trial->reference, trial->origin) % 3 != srt_slot(control->reference, control->origin) % 3) {
        p->flags |= SRT_BAD_PAIR;
        return;
    }
    int error = srt_span(trial->open, trial->returned) -
                srt_span(control->open, control->returned) - expected;
    if (row->load == SPP_PIF)
        error = srt_serial_error(error);
    accu_timing_check(result, error, 0, 0);
}

static SPP_CODE void spp_grade(struct accu_result *result, volatile struct srt_packet *p)
{
    for (unsigned i = 0; i < SPP_ROWS; ++i) {
        const volatile struct srt_row *const r = &p->rows[i];
        const volatile struct srt_sample *const s = &r->sample;
        const unsigned ref = srt_slot(s->reference, s->origin) % 3;
        const int status_cost = 21;
        const int gap_cost = r->load == SPP_PIF && ref == 2 ? -3 : 0;
        const bool grade_gap = r->load != SPP_PIF || ref != 1;
        if (r->load == SPP_PIF) {
            /* The adjacent dependent PIF return lands at residue 47.
               An independent successor preserves it at reference slot
               zero and advances it by three clocks at slot two, as in
               PFR1. Slot one's spacing effect is still observational.
               Full serial periods can vary with the same residue. */
            const int expected = 47 + (r->control ? gap_cost : 0);
            if (!r->control || grade_gap)
                accu_timing_check(result, srt_serial_error(snc_normal_return(s) - expected), 0, 0);
        } else {
            /* The sham executes 14 SP words, like the retained SCW1
               straight body. Idle SI_STATUS adds 21 CPU clocks. */
            const int expected = 434 + (3 - r->phase % 3) % 3 +
                                 (r->load == SPP_STATUS ? status_cost : 0);
            accu_timing_check(result, srt_span(s->open, s->returned), expected, expected);
        }
        if (r->mode != SPP_NOP)
            spp_grade_pair(result, p, r, SPP_NOP, r->control, r->load, 0);
        if (r->control && grade_gap)
            spp_grade_pair(result, p, r, r->mode, 0, r->load, gap_cost);
        if (r->load == SPP_STATUS)
            spp_grade_pair(result, p, r, r->mode, r->control, SPP_COPY, status_cost);
        const int late = srt_span(s->late_open, s->late_close) - 6;
        accu_timing_check(result, late, SIR_MIN_READ_CLOCKS, 8192);
        accu_timing_check(result, srt_serial_error(srt_span(s->reference, s->late_close)), 0, 0);
    }
}

#undef SPP_CODE
