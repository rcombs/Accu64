enum {
    PDE_SCOPE = 4,
    PDE_FIRST = 32, PDE_LAST = 52, PDE_STEP = 2,
    PDE_SKEWS = (PDE_LAST - PDE_FIRST) / PDE_STEP + 1,
    PDE_SHORT = 3 * PDE_SKEWS,
    PDE_IRQ_CELLS = (PDE_SHORT + 2) * PDV_ORIGINS * PDV_WINDOWS,
};
static const uint16_t pde_ages[] PDT_DATA = {2288, 2328, 2352, 2376, 2520};
enum { PDE_AGES = sizeof pde_ages / sizeof *pde_ages,
       PDE_CELLS = PDE_IRQ_CELLS + 2 * PDE_AGES * PDV_WINDOWS };

_Static_assert((unsigned)PDE_CELLS == PDI_CELLS, "PDE1 uses the same packet capacity as PDI1");

extern const uint32_t pdt_spin_setup[];
extern const uint32_t pde_tap_start[], pde_tap_age[], pde_tap_end[];
extern const uint32_t pde_tap_prefill[], pde_tap_branch[];

static PDT_CODE unsigned pde_select(struct pdi_row *r, unsigned visit, unsigned cell)
{
    r->base.train.visit = visit;
    r->base.train.mode = PDT_HELD;
    if (cell < PDE_IRQ_CELLS) {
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
    const unsigned tap = cell - PDE_IRQ_CELLS;
    r->base.placement = 0;
    r->base.window = tap % PDV_WINDOWS;
    r->buffers = 3;
    r->skew = 36 + 12 * (tap / PDV_WINDOWS / PDE_AGES);
    return pde_ages[tap / PDV_WINDOWS % PDE_AGES];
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

static PDT_CODE void pde_guard(const struct pdt_fixture *f, struct pdt_arm *a, unsigned age)
{
    const struct pdt_live *const s = &a->time;
    if (!age) {
        if (s->tap.lo || s->tap.hi || s->tap_word)
            a->flags |= BAD_SETUP;
        return;
    }

    const unsigned word = (f->source - f->asset + 252) / 2;
    const uint16_t first = word * 0x9e37u ^ (word >> 3) ^ 0x4567u;
    const uint16_t second = (word + 1) * 0x9e37u ^ ((word + 1) >> 3) ^ 0x4567u;
    const uint32_t upper = s->tap_word >> 16, lower = s->tap_word & 0xffff;
    if ((upper != first && upper != SENTINEL) || (lower != second && lower != SENTINEL))
        a->flags |= BAD_DATA;
    /* The middle cuts report the loaded value and aperture. A sufficiently
       early cut still has both canaries and the late cut has both halves. */
    if ((age == pde_ages[0] && (upper != SENTINEL || lower != SENTINEL)) ||
        (age == pde_ages[PDE_AGES - 1] && (upper != first || lower != second)))
        a->flags |= BAD_DATA;

    const struct pdt_block *const b = &s->blocks[0];
    if (s->tap.lo - b->issue.hi - age > 16 || s->tap.hi - s->tap.lo > 128 ||
        b->raw.lo - s->tap.hi > PDT_WAIT || b->raw.hi - b->raw.lo > 16)
        a->flags |= BAD_DELIVERY;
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
