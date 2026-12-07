/* One live sample per trial. Keep mode selection outside the aperture. */
static void measure(struct probe *p, uint32_t epoch, uint32_t target, unsigned mode)
{
    struct probe s = {0};
    switch (mode) {
    case STATUS_ONLY:
        wait_until(epoch, target);
        s.tick.lo = TICKS_READ() - epoch;
        s.status = dp[STATUS];
        s.tick.hi = TICKS_READ() - epoch;
        break;
    case STATUS_FIRST:
        wait_until(epoch, target);
        s.tick.lo = TICKS_READ() - epoch;
        s.end = dp[END];
        s.status = dp[STATUS];
        s.current = dp[CURRENT];
        s.mi = *mi;
        s.tick.hi = TICKS_READ() - epoch;
        break;
    case CURRENT_FIRST:
        wait_until(epoch, target);
        s.tick.lo = TICKS_READ() - epoch;
        s.end = dp[END];
        s.current = dp[CURRENT];
        s.status = dp[STATUS];
        s.mi = *mi;
        s.tick.hi = TICKS_READ() - epoch;
        break;
    case COUNTERS:
        wait_until(epoch, target);
        s.tick.lo = TICKS_READ() - epoch;
        s.clock = dp[CLOCK];
        s.tmem = dp[TMEM];
        s.tick.hi = TICKS_READ() - epoch;
        break;
    }
    *p = s;
}

static bool paced(struct trial *r)
{
    const uint32_t final_target = FIRST + STEP + second_gap[r->profile];
    const uint32_t sync_target = final_target + HOLD;
    const unsigned measured_offer = report.plan & AFTER_SECOND ? 2 : 1;
    const unsigned offset = report.plan & 0xffff;
    const unsigned mode = report.plan >> 24;

    r->start_tmem = dp[TMEM];
    dp[START] = report.base;
    barrier();
    const uint32_t epoch = TICKS_READ();
    for (unsigned i = 0; i < OFFERS; ++i) {
        struct offer *const o = &r->offers[i];
        const uint32_t target = i == 2 ? final_target : FIRST + i * STEP;
        o->end = report.base + 8 * (HEAD + i * GROUP_QWORDS);
        wait_until(epoch, target);
        o->write = extend(epoch, o->end);
        if (i == measured_offer)
            measure(&r->cut, epoch, target + offset, mode);
        if (o->write.hi > target + POLL)
            r->failed |= BAD_PACE;
    }

    wait_until(epoch, sync_target - LEAD);
    r->before_sync = observe(epoch);
    if (r->before_sync.current != report.data_end || r->before_sync.end != report.data_end ||
        (r->before_sync.mi & MI_DP))
        return false;

    wait_until(epoch, sync_target);
    r->sync_offer = extend(epoch, report.sync_end);
    if (r->sync_offer.hi > sync_target + POLL)
        r->failed |= BAD_PACE;
    r->sync_current.lo = r->raw_dp.lo = r->sync_offer.lo;
    for (uint32_t target = sync_target + POLL; target < LIMIT; target += POLL) {
        wait_until(epoch, target);
        const struct sample s = observe(epoch);
        record_edge(&r->sync_current, s.current == report.sync_end, s.tick);
        record_edge(&r->raw_dp, s.mi & MI_DP, s.tick);
        if (r->sync_current.hi && r->raw_dp.hi) {
            r->terminal = s;
            r->ack = ack_dp();
            return s.end == report.sync_end && !(s.status & DPC_UNSETTLED) &&
                   (s.mi & MI_DP) && !(r->ack & MI_DP);
        }
    }
    return false;
}
