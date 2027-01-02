#define RVD_PRE_TRACE (*(volatile struct rvd_trace *)RVD_PRE)
#define RVD_EARLY_TRACE (*(volatile struct rvd_trace *)RVD_EARLY)

extern const uint32_t rvd_exception[], rvd_visit[], rvd_end[], rvd_jump[];
extern const uint32_t rvd_first_cut[], rvd_first_close[], rvf_delay[], rvf_save[];
extern const uint32_t rvw_handler_exit[];

static bool rit_first_read(unsigned profile)
{
    return profile >= RVF_FIRST && profile <= RVF_LAST;
}

static bool rit_vector_divider(unsigned profile)
{
    return (profile >= RVD_FIRST && profile <= RVD_LAST) || rit_first_read(profile);
}

static unsigned rvf_extra_count(unsigned profile)
{
    return ((profile - RVF_FIRST) / 2) * RVF_STEP * (RVF_PERIOD / 2);
}

static void rvf_install(unsigned profile)
{
    volatile uint32_t *const delay = (void *)(RVD_EARLY + RVF_TAPS);
    for (unsigned i = 0; i < 3; ++i)
        delay[i] = 0;
    *(volatile uint32_t *)RVF_DELAY = rvf_extra_count(profile);

    /* Keep both controls and the load and dependent close at their
       original addresses. Redirect the first opening and its return. */
    const uint32_t open = (*rvd_first_cut & 0xffff0000u) |
                          ((rvf_delay - rvd_first_cut - 1) & 0xffffu);
    const uint32_t close[] = {0x10000000u | ((rvf_save - rvd_first_close - 1) & 0xffffu),
                              *rvd_first_close};
    accu_install_code((void *)(RVD_CODE + 4 * (rvd_first_cut - rvd_exception)), &open, sizeof open);
    accu_install_code((void *)(RVD_CODE + 4 * (rvd_first_close - rvd_exception)), close, sizeof close);
}

static bool rvd_prepare(unsigned profile, bool reverse)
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
    if (rit_first_read(profile))
        rvf_install(profile);
    const uintptr_t exit = RVW_HANDLER + 4 * (rvw_handler_exit - rvw_handler);
    accu_install_code((void *)exit, rvd_jump, 2 * sizeof(uint32_t));
    return true;
}

static unsigned rvd_phase(uint32_t count, uint32_t origin, unsigned half)
{
    return (2 * ((count - origin) % 3u) + half) % RVD_PHASES;
}

static unsigned rvd_grade_trace(const struct rvd_trace *t, bool reverse, uint32_t origin, unsigned delay,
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
        const uint32_t age = cut->open[0] - previous - (i == 0 ? delay : 0);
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

static unsigned rvd_grade(struct rvd_record *r, bool reverse, unsigned delay, uint32_t arm, uint32_t vector,
                          uint32_t ipl3, uint32_t budget)
{
    const struct rvd_trace *const pre = &r->train[0], *const early = &r->train[1];
    const uint32_t origin = pre->cut[0].open[0];
    unsigned failed = rvd_grade_trace(pre, reverse, origin, 0, &r->mask[0]) |
                      rvd_grade_trace(early, reverse, origin, delay, &r->mask[1]);
    if (arm - pre->cut[RVD_READS - 1].close[2] >= budget ||
        early->quiet_start - vector >= budget ||
        ipl3 - early->cut[RVD_READS - 1].close[2] >= budget ||
        early->quiet_start - origin >= 2u * budget)
        failed |= RIT_BAD_ANCHOR;
    return failed;
}

enum { RVF_LOAD_SLOT = 9, RVF_RELEASE = 259 * RVF_PERIOD, RVF_EARLY_LEAD = 24 * RVF_PERIOD };

static bool rvf_grid(const struct rvd_trace *train, uint32_t epoch, unsigned restart_phase)
{
    for (unsigned i = 0; i < RVD_READS; ++i) {
        const uint32_t *const close = train->cut[i].close;
        const int half = rvw_half(close);
        const unsigned phase = 2 * ((close[0] - epoch) % (RVF_PERIOD / 2));
        if ((half == 1 || phase != restart_phase) &&
            (half == 0 || phase + 1 != restart_phase))
            return false;
    }
    return true;
}

static unsigned rvf_grade(const struct rvd_record *r, unsigned delay)
{
    const struct rvd_cut *const first = &r->train[1].cut[0];
    const uint32_t *const open = first->open;
    const int begin = rvw_half(r->delay), end = rvw_half(open);
    if (begin < 0 || end < 0 ||
        2 * (open[0] - r->delay[0]) + end - begin != RVF_RUNWAY + 2 * delay)
        return RIT_BAD_COUNT;

    const struct rvw_hit *const hit = &r->vector.reset;
    const int last_half = rvw_half(hit->issue);
    if (r->vector.region != RVW_CLEAN || last_half < 0)
        return 0;

    const uint32_t epoch = r->train[0].cut[0].open[0];
    const uint32_t last = hit->issue[2];
    const unsigned restart = last_half + r->vector.slots;
    const unsigned phase = (2 * ((last - epoch) % (RVF_PERIOD / 2)) + restart) % RVF_PERIOD;
    if (!rvf_grid(&r->train[0], epoch, phase) || !rvf_grid(&r->train[1], epoch, phase))
        return RIT_BAD_COUNT;

    const uint32_t issue = 2 * (open[0] - last) + end + RVF_LOAD_SLOT - restart;
    uint32_t close = 2 * (first->close[0] - last) - restart;
    /* The grid selects the half when the closing triplet admits both.
       With a 24-period issue lead the quiet read has time to reach the
       recovery edge. Later offers can miss that edge and close on a
       subsequent period. Their service duration remains observational. */
    close += close % RVF_PERIOD != 0;
    if (close < RVF_RELEASE ||
        (issue <= RVF_RELEASE - RVF_EARLY_LEAD && close != RVF_RELEASE))
        return RIT_BAD_COUNT;
    return 0;
}

static void rvd_read_reset(struct rit_packet *p)
{
    struct rvd_record *const r = &p->divider;
    r->train[0] = RVD_PRE_TRACE;
    r->train[1] = RVD_EARLY_TRACE;
    const bool first_read = rit_first_read(p->profile);
    const unsigned delay = first_read ? rvf_extra_count(p->profile) : 0;
    p->failed |= rvd_grade(r, !first_read && (p->profile & RVW_REVERSE), delay,
                           p->watch_start, p->trap[0], p->ipl3_first, p->budget);
    if (first_read) {
        const volatile uint32_t *const taps = (const void *)(RVD_EARLY + RVF_TAPS);
        for (unsigned i = 0; i < 3; ++i)
            r->delay[i] = taps[i];
        p->failed |= rvf_grade(r, delay);
    }
}
