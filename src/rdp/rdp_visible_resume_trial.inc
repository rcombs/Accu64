RESUME_TRIAL_CODE static bool RESUME_TRIAL_NAME(struct resume_run *r, unsigned arm RESUME_TRIAL_EXTRA)
{
    const bool request_yield = arm != RESUME_NO_YIELD;
    const bool drain_first = arm == RESUME_DRAINED;
    const uint32_t prefix = wrap_base + 4 * (WRAP_HEAD_WORDS + 2 * WRAP_PAD);
    const uint32_t middle = prefix + 4 * WRAP_MID_WORDS;
    const uint32_t end = prefix + 4 * (PACED_COMMAND_WORDS - WRAP_HEAD_WORDS);
    const uint32_t starts[] = {wrap_base, 0, 0};
    const uint32_t ends[] = {prefix, middle, end};
    const uint32_t limit = TICKS_FROM_MS(30);
    const unsigned bottom = sizeof paced_pixels / sizeof *paced_pixels - PACED_WIDTH / 2;
    volatile uint32_t *const pixels = UncachedAddr(paced_pixels);
    const unsigned samples[] = {0, WRAP_TAIL_ROW * (PACED_WIDTH / 2) - 2,
                                WRAP_TAIL_ROW * (PACED_WIDTH / 2), bottom,
                                PACED_WIDTH / 2 - 1, bottom + PACED_WIDTH / 2 - 1};
    const uint32_t guard = 0x6b9d6b9d;
    for (unsigned i = 0; i < 6; ++i)
        pixels[samples[i]] = i >= 4 ? guard : 0;
    dma_barrier();

    accu_rsp_yield_paced_offers(starts, ends);
    struct yield_run trace = {0};
    struct yield_poll poll = {.out = &trace};
    if (!begin_yield(&poll, wrap_base - 8, true)) {
        r->failed |= WRAP_SETUP;
        return false;
    }
    /* begin_yield also clears the original fixture's final pixel. */
    pixels[samples[5]] = guard;
    dma_barrier();
    r->launch_vi = trace.beam;
    r->ai[0] = trace.ai_launch;
    r->origin = paced_vi[1];
    r->h_start = paced_vi[9];
    preempt_release(&poll, 0, RSP_GFX_ENTRY, false);
    preempt_at(&poll, RESUME_REQUEST_AT);
    r->request.lo = TICKS_READ() - poll.start;
    if (request_yield) {
        *sp_status = SP_WSTATUS_SET_SIG0;
        dma_barrier();
    }
    r->request.hi = TICKS_READ() - poll.start;

    if (!resume_irq(r, &poll, &r->first, 0, request_yield ? RESUME_YIELD_STATE : RESUME_FINAL,
                    request_yield ? 0 : middle, limit))
        goto stopped;
    if (request_yield && r->first.pc == RSP_GFX_PACED_RESUME) {
        if (!resume_sp_matches(&r->first, 0x3c3, RSP_GFX_PACED_RESUME))
            r->failed |= WRAP_SP;
        if (drain_first) {
            uint32_t last_short = r->state[RESUME_YIELD_STATE].tick.lo;
            while (TICKS_READ() - poll.start < limit) {
                const uint32_t before = TICKS_READ() - poll.start;
                if (dpc[DPC_CURRENT] == prefix) {
                    r->prefix = (struct rdp_vi_bracket){last_short, TICKS_READ() - poll.start};
                    break;
                }
                last_short = before;
            }
            if (!r->prefix.hi)
                r->failed |= WRAP_BACKLOG;
        }
        preempt_at(&poll, RESUME_AT);
        resume_sample(r, RESUME_BEFORE, poll.start);
        preempt_release(&poll, 1, RSP_GFX_PACED_RESUME, false);
        resume_sample(r, RESUME_AFTER, poll.start);
        if (!resume_irq(r, &poll, &r->final, 1, RESUME_FINAL, middle, limit))
            goto stopped;
    } else {
        if (request_yield) {
            r->failed |= WRAP_SP;
            r->state[RESUME_FINAL] = r->state[RESUME_YIELD_STATE];
            r->beam[RESUME_FINAL] = r->beam[RESUME_YIELD_STATE];
        }
        r->final = r->first;
    }
    if (r->final.pc != RSP_GFX_PACED_HALT || (r->final.status & 3) != 3)
        goto stopped;
    if (!resume_sp_matches(&r->final, 0x243, RSP_GFX_PACED_HALT))
        r->failed |= WRAP_SP;
    r->segments = accu_rsp_yield_segments();

    if (drain_first && !RESUME_TRIAL_DRAIN(r, &poll, end))
        goto stopped;
    preempt_at(&poll, RESUME_AUDIO_AT);
    resume_sample(r, RESUME_AUDIO, poll.start);
    r->ai[1] = paced_ai[2];
    preempt_release(&poll, 2, RSP_AUDIO_ENTRY, false);
    if (!resume_irq(r, &poll, &r->audio, 2, RESUME_SAMPLES, 0, limit))
        goto stopped;
    if (!drain_first && !RESUME_TRIAL_DRAIN(r, &poll, end))
        goto stopped;

    if ((r->launch_vi & 0x3feu) != YIELD_PHASE || r->h_start != PACED_VI_H ||
        r->origin != PhysicalAddr(paced_scanout))
        r->failed |= WRAP_SETUP;
    if (!resume_sp_matches(&r->audio, 0x043, RSP_AUDIO_HALT) ||
        r->segments != RSP_GFX_SEGMENTS)
        r->failed |= WRAP_SP;
    if (!resume_range(&r->state[RESUME_MIDDLE], middle) ||
        !resume_range(&r->state[RESUME_FINAL], end) ||
        !resume_range(&r->state[RESUME_AUDIO], end))
        r->failed |= WRAP_PENDING;
    if (request_yield) {
        const struct wrap_snapshot *yield = &r->state[RESUME_YIELD_STATE];
        const struct wrap_snapshot *before = &r->state[RESUME_BEFORE];
        const struct wrap_snapshot *after = &r->state[RESUME_AFTER];
        /* End the prefix with FillRectangle and PipeSync. */
        if (!resume_range(yield, prefix) || yield->current > prefix - 16 ||
            !resume_range(before, prefix) || !resume_range(after, prefix) ||
            (drain_first ? before->current != prefix || after->current != prefix
                         : before->current > prefix - 16 || after->current > prefix - 16))
            r->failed |= WRAP_BACKLOG;
    }
    const struct wrap_snapshot *audio = &r->state[RESUME_AUDIO];
    /* The last rectangle precedes the closing PipeSync and FullSync. */
    if ((!drain_first && (r->state[RESUME_FINAL].current > end - 24 || audio->current > end - 24)) ||
        (drain_first && audio->current != end))
        r->failed |= WRAP_BACKLOG;
    if (!r->current.hi || !r->dp.hi || (r->after_dp_ack & MI_DP) ||
        (audio->mi & MI_DP) || r->state[RESUME_TERMINAL].current != end ||
        !resume_range(&r->state[RESUME_TERMINAL], end) ||
        (r->state[RESUME_TERMINAL].status & DPC_BUSY) ||
        (drain_first ? r->dp.hi >= r->audio.release.lo : r->dp.lo <= r->audio.release.hi))
        r->failed |= WRAP_DP;
    for (unsigned i = 0; i < 6; ++i) {
        r->pixels[i] = pixels[samples[i]];
        if (r->pixels[i] != (i >= 4 ? guard : i >= 2 ? PACED_PIXEL : WRAP_FIRST_COLOR))
            r->failed |= WRAP_SURFACE;
    }
    if (!r->ai[0] || !accu_overlap_ai_drain())
        r->failed |= WRAP_AI;
    return true;

stopped:
    r->failed |= WRAP_SP;
    return false;
}
