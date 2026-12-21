enum {
    CROSS_V_PASS = 0x002501ff, CROSS_V_CLOSED = 0x03ff0000,
    CROSS_RI_ENABLE = 0x20000, CROSS_RI_BANK = 0x10000,
    CROSS_CLOSED = 1, CROSS_PAUSED = 2,
    /* The existing refill-stream pause limit. Only copies up to 76
       bytes can enter a paused window, followed by a 45 ms recovery. */
    CROSS_PAUSE_LIMIT = 24000,
};
static volatile uint32_t *const copy_ri = (void *)0xa4700010u;
static volatile uint32_t armed_copy_refresh;
static exception_handler_t prior_copy_handler;

static inline __attribute__((always_inline)) void restore_copy_refresh(void)
{
    volatile uint32_t *const armed = UncachedAddr(&armed_copy_refresh);
    const uint32_t saved = *armed;
    if (saved) {
        *copy_ri = saved;
        fence();
        *armed = 0;
    }
}

static BOUNDARY_CODE void copy_refresh_fault(exception_t *exception)
{
    restore_copy_refresh();
    if (prior_copy_handler)
        prior_copy_handler(exception);
}

static BOUNDARY_CODE void cleanup_crossing(void)
{
    restore_copy_refresh();
    register_exception_handler(prior_copy_handler);
    restore();
}

static unsigned crossing_sizes(unsigned gate)
{
    return gate ? CROSSING_SHORT : CROSSING_SIZES;
}

static unsigned crossing_base(unsigned gate)
{
    return gate ? CROSSING_FULL_ARMS + (gate - 1) * CROSSING_SHORT_ARMS : 0;
}

static unsigned crossing_index(unsigned gate, unsigned age, unsigned size, unsigned state)
{
    return crossing_base(gate) + ((age * crossing_sizes(gate) + size) * STATES + state) * LAYOUTS;
}

static BOUNDARY_CODE bool select_crossing_window(uint32_t vertical)
{
    if (!wait_line(522))
        return false;
    vi[9] = 0;
    vi[10] = vertical;
    fence();
    return wait_line(0) && wait_line(522) && !vi[9] && vi[10] == vertical;
}

static BOUNDARY_CODE void run_crossing_row(volatile struct crossing_row *trace, unsigned layout,
                                           unsigned bytes, unsigned state, unsigned delay, unsigned gate)
{
    const bool paused = gate & CROSS_PAUSED;
    const unsigned span = bytes + TARGET_OFFSET, offset = offsets[layout];
    const uint32_t settle_ticks = paused ? TICKS_FROM_US(2) : 0;
    uint8_t *const source = sources_buffer + offset, *const dest = target + TARGET_OFFSET;
    uint8_t *const victim = victims_buffer + offset;
    volatile struct short_row *const sample = &trace->sample;
    volatile struct row *const row = &sample->copy;
    const uint32_t vertical = vi[10];
    prepare(source, dest, victim, span, layout, state);
    row->resident_before[0] = resident(source, span);
    row->resident_before[1] = resident(dest, span);
    row->resident_before[2] = resident(victim, span);
    if (!anchor(lines[0], &row->edge)) {
        row->errors |= BAD_BEAM;
        return;
    }

    const uint32_t launch = row->edge.hi + delay;
    row->clock.deadline = launch;
    const uint32_t ri_before = *copy_ri;
    if (!(ri_before & CROSS_RI_ENABLE) || (paused && bytes > 76) ||
        vertical != ((gate & CROSS_CLOSED) ? CROSS_V_CLOSED : CROSS_V_PASS)) {
        row->errors |= BAD_REFRESH;
        return;
    }

    if (paused)
        *(volatile uint32_t *)UncachedAddr(&armed_copy_refresh) = ri_before;
    const uint32_t gate_open = TICKS_READ();
    if (paused) {
        *copy_ri = ri_before & ~CROSS_RI_ENABLE;
        fence();
        const uint32_t settle = TICKS_READ();
        while (TICKS_READ() - settle < settle_ticks) {}
    }
    const uint32_t ri_during = *copy_ri;
    const bool run = !!(ri_during & CROSS_RI_ENABLE) == !paused &&
                     (int32_t)(launch - TICKS_READ()) > 0;
    if (run)
        timed_copy(source, dest, bytes, &row->clock);
    if (paused)
        restore_copy_refresh();
    const uint32_t gate_close = TICKS_READ();
    row->before_beam = row->edge.first;
    row->after_beam = vi[4];
    row->after_count = TICKS_READ();
    const uint32_t ri_after = *copy_ri;
    trace->vertical = vertical;
    trace->ri_before = ri_before;
    trace->ri_during = ri_during;
    trace->ri_after = ri_after;
    trace->gate_open = gate_open;
    trace->gate_close = gate_close;
    if (!run || (paused && gate_close - gate_open >= CROSS_PAUSE_LIMIT) ||
        (ri_before ^ ri_after) & ~CROSS_RI_BANK ||
        (ri_before ^ ri_during) & ~(CROSS_RI_BANK | CROSS_RI_ENABLE)) {
        row->errors |= BAD_REFRESH;
        goto recover;
    }

    row->resident_after[0] = resident(source, span);
    row->resident_after[1] = resident(dest, span);
    row->resident_after[2] = resident(victim, span);
    volatile const uint32_t *const backing = UncachedAddr(dest);
    const unsigned last_word = (bytes - 1) / sizeof(uint32_t);
    sample->backing_before_flush[0] = backing[0];
    sample->backing_before_flush[1] = backing[last_word];
    readback(source, dest, victim, bytes, span, state, row);
    sample->backing_after_flush[0] = backing[0];
    sample->backing_after_flush[1] = backing[last_word];
    score_observed_row(sample, bytes, layout, state, (uintptr_t)source, false);
recover:
    if (paused) {
        while (TICKS_READ() - gate_close < TICKS_FROM_MS(45)) {}
        trace->recovery = TICKS_READ() - gate_close;
    }
}

static BOUNDARY_CODE int32_t crossing_penalty(volatile const struct crossing_row *pair,
                                               uint32_t *lo, uint32_t *hi)
{
    int32_t count[LAYOUTS];
    for (unsigned layout = 0; layout < LAYOUTS; ++layout) {
        volatile const struct row *const row = &pair[layout].sample.copy;
        const uint32_t first = row->clock.start - row->edge.hi;
        const uint32_t last = row->clock.start - row->edge.lo;
        *lo = *lo < first ? first : *lo;
        *hi = *hi > last ? last : *hi;
        count[layout] = row->clock.end - row->clock.start;
    }
    return count[SHARED_INDEX] - count[SEPARATE];
}

static BOUNDARY_CODE bool score_crossing_timing(volatile struct report *out)
{
    volatile const struct crossing_results *const result = &out->crossing;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned age = 0; age < SCALE_DELAYS; ++age)
            for (unsigned state = 0; state < STATES; ++state) {
                /* At +512 the selected step adds bytes 45–60. At
                   +1024 it adds bytes 29–44. All four gate contrasts
                   use the same observed launch aperture. */
                const unsigned step = age ? 1 : 2;
                uint32_t step_lo = 0, step_hi = UINT32_MAX;
                int32_t steps[CROSSING_GATES];
                for (unsigned gate = 0; gate < CROSSING_GATES; ++gate) {
                    int32_t previous = 0;
                    for (unsigned size = 0; size < crossing_sizes(gate); ++size) {
                        uint32_t lo = 0, hi = UINT32_MAX;
                        const unsigned base = crossing_index(gate, age, size, state);
                        const int32_t penalty = crossing_penalty(&result->rows[visit][base], &lo, &hi);
                        if (lo > hi) {
                            out->errors |= BAD_BEAM;
                            return false;
                        }
                        if (!accu_timing_at_least(penalty, (int64_t)previous + 1))
                            return false;
                        if (size == step || size == step + 1) {
                            step_lo = step_lo < lo ? lo : step_lo;
                            step_hi = step_hi > hi ? hi : step_hi;
                            if (size == step + 1)
                                steps[gate] = penalty - previous;
                        }
                        previous = penalty;
                    }
                }
                const int32_t ungated = steps[CROSS_PAUSED | CROSS_CLOSED];
                if (step_lo > step_hi) {
                    out->errors |= BAD_BEAM;
                    return false;
                }
                if (!accu_timing_at_least((int64_t)steps[CROSS_CLOSED] - ungated, 1) ||
                    !accu_timing_at_least((int64_t)steps[CROSS_PAUSED] - ungated, 1) ||
                    !accu_timing_at_least((int64_t)steps[0] - steps[CROSS_CLOSED], 1) ||
                    !accu_timing_at_least((int64_t)steps[0] - steps[CROSS_PAUSED], 1))
                    return false;
            }
    return true;
}

static BOUNDARY_CODE void run_crossing(volatile struct report *r)
{
    volatile struct crossing_results *const result = &r->crossing;
    prior_copy_handler = register_exception_handler(copy_refresh_fault);
    accu_on_cleanup(cleanup_crossing);
    for (unsigned size = 0; size < CROSSING_SIZES; ++size)
        result->lengths[size] = crossing_lengths[size];
    for (unsigned age = 0; age < SCALE_DELAYS; ++age)
        result->delays[age] = scale_delays[age];
    for (unsigned visit = 0; visit < VISITS && !r->errors; ++visit)
        for (unsigned g = 0; g < CROSSING_GATES && !r->errors; ++g) {
            const unsigned gate = visit ? CROSSING_GATES - g - 1 : g;
            if (!select_crossing_window(gate & CROSS_CLOSED ? CROSS_V_CLOSED : CROSS_V_PASS)) {
                r->errors |= BAD_BEAM;
                return;
            }
            const unsigned sizes = crossing_sizes(gate), cells = sizes * CROSSING_PAIR;
            for (unsigned i = 0; i < cells && !r->errors; ++i) {
                unsigned axis = visit ? cells - i - 1 : i;
                volatile struct crossing_row *const row = &result->rows[visit][crossing_base(gate) + axis];
                const unsigned layout = axis % LAYOUTS;
                axis /= LAYOUTS;
                const unsigned state = axis % STATES;
                axis /= STATES;
                row->sample.copy.sequence = ++r->complete;
                run_crossing_row(row, layout, crossing_lengths[axis % sizes], state, scale_delays[axis / sizes], gate);
                r->errors |= row->sample.copy.errors;
            }
        }
    if ((!r->errors && !score_crossing_timing(r)))
        r->errors |= BAD_TIMING;
}
