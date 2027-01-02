static void rit_prepare_retrap(unsigned options)
{
    const bool busy = options & RRT_BUSY;
    RIT_RETRAP_TRACE = (struct rit_retrap_trace){
        .options = options,
        .terminal_epc = busy ? RIT_SP_BUSY_EPC : RIT_SP_STATUS_WRITE_EPC,
        .terminal_watch = busy ? RIT_SP_BUSY_WATCH : RIT_SP_STATUS_WRITE_WATCH,
        .alias = options & RRT_CACHED ? RRT_CLOSE_CACHED : RRT_CLOSE_UNCACHED,
    };
    data_cache_hit_writeback_invalidate((void *)RRT_CLOSE_CACHED, 16);
    *(volatile uint32_t *)RRT_CLOSE_UNCACHED = RRT_SENTINEL;
    __asm__ volatile("sync" ::: "memory");
}

static unsigned rit_retrap_pad(unsigned i, unsigned options)
{
    if (i == 0 || i >= RRT_RELEASE)
        return 0;
    return options & RRT_REVERSE ? RRT_STEPS - i : i - 1;
}

static unsigned rit_grade_retrap(const struct rit_retrap_record *r, unsigned options,
                                 uint32_t error_epc, uint32_t ipl3_first, uint32_t budget)
{
    const struct rit_retrap_trace *const trace = &r->trace;
    const struct rit_retrap_hit *const first = &trace->hit[0];
    const bool cached = options & RRT_CACHED;
    const bool busy = options & RRT_BUSY;
    const uint32_t span = ipl3_first - first->trap[0];
    unsigned failed = 0;
    if (trace->count != RRT_HITS || trace->error || trace->options != options ||
        trace->terminal_epc != (busy ? RIT_SP_BUSY_EPC : RIT_SP_STATUS_WRITE_EPC) ||
        trace->terminal_watch != (busy ? RIT_SP_BUSY_WATCH : RIT_SP_STATUS_WRITE_WATCH) ||
        trace->alias != (cached ? RRT_CLOSE_CACHED : RRT_CLOSE_UNCACHED) ||
        span >= budget || first->leave != r->first.latch.leave ||
        first->live != r->first.latch.count.live || first->committed != r->first.latch.count.committed ||
        first->error_epc != r->first.latch.count.error_epc)
        return RIT_BAD_WATCH;

    unsigned prior = 0;
    for (unsigned i = 0; i < RRT_HITS; ++i) {
        const struct rit_retrap_hit *const hit = &trace->hit[i];
        const uint32_t open = hit->trap[0] - first->trap[0];
        const uint32_t leave = hit->leave - first->trap[0];
        const uint32_t phase_open = hit->phase[0] - first->trap[0];
        const uint32_t phase_middle = hit->phase[1] - first->trap[0];
        const uint32_t phase_close = hit->phase[2] - first->trap[0];
        const uint32_t left = hit->phase[1] - hit->phase[0];
        const uint32_t right = hit->phase[2] - hit->phase[1];
        const unsigned pad = rit_retrap_pad(i, options);
        const uint32_t watch = i < RRT_RELEASE ? RIT_SP_STATUS_WATCH :
                               i == RRT_RELEASE ? trace->terminal_watch : 0;
        if ((hit->trap[1] & 0x8000007cu) != RIT_WATCH_CODE ||
            hit->trap[2] != (i < RRT_TERMINAL ? RIT_SP_WATCH_EPC : trace->terminal_epc) ||
            (hit->trap[3] & 0x00400006u) != 2 || hit->error_epc != error_epc ||
            hit->rearm != watch || hit->pad != pad || hit->close_pc != r->runway_end - 4u * pad ||
            (i && open <= prior) || open >= phase_open || phase_open >= phase_middle ||
            phase_middle >= phase_close || phase_close >= leave || leave >= span ||
            (i && (left < 1 || left > 2 || right < 1 || right > 2 || left + right != 3)))
            failed |= RIT_BAD_WATCH;
        if (i <= RRT_RELEASE && (hit->live != first->live || hit->committed != first->committed))
            failed |= RIT_BAD_WATCH;
        if (i < RRT_TERMINAL && hit->backing != (i && cached ? RRT_SENTINEL : hit->leave))
            failed |= RIT_BAD_WATCH;
        if (i > 0 && i < RRT_RELEASE) {
            const uint32_t next = trace->hit[i + 1].trap[0];
            const uint32_t from_anchor = next - trace->hit[1].trap[0];
            const uint32_t duration = next - hit->leave;
            /* The first same-read return anchors the three-Count grid.
               A prewarmed store admits one slot for two leave phases.
               The boundary phase has direct observations in both
               adjacent slots, 358 and 361 Count after the leave. */
            if (from_anchor % RRT_RETURN_PERIOD ||
                (cached && (duration < RRT_CACHED_RETURN_MIN || duration > RRT_CACHED_RETURN_MAX)))
                failed |= RIT_BAD_COUNT;
        }
        prior = leave;
    }
    return failed;
}

static void rit_read_retrap(struct rit_packet *p, const struct rit_early_record *early)
{
    struct rit_retrap_record *const r = &p->retrap;
    r->first.latch = early->entry;
    p->watch_end = r->first.latch.leave;
    r->trace = RIT_RETRAP_TRACE;
    r->runway_end = RIT_RESET_RUNNER - 0x20000000u + 4 * (rit_retrap_runway_end - rit_retrap_runner);
    r->eret_pc = RIT_RESET_RUNNER - 0x20000000u + 4 * (rit_retrap_eret - rit_retrap_runner);
    for (unsigned i = 0; i < 4; ++i)
        if (p->trap[i] != r->trace.hit[0].trap[i])
            p->failed |= RIT_BAD_WATCH;
    p->failed |= rit_grade_retrap(r, p->profile - RRT_FIRST, p->error_epc, p->ipl3_first, p->budget);
    rit_observe_entry(p, &r->first.latch.count, p->trap[0], &r->first.observation);
}
