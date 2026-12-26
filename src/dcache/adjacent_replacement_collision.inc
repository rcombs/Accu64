/* Project onto the line after the compare using each witnessed line.
   At 3093/525 the qualified line period is 2979 + 3/16 Count.
   Some lines have no observed BANK toggle, so ordinals alone would
   shift later brackets by an entire period. */
enum { BANK_PERIOD = 2979, BANK_PERIOD_MARGIN = 2 };

static bool collision_bracket(const struct collision_row *s, int *lo, int *hi)
{
    const struct row *const r = &s->walk;
    if (!s->edge_count)
        return false;
    *lo = INT32_MIN;
    *hi = INT32_MAX;
    for (unsigned i = 0; i < s->edge_count; ++i) {
        const struct bank_edge *const edge = &s->bank[i];
        const int steps = (int)(edge->beam & 0x3fe) / 2 - 2;
        const int32_t since_compare = edge->hi - r->edge[1];
        if (steps < 0 || (since_compare + BANK_PERIOD / 2) / BANK_PERIOD != steps + 1)
            return false;
        const uint32_t base = r->stamp[2] + steps * BANK_PERIOD;
        const int lower = (int32_t)(edge->lo - base) - steps * BANK_PERIOD_MARGIN;
        const int upper = (int32_t)(edge->hi - base) + steps * BANK_PERIOD_MARGIN;
        *lo = lower > *lo ? lower : *lo;
        *hi = upper < *hi ? upper : *hi;
    }
    return *lo <= *hi;
}

static void measure_collision(struct collision_row *s, unsigned cell, bool reverse)
{
    const unsigned plan = cell / (2 * PHASES);
    const bool quiet = plan == COLLISION_PREFIX_COUNT * COLLISION_DELAY_COUNT;
    *s = (struct collision_row){
        .walk = {.pass = reverse, .phase = cell % PHASES, .stride = LINE,
                 .length = collision_prefixes[plan % COLLISION_PREFIX_COUNT],
                 .state = cell / PHASES % 2},
        .delay = quiet ? COLLISION_QUIET : collision_delays[plan / COLLISION_PREFIX_COUNT],
    };
    struct row *const r = &s->walk;
    measure_prepared(r, PACKET.phase_origin, r->phase, false, s);
    if (!s->edge_count || (s->poll_ri ^ r->ri[1]) & ~RI_BANK)
        r->flags |= BAD_EDGE;
    uint32_t ri = s->poll_ri;
    for (unsigned i = 0; i < s->edge_count; ++i) {
        const struct bank_edge *const edge = &s->bank[i];
        if ((ri ^ edge->ri) != RI_BANK || edge->hi - edge->lo > 128)
            r->flags |= BAD_EDGE;
        ri = edge->ri;
    }
}

static void score_collision(struct accu_result *result)
{
    for (unsigned i = 0; i < PACKET.complete; ++i) {
        const struct collision_row *const s = &PACKET.collision[i];
        const struct row *const r = &s->walk;
        /* 39 at phase zero, followed by 37.5 clocks per clean refill
           or 70.5 per dirty replacement. Count rounding follows the
           DPC-relative phase of the opening triplet. */
        const int cadence = r->state == DIRTY ? 141 : 75;
        const int quiet = (78 + (r->length - 1) * cadence + r->phase % 3) / 2;
        const int drain_end = (quiet + 8 + (r->phase & 1) + 1) / 2;
        int lo, hi;
        const bool before_bank = collision_bracket(s, &lo, &hi) &&
                                 drain_end + 32 <= lo && hi <= BANK_PERIOD - 34;
        if (s->delay == COLLISION_QUIET)
            accu_timing_check(result, before_bank, 1, 1);
        if (before_bank)
            score_row(result, r, (struct range){quiet, quiet});
    }
}
