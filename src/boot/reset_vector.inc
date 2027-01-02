#define RVW_LIVE (*(volatile struct rvw_hit *)RVW_TRACE)
#define RVW_SAVED ((volatile struct rvw_hit *)RVW_LOCAL_SAVED)

extern const uint32_t rvw_vector[], rvw_vector_end[], rvw_handler[], rvw_handler_end[];
extern const uint32_t rvw_wait[], rvw_wait_end[], rvw_sample[], rvw_clean_begin[], rvw_clean_end[];
extern const uint32_t rvw_update[], rvw_store[], rvw_wait_return[], rvw_local_access[];

enum { RVW_SAMPLE_HAZARD = 1, RVW_CLEAN, RVW_LOOP_CONTROL, RVW_CHECKPOINT_PREPARE,
       RVW_CHECKPOINT_STORE, RVW_CHECKPOINT_COMMIT };

static bool rit_vector_profile(unsigned profile)
{
    return profile >= RVW_FIRST && profile <= RWD_LAST;
}

static uint32_t rvw_pc(const uint32_t *site)
{
    return RVW_WAIT + 4 * (site - rvw_wait);
}

static struct rvw_hit rvw_read_hit(void)
{
    struct rvw_hit hit = RVW_LIVE;
    for (unsigned i = 0; i < 3; ++i)
        hit.trap[i] = RIT_EARLY.trap[i + 1];
    return hit;
}

static bool rvw_tag(uint32_t tag, uint32_t address)
{
    /* VR4300 UM Figure 5-18 gives PState 10 and physical address bits 31:12. */
    return (tag & 0xc0) == 0x80 && (tag & 0x0fffff00) == (((address & 0x1fffffffu) >> 4) & 0x0fffff00);
}

static bool rvw_prepared(const struct rvw_hit *hit, bool hot)
{
    return rvw_tag(hit->before[1], RVW_GUARD_LINE) &&
           (hot ? rvw_tag(hit->before[0], RIT_VECTOR) : !(hit->before[0] & 0xc0));
}

static int rvw_half(const uint32_t taps[3])
{
    const uint32_t left = taps[1] - taps[0];
    return (left == 1 || left == 2) && taps[2] - taps[0] == 3 ? (int)left - 1 : -1;
}

#include "reset_divider.inc"
#include "reset_warm_dma.inc"

static bool rvw_interval(const struct rvw_hit *hit, unsigned slots, uint32_t budget, uint32_t interval[2])
{
    const int issue = rvw_half(hit->issue);
    const int entry = rvw_half(hit->vector);
    const uint32_t age = hit->vector[0] - hit->issue[2];
    if (issue < 0 || age >= budget || 2u * age <= slots + (unsigned)issue)
        return false;
    /* The last issue tap is six CPU clocks after the first, so its
       Count half is identical. Subtract the stated restart distance. */
    const uint32_t lower = 2u * age - (unsigned)issue - slots;
    interval[0] = lower + (entry == 1);
    interval[1] = lower + (entry != 0);
    return true;
}

static unsigned rvw_grade(struct rvw_record *r, unsigned profile, uint32_t budget,
                          uint32_t error_epc, uint32_t checkpoint, bool intact_checkpoint)
{
    unsigned failed = 0;
    for (unsigned hot = 0; hot < 2; ++hot) {
        const struct rvw_hit *const hit = &r->local[hot];
        if (!rvw_prepared(hit, hot) || !rvw_tag(hit->after[0], RIT_VECTOR) ||
            !rvw_tag(hit->after[1], RVW_GUARD_LINE))
            failed |= RIT_BAD_SETUP;
        if ((hit->trap[0] & 0x8000007cu) != RIT_WATCH_CODE || hit->trap[1] != r->local_access ||
            (hit->trap[2] & 0x00400006u) != 2 || (hit->returned & 13u) != 1)
            failed |= RIT_BAD_WATCH;
        if (!rvw_interval(hit, 3, budget, r->local_cycles[hot]))
            failed |= RIT_BAD_COUNT;
    }
    if (r->local_cycles[0][0] <= r->local_cycles[1][1])
        failed |= RIT_BAD_COUNT;

    const struct rvw_hit *const hit = &r->reset;
    const bool hot = !rit_first_resource(profile) && !rit_warm_dma(profile) && (profile & RVW_HOT);
    if (!rvw_prepared(hit, hot) || !rvw_tag(hit->after[0], RIT_VECTOR) ||
        !rvw_tag(hit->after[1], RVW_GUARD_LINE))
        failed |= RIT_BAD_SETUP;
    if (hit->error_epc != error_epc || (error_epc & 3u))
        failed |= RIT_BAD_WATCH;
    const uint32_t pc = hit->error_epc;
    if (pc >= r->sample && pc < r->clean_begin)
        r->region = RVW_SAMPLE_HAZARD;
    else if (pc >= r->clean_begin && pc < r->clean_end && !(pc & 3u)) {
        r->region = RVW_CLEAN;
        r->slots = (pc - r->sample) / 4 - 6;
        if (!intact_checkpoint || checkpoint != hit->committed ||
            hit->issue[0] - hit->committed >= 2 * RIT_PERIOD ||
            !rvw_interval(hit, r->slots, budget, r->reset_cycles))
            failed |= RIT_BAD_ANCHOR;
    } else if (pc >= r->clean_end && pc < r->update)
        r->region = RVW_LOOP_CONTROL;
    else if (pc >= r->update && pc < r->store)
        r->region = RVW_CHECKPOINT_PREPARE;
    else if (pc == r->store)
        r->region = RVW_CHECKPOINT_STORE;
    else if (pc > r->store && pc < r->wait_return)
        r->region = RVW_CHECKPOINT_COMMIT;
    return failed;
}

static void rvw_read_reset(struct rit_packet *p)
{
    struct rvw_record *const r = rit_warm_dma(p->profile) ? &p->warm_dma.vector :
                                 rit_vector_divider(p->profile) ? &p->divider.vector : &p->vector;
    r->reset = rvw_read_hit();
    for (unsigned i = 0; i < 2; ++i)
        r->local[i] = RVW_SAVED[i];
    r->sample = rvw_pc(rvw_sample);
    r->clean_begin = rvw_pc(rvw_clean_begin);
    r->clean_end = rvw_pc(rvw_clean_end);
    r->update = rvw_pc(rvw_update);
    r->store = rvw_pc(rvw_store);
    r->wait_return = rvw_pc(rvw_wait_return);
    r->local_access = rvw_pc(rvw_local_access);

    const uint32_t positive = p->retained.positive;
    uint32_t latest = positive;
    for (unsigned i = 0; i < 2; ++i)
        if ((p->flags & (1u << i)) && p->retained.checkpoint[i].count - positive >= latest - positive)
            latest = p->retained.checkpoint[i].count;
    if (r->reset.vector[0] != p->trap[0] || !(p->flags & RIT_POLL_EPC))
        p->failed |= RIT_BAD_WATCH;
    p->failed |= rvw_grade(r, p->profile, p->budget, p->error_epc, latest, p->flags & RIT_CHECKPOINTS);
}

static void rvw_wait_reset(struct rit_packet *p)
{
    const size_t vector_bytes = (rvw_vector_end - rvw_vector) * sizeof(uint32_t);
    const size_t handler_bytes = (rvw_handler_end - rvw_handler) * sizeof(uint32_t);
    const size_t wait_bytes = (rvw_wait_end - rvw_wait) * sizeof(uint32_t);
    if (vector_bytes > RIT_VECTOR_BYTES || handler_bytes > RVW_WAIT_BYTES ||
        wait_bytes > RVW_WAIT_BYTES || (p->cpu_status & RIT_EXCEPTION_MODE)) {
        p->failed |= RIT_BAD_SETUP;
        return;
    }
    const volatile uint32_t *const backing = UncachedAddr((void *)RIT_VECTOR);
    uint32_t saved[RIT_VECTOR_BYTES / sizeof(uint32_t)];
    for (unsigned i = 0; i < vector_bytes / sizeof(uint32_t); ++i)
        saved[i] = backing[i];
    accu_install_code((void *)RVW_WAIT, rvw_wait, wait_bytes);
    accu_install_code((void *)RVW_HANDLER, rvw_handler, handler_bytes);
    accu_install_code((void *)RIT_VECTOR, rvw_vector, vector_bytes);

    void (*const visit)(unsigned, unsigned, unsigned) = (void *)RVW_WAIT;
    const bool resource = rit_first_resource(p->profile) || rit_warm_dma(p->profile);
    const bool reverse = !resource && !rit_first_read(p->profile) && (p->profile & RVW_REVERSE);
    for (unsigned i = 0; i < 2; ++i) {
        const unsigned hot = i ^ reverse;
        RVW_LIVE = (struct rvw_hit){0};
        RIT_EARLY = (struct rit_early_record){0};
        rit_write_watch(RIT_SP_STATUS_WATCH, 0);
        visit(hot, p->budget, 1);
        rit_write_watch(0, 0);
        RVW_SAVED[hot] = rvw_read_hit();
    }

    /* The fixed entry issues the last fill or invalidate, reads both
       tags and stays in disjoint cache indices until the first Watch. */
    if ((rit_warm_dma(p->profile) && !rwd_prepare(p->profile)) ||
        (rit_vector_divider(p->profile) && !rvd_prepare(p->profile, reverse)))
        p->failed |= RIT_BAD_SETUP;
    else {
        RVW_LIVE = (struct rvw_hit){0};
        RIT_EARLY = (struct rit_early_record){.arm = C0_COUNT()};
        rit_write_watch(RIT_SP_STATUS_WATCH, 0);
        visit(!resource && (p->profile & RVW_HOT), p->budget, 0);
    }
    rit_write_watch(p->watch_lo, p->watch_hi);
    accu_install_code((void *)RIT_VECTOR, saved, vector_bytes);
    for (unsigned i = 0; i < vector_bytes / sizeof(uint32_t); ++i)
        if (backing[i] != saved[i])
            p->failed |= RIT_BAD_RESTORE;
    if (C0_WATCHLO() != p->watch_lo || rit_watch_hi() != p->watch_hi || RIT_EARLY.receipt)
        p->failed |= RIT_BAD_RESTORE;
    RIT_EARLY.receipt = 0;
}
