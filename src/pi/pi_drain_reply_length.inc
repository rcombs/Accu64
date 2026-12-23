/* PDS2 keeps the PDS1 issue, read and dependent-use PCs. The five
 * geometries differ only in WR_LEN or the Domain 1 pulse register. */
static const struct pds2_case {
    uint16_t bytes, center;
    uint8_t extra_pulse;
} pds2_cases[] = {
    {256, 2338, 0}, {256, 2434, 1}, {128, 2338, 0}, {64, 1234, 0}, {32, 682, 0},
};
static const struct pds2_arm { uint8_t port; bool active; } pds2_arms[] = {
    {PDS_STATUS, true}, {PDS_STATUS, false}, {PDS_CAUSE, true},
    {PDS_VI, true}, {PDS_VI, false}, {PDS_MI, true}, {PDS_MI, false}, {PDS_DRY, true},
};
static const uint8_t pds2_tail[] = {18, 22, 26, 30, 39, 50};
enum { PDS2_CONSECUTIVE = 23, PDS2_DENSE_SLOTS = PDS2_CONSECUTIVE + LEN(pds2_tail),
       PDS2_SURVEY_SLOTS = 53, PDS2_SURVEY_ARMS = 3 };
_Static_assert(LEN(pds2_cases) * (PDS2_DENSE_SLOTS * LEN(pds2_arms) + 2) <= PDS_ROWS &&
               LEN(pds2_cases) * (PDS2_SURVEY_SLOTS * PDS2_SURVEY_ARMS + 2) <= PDS_ROWS,
               "Drain-length scopes fit the raw packet");

static unsigned pds2_aperture(const struct pds2_case *work, bool survey, unsigned slot)
{
    /* The Game Pak timing fields are independent (N64 Programming
     * Manual §27.1). The +1-pulse case adds one PI clock to each of
     * 64 halfwords, or 96 CPU clocks before the first 128-byte drain.
     * A survey keeps wider sentinels on either side of that prediction. */
    if (survey)
        return work->center - 104 + slot * 4;
    const int offset = slot < PDS2_CONSECUTIVE ? (int)slot - 8 : pds2_tail[slot - PDS2_CONSECUTIVE];
    return work->center - 13 + offset;
}

static uint32_t pds2_reference(unsigned bytes)
{
    uint32_t hash = 2166136261u;
    for (unsigned i = 0; i < bytes / 4; ++i)
        hash = (hash ^ pbp_reference[i]) * 16777619u;
    return hash;
}

static unsigned pds2_opening(const struct pds_row *row)
{
    const struct pbd_clock *const clock = &row->base.clock.base.base;
    const unsigned half = 1 - (clock->tap_lo - row->base.clock.last_value);
    const unsigned launch_half = clock->phase[1] - clock->phase[0] - 1;
    return 2 * (clock->tap_lo - clock->phase[2]) + half - launch_half;
}

static bool pds2_matched(const struct pds_packet *p, const struct pds_row *a, const struct pds_row *b)
{
    const struct band open_a = pbp_opening(&a->base), open_b = pbp_opening(&b->base);
    return a->base.clock.base.base.ri_before == b->base.clock.base.base.ri_before &&
           open_a.lo <= open_b.hi && open_b.lo <= open_a.hi &&
           pds2_opening(a) == pds2_opening(b) &&
           pds_read_phase(a, p->header.elapsed) == pds_read_phase(b, p->header.elapsed);
}

static const struct pds_row *pds2_row(const struct pds_packet *p, unsigned i)
{
    return &p->rows[p->header.full == PDS2_REVERSE ? p->header.expected - 1 - i : i];
}

static void pds2_grade(struct pds_packet *p, unsigned origin)
{
    if (pds_phase_reference(p) != origin) {
        p->header.flags |= BAD_PHASE;
        return;
    }
    for (unsigned i = 0; i < p->header.complete; ++i) {
        const struct pds_row *const row = &p->rows[i];
        const unsigned port = row->base.observer;
        const unsigned phase = (pds_read_phase(row, p->header.elapsed) + origin) % 3;
        const unsigned idle = port == PDS_MI ? pds_mi_clocks[phase] : pds_pi_clocks[phase];
        accu_timing_in_range(pds2_opening(row), row->pad + 13, row->pad + 13);
        if (port == PDS_DRY)
            accu_timing_in_range(pds_read_response(row), 3, 3);
        else if (port == PDS_MI || (!row->active && port != PDS_CAUSE))
            accu_timing_in_range(pds_read_response(row), idle, idle);
    }

    const bool survey = p->header.full == PDS2_SURVEY;
    const unsigned slots = survey ? PDS2_SURVEY_SLOTS : PDS2_DENSE_SLOTS;
    const unsigned arms = survey ? PDS2_SURVEY_ARMS : LEN(pds2_arms);
    const unsigned cells = slots * arms + 2;
    static const unsigned active_slots[] = {0, 3, 5};
    /* The archived PDS1 clocks and the length sweep put the reply
     * stretch at a common serial-relative origin. Terminal and
     * original-speed quiet completion brackets support Count checks.
     * The slower continuing arm reached multiple later IRQ apertures
     * with matching RI and offer brackets, so retain those independently. */
    static const uint8_t stretch[] = {3, 3, 3, 3, 3, 5, 3, 3, 2};
    static const struct band irq_reference[] = {
        {2311, 2320}, {0, 0}, {1188, 1196}, {632, 640}, {352, 360},
    };
    for (unsigned group = 0; group < LEN(pds2_cases); ++group) {
        const struct band reference = irq_reference[group];
        if (!pds2_cases[group].extra_pulse) {
            for (unsigned q = slots * arms; q < cells; ++q) {
                const struct band irq = pbp_completion(&pds2_row(p, group * cells + q)->base);
                accu_timing_overlaps(irq.lo, irq.hi, reference.lo, reference.hi);
            }
        }
        for (unsigned slot = 0; slot < slots; ++slot) {
            const unsigned index = group * cells + slot * arms;
            const struct pds_row *const cause = pds2_row(p, index + 2);
            const unsigned opening = pds2_opening(cause);
            const unsigned end = opening + pds_read_response(cause);
            const bool pending = cause->base.clock.base.base.tapped & IP2;
            if (pds2_cases[group].bytes == PDS_BYTES ? pending :
                    (end < 2u * reference.lo && pending) || (opening > 2u * reference.hi && !pending))
                p->header.flags |= BAD_IRQ;

            for (unsigned pair = 0; pair < (survey ? 1u : LEN(active_slots)); ++pair) {
                const struct pds_row *const active = pds2_row(p, index + active_slots[pair]);
                const struct pds_row *const idle = pds2_row(p, index + active_slots[pair] + 1);
                if (!pds2_matched(p, active, idle) || !pds2_matched(p, active, cause) ||
                        (!survey && !pds2_matched(p, active, pds2_row(p, index + 7)))) {
                    p->header.flags |= BAD_PHASE;
                    continue;
                }
                const unsigned edge = opening - (pds2_cases[group].center - 4);
                const int expected = pair < 2 && edge < LEN(stretch) ? stretch[edge] : 0;
                const int signed_reply = (int)pds_read_response(active) - (int)pds_read_response(idle);
                accu_timing_in_range(signed_reply, expected, expected);
            }
        }
    }
}

static void pds2_test(struct accu_result *result, struct pds_packet *p, unsigned profile)
{
    const bool survey = profile == PDS2_SURVEY;
    const unsigned slots = survey ? PDS2_SURVEY_SLOTS : PDS2_DENSE_SLOTS;
    const unsigned arms = survey ? PDS2_SURVEY_ARMS : LEN(pds2_arms);
    const unsigned cells = slots * arms + 2;
    const unsigned expected = cells * LEN(pds2_cases);
    const bool ready = pbd_setup(&p->header, TICKS_READ(), true, PDS2_MAGIC, 3,
                                 sizeof(struct pds_row), expected, 0);
    p->header.full = profile;
    p->header.source = PBP_SOURCE;
    p->header.dest = PBP_DEST;
    p->header.primes[0] = PBP_PRIME;
    p->header.primes[1] = 0;
    p->header.poll = (uintptr_t)CODE + 4 * PDS_OFFSET(pds_cause);
    p->load_pc = (uintptr_t)CODE + 4 * PDS_OFFSET(pds_read);
    p->ref_hash = p->ref_first = p->mi_version = 0;
    accu_after_cleanup(pds_capture);
    if (!ready || pds_end - pds_dispatch > (PDS_CODE_LIMIT - PCS_CODE_BYTES) / 4) {
        p->header.flags = BAD_SETUP;
        goto done;
    }

    data_cache_hit_writeback_invalidate((void *)(PBP_PRIME | 0x80000000), 16);
    *(volatile uint32_t *)(PBP_PRIME | 0xa0000000) = SENTINEL_WORD;
    p->ref_hash = pds_reference();
    p->ref_first = pbp_reference[0];
    p->mi_version = *(volatile const uint32_t *)pds_ports[PDS_MI];
    if (p->ref_first == SENTINEL_WORD) {
        p->header.flags = BAD_DATA;
        goto done;
    }

    const unsigned origin = pds_calibrate(p);
    if (origin == 3) {
        p->header.flags |= BAD_PHASE;
        goto done;
    }
    p->header.complete = 0;
    uint32_t hashes[LEN(pds2_cases)];
    for (unsigned i = 0; i < LEN(pds2_cases); ++i)
        hashes[i] = pds2_reference(pds2_cases[i].bytes);
    unsigned pulse = domain[1];
    for (unsigned i = 0; i < expected; ++i) {
        const unsigned index = profile == PDS2_REVERSE ? expected - 1 - i : i;
        const unsigned group = index / cells;
        const unsigned cell = index % cells;
        const struct pds2_case *const work = &pds2_cases[group];
        const unsigned wanted = domain[1] + work->extra_pulse;
        if (pulse != wanted) {
            pi[DOM1_PWD] = wanted;
            pulse = pi[DOM1_PWD];
            if (pulse != wanted) {
                p->header.flags |= BAD_SETUP;
                break;
            }
        }

        /* Dedicated register-only visits start the Cause loop before the
         * endpoint. Timed read visits take their own fixed late sample.
         * A late positive sample with no prior clear is only an upper bound. */
        const bool quiet = cell >= slots * arms;
        const unsigned irq_age = quiet && work->bytes < PDS_BYTES ? work->center / 2 - 100 : PDS_IRQ_AGE;
        const struct pds2_arm arm = quiet ? (struct pds2_arm){PDS_DRY, true} : pds2_arms[cell % arms];
        struct pds_row *const row = &p->rows[p->header.complete++];
        *row = (struct pds_row){.base = {.visit = group, .bytes = work->bytes, .age = pbp_ages[0],
                                        .observer = arm.port},
                                .pad = quiet ? PDS2_QUIET_PAD : pds2_aperture(work, survey, cell / arms),
                                .active = arm.active};
        row->base.flags = pds_visit(p, row, 2 * origin, irq_age, hashes[group]);
        row->pulse_width = pulse;
        row->completion_gate = irq_age;
        p->header.flags |= row->base.flags;
        if (row->base.flags & (BAD_SETUP | BAD_IRQ | BAD_ACK))
            break;
    }
    pi[DOM1_PWD] = domain[1];
    if (pi[DOM1_PWD] != domain[1])
        p->header.flags |= BAD_SETUP;
    pbd_final_checks(&p->header);
    if (!p->header.flags)
        pds2_grade(p, origin);
done:
    if (p->header.complete != expected)
        p->header.flags |= BAD_SETUP;
    accu_exact(result, p->header.flags, 0);
}
