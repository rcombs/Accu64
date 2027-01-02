extern const uint32_t rwd_exception[], rwd_visit[], rwd_end[];

static bool rit_warm_dma(unsigned profile)
{
    return profile >= RWD_FIRST && profile <= RWD_LAST;
}

static unsigned rwd_gap(unsigned profile)
{
    static const unsigned gaps[] = {0, RWD_MIDDLE, RWD_LATE};
    return gaps[profile - RWD_FIRST];
}

static bool rwd_pair_ordered(const struct rwd_pair *pair, uint32_t origin)
{
    return pair->between - pair->before <= pair->after - pair->before &&
           pair->after - origin < RWD_TIMEOUT;
}

static unsigned rwd_grade(const struct rwd_trace *t, unsigned gap)
{
    if (t->done != RWD_OK || (t->pre.si & 0x100bu) || (t->pre.mi & 2) ||
        (t->ready.si & 0x100bu) || (t->ready.mi & 2) ||
        !(t->first.si & 1) || !(t->last_pending.si & 3) || (t->last_pending.mi & 2) ||
        ((t->edge.si & 3) && !(t->edge.mi & 2)) ||
        (t->complete.si & 0x100bu) != 0x1000u || !(t->complete.mi & 2))
        return RIT_BAD_SETUP;
    if (t->guard_left != RWD_GUARD || t->guard_right != (uint32_t)~RWD_GUARD ||
        t->dram_restored != t->dram_old || (t->ack_si & 0x100bu) || (t->ack_mi & 2))
        return RIT_BAD_RESTORE;

    const uint32_t offer = t->offer[0];
    const struct rwd_pair *const order[] = {&t->first, &t->last_pending, &t->edge,
                                          &t->last_partial, &t->complete};
    for (unsigned i = 0; i < sizeof order / sizeof order[0]; ++i)
        if (!rwd_pair_ordered(order[i], offer))
            return RIT_BAD_COUNT;
    if (t->gap != gap || t->ready.before - t->pre.after < gap || offer - t->pre.after > gap + 256u ||
        !rwd_pair_ordered(&t->ready, t->pre.after) || offer - t->ready.after >= 256u ||
        rvw_half(t->offer) < 0 || t->offer_after - t->offer[2] >= RWD_TIMEOUT ||
        t->first.before - t->offer_after >= RWD_TIMEOUT ||
        t->edge.before - t->last_pending.after >= RWD_TIMEOUT ||
        t->complete.before - t->last_partial.after >= RWD_TIMEOUT ||
        rvw_half(t->ram.open) < 0 || t->ram.open[0] - t->complete.after < RVQ_NEXT ||
        t->ram.open[0] - t->complete.after >= RVQ_NEXT + 1024u ||
        t->ram.close[0] - t->ram.open[2] >= RWD_TIMEOUT ||
        t->ram.close[2] - t->ram.close[0] >= RVQ_NEXT ||
        t->ram.close[1] - t->ram.close[0] > t->ram.close[2] - t->ram.close[0])
        return RIT_BAD_COUNT;
    return 0;
}

struct rwd_range {
    int32_t lo, hi;
};

enum {
    /* The original console implies +22787..22918 clocks to service.
       Round outward to serial periods and leave one more at each end. */
    RWD_GATE_LO = 236 * RVF_PERIOD, RWD_GATE_HI = 240 * RVF_PERIOD,
    /* Cold Watch entered at +2884..2886. Leave a period each way when
       ErrorEPC cannot locate restart in the straight-line wait. */
    RWD_WATCH_LO = 2884 - RVF_PERIOD, RWD_WATCH_HI = 2886 + RVF_PERIOD,
    /* The settled BUSY and IRQ intervals cover 13267..13586 clocks.
       Round outward and allow four more periods for launch/return phase. */
    RWD_SETTLED_LO = 134 * RVF_PERIOD, RWD_SETTLED_HI = 146 * RVF_PERIOD,
    RWD_SERVICE_MARGIN = 4 * RVF_PERIOD,
    RWD_RAM_LO = 18 * RVF_PERIOD, RWD_RAM_HI = 25 * RVF_PERIOD,
    RWD_ISSUE_SLOT = 9,
};

static struct rwd_range rwd_intersect(struct rwd_range a, struct rwd_range b)
{
    return (struct rwd_range){a.lo > b.lo ? a.lo : b.lo, a.hi < b.hi ? a.hi : b.hi};
}

static int32_t rwd_clocks(uint32_t count, uint32_t origin)
{
    return (int32_t)(2u * (count - origin));
}

static struct rwd_range rwd_offer(const struct rwd_trace *t, uint32_t origin)
{
    return (struct rwd_range){
        rwd_clocks(t->offer[0], origin) + rvw_half(t->offer) + RWD_ISSUE_SLOT,
        rwd_clocks(t->offer_after, origin) + 1,
    };
}

static struct rwd_range rwd_endpoint(const struct rwd_trace *t, uint32_t origin, bool irq)
{
    const bool first_edge = irq ? (t->edge.mi & 2) != 0 : !(t->edge.si & 3);
    const struct rwd_pair *prev = first_edge ? &t->last_pending : &t->last_partial;
    const struct rwd_pair *next = first_edge ? &t->edge : &t->complete;
    return (struct rwd_range){
        rwd_clocks(irq ? prev->between : prev->before, origin),
        rwd_clocks(irq ? next->after : next->between, origin) + 1,
    };
}

static struct rwd_range rwd_settled_service(const struct rwd_trace *t, bool irq)
{
    const uint32_t origin = t->offer[0];
    const struct rwd_range offer = rwd_offer(t, origin), end = rwd_endpoint(t, origin, irq);
    return rwd_intersect((struct rwd_range){end.lo - offer.hi, end.hi - offer.lo},
                         (struct rwd_range){RWD_SETTLED_LO, RWD_SETTLED_HI});
}

static struct rwd_range rwd_possible_start(struct rwd_range end, struct rwd_range service)
{
    return (struct rwd_range){
        end.lo - service.hi - RWD_SERVICE_MARGIN,
        end.hi - service.lo + RWD_SERVICE_MARGIN,
    };
}

static struct rwd_range rwd_ram_service(const struct rvd_cut *ram)
{
    const int half = rvw_half(ram->close);
    const int32_t span = rwd_clocks(ram->close[0], ram->open[0]) - rvw_half(ram->open) - RWD_ISSUE_SLOT;
    return (struct rwd_range){span + (half == 1), span + (half != 0)};
}

static unsigned rwd_timing_grade(const struct rwd_record *r)
{
    const struct rwd_range settled_irq = rwd_settled_service(&r->pre, true);
    const struct rwd_range settled_busy = rwd_settled_service(&r->pre, false);
    const struct rwd_range ram_window = {RWD_RAM_LO, RWD_RAM_HI};
    const struct rwd_range pre_ram = rwd_intersect(rwd_ram_service(&r->pre.ram), ram_window);
    if (settled_irq.lo > settled_irq.hi || settled_busy.lo > settled_busy.hi || pre_ram.lo > pre_ram.hi)
        return RIT_BAD_COUNT;
    const struct rwd_range ram = rwd_intersect(rwd_ram_service(&r->early.ram), ram_window);
    if (ram.lo > ram.hi || ram.lo > pre_ram.hi + RWD_SERVICE_MARGIN ||
        ram.hi < pre_ram.lo - RWD_SERVICE_MARGIN)
        return RIT_BAD_COUNT;

    const struct rvw_hit *const hit = &r->vector.reset;
    const int issue_half = rvw_half(hit->issue), watch_half = rvw_half(hit->vector);
    const bool clean = r->vector.region == RVW_CLEAN && issue_half >= 0;
    const uint32_t origin = clean ? hit->issue[2] : hit->vector[0];
    const int32_t first = clean ? (int32_t)r->vector.slots + issue_half : watch_half == 1;
    const int32_t last = clean ? first : watch_half != 0;
    const struct rwd_range offer = rwd_offer(&r->early, origin);
    const struct rwd_range irq = rwd_possible_start(rwd_endpoint(&r->early, origin, true), settled_irq);
    const struct rwd_range busy = rwd_possible_start(rwd_endpoint(&r->early, origin, false), settled_busy);

    /* Both observers must admit the same effective start: the offer
       or the warm service release, whichever comes later. Use the
       same Watch half for both if restart cannot be reconstructed. */
    for (int32_t delta = first; delta <= last; ++delta) {
        const int32_t gate_lo = delta + RWD_GATE_LO - (clean ? 0 : RWD_WATCH_HI);
        const int32_t gate_hi = delta + RWD_GATE_HI - (clean ? 0 : RWD_WATCH_LO);
        const struct rwd_range eligible = {offer.lo > gate_lo ? offer.lo : gate_lo,
                                           offer.hi > gate_hi ? offer.hi : gate_hi};
        const struct rwd_range start = rwd_intersect(eligible, rwd_intersect(irq, busy));
        if (start.lo <= start.hi)
            return 0;
    }
    return RIT_BAD_COUNT;
}

static bool rwd_prepare(unsigned profile)
{
    const size_t bytes = (rwd_end - rwd_exception) * sizeof(uint32_t);
    if (bytes > RWD_CODE_BYTES)
        return false;
    volatile struct rwd_trace *const pre = (void *)RVD_PRE;
    volatile struct rwd_trace *const early = (void *)RVD_EARLY;
    *pre = (struct rwd_trace){0};
    *early = (struct rwd_trace){0};
    *(volatile uint32_t *)(RWD_BUFFER - 4) = RWD_GUARD;
    *(volatile uint32_t *)(RWD_BUFFER + 64) = (uint32_t)~RWD_GUARD;
    accu_install_code((void *)RVD_CODE, rwd_exception, bytes);
    void (*const visit)(volatile struct rwd_trace *, unsigned) =
        (void *)(RVD_CODE + 4 * (rwd_visit - rwd_exception));
    visit(pre, RWD_LATE);
    const struct rwd_trace settled = *pre;
    if (rwd_grade(&settled, RWD_LATE))
        return false;
    *(volatile uint32_t *)RVD_ORDER = rwd_gap(profile);
    const uintptr_t exit = RVW_HANDLER + 4 * (rvw_handler_exit - rvw_handler);
    accu_install_code((void *)exit, rvd_jump, 2 * sizeof(uint32_t));
    return true;
}

static void rwd_read_reset(struct rit_packet *p)
{
    struct rwd_record *const r = &p->warm_dma;
    r->pre = *(volatile struct rwd_trace *)RVD_PRE;
    r->early = *(volatile struct rwd_trace *)RVD_EARLY;
    p->failed |= rwd_grade(&r->pre, RWD_LATE) | rwd_grade(&r->early, rwd_gap(p->profile));
    if (p->watch_start - r->pre.ram.close[2] >= p->budget ||
        r->early.pre.before - r->vector.reset.vector[0] >= p->budget ||
        p->ipl3_first - r->early.ram.close[2] >= p->budget)
        p->failed |= RIT_BAD_ANCHOR;
    if (!p->failed)
        p->failed |= rwd_timing_grade(r);
}
