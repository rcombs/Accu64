/* Fit the aperture from marker visits with a single admissible VI slot.
   Rate is in fixed-point CPU clocks per opportunity, relative to the
   integer Count period used only to assign nearby opportunity ordinals. */
enum { RMB_RELEASE_SCALE = 4096, RMB_RELEASE_MARKS = RMB_BANK_ROWS / RMB_BANK_ARMS };
struct rmb_anchor { int32_t line, lo, hi; bool held; };
struct rmb_series {
    unsigned count;
    struct rmb_anchor anchor[RMB_RELEASE_MARKS];
};

static bool rmb_rate(const struct rmb_series *series, bool combined, int32_t rate[2])
{
    for (unsigned i = 0; i < series->count; ++i) {
        const struct rmb_anchor *const a = &series->anchor[i];
        for (unsigned j = i + 1; j < series->count; ++j) {
            const struct rmb_anchor *const b = &series->anchor[j];
            if (!combined && (a->held || b->held))
                continue;
            const int32_t steps = b->line - a->line;
            const int64_t lo = (int64_t)b->lo - a->hi, hi = (int64_t)b->hi - a->lo;
            if (steps <= 0)
                return false;
            const int64_t low = lo / steps - (lo % steps < 0);
            const int64_t high = hi / steps + (hi % steps > 0);
            if (low > rate[0])
                rate[0] = low;
            if (high < rate[1])
                rate[1] = high;
        }
    }
    return rate[0] <= rate[1];
}

static void rmb_project(const struct rmb_series *series, bool combined, const int32_t rate[2],
                        int32_t line, int32_t aperture[2])
{
    aperture[0] = INT32_MIN;
    aperture[1] = INT32_MAX;
    for (unsigned i = 0; i < series->count; ++i) {
        const struct rmb_anchor *const a = &series->anchor[i];
        if (!combined && a->held)
            continue;
        const int32_t step = line - a->line;
        const int32_t lo = a->lo + step * rate[step < 0];
        const int32_t hi = a->hi + step * rate[step >= 0];
        if (lo > aperture[0])
            aperture[0] = lo;
        if (hi < aperture[1])
            aperture[1] = hi;
    }
}

static int32_t rmb_issue(const volatile struct demand_trace *s, uint32_t base, int32_t line)
{
    const int32_t elapsed = (int32_t)(s->stamp[0] - base) - line * RCS_PERIOD;
    const unsigned half = s->stamp[1] - s->stamp[0] - 1;
    return (2 * elapsed + (int32_t)half + ROS_ISSUE) * RMB_RELEASE_SCALE;
}

static bool rmb_marker_allowed(unsigned extra, unsigned residue, int32_t lo, int32_t hi)
{
    const int32_t slot = 3 * RMB_RELEASE_SCALE / 2;
    if (!extra)
        return lo <= -3 * slot || hi >= 3 * slot;
    if (extra == 3)
        return (lo <= 0 && hi >= -3 * slot) || (lo <= 2 * slot && hi >= slot);
    if (extra == 4 + (residue == 0))
        return lo <= slot && hi >= 0;
    if (extra == 1 + (residue == 0))
        return lo <= 3 * slot && hi >= 2 * slot;
    return false;
}

static bool rmb_score_release(volatile struct rmb_packet *p)
{
    struct rmb_series markers = {0}, work[2][2] = {0};
    int32_t lines[RMB_BANK_ROWS], line = 0;
    unsigned marker_index = 0;
    const uint32_t base = p->rows[0].demand.trace.edge;
    uint32_t previous = base;
    volatile struct rmb_release_evidence *const evidence = &p->release;
    for (unsigned i = 0; i < p->complete; ++i) {
        const volatile struct rmb_visit *const v = &p->rows[i];
        const volatile struct demand_trace *const s = &v->demand.trace;
        const int32_t gap = s->edge - previous;
        const int32_t opportunities = (gap + RCS_PERIOD / 2) / RCS_PERIOD;
        if (i && (opportunities <= 0 || opportunities > 100 ||
                  (unsigned)(gap - opportunities * RCS_PERIOD + 256) > 512))
            return false;
        previous = s->edge;
        line += opportunities;
        lines[i] = line;
        const struct rmb_cell cell = rmb_coordinates(i, p->profile);
        if (!cell.marker)
            continue;
        const bool held = marker_index++ % 5 == 4;
        if (held)
            ++evidence->marker_holdout;
        else
            ++evidence->marker_train;
        const unsigned residue = cell.phase % 3;
        const unsigned extra = v->demand.clocks - rmb_register_base(cell.phase);
        unsigned slot;
        if (extra == 4 + (residue == 0))
            slot = 0;
        else if (extra == 1 + (residue == 0))
            slot = 2;
        else
            continue;
        const int32_t bias = ((residue == 1) - (residue == 2)) * RMB_RELEASE_SCALE / 2;
        const int32_t lo = rmb_issue(s, base, line) + bias - (slot + 1) * 3 * RMB_RELEASE_SCALE / 2;
        markers.anchor[markers.count++] = (struct rmb_anchor){line, lo, lo + 3 * RMB_RELEASE_SCALE / 2, held};
    }
    int32_t training_rate[2] = {-4 * RMB_RELEASE_SCALE, 4 * RMB_RELEASE_SCALE};
    if (!markers.count || !rmb_rate(&markers, false, training_rate))
        return false;
    marker_index = 0;
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct rmb_cell cell = rmb_coordinates(i, p->profile);
        const volatile struct rmb_visit *const v = &p->rows[i];
        const volatile struct demand_trace *const s = &v->demand.trace;
        if (cell.marker) {
            const bool held = marker_index++ % 5 == 4;
            if (held) {
                const unsigned residue = cell.phase % 3;
                const unsigned extra = v->demand.clocks - rmb_register_base(cell.phase);
                const int32_t bias = ((residue == 1) - (residue == 2)) * RMB_RELEASE_SCALE / 2;
                const int32_t issue = rmb_issue(s, base, lines[i]) + bias;
                int32_t cutoff[2];
                rmb_project(&markers, false, training_rate, lines[i], cutoff);
                if (!rmb_marker_allowed(extra, residue, issue - cutoff[1], issue - cutoff[0]))
                    return false;
            }
            continue;
        }
        if (cell.arm != RMB_MI && cell.arm != RMB_SHAM)
            continue;
        const bool old = s->pre[3].value & BANK;
        if (!!(s->confirm[0].value & BANK) == old)
            continue;
        const int32_t issue_gap = v->demand.clocks + 8 + p->runway;
        const int32_t issue = rmb_issue(s, base, lines[i]) + issue_gap * RMB_RELEASE_SCALE;
        int32_t cutoff[2];
        rmb_project(&markers, false, training_rate, lines[i], cutoff);
        /* Select by the independent cutoff, not by the measured RAM
           latency. The late edge and the first few clocks remain raw. */
        if (issue - cutoff[1] < 8 * RMB_RELEASE_SCALE || issue - cutoff[0] > 72 * RMB_RELEASE_SCALE)
            continue;
        const unsigned phase = (cell.phase + issue_gap) % ROS_PHASES;
        const unsigned exit = (phase + v->ram_clocks) % 3;
        if (v->ram_clocks <= rmb_ram_base(phase) || exit == 1)
            return false;
        const bool held = i / RMB_BANK_ARMS % 5 == 4;
        struct rmb_series *const group = &work[old][exit == 2];
        const int32_t end = issue + v->ram_clocks * RMB_RELEASE_SCALE;
        /* The two returning CPU residues are distinct. For each, leave
           one RCP slot of total sub-slot service uncertainty around a
           single release time. Train and validate the shared period
           jointly with all four release intervals. */
        const int32_t tolerance = 3 * RMB_RELEASE_SCALE / 4;
        group->anchor[group->count++] = (struct rmb_anchor){lines[i], end - tolerance, end + tolerance, held};
        if (held)
            ++evidence->holdout[old][exit];
        else
            ++evidence->train[old][exit];
    }
    int32_t joint[2] = {training_rate[0], training_rate[1]};
    for (unsigned old = 0; old < 2; ++old)
        for (unsigned end = 0; end < 2; ++end)
            if (!evidence->train[old][end * 2] || !evidence->holdout[old][end * 2] ||
                !rmb_rate(&work[old][end], false, joint))
                return false;
    if (!rmb_rate(&markers, true, joint))
        return false;
    for (unsigned old = 0; old < 2; ++old)
        for (unsigned end = 0; end < 2; ++end)
            if (!rmb_rate(&work[old][end], true, joint))
                return false;
    const int32_t center = lines[p->complete / 2];
    int32_t cutoff[2];
    rmb_project(&markers, true, joint, center, cutoff);
    evidence->rate[0] = joint[0];
    evidence->rate[1] = joint[1];
    for (unsigned old = 0; old < 2; ++old)
        for (unsigned end = 0; end < 2; ++end) {
            int32_t envelope[2];
            rmb_project(&work[old][end], true, joint, center, envelope);
            evidence->endpoints[old][end * 2][0] = envelope[0] - cutoff[1];
            evidence->endpoints[old][end * 2][1] = envelope[1] - cutoff[0];
        }
    /* Compare release windows at the same line, so the independent
       cutoff cancels. The original order holds at both tested groups. */
    for (unsigned end = 0; end < 2; ++end) {
        int32_t rising[2], falling[2];
        rmb_project(&work[0][end], true, joint, center, rising);
        rmb_project(&work[1][end], true, joint, center, falling);
        if (rising[0] <= falling[1])
            return false;
    }
    return true;
}
