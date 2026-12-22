static void setup_tail(struct trial *r)
{
    struct publication_tail *const t = &r->tail;
#ifdef ACCU64_PUBLICATION_CADENCE
    t->observer = MI_ONLY;
    setup_cadence(r);
#else
    t->observer = r->arm % OBSERVERS;
#endif
    t->long_list = r->arm < ARMS / 2;
    t->linear = linear_arm(r->arm);
    const unsigned pixel = GUARDS + FINAL_ROW * WIDTH + FINAL_COLUMN;
    t->pre_color = surface(r->color)[pixel];
    t->pre_depth = surface(r->depth)[pixel];
    t->vi_control = vi[0];
    t->vi_origin = vi[1];
    t->ai_before = ai[1];
}

#ifndef ACCU64_PUBLICATION_CADENCE
static struct tail_read tail_read(const struct trial *r, const volatile uint16_t *pixel)
{
    struct tail_read read;
    read.count.lo = now(r);
    read.mi_before = *mi;
    if (pixel)
        read.value = *pixel;
    else if (r->tail.observer == CURSOR_ONLY)
        read.value = dp[CURRENT];
    else
        read.value = read.mi_before;
    read.mi_after = *mi;
    read.count.hi = now(r);
    return read;
}

#endif

static bool observe_tail(struct trial *r, const struct state *opening)
{
    struct publication_tail *const t = &r->tail;
    const struct state *const sp_edge = &r->irq[FINAL_SP].seen;
    const uint32_t old_end = r->want[1], end = r->want[3];
    const uint32_t current = sp_edge->current;
    if (current >= report.upper && current < old_end)
        t->unread = old_end - current + end - r->successor;

#ifdef ACCU64_PUBLICATION_CADENCE
    return observe_cadence(r, opening);
#else
    const unsigned index = GUARDS + FINAL_ROW * WIDTH + FINAL_COLUMN;
    const volatile uint16_t *pixel = NULL;
    uint32_t sentinel = 0;
    if (t->observer == COLOR_ONLY) {
        pixel = surface(r->color) + index;
        sentinel = t->pre_color;
    } else if (t->observer == DEPTH_ONLY) {
        pixel = surface(r->depth) + index;
        sentinel = t->pre_depth;
    }

    struct bracket last_mi_clear = opening->count;
    struct tail_read negative = {0};
    const uint32_t first = r->successor + (t->linear ? 8 : 0);
    for (uint32_t next = now(r); next < TAIL_LIMIT; next += TAIL_STEP) {
        while (now(r) < next) {}
        const struct tail_read read = tail_read(r, pixel);
        if (!t->positive.count.hi && t->observer != MI_ONLY) {
            const bool positive = pixel ? read.value != sentinel : read.value == end;
            if (positive) {
                t->negative = negative;
                t->positive = read;
            } else {
                negative = read;
            }
        }
        if (t->observer == CURSOR_ONLY && !t->promotion.count.hi &&
            read.value >= first && read.value <= end) {
            t->promotion = read;
            t->promotion_status = dp[STATUS];
        }

        if ((read.mi_before | read.mi_after) & MI_DP) {
            if (!r->irq[DP_EDGE].raw.hi) {
                const struct state seen = sample(r);
                acknowledge(r, DP_EDGE, opening, &seen);
                r->irq[DP_EDGE].raw = (struct bracket){last_mi_clear.lo, read.count.hi};
                /* If MI rose between the paired reads, the current
                   aperture is the tighter raw assertion bracket. */
                if (!(read.mi_before & MI_DP))
                    r->irq[DP_EDGE].raw.lo = read.count.lo;
            }
        } else {
            last_mi_clear = read.count;
        }
        if (r->irq[DP_EDGE].ack.hi && (t->observer == MI_ONLY || t->positive.count.hi)) {
            const struct state done = sample(r);
            if (done.current == end && done.end == end && !(done.status & BUSY)) {
                t->ai_after = ai[1];
                r->final = done;
                return true;
            }
        }
    }
    r->final = sample(r);
    return false;
#endif
}

static bool valid_bracket(struct bracket b)
{
    return b.lo && b.lo <= b.hi;
}

static bool valid_sp_edge(const struct trial *r, unsigned edge, unsigned cut, uint32_t pc, uint32_t signal)
{
    const struct interrupt *const irq = &r->irq[edge];
    const uint32_t halted = SP_STATUS_HALTED | SP_STATUS_BROKE | SP_STATUS_INTERRUPT_ON_BREAK;
    const uint32_t mask = halted | SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL | SP_STATUS_SIG1 | SP_STATUS_SIG2;
    return valid_bracket(irq->raw) && valid_bracket(irq->ack) && irq->pc == pc &&
           irq->raw.hi > r->cut[cut].count.lo && (irq->seen.sp & mask) == (halted | signal) &&
           (irq->seen.mi_after & MI_SP) && !(irq->after_ack & MI_SP);
}

static void check_tail(struct trial *r)
{
    const struct publication_tail *const t = &r->tail;
    const struct interrupt *const done = &r->irq[FINAL_SP], *const dp_irq = &r->irq[DP_EDGE];
    if (!t->unread || (t->long_list ? t->unread < 32 * 1024 || t->unread > 55 * 1024 :
                                      t->unread >= 32 * 1024) ||
        (done->seen.status & PENDING) != (t->linear ? 0 : PENDING) ||
        done->seen.starts[0] != report.upper || done->seen.starts[1] != (t->linear ? 0 : r->successor))
        r->errors |= BAD_BACKLOG;
    for (unsigned i = 0; i < OFFERS; ++i)
        if (done->seen.offered[i] != r->want[i])
            r->errors |= BAD_BACKLOG;

    for (unsigned i = 0; i < CUTS; ++i) {
        const struct bracket cut = r->cut[i].count;
        if (!valid_bracket(cut) || cut.lo < due[i] || cut.hi > due[i] + CUT_SLOP)
            r->errors |= BAD_ORDER;
    }
    if (!valid_sp_edge(r, YIELD1, REQUEST1, report.yield_pc[0], SP_STATUS_SIG1) ||
        !valid_sp_edge(r, YIELD2, REQUEST2, report.yield_pc[1], SP_STATUS_SIG1) ||
        !valid_sp_edge(r, AUDIO_END1, AUDIO1, report.audio_pc, 0) ||
        !valid_sp_edge(r, AUDIO_END2, AUDIO2, report.audio_pc, 0) ||
        !valid_sp_edge(r, FINAL_SP, RELEASE3, report.final_pc, SP_STATUS_SIG2) ||
        !valid_bracket(dp_irq->raw) || !valid_bracket(t->pre_ack) || !valid_bracket(dp_irq->ack) ||
        dp_irq->raw.lo <= done->raw.hi || !(t->pre_ack_mi & MI_DP) || dp_irq->after_ack & MI_DP ||
        t->pre_ack.lo < dp_irq->raw.hi || t->pre_ack.hi > dp_irq->ack.lo ||
        r->cut[REQUEST1].count.hi >= r->irq[YIELD1].raw.hi ||
        r->cut[REQUEST2].count.hi >= r->irq[YIELD2].raw.hi ||
        r->cut[RELEASE3].count.hi >= done->raw.hi)
        r->errors |= BAD_ORDER;

    if (r->final.start != (t->linear ? report.upper : r->successor) ||
        r->final.end != r->want[3] || r->final.current != r->want[3] ||
        (r->final.status & (BUSY | FREEZE | 1)) || (r->final.mi_after & (MI_SP | MI_DP)))
        r->errors |= BAD_ORDER;
    if (t->vi_control != 0x13016 || t->vi_origin != report.scan || r->h_start != H_VISIBLE || vi[9] != H_VISIBLE ||
        (r->new_line & 0x3fe) != LINE || t->ai_before || t->ai_after)
        r->errors |= BAD_SETUP;
    if (r->guard_errors || r->old_pixel == BG || r->next_pixel == BG ||
        t->pre_color != BG || t->pre_depth != Z_CLEAR ||
        t->final_color == t->pre_color || t->final_depth == t->pre_depth)
        r->errors |= BAD_SURFACE;
#ifdef ACCU64_PUBLICATION_CADENCE
    check_cadence(r);
#endif
    if (t->observer == MI_ONLY)
        return;

    /* A positive load and MI.DP can land in the same Count bracket.
     * Only a sentinel read after observed MI.DP proves late publication. */
    if (!valid_bracket(t->negative.count) || !valid_bracket(t->positive.count) ||
        t->negative.count.hi > t->positive.count.lo || (t->negative.mi_before & MI_DP) ||
        dp_irq->raw.hi < t->negative.count.lo)
        r->errors |= BAD_PUBLICATION;
    if (t->observer == CURSOR_ONLY) {
        if (!valid_bracket(t->promotion.count) || t->promotion_status & PENDING ||
            t->negative.value == r->want[3] || t->positive.value != r->want[3] ||
            t->positive.count.hi >= dp_irq->raw.lo)
            r->errors |= BAD_PUBLICATION;
    } else {
        const uint32_t initial = t->observer == COLOR_ONLY ? t->pre_color : t->pre_depth;
        const uint32_t final = t->observer == COLOR_ONLY ? t->final_color : t->final_depth;
        if (t->negative.value != initial || t->positive.value != final)
            r->errors |= BAD_PUBLICATION;
    }
}

static const struct trial *tail_peer(unsigned visit, unsigned arm)
{
    return &report.rows[visit * ARMS + (visit ? ARMS - 1 - arm : arm)];
}

static bool dp_later_than(const struct trial *later, const struct trial *earlier)
{
    return accu_timing_at_least(later->irq[DP_EDGE].raw.lo - later->irq[FINAL_SP].raw.hi,
                                (earlier->irq[DP_EDGE].raw.hi - earlier->irq[FINAL_SP].raw.lo) + 1);
}

#ifdef ACCU64_PUBLICATION_CADENCE
static void check_cadence_pairs(struct trial *r)
{
    const unsigned mode = r->cadence.mode;
    const unsigned base = r->arm - mode;
    const struct trial *const sham = tail_peer(r->visit, base);
    if (!cadence_phase_matches(r, sham))
        r->errors |= BAD_TIME | BAD_SETUP;

    if (r->cadence.period != TAIL_STEP || mode == REGISTER_SHAM)
        return;
    const struct trial *const slow = tail_peer(r->visit, r->arm + CADENCE_MODES);
    const struct trial *const slow_sham = tail_peer(r->visit, base + CADENCE_MODES);
    const struct trial *const remote = tail_peer(r->visit, base + REMOTE_READ);
    if (!cadence_phase_matches(r, slow) || !cadence_phase_matches(sham, slow_sham) ||
        !cadence_phase_matches(r, remote))
        r->errors |= BAD_TIME | BAD_SETUP;
    for (unsigned cursor = 0; cursor < 2; ++cursor) {
        const int32_t fast_lo = cadence_delta(r, sham, cursor, true);
        const int32_t slow_hi = cadence_delta(slow, slow_sham, cursor, false);
        if ((!accu_timing_at_least(fast_lo, (0) + 1) || !accu_timing_at_least(fast_lo, (slow_hi) + 1) ||
             (mode != REMOTE_READ && !accu_timing_at_least(cadence_delta(r, remote, cursor, true), (0) + 1))))
            r->errors |= BAD_TIME;
    }
}
#endif

static void check_tail_pairs(void)
{
    for (unsigned i = 0; i < report.completed; ++i) {
        struct trial *const r = &report.rows[i];
        const struct trial *const peer = &report.rows[r->tail.long_list ? 0 : ARMS / 2];
        if (r->upper_hash != peer->upper_hash || r->lower_hash != peer->lower_hash ||
            r->color_hash != peer->color_hash || r->depth_hash != peer->depth_hash)
            r->errors |= BAD_SURFACE;
        /* Compare independent visits at the same observer and layout,
         * or compare a surface observer with its MI-only control. */
        if (((r->tail.long_list && !dp_later_than(r, tail_peer(r->visit, r->arm + ARMS / 2))) ||
             (r->tail.observer >= COLOR_ONLY && !dp_later_than(r, tail_peer(r->visit, r->arm - r->tail.observer)))))
            r->errors |= BAD_TIME;
#ifdef ACCU64_PUBLICATION_CADENCE
        check_cadence_pairs(r);
#endif
        report.setup |= r->errors;
    }
}
