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
}
