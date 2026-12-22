static void device_ack(struct interrupt *irq, const struct state *last, const struct state *s,
                       volatile uint32_t *reg, uint32_t value, const struct trial *r)
{
    const unsigned bit = reg == vi + 4 ? MI_VI : MI_DP;
    irq->raw = (struct bracket){s->mi_before & bit ? last->count.lo : s->count.lo, s->count.hi};
    irq->seen = *s;
    irq->ack.lo = now(r);
    *reg = value;
    fence();
    irq->after_ack = *mi;
    irq->ack.hi = now(r);
}

static bool schedule(struct trial *r)
{
    struct scheduler_trace *const events = scheduler(r);
    const unsigned release = SP_WSTATUS_CLEAR_HALT | SP_WSTATUS_CLEAR_BROKE |
                             SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG1 | SP_WSTATUS_CLEAR_SIG2;
    const unsigned audio = (audio_entry - producer) * 4;
    unsigned window = REQUEST1, slot = 0;
    unsigned running_audio = 0;

    vi[3] = FIRST_VI;
    vi[4] = 0;
    fence();
    write_sp(r, RELEASE1, release, true, 0);
    struct state previous = r->cut[RELEASE1].before;
    for (unsigned next = STEP; next < LIMIT; next += STEP) {
        while (now(r) < next) {}
        const struct state s = sample(r);
        const unsigned pending = s.mi_before | s.mi_after;
        progress(r, &previous, &s);

        if (pending & MI_VI && slot < 2) {
            device_ack(&events->vi_slot[slot], &previous, &s, vi + 4, 0, r);
            vi[3] = ++slot == 1 ? SECOND_VI : 1023;
            fence();
        }
        if (pending & MI_SP) {
            const struct state halted = sample(r);
            const unsigned which = running_audio ? running_audio :
                                   (halted.sp & SP_STATUS_SIG1) ?
                                   (r->irq[YIELD1].raw.hi ? YIELD2 : YIELD1) : FINAL_SP;
            if (!r->irq[which].raw.hi) {
                acknowledge(r, which, &previous, &s);
                r->irq[which].seen = halted;
                running_audio = 0;
            }
        }
        if (pending & MI_DP) {
            if (!events->prefix_dp.raw.hi) {
                device_ack(&events->prefix_dp, &previous, &s, mi_mode, 0x800, r);
                const uint32_t end = dp[END];
                const uint32_t current = dp[CURRENT];
                /* FullSync can strand the already accepted suffix.
                   Continue the linear range at its existing END. */
                if (current < end) {
                    events->restart_current = current;
                    events->restarted_end = end;
                    events->prefix_restart.lo = now(r);
                    dp[END] = end;
                    fence();
                    events->prefix_restart.hi = now(r);
                }
            } else if (!r->irq[DP_EDGE].raw.hi) {
                device_ack(&r->irq[DP_EDGE], &previous, &s, mi_mode, 0x800, r);
            }
        }

        switch (window) {
        case REQUEST1:
            if (slot < 1)
                break;
            write_sp(r, REQUEST1, SP_WSTATUS_SET_SIG0, false, 0);
            window = AUDIO1;
            break;
        case AUDIO1:
            if (!r->irq[YIELD1].ack.hi)
                break;
            running_audio = AUDIO_END1;
            write_sp(r, AUDIO1, release, true, audio);
            window = RELEASE2;
            break;
        case RELEASE2:
            if (!r->irq[AUDIO_END1].ack.hi)
                break;
            write_sp(r, RELEASE2, release, true, r->irq[YIELD1].pc);
            window = REQUEST2;
            break;
        case REQUEST2:
            if (slot < 2 || (dp_gate(r->arm) && !events->prefix_dp.ack.hi))
                break;
            events->eligible = sample(r);
            if (!r->irq[FINAL_SP].ack.hi)
                write_sp(r, REQUEST2, SP_WSTATUS_SET_SIG0, false, 0);
            window = AUDIO2;
            break;
        case AUDIO2:
            if (!r->irq[YIELD2].ack.hi && !r->irq[FINAL_SP].ack.hi)
                break;
            running_audio = AUDIO_END2;
            write_sp(r, AUDIO2, release, true, audio);
            window = RELEASE3;
            break;
        case RELEASE3:
            if (!r->irq[AUDIO_END2].ack.hi)
                break;
            if (r->irq[YIELD2].ack.hi)
                write_sp(r, RELEASE3, release, true, r->irq[YIELD2].pc);
            window = CUTS;
            break;
        }
        if (window == CUTS && r->irq[FINAL_SP].ack.hi && r->irq[DP_EDGE].ack.hi &&
            s.current == r->want[3] && !(s.status & BUSY)) {
            r->final = sample(r);
            return true;
        }
        previous = s;
    }
    r->final = previous;
    return false;
}
