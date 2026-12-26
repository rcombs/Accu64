/* Compare a Count write with the NOP at the very same SP address.
   Count triplets before the jump and immediately after the warm return
   live in the copied SRT caller. The worker does no device traffic. */
extern const uint32_t scw_body[SCW_WORDS], scw_read[], scw_branch[];

static SRT_CODE unsigned scw_check(const volatile struct srt_packet *p,
                                   const volatile struct srt_row *r)
{
    const volatile struct srt_sample *const s = &r->sample;
    unsigned flags = 0;
    const int age = srt_span(s->reference, s->open);
    const unsigned returned = r->control ? s->returned[0] : s->returned[0] - s->open[0];
    if (srt_half(s->reference) < 0 || srt_half(s->open) < 0 || srt_half(s->returned) < 0 ||
        srt_half(s->late_open) < 0 || srt_half(s->late_close) < 0 ||
        srt_slot(s->open, s->origin) != r->phase || age < 2 * SRT_IDLE_AGE ||
        age >= 2 * SRT_IDLE_AGE + SRT_PHASES || returned > 512 ||
        s->late_open[0] - s->returned[0] - 8192 > 32 ||
        s->late_close[0] - s->late_open[2] > 4096)
        flags |= SRT_BAD_PHASE;
    if (s->first_word != p->original || s->late_word != p->original || s->marker != 1 ||
        (r->mode != SCW_EARLY_READ && s->entry))
        flags |= SRT_BAD_DATA;
    if (r->si_after != s->status || (s->status & (SI_BUSY | SI_INTERRUPT)) ||
        ((r->mi[0] | r->mi[1]) & MI_SI) || ((r->ri[0] ^ r->ri[1]) & ~SRT_BANK))
        flags |= SRT_BAD_DEVICE;
    const uint32_t tag = ((p->returned & 0x1ffff000u) >> 4) | 0x80;
    if ((s->tags[0] & 0xffffffc0u) != tag || (s->tags[1] & 0xffffffc0u) != tag)
        flags |= SRT_BAD_CACHE;
    /* Use the old-epoch launch to bound the complete SP interval. The
       final comparison independently grades the retained return. */
    if (!(s->bank & SRT_BANK) || s->edge[1] - s->edge[0] > 96 ||
        s->reference[0] - s->edge[1] < SRT_BANK_SETTLE || s->open[0] - s->edge[1] < 9200 ||
        s->open[0] - s->edge[0] + 512 >= 11300)
        flags |= SRT_BAD_APERTURE;
    return flags;
}

static SRT_CODE bool scw_visit(volatile struct srt_packet *p, volatile struct srt_row *r)
{
    uint32_t body[SCW_WORDS];
    memcpy(body, scw_body, sizeof body);
    if (r->mode == SCW_EARLY_READ)
        body[SCW_READ_WORD] = *scw_read;
    if (r->control) {
        const unsigned word = r->load == SCW_GAPS - 1 ? 0 : SCW_JUMP_WORD - 1 - r->load;
        body[word] = *srt_count_write;
    }
    if (r->mode == SCW_LOCAL_BRANCH) {
        const unsigned tail = SCW_BRANCH_WORD + 2;
        memmove(body + tail + 1, body + tail, (SCW_JUMP_WORD + 2 - tail) * sizeof body[0]);
        body[SCW_BRANCH_WORD] = scw_branch[0];
        body[tail] = scw_branch[2];
    }

    const unsigned address = srt_destination[r->bank];
    uint32_t origin;
    if (!srt_write(address, body, SCW_WORDS) || !accu_rdp_entry_phase(&origin)) {
        p->flags |= SRT_BAD_SETUP;
        return false;
    }

    volatile const uint32_t *const ri = (const void *)0xa4700010u;
    r->sample.origin = origin;
    r->sample.worker = address;
    r->sample.status = si[SI_STATUS];
    r->mi[0] = *mi_irq;
    r->ri[0] = *ri;
    if (r->control)
        srt_saved()->reset_epoch = true;
    const unsigned incomplete = ((srt_worker *)(uintptr_t)SRT_CALLER)(
        &r->sample, address, p->original, r->phase);
    r->ri[1] = *ri;
    r->si_after = si[SI_STATUS];
    r->mi[1] = *mi_irq;
    r->flags = incomplete ? SRT_BAD_SETUP : scw_check(p, r);
    p->flags |= r->flags;
    ++p->count;
    return !incomplete;
}

static SRT_CODE void scw_collect(volatile struct srt_packet *p, bool reverse)
{
    for (unsigned i = 0; i < SCW_PAIRS; ++i) {
        const unsigned cell = reverse ? SCW_PAIRS - 1 - i : i;
        const unsigned variant = cell / (SRT_PHASES * SRT_BANKS);
        const unsigned mode = variant / SCW_GAPS;
        const unsigned gap = mode == SCW_LOCAL_BRANCH ? (variant % SCW_GAPS ? 0 : 4) : variant % SCW_GAPS;
        for (unsigned arm = 0; arm < 2; ++arm) {
            volatile struct srt_row *const r = &p->rows[p->count];
            r->phase = cell % SRT_PHASES;
            r->bank = cell / SRT_PHASES % SRT_BANKS;
            r->mode = mode;
            r->load = gap;
            r->control = (arm ^ i) & 1;
            if (!scw_visit(p, r))
                return;
        }
    }
}

static SRT_CODE void scw_grade(struct accu_result *result, volatile struct srt_packet *p)
{
    /* For a direct return the last SP write has just the JR and its
       filled slot to retire before the immediate warm Count triplet.
       Moving the write earlier allows the next SP fetch to cover its
       cost. Each further intervening fetch adds exactly 30 clocks to
       the seed epoch. Keep the first-word case as a separate placement. */
    static const uint16_t from_seed[SCW_GAPS] SRT_CONST = {1, 2, 32, 62, 92, 122, 302};
    for (unsigned i = 0; i < SCW_PAIRS; ++i) {
        const unsigned first = i & 1;
        const volatile struct srt_row *const row = &p->rows[2 * i];
        const volatile struct srt_sample *const nop = &p->rows[2 * i + first].sample;
        const volatile struct srt_sample *const write = &p->rows[2 * i + !first].sample;
        const unsigned ref = srt_slot(nop->reference, nop->origin) % 3;
        const int open_delta = srt_span(write->reference, write->open) - srt_span(nop->reference, nop->open);
        if (ref != srt_slot(write->reference, write->origin) % 3 || open_delta % 3)
            p->flags |= SRT_BAD_PAIR;
        const int retained = 434 + (3 - row->phase % 3) % 3;
        accu_timing_check(result, srt_span(nop->open, nop->returned), retained, retained);
        accu_timing_check(result, srt_serial_error(srt_span(nop->reference, nop->late_close)), 0, 0);
        const int written = 2 * (int)write->returned[0] + srt_half(write->returned);
        accu_timing_check(result, written, from_seed[row->load], from_seed[row->load]);

        /* A three-clock rotation of the old Count origin can select
           the same physical opening with a different serial age. Carry
           the new-epoch reply through the NOP and remove that age from
           the inferred physical delay. The true reply lattice is 96
           clocks even when a late read spans an extra whole period. */
        const int projected = srt_span(nop->reference, nop->returned) +
                              srt_span(write->returned, write->late_close) + open_delta;
        const int physical = -srt_serial_error(projected);
        const int expected = row->load == 0;
        accu_timing_check(result, physical, expected, expected);

        /* In the late-write arms the early tap still sees the old
           epoch. A single MFC0 admits either half of its Count tick. */
        if (row->mode == SCW_EARLY_READ) {
            const int tail = 2 * (int)(nop->returned[0] - nop->entry) + srt_half(nop->returned);
            accu_timing_check(result, tail, 243, 244);
            if (row->load == SCW_GAPS - 1) {
                accu_timing_check(result, write->entry, 29, 29);
            } else {
                const int old_nop = 2 * (int)(nop->entry - nop->open[0]) - srt_half(nop->open);
                const int old_write = 2 * (int)(write->entry - write->open[0]) - srt_half(write->open);
                accu_timing_check(result, old_write - old_nop, -1, 1);
            }
        }

        const int nop_read = srt_span(nop->late_open, nop->late_close) - 6;
        const int write_read = srt_span(write->late_open, write->late_close) - 6;
        accu_timing_check(result, nop_read, SIR_MIN_READ_CLOCKS, 8192);
        accu_timing_check(result, write_read, SIR_MIN_READ_CLOCKS, 8192);
    }
}
