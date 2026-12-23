static int mis2_read_age(const struct mis_row *r)
{
    /* VR4300 UM §6.3.3. The second stamp identifies its Count
       half, and LW issues in the following instruction slot. */
    const struct mis_clock *const c = &r->clock;
    const uint32_t *const stamp = c->common.stamp;
    const int half = 1 - (int)(c->issued - c->opened);
    const int launch_half = (int)(stamp[1] - stamp[0]) - 1;
    return 2 * (int)(c->issued - stamp[2]) + half - launch_half + 1;
}

static void mis2_sweep(struct mis_report *p, bool reverse)
{
    const unsigned signal_cells = 2 * (MIS2_SIGNAL_STEPS + 1);
    for (unsigned i = 0; i < MIS2_ROWS && !p->flags; ++i) {
        const unsigned index = reverse ? MIS2_ROWS - i - 1 : i;
        const unsigned phase = index / MIS2_PER_PHASE;
        const unsigned cell = index % MIS2_PER_PHASE;
        struct mis2_row *const row = &p->edge_rows[p->count++];
        *row = (struct mis2_row){.base.phase = phase};
        struct mis_row *const r = &row->base;

        if (cell < signal_cells) {
            const unsigned step = cell % (MIS2_SIGNAL_STEPS + 1);
            r->prefix = cell / (MIS2_SIGNAL_STEPS + 1);
            r->arm = step == MIS2_SIGNAL_STEPS ? MIS_CLEAR : MIS_SHAM;
            row->adjustment = r->arm == MIS_CLEAR ? 0 : MIS2_SIGNAL_FIRST + (int)step;
        } else {
            /* Slots 25 and 26 straddle the original no-prefix edge.
               Keep the same resident MFC0/NOP/SW train, and suppress
               the signal store for every separate DMEM visitor. */
            const unsigned tap = cell - signal_cells;
            r->sample = MIS2_FIRST_SLOT + tap / MIS2_DMEM_STEPS;
            r->target = MIS_SAMPLE;
            r->arm = MIS_CALIBRATE;
            r->cut = MIS2_DMEM_CUT;
            const int age = 6 * (int)r->sample + (int)(tap % MIS2_DMEM_STEPS);
            row->adjustment = age - (165 + MIS2_DMEM_CUT);
        }

        mis_visit(r, row->adjustment, true);
        if (r->arm == MIS_CALIBRATE && !(r->flags & BAD_SETUP)) {
            row->settled = dmem[PSO_SAMPLES / 4 + r->sample];
            if (r->clock.value != SENTINEL && r->clock.value != row->settled)
                r->flags |= BAD_DATA;
            if (r->clock.issued - r->clock.opened > 1)
                r->flags |= BAD_CLOCK;
        }
        p->flags |= r->flags;
    }
}

static void mis2_score(struct mis_report *p)
{
    bool empty[PHASES][MIS2_SLOTS] = {0};
    bool written[PHASES][MIS2_SLOTS] = {0};

    accu_timing_relative();
    for (unsigned i = 0; i < p->count; ++i) {
        const struct mis2_row *const row = &p->edge_rows[i];
        const struct mis_row *const r = &row->base;
        const int prefix = 155 + row->adjustment;
        const bool early = r->phase % 3 == 2;
        accu_timing_in_range(mis_prefix_age(r), prefix, prefix);
        if (r->arm == MIS_CALIBRATE) {
            const unsigned slot = r->sample - MIS2_FIRST_SLOT;
            const int opening = prefix + 10 + MIS2_DMEM_CUT;
            /* The hardware change of word advances by six clocks for
               the neighboring RSP slot. Only launch phases 2 and 5
               return the new word one CPU clock earlier. */
            const unsigned fresh = opening >= 6 * (int)r->sample + 12 - early;
            const unsigned seen = r->clock.value != SENTINEL;
            /* The dependent OR issues two clocks before the closing
               stamp. The steady DMEM reply takes 29 or 30 CPU clocks,
               according to the access residue relative to launch. */
            const int elapsed = 29 + ((opening + (int)r->phase) % 3 == 1);
            accu_timing_in_range(mis2_read_age(r), opening, opening);
            accu_timing_in_range(mis_close(r) - 2 - mis2_read_age(r), elapsed, elapsed);
            accu_timing_in_range(seen, fresh, fresh);
            empty[r->phase][slot] |= !seen;
            written[r->phase][slot] |= seen;
        } else {
            accu_timing_in_range(mis_close(r), prefix + 13, prefix + 13);
            if (r->arm == MIS_SHAM) {
                /* Phases 2 and 5 cross each edge one CPU clock sooner.
                   The two VI writes move the base index by three and
                   the transition within that sample interval by one. */
                const int first_step = -4 - (int)r->prefix - early;
                const int age = row->adjustment - first_step;
                const unsigned edge = 25 + 3 * r->prefix + (age < 0 ? 0 : 1 + age / 6);
                accu_timing_in_range(r->edge, edge, edge);
            }
        }
    }

    for (unsigned phase = 0; phase < PHASES; ++phase)
        for (unsigned slot = 0; slot < MIS2_SLOTS; ++slot)
            if (!empty[phase][slot] || !written[phase][slot])
                p->flags |= BAD_SAMPLE;
}
