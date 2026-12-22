/* The payload must reach CURRENT before the second FullSync is offered.
   Each staged END is posted without waiting for the previous stage to fetch. */
#define OWNER_PAINT_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.4.rdp_owner_paint")))

enum {
    PAINT_TERMINAL, PAINT_QUEUED, PAINT_SINGLE,
    PAINT_APERTURE = 0x100, PAINT_QUEUE_AGE = 4096,
};
_Static_assert((unsigned)PAINT_SINGLE + 1 == (unsigned)END_ARMS, "Both successor matrices have three arms");

static inline bool paint_old_current(const struct end_run *r, const struct end_state *s)
{
    return s->current >= r->old_start && s->current < r->old_end && !(s->current & 7);
}

static inline bool paint_terminal(const struct end_run *r, const struct end_state *s)
{
    return s->current == r->old_end && (s->status & OWNER_PIPE_BUSY) && !end_pending(s);
}

OWNER_PAINT_CODE static void paint_note_old(struct end_run *r, const struct end_state *s)
{
    end_irq_sample(&r->old_dp, s, &r->old_state);
    if (r->old_fetched.hi)
        return;
    if (s->current == r->old_end)
        r->old_fetched.hi = s->count.hi;
    else if (paint_old_current(r, s))
        r->old_fetched.lo = s->count.lo;
}

OWNER_PAINT_CODE static void paint_offer(struct end_run *r, unsigned stage, unsigned bytes, bool first)
{
    struct end_offer *const o = &r->stage[stage];
    o->target = r->next_start + bytes;
    end_sample(r->epoch, &o->before);
    paint_note_old(r, &o->before);
    end_write(r, &o->write, &dpc[DPC_END], o->target, first ? r->next_start : 0);

    if (!r->old_dp.hi && !((o->write.mi_before | o->write.mi_after) & MI_DP))
        r->pre_old |= 1u << stage;
    end_sample(r->epoch, &o->after);
    paint_note_old(r, &o->after);
    if (!(o->write.mi_before & MI_DP) && (o->write.mi_after & MI_DP)) {
        /* An assertion inside this write tap has a tighter upper bound. */
        r->old_dp.lo = o->write.count.lo;
        r->old_dp.hi = o->write.count.hi;
    }
    const bool in_aperture = r->arm == PAINT_TERMINAL
        ? paint_terminal(r, &o->before)
        : paint_old_current(r, &o->before) && paint_old_current(r, &o->after);
    if (!in_aperture || !(r->pre_old & (1u << stage)))
        r->failed |= PAINT_APERTURE;
    if ((!first && o->before.start != r->next_start) ||
        ((o->before.status | o->after.status) & FREEZE))
        r->failed |= REGISTER_STATE;
}

OWNER_PAINT_CODE static bool paint_wait_payload(struct end_run *r)
{
    struct end_offer *const payload = &r->stage[END_PAYLOAD];
    const struct end_state *sample = &payload->after;
    payload->fetched.lo = payload->write.count.lo;
    for (;;) {
        paint_note_old(r, sample);
        if (!payload->fetched.hi) {
            if (sample->current == payload->target)
                payload->fetched.hi = sample->count.hi;
            else
                payload->fetched.lo = sample->count.lo;
        }
        const bool done = r->old_dp.hi && payload->fetched.hi;
        if (done || TICKS_READ() - r->epoch >= END_LIMIT) {
            if (sample == &payload->after)
                end_keep_sample(&payload->last, sample);
            return done;
        }
        end_sample(r->epoch, &payload->last);
        sample = &payload->last;
    }
}

OWNER_PAINT_CODE static bool paint_observe(struct end_run *r)
{
    if (r->arm == PAINT_TERMINAL) {
        if (!end_wait_old(r, false))
            return false;
    } else {
        const uint32_t gate = r->old_offers[FETCH_OFFERS - 1].hi + PAINT_QUEUE_AGE;
        while (TICKS_READ() - r->epoch < gate) {}
    }

    if (r->arm == PAINT_QUEUED) {
        paint_offer(r, END_SHORT, END_SHORT_BYTES, true);
        paint_offer(r, END_EXTEND, END_EXTEND_BYTES, false);
    }
    paint_offer(r, END_PAYLOAD, END_PAYLOAD_BYTES, r->arm != PAINT_QUEUED);
    if (!paint_wait_payload(r) || !end_ack(r, &r->old_ack, &r->after_old_ack))
        return false;

    const uint32_t payload_end = r->next_start + END_PAYLOAD_BYTES;
    if (r->after_old_ack.start != r->next_start || r->after_old_ack.current != payload_end ||
        r->after_old_ack.end != payload_end)
        r->failed |= REGISTER_STATE;

    const volatile uint32_t *const marker = owner_marker();
    r->pre_sync.lo = TICKS_READ() - r->epoch;
    r->before_sync[0] = marker[0];
    r->before_sync[1] = marker[16];
    r->before_sync[2] = marker[24];
    r->pre_sync.hi = TICKS_READ() - r->epoch;

    if (!end_offer_stage(r, END_SYNC, END_SYNC_BYTES, payload_end, false) ||
        !end_ack(r, &r->new_ack, &r->after_new_ack))
        return false;
    return r->after_new_ack.current == r->next_end && r->after_new_ack.end == r->next_end &&
           !(r->after_new_ack.status & (DPC_BUSY | FREEZE));
}
