enum { RETURN_AROUND_PACKET = 1, RETURN_PARKED = 2, RETURN_EXPANDED = 4, RETURN_OBSERVER_ONLY = 8 };

/* The relative cuts use the existing PBC1 recovery stamp. The actual LW
   issues three CPU clocks after that stamp. Keep tag/error classification
   diagnostic at the close cuts and grade it independently on the flanks. */
static const struct {
    int16_t age;
    uint8_t flags, known;
    unsigned observers;
} return_cuts[] = {
    {1280, 0, RECOVERY_EARLY, 1u << CURSOR},
    {1281, 0, RECOVERY_EARLY, 0},
    {-9, RETURN_AROUND_PACKET | RETURN_OBSERVER_ONLY, RACE, 1u << LAST},
    {-7, RETURN_AROUND_PACKET, RACE, 1u << CURSOR},
    {-6, RETURN_AROUND_PACKET, RACE, (1u << CURSOR) | (1u << LAST)},
    {-5, RETURN_AROUND_PACKET, RACE, 0},
    {-4, RETURN_AROUND_PACKET | RETURN_EXPANDED, RACE, 0},
    {-3, RETURN_AROUND_PACKET, RACE, (1u << CURSOR) | (1u << LAST)},
    {-2, RETURN_AROUND_PACKET, RACE, 0},
    {-1, RETURN_AROUND_PACKET, RACE, (1u << STATUS) | (1u << RAW_MI)},
    {0, RETURN_AROUND_PACKET, RACE, (1u << CURSOR) | (1u << LAST) | (1u << RAW_MI)},
    {1, RETURN_AROUND_PACKET | RETURN_EXPANDED, RACE, 0},
    {2, RETURN_AROUND_PACKET, RACE, 0},
    {3, RETURN_AROUND_PACKET, RACE, (1u << STATUS) | (1u << RAW_MI)},
    {9, RETURN_AROUND_PACKET | RETURN_EXPANDED, RECOVERY_LATE, 0},
    {4200, 0, KNOWN_ORDER, 0},
    {4201, 0, KNOWN_ORDER, 0},
    {4200, RETURN_PARKED, KNOWN_ORDER, 0},
    {4201, RETURN_PARKED, KNOWN_ORDER, 0},
};

static int32_t return_recovery_age(unsigned geometry, unsigned phase)
{
    return dense_edges[geometry].recovery + phase;
}

static void return_sweep(struct packet *p, bool compact)
{
    if (!enable_dense(p))
        return;
    const bool reverse = p->profile == RETURN_REVERSE;
    const unsigned cuts = sizeof return_cuts / sizeof *return_cuts;
    for (unsigned g = 0; g < 2; ++g) {
        const unsigned geometry = dense_order(g, 2, reverse);
        for (unsigned h = 0; h < 2; ++h) {
            const unsigned phase = 3 * dense_order(h, 2, reverse);
            const int32_t recovery = return_recovery_age(geometry, phase);
            for (unsigned i = 0; i < cuts; ++i) {
                const unsigned index = dense_order(i, cuts, reverse);
                const unsigned flags = return_cuts[index].flags;
                if (compact && (flags & RETURN_EXPANDED))
                    continue;
                const int32_t age = return_cuts[index].age + (flags & RETURN_AROUND_PACKET ? recovery : 0);
                const unsigned active = flags & RETURN_PARKED ? PARKED : LIVE_DMA;
                const unsigned pio = flags & RETURN_OBSERVER_ONLY ? 0 : (1u << PIO) | (1u << PIO_ALT);
                const unsigned visits = return_cuts[index].observers | (1u << REGISTER) | pio;
                for (unsigned j = 0; j <= RAW_MI; ++j) {
                    const unsigned kind = dense_order(j, RAW_MI + 1, reverse);
                    if (!(visits & (1u << kind)))
                        continue;
                    const unsigned known = is_pio(kind) ? return_cuts[index].known : RACE;
                    const struct plan plan = {geometry, active, kind, known, age};
                    if (!dense_take(p, &plan, reverse, phase))
                        return;
                }
            }
        }
    }
}

/* Count advances every other PClock (VR4300 User's Manual §6.3.3).
   Match the half from each 3/5 triplet, with the dependent OR and
   branch delay slot in the measured interval. */
static int32_t return_clocks(const struct row *r)
{
    return 2 * (int32_t)(r->c.close[0] - r->c.open[2]) + (int32_t)half(r->c.close) - (int32_t)half(r->c.open);
}

static int32_t expected_return(const struct row *r, unsigned late)
{
    const int32_t age = r->plan.age;
    const unsigned residue = age % 3;
    if (r->plan.kind == REGISTER)
        return 19 - (residue == 2);
    if (!(r->pi_status & PI_ERROR))
        return 221 + (residue == 1);
    const int32_t since_edge = age - return_recovery_age(r->plan.geometry, r->c.phase) - 3 * (int32_t)late;
    /* In the final packet, the rejected return closes at one common
       PClock across six consecutive openings. Earlier rejects retain
       the phase-conditioned local service interval. */
    if (since_edge >= -6 && since_edge < 0)
        return 31 - since_edge;
    return 32 + (residue == 1);
}

static bool same_return_cut(const struct row *a, const struct row *b)
{
    return a->plan.geometry == b->plan.geometry && a->plan.active == b->plan.active &&
           a->plan.age == b->plan.age && a->c.phase == b->c.phase;
}

static bool matched_return(const struct row *r, const struct row *peer)
{
    const uint32_t a = r->c.dense.epoch, b = peer->c.dense.epoch;
    return r->c.bank == peer->c.bank && r->c.dense.domain == peer->c.dense.domain &&
           a - r->c.ri.hi <= b - peer->c.ri.lo && b - peer->c.ri.hi <= a - r->c.ri.lo &&
           r->c.open[2] - a == peer->c.open[2] - b && half(r->c.open) == half(peer->c.open);
}

/* The original one-clock sweep and the short return schedule can
   publish the last RDRAM word three clocks apart at identical nominal
   issue stamps. Independent LAST visitors identify the phase before
   grading PIO latency. Require both bracketing controls and retain
   the middle word. No PIO timing or tag selects its own expectation. */
static bool return_publication_phase(const struct packet *p, unsigned first, unsigned phase[2][2])
{
    unsigned witness[2][2] = {{0}};
    for (unsigned i = first; i < p->count; ++i) {
        const struct row *const r = &p->rows[i];
        if (r->plan.kind != LAST || r->flags)
            continue;
        const unsigned geo = r->plan.geometry, slot = r->c.phase / 3;
        const int32_t age = r->plan.age - return_recovery_age(geo, r->c.phase);
        const bool old = r->c.value == OLD;
        if (age == -9 && old)
            witness[geo][slot] |= 1;
        if (age == -6) {
            witness[geo][slot] |= 2;
            phase[geo][slot] = old;
        }
        if (age == -3 && !old)
            witness[geo][slot] |= 4;
    }
    return witness[WITHIN][0] == 7 && witness[WITHIN][1] == 7 &&
           witness[CROSS][0] == 7 && witness[CROSS][1] == 7;
}

static void score_return(struct accu_result *result, struct packet *p)
{
    const unsigned first = p->profile ? 0 : COMPACT_LEGACY_ROWS;
    unsigned phase[2][2] = {{0}};
    const bool resolved = return_publication_phase(p, first, phase);
    if (!resolved)
        p->flags |= BAD_CLOCK;
    for (unsigned i = first; i < p->count;) {
        unsigned end = i, registers = 0, primers = 0;
        struct row *peer = NULL;
        for (; end < p->count && same_return_cut(&p->rows[i], &p->rows[end]); ++end) {
            struct row *const r = &p->rows[end];
            if (r->plan.kind == REGISTER) {
                peer = r;
                ++registers;
            }
            if (r->plan.kind == PIO)
                primers |= 1;
            if (r->plan.kind == PIO_ALT)
                primers |= 2;
        }
        const struct row *const opening = &p->rows[i];
        const int32_t recovery = return_recovery_age(opening->plan.geometry, opening->c.phase);
        const bool publication_control = opening->plan.age == recovery - 9;
        if (registers != 1 || primers != (publication_control ? 0 : 3)) {
            p->flags |= BAD_CLOCK;
            break;
        }
        const unsigned late = phase[peer->plan.geometry][peer->c.phase / 3];
        const int32_t control = return_clocks(peer), control_expected = expected_return(peer, late);
        for (; i < end; ++i) {
            struct row *const r = &p->rows[i];
            const bool packet_reject = r->plan.age >= recovery - 7 && r->plan.age <= recovery + 3 &&
                                       (r->pi_status & PI_ERROR);
            if (!matched_return(r, peer)) {
                r->flags |= BAD_CLOCK;
            } else if (!r->flags && !(peer->flags & ~BAD_LATENCY) &&
                       (r == peer || (is_pio(r->plan.kind) && (resolved || !packet_reject)))) {
                const int32_t clocks = return_clocks(r), expected = expected_return(r, late);
                accu_timing_check(result, clocks, expected, expected);
                if (r != peer)
                    accu_timing_check(result, clocks - control, expected - control_expected, expected - control_expected);
                if (clocks != expected || (r != peer && control != control_expected))
                    r->flags |= BAD_LATENCY;
            }
            p->flags |= r->flags;
        }
    }
    /* Publish an invalid phase as an exact failure while keeping timing
       misses from the independently qualified rows in the packet. */
    if (p->flags & BAD_CLOCK)
        accu_exact(result, p->flags & ~BAD_LATENCY, 0);
}
