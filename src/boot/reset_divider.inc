#define RVD_PRE_TRACE (*(volatile struct rvd_trace *)RVD_PRE)
#define RVD_EARLY_TRACE (*(volatile struct rvd_trace *)RVD_EARLY)

extern const uint32_t rvd_exception[], rvd_visit[], rvd_end[], rvd_jump[];
extern const uint32_t rvw_handler_exit[];

static bool rit_vector_divider(unsigned profile)
{
    return profile >= RVD_FIRST && profile <= RVD_LAST;
}

static bool rvd_prepare(bool reverse)
{
    const size_t bytes = (rvd_end - rvd_exception) * sizeof(uint32_t);
    if (bytes > RVD_CODE_BYTES)
        return false;
    RVD_PRE_TRACE = (struct rvd_trace){0};
    RVD_EARLY_TRACE = (struct rvd_trace){0};
    *(volatile uint32_t *)RVD_ORDER = reverse;
    accu_install_code((void *)RVD_CODE, rvd_exception, bytes);

    /* The same cached body calibrates the settled return edge before
       the RVW wait. The patch reaches it only after the early tags. */
    void (*const visit)(volatile struct rvd_trace *, unsigned) =
        (void *)(RVD_CODE + 4 * (rvd_visit - rvd_exception));
    visit(&RVD_PRE_TRACE, reverse);
    const uintptr_t exit = RVW_HANDLER + 4 * (rvw_handler_exit - rvw_handler);
    accu_install_code((void *)exit, rvd_jump, 2 * sizeof(uint32_t));
    return true;
}

static unsigned rvd_phase(uint32_t count, uint32_t origin, unsigned half)
{
    return (2 * ((count - origin) % 3u) + half) % RVD_PHASES;
}

static unsigned rvd_grade_trace(const struct rvd_trace *t, bool reverse, uint32_t origin,
                                uint32_t *mask)
{
    if (t->done != RVD_READS || (t->pre_si | t->post_si) & 3u ||
        ((t->pre_si ^ t->post_si) & 0x1008u) || ((t->pre_mi ^ t->post_mi) & 2u))
        return RIT_BAD_SETUP;

    unsigned possible = (1u << RVD_PHASES) - 1;
    uint32_t previous = t->quiet_start;
    unsigned failed = 0;
    for (unsigned i = 0; i < RVD_READS; ++i) {
        const struct rvd_cut *const cut = &t->cut[i];
        const int open_half = rvw_half(cut->open);
        const int close_half = rvw_half(cut->close);
        const uint32_t age = cut->open[0] - previous;
        const uint32_t span = cut->close[0] - cut->open[2];
        const uint32_t middle = cut->close[1] - cut->close[0];
        const uint32_t end = cut->close[2] - cut->close[0];
        if (open_half < 0 || age < RVD_QUIET || age > RVD_QUIET + 256u ||
            span < 16 || span > 65536u || !middle || middle >= end || end >= RVD_QUIET)
            failed |= RIT_BAD_COUNT;
        if (i && open_half >= 0) {
            const unsigned phase = rvd_phase(cut->open[0], t->cut[0].close[0], open_half);
            if (phase != (reverse ? RVD_PHASES - i : i - 1))
                failed |= RIT_BAD_COUNT;
        }
        /* A missing half leaves both adjacent close phases possible.
           Intersect all reads in one Count epoch to keep joint fits. */
        const unsigned low = rvd_phase(cut->close[0], origin, 0);
        unsigned admitted = 0;
        if (close_half != 1)
            admitted |= 1u << low;
        if (close_half != 0)
            admitted |= 1u << ((low + 1) % RVD_PHASES);
        possible &= admitted;
        previous = cut->close[0];
    }
    *mask = possible;
    if (!possible)
        failed |= RIT_BAD_COUNT;
    return failed;
}

static unsigned rvd_grade(struct rvd_record *r, bool reverse, uint32_t arm, uint32_t vector,
                          uint32_t ipl3, uint32_t budget)
{
    const struct rvd_trace *const pre = &r->train[0], *const early = &r->train[1];
    const uint32_t origin = pre->cut[0].open[0];
    unsigned failed = rvd_grade_trace(pre, reverse, origin, &r->mask[0]) |
                      rvd_grade_trace(early, reverse, origin, &r->mask[1]);
    if (arm - pre->cut[RVD_READS - 1].close[2] >= budget ||
        early->quiet_start - vector >= budget ||
        ipl3 - early->cut[RVD_READS - 1].close[2] >= budget ||
        early->quiet_start - origin >= 2u * budget)
        failed |= RIT_BAD_ANCHOR;
    return failed;
}

static void rvd_read_reset(struct rit_packet *p)
{
    struct rvd_record *const r = &p->divider;
    r->train[0] = RVD_PRE_TRACE;
    r->train[1] = RVD_EARLY_TRACE;
    p->failed |= rvd_grade(r, p->profile & RVW_REVERSE, p->watch_start, p->trap[0], p->ipl3_first, p->budget);
}
