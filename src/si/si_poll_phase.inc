/* The serial-period sweep shares SLR1's warm caller. Its separate
 * IMEM worker leaves only two independent instructions between the
 * offer and the first LW and never spills inside the counted loop. */
enum {
    SLP_FORWARD = 8, SLP_REVERSE, SLP_TAP_FORWARD, SLP_TAP_REVERSE,
    SLP_CACHED_FORWARD, SLP_CACHED_REVERSE, SLP_RECENT_FORWARD, SLP_RECENT_REVERSE,
    SLP_MAGIC = 0x534c5032, /* SLP2 */
    SLP_CLOCKS = 96, SLP_SETTLED = 8400, SLP_RECENT = 384, SLP_IMEM_LEAD = 52,
    SLP_CACHED_LEAD = 24, SLP_CORE_ARMS = 4,
};
enum { SLP_OFFER, SLP_NO_STORE, SLP_COUNTED, SLP_FIRST_STATUS, SLP_STATUS_TAP, SLP_MI_TAP, SLP_TAP_CUT };
enum { SLP_TAP_PHASES = 6, SLP_RECENT_PHASES = 16, SLP_TAP_START = 47, SLP_TAP_LIMIT = 63,
       SLP_TAP_KINDS = 3, SLP_TAP_ARMS = SLP_CORE_ARMS + SLP_TAP_KINDS * (SLP_TAP_LIMIT - SLP_TAP_START),
       SLP_ROWS = SLP_CLOCKS * SLP_CORE_ARMS };

struct slp_packet {
    uint32_t magic, version, parameter, origin, count, flags, elapsed;
    uint32_t offer_pc, poll_pc, reply_pc, tag, starting_status;
    uint32_t saved[WORDS];
    struct slr_row row[SLP_ROWS];
};

extern const uint32_t slp_worker[], slp_worker_end[], slp_store[], slp_poll[], slp_mask[];
extern const uint32_t slp_branch[], slp_reply[], slp_read[], slp_cut[];
extern const uint32_t slp_skip[], slp_copy_open[], slp_status[], slp_mi[];
extern const uint32_t slp_cached[], slp_cached_store[], slp_cached_end[];

_Static_assert(SLP_TAP_PHASES * SLP_TAP_ARMS <= SLP_ROWS &&
               SLR_CALLER >= ACCU_SCRATCH_BASE + ACCU_probe_packet_OFFSET + sizeof(struct slp_packet),
               "SLP2 period sweep fits below the warm caller");

static unsigned slp_offset(const uint32_t *pc)
{
    return 4 * (pc - slp_worker);
}

static bool slp_store_arm(unsigned arm)
{
    return arm >= SLP_COUNTED;
}

static void slp_install(unsigned arm, bool cached, unsigned bytes, uint32_t witness)
{
    uint32_t image[0x400 / 4];
    memcpy(image, slp_worker, bytes);
    if (arm == SLP_OFFER) {
        if (!cached)
            image[slp_store - slp_worker] = *slp_cut;
        image[slp_poll - slp_worker] = *slr_zero;
        image[slp_read - slp_worker] = 0;
    } else if (arm == SLP_NO_STORE) {
        image[slp_store - slp_worker] = 0;
    } else if (arm == SLP_FIRST_STATUS) {
        image[slp_branch - slp_worker] = 0;
        image[slp_read - slp_worker] = 0;
    } else if (arm >= SLP_STATUS_TAP) {
        /* The first poll slot redirects through the IMEM runway. There
         * is exactly one timed MMIO load, at the fixed reply PC. */
        image[slp_poll - slp_worker] = *slp_skip;
        image[slp_mask - slp_worker] = *slp_copy_open;
        image[slp_read - slp_worker] = arm == SLP_STATUS_TAP ? *slp_status :
                                      arm == SLP_MI_TAP ? *slp_mi : *slp_cut;
    }
    if (!cached && witness)
        image[slp_store - slp_worker] = witness;
    volatile uint32_t *const imem = (void *)SLR_IMEM;
    for (unsigned i = 0; i < bytes / 4; ++i)
        imem[i] = image[i];
    __asm__ volatile("sync" ::: "memory");
    if (cached) {
        const unsigned size = 4 * (slp_cached_end - slp_cached);
        memcpy(image, slp_cached, size);
        if (arm <= SLP_NO_STORE)
            image[slp_cached_store - slp_cached] = arm == SLP_OFFER ? *slp_cut : 0;
        if (witness)
            image[slp_cached_store - slp_cached] = witness;
        accu_install_code((void *)SLR_CACHED, image, size);
    }
}

static unsigned slp_check_row(struct slr_row *r, uint32_t tag, uint32_t starting_status,
                              const uint32_t saved[WORDS], bool grade_ends)
{
    const bool store = slp_store_arm(r->arm);
    const bool tap = r->arm >= SLP_STATUS_TAP;
    const bool cached = r->place == 0;
    const struct slr_trace *const t = &r->time;
    r->done_status = *si_status;
    r->mi_open = TICKS_READ();
    r->done_mi = *mi;
    r->mi_close = TICKS_READ();
    const uint32_t expected = store ? tag : saved[1];
    for (unsigned i = 0; i < WORDS; ++i)
        if (pif[i] != (i == 1 ? expected : saved[i]))
            r->bad_words |= 1u << i;
    unsigned flags = r->bad_words || t->marker != saved[2] ||
                     ((r->arm == SLP_COUNTED || r->arm == SLP_NO_STORE) && t->value != expected) ? BAD_WORD : 0;
    const uint32_t sampled = tap ? t->value : t->last_status;
    if (((r->done_status ^ starting_status) & SI_ERROR) || *si_dram != owner.dram ||
        (r->done_status & (IO_BUSY | DMA_BUSY)) ||
        (r->arm != SLP_OFFER && r->arm < SLP_MI_TAP && ((sampled ^ starting_status) & SI_ERROR)) ||
        (r->arm == SLP_FIRST_STATUS && !(t->last_status & IO_BUSY)) ||
        (r->arm <= SLP_COUNTED && (t->last_status & IO_BUSY)) ||
        (!store && (t->last_status & DMA_BUSY)))
        flags |= BAD_STATUS;
    if (!!(r->done_status & SI_IRQ) != store || !!(r->done_mi & MI_SI) != store)
        flags |= BAD_IRQ;
    /* The endpoints are separated from the release window. At the
     * interior cuts a whole additional serial period remains valid. */
    if (grade_ends && r->arm == SLP_STATUS_TAP &&
        ((r->nops == SLP_TAP_START && !(sampled & IO_BUSY)) ||
         (r->nops == SLP_TAP_LIMIT - 1 && (sampled & IO_BUSY))))
        flags |= BAD_STATUS;
    if (grade_ends && r->arm == SLP_MI_TAP &&
        ((r->nops == SLP_TAP_START && (sampled & MI_SI)) ||
         (r->nops == SLP_TAP_LIMIT - 1 && !(sampled & MI_SI))))
        flags |= BAD_IRQ;

    const uint32_t half = t->reference[1] - t->reference[0];
    if (!(t->bank & RI_BANK) || !(r->ri_before & RI_ENABLE) ||
        ((r->ri_before ^ r->ri_after) & ~RI_BANK) || t->edge[1] - t->edge[0] > 128 ||
        t->reference[2] - t->reference[0] != 3 || (half != 1 && half != 2) ||
        t->reference[0] - t->edge[1] < 160 || t->reference[0] - t->edge[1] > 2000 ||
        t->reply_close - t->reply_open > 10000 || t->reply_open - t->offer > 12000 ||
        (tap ? t->polls != 0 : t->polls > SLR_MAX_POLLS ||
          (r->arm == SLP_COUNTED ? t->polls < 2 : t->polls != 1)))
        flags |= BAD_SETUP;
    const uint32_t opened = t->offer - t->reference[0];
    const unsigned scheduled = r->history + r->launch / 2;
    if (opened < scheduled - (cached ? 32 : 12) || opened > scheduled + 4)
        flags |= BAD_PHASE;
    if (r->arm == SLP_TAP_CUT && t->value - t->reply_open > t->reply_close - t->reply_open)
        flags |= BAD_PHASE;
    if (!restore_word())
        flags |= BAD_RESTORE;
    r->ack_status = *si_status;
    r->ack_mi = *mi;
    return flags;
}

static unsigned slp_sample(const struct slp_packet *p, struct slr_row *r, unsigned bytes)
{
    const bool store = slp_store_arm(r->arm);
    const bool cached = r->place == 0;
    slp_install(r->arm, cached, bytes, 0);
    struct slr_trace *const t = &r->time;
    t->worker = cached ? SLR_CACHED : SLR_IMEM;
    t->train = SLR_IMEM + slp_offset(slp_reply) - 4 * r->nops;
    t->age = r->history + r->launch / 2 - (cached ? SLP_CACHED_LEAD : SLP_IMEM_LEAD);
    t->stagger = r->launch % 2;
    t->tag = p->tag;
    t->old = (uint32_t)(uintptr_t)mi; /* k1 for the independent MI load */

    r->status_before = *si_status;
    r->mi_before = *mi;
    r->ri_before = *ri;
    if ((r->status_before & (DMA_BUSY | IO_BUSY | SI_IRQ)) || (r->mi_before & MI_SI))
        return BAD_SETUP;
    owner.changed = store;
    const unsigned error = ((unsigned (*)(struct slr_trace *))SLR_CALLER)(t);
    r->ri_after = *ri;
    if (error || !drain())
        return BAD_SETUP;

    return slp_check_row(r, p->tag, p->starting_status, p->saved, true);
}

static unsigned slp_phase(const struct slr_trace *t, uint32_t stamp)
{
    const uint32_t half = t->reference[1] - t->reference[0] - 1;
    return (SLP_CLOCKS + 2 * (stamp - t->reference[0]) - half) % SLP_CLOCKS;
}

static void slp_grade(struct accu_result *result, struct slp_packet *p, unsigned cells, bool reverse)
{
    for (unsigned block = 0; block < p->count; block += cells) {
        const struct slr_row *const rows = &p->row[block];
        const struct slr_trace *const cut = &rows[reverse ? cells - 1 - SLP_OFFER : SLP_OFFER].time;
        const struct slr_trace *const sham = &rows[reverse ? cells - 1 - SLP_NO_STORE : SLP_NO_STORE].time;
        const struct slr_trace *const live = &rows[reverse ? cells - 1 - SLP_COUNTED : SLP_COUNTED].time;
        const uint32_t opening = cut->offer - cut->reference[0];
        const unsigned ref_phase = reference_phase(cut, p->origin);
        bool matched = true;
        for (unsigned i = 0; i < cells; ++i) {
            const struct slr_trace *const t = &rows[i].time;
            matched &= t->offer - t->reference[0] == opening && reference_phase(t, p->origin) == ref_phase;
        }
        if (!matched) {
            p->flags |= BAD_PHASE;
            continue;
        }
        const bool cached = p->parameter == SLP_CACHED_FORWARD || p->parameter == SLP_CACHED_REVERSE;
        const int32_t offer_delay = cut->value - cut->offer;
        /* The cached delay-slot cut includes the IMEM target fetch.
         * SPS1 /0c–0d independently measures this redirect delay. */
        accu_timing_check(result, offer_delay, cached ? 29 : 15, cached ? 30 : 15);
        /* SLR1 prices each additional IMEM iteration at 141 CPU
         * clocks. Allow the first status response's phase and both
         * Count halves before charging the recurrent part. */
        const int32_t clocks = (int32_t)(live->polls - 1) * 141;
        const int32_t extra = (int32_t)(live->idle - live->offer) - (int32_t)(sham->idle - sham->offer);
        accu_timing_check(result, extra, (clocks - 3) / 2, (clocks + 4) / 2);
        if (p->parameter < SLP_CACHED_FORWARD) {
            const unsigned phase = slp_phase(cut, cut->value);
            /* The transition region and reference shift take several
             * clocks. Grade only the settled late interior. An extra
             * serial opportunity can lengthen either plateau. */
            const unsigned minimum = phase >= 66 && phase < 90 ? 14 : 13;
            accu_timing_check(result, live->polls, minimum, SLR_MAX_POLLS);
        }
    }
}

static void slp_sweep(struct accu_result *result, unsigned parameter)
{
    const bool reverse = parameter & 1;
    const bool taps = parameter == SLP_TAP_FORWARD || parameter == SLP_TAP_REVERSE;
    const bool cached = parameter == SLP_CACHED_FORWARD || parameter == SLP_CACHED_REVERSE;
    const bool recent = parameter >= SLP_RECENT_FORWARD;
    const unsigned phases = taps ? SLP_TAP_PHASES : recent ? SLP_RECENT_PHASES : SLP_CLOCKS;
    const unsigned cells = taps ? SLP_TAP_ARMS : SLP_CORE_ARMS;
    const unsigned total = phases * cells;
    struct slp_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    *p = (struct slp_packet){.magic = SLP_MAGIC, .version = 2, .parameter = parameter};
    const unsigned bytes = slp_offset(slp_worker_end);
    if (!slr_prepare(result, &p->origin, &p->starting_status, p->saved, bytes, false))
        return;
    p->tag = p->saved[1] ^ SI_POSTED_TAG;
    p->offer_pc = cached ? SLR_CACHED + 4 * (slp_cached_store - slp_cached) : SLR_IMEM + slp_offset(slp_store);
    p->poll_pc = SLR_IMEM + slp_offset(slp_poll);
    p->reply_pc = SLR_IMEM + slp_offset(slp_read);
    const uint32_t start = TICKS_READ();
    for (unsigned i = 0; i < total; ++i) {
        const unsigned cell = reverse ? total - i - 1 : i;
        const unsigned arm = cell % cells;
        struct slr_row *const r = &p->row[p->count++];
        r->place = !cached;
        r->history = recent ? SLP_RECENT : SLP_SETTLED;
        r->launch = (cell / cells) * (SLP_CLOCKS / phases);
        r->arm = arm < SLP_CORE_ARMS ? arm : SLP_STATUS_TAP + (arm - SLP_CORE_ARMS) % SLP_TAP_KINDS;
        r->nops = arm < SLP_CORE_ARMS ? 22 : SLP_TAP_START + (arm - SLP_CORE_ARMS) / SLP_TAP_KINDS;
        r->failed = slp_sample(p, r, bytes);
        p->flags |= r->failed;
        if (r->failed & (BAD_SETUP | BAD_RESTORE))
            break;
    }
    p->flags |= slr_restore(p->saved, bytes);
    p->elapsed = TICKS_READ() - start;
    accu_exact(result, p->flags, 0);
    if (!p->flags) {
        slp_grade(result, p, cells, reverse);
        if (p->flags)
            accu_exact(result, p->flags, 0);
    }
    accu_probe_capture(SLR_ID, p, offsetof(struct slp_packet, row) + p->count * sizeof p->row[0]);
}
