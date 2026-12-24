enum {
    PDE_SCOPE = 4, PDE_COMPACT = 5, PDE_COMPACT_ID = 2861,
    PDE_FIRST = 32, PDE_LAST = 52, PDE_STEP = 2,
    PDE_SKEWS = (PDE_LAST - PDE_FIRST) / PDE_STEP + 1,
    PDE_SHORT = 3 * PDE_SKEWS,
    PDE_IRQ_CELLS = (PDE_SHORT + 2) * PDV_ORIGINS * PDV_WINDOWS,
    PDE_OLD = 2328, PDE_NEW = 2376,
    PDE_WORD_INVALID = 0x1000, PDE_WORD_PREMATURE = 0x2000, PDE_WORD_STALE = 0x4000,
};
static const uint16_t pde_ages[] PDT_DATA = {2288, PDE_OLD, 2352, PDE_NEW, 2520};
static const uint16_t pde_adjacent[] PDT_DATA = {2344, 2360};
static const uint16_t pde_compact[] PDT_DATA = {PDE_OLD, PDE_NEW};
enum { PDE_AGES = sizeof pde_ages / sizeof *pde_ages,
       PDE_TAP_CELLS = 2 * PDE_AGES * PDV_WINDOWS,
       PDE_COMPACT_CELLS = sizeof pde_compact / sizeof *pde_compact,
       PDE_CELLS = PDE_IRQ_CELLS + PDE_TAP_CELLS + sizeof pde_adjacent / sizeof *pde_adjacent };

_Static_assert(PDE_CELLS * PDV_VISITS == PDE_VISITS, "PDE1 reciprocal packet capacity");

extern const uint32_t pdt_spin_setup[];
extern const uint32_t pde_tap_start[], pde_tap_age[], pde_tap_end[];
extern const uint32_t pde_tap_prefill[], pde_tap_branch[];

static inline unsigned pde_age(unsigned cell, bool compact)
{
    if (compact)
        return pde_compact[cell];
    if (cell < PDE_IRQ_CELLS)
        return 0;
    const unsigned tap = cell - PDE_IRQ_CELLS;
    return tap < PDE_TAP_CELLS ? pde_ages[tap / PDV_WINDOWS % PDE_AGES]
                               : pde_adjacent[tap - PDE_TAP_CELLS];
}

static PDT_CODE unsigned pde_select(struct pdi_row *r, unsigned visit, unsigned cell, bool compact)
{
    r->base.train.visit = visit;
    r->base.train.mode = PDT_HELD;
    if (!compact && cell < PDE_IRQ_CELLS) {
        const unsigned pick = cell / (PDV_ORIGINS * PDV_WINDOWS);
        r->base.placement = cell % PDV_ORIGINS;
        r->base.window = cell / PDV_ORIGINS % PDV_WINDOWS;
        r->buffers = pick < PDE_SHORT ? 1 + pick / PDE_SKEWS : 32;
        r->skew = pick < PDE_SHORT ? PDE_FIRST + PDE_STEP * (pick % PDE_SKEWS)
                                  : 36 + 12 * (pick - PDE_SHORT);
        return 0;
    }

    /* Independent 384-byte visits. The word belongs to buffer two
       even though the raw interrupt follows buffer three. */
    const bool regular = !compact && cell < PDE_IRQ_CELLS + PDE_TAP_CELLS;
    const unsigned tap = regular ? cell - PDE_IRQ_CELLS : 0;
    r->base.placement = 0;
    r->base.window = tap % PDV_WINDOWS;
    r->buffers = 3;
    r->skew = regular ? 36 + 12 * (tap / PDV_WINDOWS / PDE_AGES) : 48;
    return pde_age(cell, compact);
}

static PDT_CODE bool pde_install(void)
{
    const uint32_t start = pdt_pc(pde_tap_start), end = pdt_pc(pde_tap_end);
    if (end - PDT_RUNNER > PDT_RUN_BYTES)
        return false;
    accu_install_code((void *)start, pde_tap_start, end - start);
    return true;
}

static PDT_CODE void pde_observer(unsigned age, bool was_tap)
{
    if ((age != 0) != was_tap) {
        const uint32_t *prefill = age ? pde_tap_prefill : pdt_compare_prefill;
        const uint32_t *entry = age ? pde_tap_branch : pdt_spin_setup;
        accu_install_code((void *)pdt_pc(pdt_runner_prefill), prefill, sizeof *prefill);
        accu_install_code((void *)pdt_pc(pdt_spin_setup), entry, sizeof *entry);
    }
    if (age) {
        const uint32_t gate = (*pde_tap_age & 0xffff0000u) | age;
        accu_install_code((void *)pdt_pc(pde_tap_age), &gate, sizeof gate);
    }
}

static PDT_CODE void pde_bracket(struct pdt_arm *a, unsigned age)
{
    const struct pdt_live *const s = &a->time;
    if (!age) {
        if (s->tap.lo || s->tap.hi || s->tap_word)
            a->flags |= BAD_SETUP;
        return;
    }

    const struct pdt_block *const b = &s->blocks[0];
    if (s->tap.lo - b->issue.hi - age > 16 || s->tap.hi - s->tap.lo > 128 ||
        b->raw.lo - s->tap.hi > PDT_WAIT || b->raw.hi - b->raw.lo > 16)
        a->flags |= BAD_DELIVERY;
}

static PDT_CODE unsigned pde_grade_words(struct pdi_packet *p, unsigned cells, bool compact)
{
    const unsigned word = (p->fixture.source - p->fixture.asset + 252) / 2;
    const uint16_t first = word * 0x9e37u ^ (word >> 3) ^ 0x4567u;
    const uint16_t second = (word + 1) * 0x9e37u ^ ((word + 1) >> 3) ^ 0x4567u;
    unsigned flags = 0;
    for (unsigned i = 0; i < p->complete; ++i) {
        struct pdt_arm *const a = &p->rows[i].base.train;
        const unsigned step = i % cells;
        const unsigned age = pde_age(i / cells ? cells - 1 - step : step, compact);
        if (!age)
            continue;
        const uint32_t upper = a->time.tap_word >> 16, lower = a->time.tap_word & 0xffff;
        if ((upper != first && upper != SENTINEL) || (lower != second && lower != SENTINEL))
            a->flags |= PDE_WORD_INVALID;
        else if (age <= PDE_OLD && (upper != SENTINEL || lower != SENTINEL))
            a->flags |= PDE_WORD_PREMATURE;
        else if (age >= PDE_NEW && (upper != first || lower != second))
            a->flags |= PDE_WORD_STALE;
        flags |= a->flags;
    }
    return flags;
}

static PDT_CODE void pde_grade(const struct pdi_packet *p)
{
    /* Before the line edge, the 128-byte control has already finished
       and stays flat. Grade the separate endpoint shifts for each
       longer prefix, with the empty V controls in their own bands.
       The intervening cuts can intersect a transition and retain raw
       timing. The +36 and +48 witnesses sit outside that aperture. */
    static const struct pdt_band range[PDV_WINDOWS][4] PDT_DATA = {
        {{-12, 12}, {42, 83}, {35, 80}, {32, 83}},
        {{-12, 12}, {23, 62}, {23, 60}, {22, 60}},
    };
    const unsigned arms = PDV_ORIGINS * PDV_WINDOWS;
    for (unsigned visit = 0; visit < PDV_VISITS; ++visit)
        for (unsigned n = 0; n < 4; ++n)
            for (unsigned arm = 0; arm < arms; ++arm) {
                const unsigned early = n < 3 ? n * PDE_SKEWS + (36 - PDE_FIRST) / PDE_STEP : PDE_SHORT;
                const unsigned late = early + (n < 3 ? (48 - 36) / PDE_STEP : 1);
                const struct pdt_live *const a = &pdi_at(p, visit, early * arms + arm)->base.train.time;
                const struct pdt_live *const b = &pdi_at(p, visit, late * arms + arm)->base.train.time;
                const struct pdt_band oa = pdt_subtract(a->blocks[0].issue, a->edge);
                const struct pdt_band ob = pdt_subtract(b->blocks[0].issue, b->edge);
                accu_timing_overlaps(ob.lo - oa.hi, ob.hi - oa.lo, 9, 15);
                const struct pdt_band ca = pdt_arrival(&a->blocks[0], true);
                const struct pdt_band cb = pdt_arrival(&b->blocks[0], true);
                const struct pdt_band limit = range[arm / PDV_ORIGINS][n];
                accu_timing_overlaps(cb.lo - ca.hi, cb.hi - ca.lo, limit.lo, limit.hi);
            }
}
