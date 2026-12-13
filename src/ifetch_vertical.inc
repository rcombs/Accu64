/* #1457 RUN parameter 4. The original UIF1 rows retain their wire layout. */
#define VERTICAL_LATE(name) __attribute__((noipa, section(".text.accu64.after_scopes.final.3.ifetch_vertical." #name)))

_Static_assert(offsetof(struct vertical_clocks, start_pre) == VERTICAL_START_PRE &&
               offsetof(struct vertical_clocks, stop_post) == VERTICAL_STOP_POST &&
               offsetof(struct vertical_clocks, remaining) == VERTICAL_RETURN_COUNTER,
               "vertical assembly clock layout");
_Static_assert(sizeof(struct vertical_trial) == 220, "UIF2 wire layout");

extern void measure_vertical_fetch(uint32_t *, uint32_t, struct vertical_clocks *);

static VERTICAL_LATE(read_edge) bool vertical_read_edge(struct vertical_edge *edge, unsigned line)
{
    struct sample s;
    if (!anchor(&s, line))
        return false;
    *edge = (struct vertical_edge){s.edge_lo, s.edge_hi, s.previous, s.current};
    return true;
}

static VERTICAL_LATE(visit) unsigned vertical_visit(struct vertical_trial *r, unsigned line,
                                                  int offset, unsigned kind, unsigned window)
{
    uint32_t *const entry = install(kind);
    r->h_start = vi[9];
    r->v_start = vi[10];
    if (r->h_start || r->v_start != window)
        return BAD_SETUP;

    for (unsigned i = 0; i < VERTICAL_EDGES; ++i) {
        const unsigned distance = VERTICAL_EDGES - i;
        struct vertical_edge *const edge = &r->preceding[i];
        if (!vertical_read_edge(edge, line + 2 - 2 * distance))
            return BAD_EDGE;
        const uint32_t lo = edge->lo + distance * VERTICAL_LINE_MIN;
        const uint32_t hi = edge->hi + distance * VERTICAL_LINE_MAX;
        if (!i || (int32_t)(lo - r->edge_lo) > 0)
            r->edge_lo = lo;
        if (!i || (int32_t)(hi - r->edge_hi) < 0)
            r->edge_hi = hi;
    }
    if ((int32_t)(r->edge_hi - r->edge_lo) < 0)
        return BAD_EDGE;
    r->deadline = r->edge_lo + (r->edge_hi - r->edge_lo) / 2 + offset;

    r->before = *ri;
    if (!(r->before & RI_ENABLE))
        return BAD_REFRESH;
    armed_refresh = r->before;
    r->pause = TICKS_READ();
    *ri = r->before & ~RI_ENABLE;
    fence();
    wait_for(TICKS_FROM_US(2));
    r->during = *ri;
    if (!(r->during & RI_ENABLE))
        measure_vertical_fetch(entry, r->deadline, &r->clocks);
    restore_refresh();
    r->resume = TICKS_READ();
    r->after = *ri;

    /* Bracket the next edge after the sweep. Polling at the swept edge
       would itself make an RCP request during the measured aperture. */
    const bool following = vertical_read_edge(&r->following, line + 4);
    wait_for(TICKS_FROM_MS(45));
    ++report.recovery;
    if ((r->during & RI_ENABLE) || ((r->after ^ r->before) & ~RI_BANK) || r->resume - r->pause >= PAUSE_MAX)
        return BAD_REFRESH;
    if (!following || (int32_t)(r->following.hi - VERTICAL_LINE_MIN - r->edge_lo) < 0 ||
        (int32_t)(r->edge_hi - (r->following.lo - VERTICAL_LINE_MAX)) < 0)
        return BAD_EDGE;
    const struct vertical_clocks *const c = &r->clocks;
    if (c->start - r->deadline > 8 || c->start - c->start_pre > 1 || c->stop_post - c->stop > 1 ||
        c->inner_start - c->start > 2000 || c->inner_stop - c->inner_start == 0 ||
        c->stop - c->inner_stop > 2000 || c->stop - c->start >= 2000 ||
        c->remaining != bodies[kind].remaining || c->tag != bodies[kind].tag)
        return BAD_SAMPLE;
    return code_intact(kind) ? 0 : BAD_CODE;
}

static VERTICAL_LATE(sweep) unsigned vertical_sweep(void)
{
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        for (unsigned v = 0; v < MODES; ++v) {
            const unsigned passing = v ^ visit;
            const unsigned window = passing ? V_PASS : V_EMPTY;
            if (!select_windows(0, window, ORIGIN))
                return BAD_EDGE;
            for (unsigned l = 0; l < LINES; ++l) {
                const unsigned line = l ^ visit;
                for (unsigned a = 0; a < VERTICAL_STEPS; ++a) {
                    const unsigned age = visit ? VERTICAL_STEPS - 1 - a : a;
                    const int offset = (int)age * 8 - 32;
                    for (unsigned k = 0; k < MODES; ++k) {
                        const unsigned long_body = k ^ ((age + line + visit) & 1);
                        struct vertical_trial *const r = &report.vertical[visit][passing][line][age][long_body];
                        const unsigned failed = vertical_visit(r, lines[line], offset,
                                                               long_body ? CROSS : COUNT_ONLY, window);
                        if (failed)
                            return failed;
                        r->sequence = ++report.completed;
                    }
                }
            }
        }
    }
    return 0;
}

/* Use the projected edge cross-checked by the following observed line.
   Compare short calls only where both opening brackets overlap and are
   on the same side of the edge. Keep the intermediate curve ungraded. */
static VERTICAL_LATE(age) void vertical_age(const struct vertical_trial *r, int32_t age[2])
{
    const uint32_t lo = r->following.lo - VERTICAL_LINE_MAX;
    const uint32_t hi = r->following.hi - VERTICAL_LINE_MIN;
    age[0] = r->clocks.start - ((int32_t)(hi - r->edge_hi) < 0 ? hi : r->edge_hi);
    age[1] = r->clocks.start - ((int32_t)(lo - r->edge_lo) > 0 ? lo : r->edge_lo);
}

static VERTICAL_LATE(score) void vertical_score(struct accu_result *result)
{
    int32_t minimum_change = INT32_MAX;
    for (unsigned line = 0; line < LINES; ++line) {
        int32_t best = INT32_MIN;
        for (unsigned visit = 0; visit < VISITS; ++visit) {
            int32_t difference[2];
            bool matched = true;
            for (unsigned end = 0; end < 2; ++end) {
                const unsigned index = end ? VERTICAL_STEPS - 1 : 0;
                const struct vertical_trial *const closed = &report.vertical[visit][0][line][index][0];
                const struct vertical_trial *const pass = &report.vertical[visit][1][line][index][0];
                int32_t a[2], b[2];
                vertical_age(closed, a);
                vertical_age(pass, b);
                matched &= a[0] <= b[1] && b[0] <= a[1] &&
                           (end ? a[0] > 0 && b[0] > 0 : a[1] < 0 && b[1] < 0);
                difference[end] = (int32_t)((pass->clocks.stop - pass->clocks.start) -
                                            (closed->clocks.stop - closed->clocks.start));
            }
            if (matched && difference[0] - difference[1] > best)
                best = difference[0] - difference[1];
        }
        if (best == INT32_MIN) {
            accu_exact(result, BAD_EDGE, 0);
            return;
        }
        if (best < minimum_change)
            minimum_change = best;
    }
    /* A whole-Count endpoint can round a difference of differences
       by two Count. Require a larger fall in the passing penalty. */
    accu_timing(result, minimum_change, 4, INT32_MAX);
}
