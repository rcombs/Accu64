/* Sweep the phase of the CPU timer match against the two warmed loop
   bodies. The late VI interrupt recovers a missed IP7 without entering
   the scored window for any of the timer arms. */
static unsigned timer_clocks_to_match(const struct stamps *s)
{
    const unsigned half = (s->launch - s->timer.launch_lo) & 1;
    return 2 * (s->watch - s->launch) - half - VIW_TIMER_LOOP_CLOCKS;
}

static unsigned timer_inspect(const struct header *p, const struct timer_row *r)
{
    const struct stamps *const s = &r->time;
    const bool recovery = r->mode == WATCHDOG;
    const unsigned source = recovery ? IP2 | IP7 : IP7;
    const unsigned masked = p->status[0] & ~0xff01u;
    const unsigned enabled = recovery ? VIW_ENABLED & ~IP7 : VIW_ENABLED;
    const unsigned before = s->timer.beam & 0x3fe;
    const unsigned after = s->beam & 0x3fe;
    const unsigned pc = r->mode == ACTIVE ? p->active_pc : p->idle_pc;
    const bool at_body = s->epc == pc && (r->mode != ACTIVE || !(s->cause & BD));
    const bool at_backedge = r->mode == ACTIVE && s->epc == pc + 4;
    const unsigned base_delta = s->timer.base_hi - s->timer.base_lo;
    const unsigned launch_delta = s->launch - s->timer.launch_lo;
    const unsigned base_half = base_delta & 1;
    const unsigned launch_half = launch_delta & 1;
    const unsigned pad = r->shift + (base_half ^ (r->half ^ 1));
    const unsigned path = 2 * (s->launch - s->timer.base_hi) + launch_half - base_half;
    const unsigned clocks = 2 * VIW_TIMER_AGE - VIW_TIMER_FIXED_CLOCKS - VIW_TIMER_LOOP_CLOCKS - 1 +
                            r->half - r->shift;
    unsigned flags = 0;

    if (before < VIW_ANCHOR || before > VIW_TIMER_LAST_ARM || (s->arm_mi & MI_VI) ||
        (s->arm_cause & (IP2 | IP7)) || base_delta - 1 > 1 || launch_delta - 1 > 1 ||
        path != VIW_TIMER_FIXED_CLOCKS + pad || (launch_half ^ 1) != ((r->half + r->shift) & 1) ||
        timer_clocks_to_match(s) != clocks || s->watch - s->timer.base_hi != VIW_TIMER_AGE + (base_half & r->half) ||
        s->watch != s->timer.compare_read)
        flags |= BAD_LAUNCH;
    if ((s->cause & 0xfc00) != source || (s->mi & MI_VI) != (recovery ? MI_VI : 0) ||
        (recovery ? after - (VIW_TIMER_RECOVERY - 2) > 4 : after >= VIW_TIMER_RECOVERY - 2))
        flags |= BAD_SOURCE;
    if (!s->complete || s->status != (masked | enabled | 2u) || s->resume_status != masked ||
        (s->cause & 0x7c) || !(at_body || at_backedge) || (r->mode == ACTIVE ? !s->work : s->work != 0))
        flags |= BAD_FRAME;
    if ((s->ack_mi & MI_VI) || (s->ack_cause & (IP2 | IP7)))
        flags |= BAD_ACK;

    if (!recovery) {
        const unsigned slot = r->mode == ACTIVE ? clocks % 3 : clocks % 2;
        /* Compare at the first idle slot saves the branch with BD.
           The active loop retires its increment before vectoring in
           all three slots. EPC moves to the next increment at slot 2. */
        const unsigned expected_pc = r->mode == ACTIVE && slot != 2 ? pc + 4 : pc;
        const bool expected_bd = slot == (r->mode == ACTIVE ? 1 : 0);
        const unsigned expected_work = r->mode == ACTIVE ? clocks / 3 + 1 : 0;
        if (s->epc != expected_pc || !!(s->cause & BD) != expected_bd || s->work != expected_work)
            flags |= BAD_FRAME;
    }
    return flags;
}

static void timer_finish(struct accu_result *result)
{
    const struct timer_packet *const p = &TIMER_PACKET;
    const struct header *const h = &p->header;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, h->completed, TIMER_ROWS);
        accu_exact(result, h->flags, 0);
        for (unsigned i = 0; !h->flags && i < h->completed; ++i) {
            const struct timer_row *const r = &p->rows[i];
            const struct stamps *const s = &r->time;
            if (r->mode == WATCHDOG)
                continue;
            accu_timing_in_range((int32_t)(s->entry - s->watch), 3, 3);
        }
    }
    accu_probe_capture(ACCU_CPU_IP7_CACHED_ENTRY, p, offsetof(struct timer_packet, rows) +
                       h->completed * sizeof(struct timer_row));
}

static bool timer_recovery_line(void)
{
    const uint32_t start = TICKS_READ();
    while ((vi[4] & 0x3fe) != VIW_ANCHOR)
        if (TICKS_READ() - start >= VIW_EDGE_LIMIT)
            return false;
    vi[3] = VIW_TIMER_RECOVERY;
    vi[4] = 0;
    dma_barrier();
    C0_WRITE_COMPARE(TICKS_READ() + 0x40000000u);
    return vi[3] == VIW_TIMER_RECOVERY;
}

static void timer_test(struct accu_result *result)
{
    if (!supported(result))
        return;
    struct timer_packet *const p = &TIMER_PACKET;
    struct header *const h = &p->header;
    memset(p, 0, sizeof *p);
    accu_after_cleanup(timer_finish);
    if (!prepare(h, TIMER_MAGIC, sizeof(struct timer_row), VIW_TIMER_IMAGE_BYTES, viw_timer_handler))
        return;
    if (!timer_recovery_line()) {
        h->flags = BAD_SETUP;
        return;
    }

    const bool reverse = accu_test_argument() == 1;
    const unsigned masked = h->status[0] & ~0xff01u;
    void (*const run)(struct stamps *, unsigned, uintptr_t, unsigned) = (void *)installed(viw_timer_run);
    for (unsigned i = 0; i < TIMER_ROWS; ++i) {
        struct timer_row *const r = &p->rows[h->completed++];
        if (i == TIMER_SWEEP) {
            r->mode = WATCHDOG;
        } else {
            const unsigned cell = reverse ? TIMER_SWEEP - 1 - i : i;
            const bool active = cell >= TIMER_IDLE;
            const unsigned period = active ? 3 : 2;
            const unsigned point = active ? cell - TIMER_IDLE : cell;
            r->mode = active ? ACTIVE : IDLE;
            r->half = point / period;
            r->shift = point % period;
        }
        memset(&LIVE, 0, sizeof LIVE);
        const unsigned control = (r->half ^ 1) | (r->shift << 1) | (r->mode == WATCHDOG ? 8 : 0);
        run(&LIVE, masked, r->mode == ACTIVE ? h->active_pc : h->idle_pc, control);
        r->time = LIVE;
        r->flags = timer_inspect(h, r);
        h->flags |= r->flags;
        if (!r->time.complete)
            break;
    }
}

static const struct accu_parameter_range timer_ranges[] = {
    {1, 1, 1, "Reverse phase order"},
};
static const struct accu_parameters timer_parameters = {
    .ranges = timer_ranges, .range_count = sizeof timer_ranges / sizeof *timer_ranges,
};
const struct accu_test_meta accu_meta_2875 = {.parameters = &timer_parameters};
