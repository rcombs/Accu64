/* SNC1 couples a dependent direct PIF read to an unchanged data-word
   store in a halted SP stream. Hold the store and tail PCs fixed across
   the likely/straight contrast. Use a separate aligned return block for
   the local-JR arm, and a sentinel to verify the selected block. */
extern const uint32_t snc_bodies[2][SNC_HEAD_WORDS], snc_tail[SNC_TAIL_WORDS];
extern const uint32_t snc_bad_tail[], snc_no_status[], snc_no_store[], snc_early_tap[];

_Static_assert(SRT_PIF == 0xbfc007c8u && SNC_JUMP_TAIL + SNC_TAIL_WORDS <= SNC_WORDS &&
               (SNC_FALL_TAIL * 4) % 64 == 0 && (SNC_JUMP_TAIL * 4) % 64 == 0,
               "SNC1 saved PIF data word and aligned return images");

static SRT_CODE unsigned snc_check(const volatile struct srt_packet *p,
                                  const volatile struct srt_row *r, uint32_t original)
{
    const volatile struct srt_sample *const s = &r->sample;
    const unsigned expected_irq = r->load ? SI_INTERRUPT : 0;
    unsigned flags = 0;
    const int age = srt_span(s->reference, s->open);
    if (srt_half(s->reference) < 0 || srt_half(s->open) < 0 || srt_half(s->returned) < 0 ||
        srt_half(s->late_open) < 0 || srt_half(s->late_close) < 0 ||
        srt_slot(s->open, s->origin) != r->phase || age < 2 * SRT_IDLE_AGE ||
        age >= 2 * SRT_IDLE_AGE + SRT_PHASES || s->landing - s->open[2] > 4096 ||
        (r->control ? s->returned[0] : s->returned[0] - s->landing) > 256 ||
        s->late_open[0] - s->returned[0] - 8192 > 32 ||
        s->late_close[0] - s->late_open[2] > 4096)
        flags |= SRT_BAD_PHASE;
    if (s->value != p->original || s->used != p->original || s->first_word != p->original ||
        s->late_word != p->original || s->marker != SRT_MARK || s->filtered)
        flags |= SRT_BAD_DATA;
    if (r->mode == SNC_EARLY_TAP) {
        if (s->entry - s->open[2] > 4096 || s->landing - s->entry > 96)
            flags |= SRT_BAD_PHASE;
    } else if (s->entry != original) {
        flags |= SRT_BAD_DATA;
    }
    if (s->direct_status != s->status || r->si_after != (s->status | expected_irq) ||
        (s->status & (SI_BUSY | SI_INTERRUPT)) || (r->mi[0] & MI_SI) ||
        !!(r->mi[1] & MI_SI) != (r->load != 0) || ((r->ri[0] ^ r->ri[1]) & ~SRT_BANK))
        flags |= SRT_BAD_DEVICE;
    const uint32_t tag = ((p->returned & 0x1ffff000u) >> 4) | 0x80;
    if ((s->tags[0] & 0xffffffc0u) != tag || (s->tags[1] & 0xffffffc0u) != tag)
        flags |= SRT_BAD_CACHE;
    if (!(s->bank & SRT_BANK) || s->edge[1] - s->edge[0] > 96 ||
        s->reference[0] - s->edge[1] < SRT_BANK_SETTLE || s->open[0] - s->edge[1] < 9200 ||
        (r->control ? s->landing + 32 : s->returned[2]) - s->edge[0] >= 11300)
        flags |= SRT_BAD_APERTURE;
    return flags;
}

static SRT_CODE bool snc_visit(volatile struct srt_packet *p, volatile struct srt_row *r)
{
    const bool likely = r->mode >= SNC_NO_STORE;
    const bool jump = r->mode != SNC_LOAD && r->mode != SNC_FALL;
    const unsigned missed_tail = jump ? SNC_FALL_TAIL : SNC_JUMP_TAIL;
    uint32_t body[SNC_WORDS] = {0};
    memcpy(body, snc_bodies[likely], sizeof snc_bodies[0]);
    memcpy(body + SNC_FALL_TAIL, snc_tail, sizeof snc_tail);
    memcpy(body + SNC_JUMP_TAIL, snc_tail, sizeof snc_tail);
    body[missed_tail + SNC_TAIL_MARK] = *snc_bad_tail;
    if (r->control) {
        body[SNC_FALL_TAIL + SNC_TAIL_WRITE] = *srt_count_write;
        body[SNC_JUMP_TAIL + SNC_TAIL_WRITE] = *srt_count_write;
    }
    if (!r->load)
        body[SNC_STORE_WORD] = *snc_no_store;
    if (!jump)
        body[SNC_JUMP_WORD] = 0;
    if (r->mode == SNC_LOAD)
        body[SNC_STRAIGHT_STATUS] = *snc_no_status;
    if (r->mode == SNC_EARLY_TAP)
        body[SNC_EARLY_WORD] = *snc_early_tap;

    const unsigned address = srt_destination[r->bank];
    uint32_t origin;
    if (!srt_write(address, body, SNC_WORDS) || !accu_rdp_entry_phase(&origin)) {
        p->flags |= SRT_BAD_SETUP;
        return false;
    }
    const uint32_t data = uncached_scratch()->saved[0];
    volatile const uint32_t *const ri = (const void *)0xa4700010u;
    r->sample.origin = origin;
    r->sample.worker = address + (likely ? 0 : 4 * SNC_STRAIGHT_ENTRY);
    r->sample.status = si[SI_STATUS];
    r->mi[0] = *mi_irq;
    r->ri[0] = *ri;
    if ((r->sample.status & (SI_BUSY | SI_INTERRUPT)) || (r->mi[0] & MI_SI)) {
        p->flags |= SRT_BAD_DEVICE;
        return false;
    }

    volatile struct srt_backup *const save = srt_saved();
    save->reset_epoch |= r->control != 0;
    save->neutral_store = r->load != 0;
    const unsigned incomplete = ((srt_worker *)(uintptr_t)SRT_CALLER)(
        &r->sample, address + 4 * SNC_JUMP_TAIL, data, r->phase);
    r->ri[1] = *ri;
    r->si_after = si[SI_STATUS];
    r->mi[1] = *mi_irq;
    r->flags = incomplete ? SRT_BAD_SETUP : snc_check(p, r, data);

    if (r->load) {
        if (pif_ram[0] != data)
            r->flags |= SRT_BAD_DATA;
        if (snc_restore_data())
            save->neutral_store = false;
        else
            r->flags |= SRT_BAD_DEVICE;
    }
    p->flags |= r->flags;
    ++p->count;
    return !incomplete && !save->neutral_store;
}

static SRT_CODE void snc_collect(volatile struct srt_packet *p, bool reverse)
{
    for (unsigned i = 0; i < SNC_PAIRS; ++i) {
        const unsigned cell = reverse ? SNC_PAIRS - 1 - i : i;
        for (unsigned arm = 0; arm < 2; ++arm) {
            volatile struct srt_row *const r = &p->rows[p->count];
            r->phase = cell % SRT_PHASES;
            r->bank = cell / SRT_PHASES % SRT_BANKS;
            r->mode = cell / (SRT_PHASES * SRT_BANKS);
            r->load = r->mode != SNC_LOAD && r->mode != SNC_NO_STORE;
            r->control = arm ^ reverse;
            if (!snc_visit(p, r))
                return;
        }
    }
}

static inline int snc_normal_return(const volatile struct srt_sample *s)
{
    const unsigned ref = srt_slot(s->reference, s->origin) % 3;
    return srt_span(s->reference, s->returned) - (3 - ref) % 3;
}

static inline const volatile struct srt_sample *snc_retained(const volatile struct srt_packet *p,
                                                           unsigned mode, unsigned bank, unsigned phase,
                                                           bool reverse)
{
    unsigned cell = (mode * SRT_BANKS + bank) * SRT_PHASES + phase;
    if (reverse)
        cell = SNC_PAIRS - 1 - cell;
    return &p->rows[2 * cell + reverse].sample;
}

static SRT_CODE void snc_grade(struct accu_result *result, volatile struct srt_packet *p, bool reverse)
{
    /* The settled dependent reply keeps the PFR1 three-slot correction.
       The load-only stream returns at residue 29 after that correction.
       SI_STATUS adds 21 clocks and the unchanged data SW adds three. */
    static const int residue[SNC_MODES] SRT_CONST = {29, 53, 50, 53, 53, 53};
    for (unsigned i = 0; i < SNC_PAIRS; ++i) {
        const volatile struct srt_row *const row = &p->rows[2 * i + reverse];
        const volatile struct srt_sample *const nop = &row->sample;
        const volatile struct srt_sample *const write = &p->rows[2 * i + !reverse].sample;
        const int open_delta = srt_span(write->reference, write->open) - srt_span(nop->reference, nop->open);
        if (srt_slot(nop->reference, nop->origin) % 3 != srt_slot(write->reference, write->origin) % 3 ||
            open_delta % 3)
            p->flags |= SRT_BAD_PAIR;
        const int elapsed = snc_normal_return(nop);
        accu_timing_check(result, srt_serial_error(elapsed - residue[row->mode]), 0, 0);
        accu_timing_check(result, srt_serial_error(srt_span(nop->reference, nop->late_close)), 0, 0);

        /* The dependent in-SP PIF read rejoins the serial lattice. A
           three-clock opening-age rotation can therefore disappear by
           the time the local jump lands. Compare the two old-epoch
           MFC0 brackets from the serial reference. */
        const int old_nop = 2 * (int)(nop->landing - nop->reference[0]) - srt_half(nop->reference);
        const int old_write = 2 * (int)(write->landing - write->reference[0]) - srt_half(write->reference);
        accu_timing_check(result, srt_serial_error(old_write - old_nop), -1, 1);
        if (row->mode == SNC_EARLY_TAP) {
            const int early_nop = 2 * (int)(nop->entry - nop->reference[0]) - srt_half(nop->reference);
            const int early_write = 2 * (int)(write->entry - write->reference[0]) - srt_half(write->reference);
            accu_timing_check(result, srt_serial_error(early_write - early_nop), -1, 1);
            /* Three SP fetches separate the taps, giving 90 CPU
               clocks or exactly 45 Count ticks in either half. */
            accu_timing_check(result, nop->landing - nop->entry, 45, 45);
            accu_timing_check(result, write->landing - write->entry, 45, 45);
        }
        const int tail = 2 * (int)(nop->returned[0] - nop->landing) + srt_half(nop->returned);
        accu_timing_check(result, tail, 63, 64);
        const int seeded = 2 * (int)write->returned[0] + srt_half(write->returned);
        accu_timing_check(result, seeded, 2, 2);
        const int carried = srt_span(nop->reference, nop->returned) +
                            srt_span(write->returned, write->late_close);
        accu_timing_check(result, srt_serial_error(carried), 0, 0);

        if (row->bank == 1) {
            const volatile struct srt_sample *const other = snc_retained(p, row->mode, 0, row->phase, reverse);
            accu_timing_check(result, srt_serial_error(elapsed - snc_normal_return(other)), 0, 0);
        }
        if (row->mode != SNC_CHAIN) {
            const volatile struct srt_sample *const chain = snc_retained(p, SNC_CHAIN, row->bank, row->phase, reverse);
            const int expected = residue[SNC_CHAIN] - residue[row->mode];
            accu_timing_check(result, srt_serial_error(snc_normal_return(chain) - elapsed - expected), 0, 0);
        }
    }
}
