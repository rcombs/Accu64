/* Keep the two established 136-byte source geometries and the domain
   tuple. A phase-zero epoch follows the measured BANK bracket. Shift
   the DMA offer within it while the timed visitor stays on its own
   absolute PClock. The delay code never accesses cartridge registers. */
static const struct { unsigned lo, hi, recovery; } dense_edges[] = {
    {2520, 2552, 2529}, {2632, 2668, 2647},
};
enum { RECOVERY_MARGIN = 9 };
static const unsigned dense_preceding[] = {120, 80, 48, 24, 12, 6};

static unsigned dense_grade(unsigned geometry, unsigned age, unsigned phase, unsigned kind)
{
    /* The original-console scout located the transition relative to
       WR_LEN, with the same result after moving the offer. Keep nine
       clocks between it and each graded flank. The one-clock cuts
       around the transition still export their observed results. */
    if (!is_pio(kind))
        return RACE;
    const unsigned recovery = dense_edges[geometry].recovery + phase;
    if (age == recovery - RECOVERY_MARGIN)
        return RECOVERY_EARLY;
    if (age == recovery + RECOVERY_MARGIN)
        return RECOVERY_LATE;
    return RACE;
}

static unsigned dense_order(unsigned i, unsigned n, bool reverse)
{
    return reverse ? n - 1 - i : i;
}

static bool dense_tags(const struct packet *p)
{
    const uint32_t a = pattern(p->pio_source + 4, p->asset);
    const uint32_t b = pattern(p->pio_source + 8, p->asset);
    if (a == b || a == p->pio_word || b == p->pio_word ||
        p->pio_word == OLD || a == OLD || b == OLD)
        return false;
    for (unsigned g = WITHIN; g <= CROSS; ++g)
        for (unsigned offset = 0; offset + 4 <= PBC_BYTES; offset += 2) {
            const uint32_t word = pattern(p->dma_source[g] + offset, p->asset);
            if (word == a || word == b || word == p->pio_word)
                return false;
        }
    return true;
}

static void dense_branch(const uint32_t *slot, const uint32_t *target)
{
    const uint32_t branch = 0x10000000u | (uint16_t)(target - slot - 1);
    accu_install_code(CODE + (slot - pbc_start) * 4, &branch, sizeof branch);
}

static bool dense_take(struct packet *p, const struct plan *plan, unsigned reverse, unsigned phase)
{
    if (p->expected == MAX_ROWS) {
        p->flags |= BAD_SETUP;
        return false;
    }
    ++p->expected;
    return visit(plan, reverse, phase, true);
}

static bool enable_dense(struct packet *p)
{
    if (!dense_tags(p) || read_domain() != DENSE_DOMAIN) {
        p->flags |= BAD_SETUP;
        return false;
    }
    dense_branch(pbc_offer_gate, pbc_dense_offer);
    dense_branch(pbc_probe_gate, pbc_dense_probe);
    return true;
}

static void dense_recovery(struct packet *p)
{
    if (!enable_dense(p))
        return;

    const bool reverse = p->profile == DENSE_REVERSE;
    static const unsigned visitors[] = {PIO, PIO_ALT, REGISTER, CURSOR, LAST, RAW_MI, STATUS};
    enum { CORE = 3, PRELUDE = 2 };
    const unsigned n_visitors = sizeof visitors / sizeof *visitors;
    const unsigned preceding = sizeof dense_preceding / sizeof *dense_preceding;
    for (unsigned g = 0; g < sizeof dense_edges / sizeof *dense_edges; ++g) {
        const unsigned geo = dense_order(g, sizeof dense_edges / sizeof *dense_edges, reverse);
        const unsigned lo = dense_edges[geo].lo, hi = dense_edges[geo].hi;
        const unsigned middle = (hi + lo) / 2;
        const unsigned ages = hi - lo + 1;
        const struct plan controls[] = {
            {geo, LIVE_DMA, UNPROBED, RACE, 0},
            {geo, LIVE_DMA, PIO, REJECT_CONTROL, 1280},
            {geo, LIVE_DMA, PIO_ALT, REJECT_CONTROL, 1280},
            {geo, LIVE_DMA, REGISTER, RACE, 1280},
            {geo, LIVE_DMA, CURSOR, RACE, 1280},
            {geo, PARKED, PIO, KNOWN_ORDER, middle},
            {geo, PARKED, PIO_ALT, KNOWN_ORDER, middle},
            {geo, PARKED, REGISTER, RACE, middle},
            {geo, PARKED, PIO, KNOWN_ORDER, middle + 1},
            {geo, PARKED, PIO_ALT, KNOWN_ORDER, middle + 1},
            {geo, PARKED, REGISTER, RACE, middle + 1},
            {geo, LIVE_DMA, PIO, KNOWN_ORDER, 4200},
            {geo, LIVE_DMA, PIO_ALT, KNOWN_ORDER, 4200},
            {geo, LIVE_DMA, REGISTER, RACE, 4200},
        };
        const unsigned controls_count = sizeof controls / sizeof *controls;
        for (unsigned p_index = 0; p_index < 2; ++p_index) {
            const unsigned phase = 3 * dense_order(p_index, 2, reverse);
            const unsigned steps = ages + controls_count + preceding;
            for (unsigned j = 0; j < steps; ++j) {
                const unsigned step = dense_order(j, steps, reverse);
                if (step < controls_count) {
                    if (!dense_take(p, &controls[step], reverse, phase))
                        return;
                    continue;
                }
                const unsigned i = step - controls_count;
                if (i < preceding) {
                    /* A short observer-only prelude can catch the last
                       incomplete cart cursor before the dense PIO grid. */
                    const unsigned n = i < preceding - 2 ? PRELUDE : n_visitors - 2;
                    for (unsigned v = 0; v < n; ++v) {
                        const unsigned kind = visitors[2 + dense_order(v, n, reverse)];
                        const struct plan plan = {geo, LIVE_DMA, kind, RACE, lo - dense_preceding[i]};
                        if (!dense_take(p, &plan, reverse, phase))
                            return;
                    }
                    continue;
                }
                /* Keep the two primers and MI_VERSION at every cut.
                   The four extra observers get separate, sparser
                   visits and still share this cut's MI_VERSION peer. */
                const unsigned cut = i - preceding;
                const unsigned n = cut % 3 == 0 ? n_visitors : CORE;
                for (unsigned v = 0; v < n; ++v) {
                    const unsigned kind = visitors[dense_order(v, n, reverse)];
                    const unsigned age = lo + cut;
                    const struct plan plan = {geo, LIVE_DMA, kind, dense_grade(geo, age, phase, kind), age};
                    if (!dense_take(p, &plan, reverse, phase))
                        return;
                }
            }
        }
    }
}

static const struct accu_parameter_range pbc_parameters[] = {
    {ACCU_RECIPROCAL_FORWARD, ACCU_RECIPROCAL_COMPACT, 1, "Forward, reverse, compact"},
    {DENSE_FORWARD, DENSE_REVERSE, 1, "Single-clock PIO recovery sweeps"},
    {RETURN_FORWARD, RETURN_REVERSE, 1, "Phase-matched dependent PI return timing"},
};
static const struct accu_parameters pbc_schema = {
    .ranges = pbc_parameters, .range_count = sizeof pbc_parameters / sizeof *pbc_parameters,
};
const struct accu_test_meta accu_meta_4034 = {.parameters = &pbc_schema};
