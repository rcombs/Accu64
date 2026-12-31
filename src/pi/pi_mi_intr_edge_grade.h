static int mie_span(const struct ptm_row *r)
{
    const struct prd_clock *const c = &r->clock;
    return 2 * (c->tap.hi - c->tap.lo) + (c->irq.word - c->tap.hi) - (c->irq.hi - c->irq.lo);
}

static unsigned mie_value_flags(const struct mie_packet *p, const struct ptm_row *r)
{
    const bool rsp = p->mode == MIE_SP_EDGE;
    const uint32_t bit = rsp ? MIE_SP_IRQ : MI_PI;
    const uint32_t value = r->clock.tap.word;
    if (!(r->mi & bit) || !(r->cause & IP2))
        return BAD_IRQ;
    if ((r->mi & ~bit) != (p->pending & ~bit))
        return BAD_SETUP;
    if (r->port == MIE_VERSION)
        return value == p->version ? 0 : BAD_DATA;
    if (r->port == MIE_INTR)
        return (value & ~bit) == (p->pending & ~bit) ? 0 : BAD_DATA;
    const unsigned done = rsp ? SP_STATUS_HALTED | SP_STATUS_BROKE : PI_IRQ;
    const unsigned state = value & (rsp ? done : 15);
    return state == done || state == (rsp ? 0 : PI_DMA_BUSY) ? 0 : BAD_DATA;
}

static unsigned mie_first_set(unsigned phase, unsigned port, bool rsp)
{
    static const uint16_t sp_cuts[3][2] = {{203, 195}, {203, 196}, {202, 195}};
    return rsp ? sp_cuts[phase % 3][port] : ptm_page_cuts[0][phase % 3][port];
}

static bool mie_is_set(const struct ptm_row *r, bool rsp)
{
    const unsigned bit = r->port == MIE_INTR ? (rsp ? MIE_SP_IRQ : MI_PI) :
                                              (rsp ? SP_STATUS_BROKE : PI_IRQ);
    return (r->clock.tap.word & bit) != 0;
}

static void mie_score(struct accu_result *result, struct mie_packet *p)
{
    const unsigned arms = p->mode == MIE_TIMING ? 4 : 3;
    for (unsigned start = 0; start < p->header.complete; start += arms) {
        const struct ptm_row *independent[2] = {0}, *dependent[2] = {0};
        struct band launch = {INT32_MIN, INT32_MAX}, bank = launch;
        for (unsigned i = 0; i < arms; ++i) {
            const struct ptm_row *const r = &p->rows[start + i];
            ptm_intersect(r, &launch, &bank);
            if (p->mode == MIE_TIMING) {
                const unsigned issue = ((r->clock.tap_address & PTM_PHASE_MASK) + r->clocks + 1) % 3;
                const int clocks = 14 - (issue == 2) + r->visit;
                accu_timing_check(result, mie_span(r), clocks, clocks);
                (r->visit ? dependent : independent)[r->port == MIE_VERSION] = r;
            } else if (r->port != MIE_VERSION) {
                const bool rsp = p->mode == MIE_SP_EDGE;
                const unsigned cut = mie_first_set(r->clock.tap_address & PTM_PHASE_MASK, r->port, rsp);
                if (mie_is_set(r, rsp))
                    accu_timing_check(result, r->clocks, cut, INT32_MAX);
                else
                    accu_timing_check(result, r->clocks, 0, cut - 1);
            }
        }
        if (launch.lo > launch.hi || bank.lo > bank.hi)
            p->header.flags |= BAD_PHASE;
        if (p->mode == MIE_TIMING) {
            for (unsigned i = 0; i < 2; ++i)
                accu_timing_check(result, mie_span(dependent[i]) - mie_span(independent[i]), 1, 1);
            accu_timing_check(result, mie_span(independent[0]) - mie_span(independent[1]), 0, 0);
            accu_timing_check(result, mie_span(dependent[0]) - mie_span(dependent[1]), 0, 0);
        }
    }
    if (p->header.flags)
        accu_exact(result, p->header.flags, 0);
}
