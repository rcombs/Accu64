enum {
    SPR_FORWARD = 0x176, SPR_REVERSE, SPR_SHORT_FORWARD, SPR_SHORT_REVERSE,
    SPR_LONG_FORWARD, SPR_LONG_REVERSE, SPR_SINGLE_FORWARD, SPR_SINGLE_REVERSE,
    SPR_SUBJECT_PAIR = 8, SPR_PREFIX_PAIR = 2, SPR_SLOT = 15,
    SPR_ARMS = SLT_FORMS - SLP_DEPENDENT,
};

/* Request a closed sweep of the normalized subject coordinate. The
   independently measured bounds determine which exposure was reached. */
static const unsigned spr_subjects[] = {
    1414, 1423, 1426, 1428, 1431, 1433, 1434, 1435,
    1436, 1437, 1438, 1440, 1443, 1447, 1451, 1457,
};
enum {
    SPR_STEPS = sizeof spr_subjects / sizeof *spr_subjects,
    SPR_SUBJECT_ROWS = 2 * SPR_STEPS * SPR_ARMS,
    SPR_PREFIX_ROWS = 2 * SPR_STEPS,
    SPR_QUIET_ROWS = 2 * SPR_ARMS,
    SPR_ROWS = SPR_SUBJECT_ROWS + SPR_PREFIX_ROWS + SPR_QUIET_ROWS,
};

struct spr_row {
    struct slt_row body;
    struct dsr_clock_marker before, after;
};

struct spr_packet {
    struct spa_header header;
    uint32_t complete, expected, stride, restored, saved;
    uint32_t original_image[SLT_IMAGE_WORDS + 2], original_data[SLP_DATA_WORDS];
    struct spa_clock clock;
    struct spr_row rows[SPR_ROWS];
};

#define SPR_PACKET (*(struct spr_packet *)ACCU_SCRATCH(probe_packet))
#define SPR_FIT (*(struct local_fit *)(&SPR_PACKET + 1))

_Static_assert(offsetof(struct spr_packet, rows) == offsetof(struct slt_packet, rows) &&
               sizeof SPR_PACKET <= 0x40000 &&
               sizeof SPR_PACKET + sizeof SPR_FIT <= ACCU_probe_packet_BYTES,
               "Paired opportunities fit the SLT1 mailbox and shared scratch");

static struct local_bound spr_project(const struct local_bound *samples, unsigned count,
                                       const struct ros_rates *rates, unsigned line)
{
    struct local_bound bound = {.lo = INT32_MIN, .hi = INT32_MAX, .line = line};
    for (unsigned i = 0; i < count; ++i)
        local_intersect(&bound, &samples[i], rates, line);
    return bound;
}

/* Each phase occurs once in six half CPU clocks. Consider nine lines
   of each parity to cover a full turn of the stock residue. */
static bool spr_appointments(struct spa_launch plans[2], const struct spa_clock *g,
                              const struct local_bound samples[3], const struct ros_rates *rates,
                              int64_t rate, unsigned phase, unsigned half_age)
{
    const uint32_t earliest = TICKS_READ() + TICKS_FROM_US(850);
    unsigned line = spa_line(g, earliest, rate);
    unsigned error[2] = {4, 4};
    for (unsigned n = 0; n < 18; ++n, ++line) {
        const struct local_bound edge = spr_project(samples, 3, rates, line);
        if (edge.lo == INT32_MIN || edge.hi == INT32_MAX || edge.lo > edge.hi)
            return false;
        const int64_t center = INT64_C(4) * line * g->period + edge.lo + (edge.hi - edge.lo + 2) / 2;
        const uint32_t opening = (center - half_age) / 2;
        const unsigned residue = 2 * ((g->base + opening / 2 - g->origin) % 3) + (opening & 1u);
        const int correction = (int)((phase + 9 - residue) % 6) - 3;
        const uint32_t aligned = opening + correction;
        const uint32_t target = g->base + aligned / 2;
        const unsigned miss = correction < 0 ? -correction : correction;
        const unsigned parity = line & 1u;
        if ((int32_t)(target - earliest) >= 0 && miss < error[parity]) {
            plans[parity] = (struct spa_launch){target, line, aligned & 1u, edge.lo, edge.hi};
            error[parity] = miss;
        }
    }
    return error[0] < 4 && error[1] < 4;
}

static unsigned spr_coordinates(struct slt_row *r, unsigned cell, bool single, unsigned period)
{
    struct slp_row *const v = &r->visit;
    const bool subject = cell < SPR_SUBJECT_ROWS;
    const bool prefix = !subject && !single && cell < SPR_SUBJECT_ROWS + SPR_PREFIX_ROWS;
    const unsigned index = subject ? cell / SPR_ARMS : cell - SPR_SUBJECT_ROWS;
    v->edges = subject ? (single ? 1 : 2) : prefix;
    v->trips = 2 * SLT_PAIRS;
    v->form = SLP_DEPENDENT;
    v->run.phase = 5;
    v->run.automatic = !(index & 1u);
    v->reset_expected = -1;
    r->pair = subject && !single ? SPR_SUBJECT_PAIR : v->edges ? SPR_PREFIX_PAIR : 0;
    r->arm = SLP_DEPENDENT + (prefix ? 0 : cell % SPR_ARMS);
    r->slot = SPR_SLOT;
    r->shape = SLT_SUFFIX;
    v->cut = r->pair * SLT_PAIR_WORDS + r->slot;

    unsigned half_age = 3540;
    if (v->edges) {
        const unsigned stride = 2 * slp_pair_clocks(SLP_DEPENDENT);
        half_age = spr_subjects[index / 2] + stride * (single ? SPR_PREFIX_PAIR : SPR_SUBJECT_PAIR);
        if (!single)
            half_age -= period;
    }
    v->age = half_age / 2;
    return half_age;
}

static bool spr_sample(struct spr_row *r, struct local_bound *out, const struct spa_clock *g,
                        unsigned cell, int64_t rate, unsigned n)
{
    struct slp_row *const v = &r->body.visit;
    struct dsr_clock_marker *const marks[] = {
        &v->run.witness[0], &r->before, &v->run.witness[1],
        &v->run.witness[2], &r->after, &v->run.witness[3],
    };
    static const int offsets[] = {-7, 0, 7, -2, 1, 3};
    const int center = g->horizontal < REFRESH_NTSC_TOTAL ? -11 :
                       g->horizontal > REFRESH_NTSC_TOTAL ? -2 : -8;
    struct dsr_clock_marker *const m = marks[n];
    if (!local_mark_at(m, (cell + n) % SCR_PHASES, center + offsets[n], g->origin, g->period, g->ri))
        return false;
    const unsigned line = spa_line(g, m->pre[RCS_PRE_COUNT - 1].hi, rate) + 1;
    return local_bound(out, m, g->base, g->period, line, false);
}

static bool spr_fit(struct ros_rates *rates, const struct local_bound *samples, unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        const struct local_bound *const a = &samples[i];
        for (unsigned j = 0; j < count; ++j) {
            const struct local_bound *const b = &samples[j];
            if (a->lo != INT32_MIN && b->hi != INT32_MAX &&
                !ros_limit(rates, a->lo, a->line, b->hi, b->line, false))
                return false;
        }
    }
    return true;
}

static void spr_bound_edge(int32_t edge[2], unsigned line, const struct spa_visit *v,
                            const struct spa_clock *g, const struct local_bound samples[6],
                            const struct ros_rates *rates)
{
    const struct local_bound bound = spr_project(samples, 6, rates, line);
    const int32_t shift = 4 * (int32_t)(line * g->period - (v->s.open[2] - g->base)) - 2 * v->half;
    edge[0] = bound.lo == INT32_MIN ? bound.lo : bound.lo + shift;
    edge[1] = bound.hi == INT32_MAX ? bound.hi : bound.hi + shift;
}

static bool spr_finite(const int32_t edge[2])
{
    return edge[0] != INT32_MIN && edge[1] != INT32_MAX && edge[0] <= edge[1];
}

static bool spr_visit(struct spr_row *row, const struct spa_clock *g,
                       const uint32_t image[SLT_IMAGE_WORDS], unsigned cell,
                       int64_t rate, unsigned half_age, bool single)
{
    struct slt_row *const r = &row->body;
    struct slp_row *const v = &r->visit;
    struct spa_visit *const run = &v->run;
    struct local_bound samples[6];
    struct spa_launch plans[2];
    /* Training identifies the line ordinal and a coarse rate. Fit a
       fresh local intercept and slope from enabled reads in each visit.
       A long extrapolation across recovery does not fix the intercept. */
    struct ros_rates rates = {
        .low = {local_delta(g->rates.low, 32, false) - 1, 32, false},
        .high = {local_delta(g->rates.high, 32, true) + 1, 32, false},
    };
    for (unsigned n = 0; n < 3; ++n)
        if (!spr_sample(row, &samples[n], g, cell, rate, n))
            return false;
    /* Use the last pre-sample to aim the guard at a rise. Its actual
       rising ordinal selects the program's first-edge polarity. */
    const unsigned first_falls = single && v->edges;
    const unsigned before_fall = !!(run->witness[1].pre[RCS_PRE_COUNT - 1].ri & RI_BANK);
    const unsigned rising_parity = (samples[2].line ^ before_fall) & 1u;
    if (!spr_fit(&rates, samples, 3) ||
        !spr_appointments(plans, g, samples, &rates, rate, run->phase, half_age)) {
        run->flags |= SCR_BAD_PHASE;
        return false;
    }

    /* Start polling shortly before an independently located rise.
       The shared guard samples that rise and still enforces the same
       quiet-write window and pause budget in both modes. */
    const uint32_t earliest = (int32_t)(plans[1].target - plans[0].target) < 0 ?
                               plans[1].target : plans[0].target;
    unsigned guard_line = spa_line(g, earliest - TICKS_FROM_US(500), rate);
    guard_line += (guard_line ^ rising_parity) & 1u;
    const struct local_bound predicted = spr_project(samples, 3, &rates, guard_line);
    const uint32_t guard_time = g->base + guard_line * g->period +
                                predicted.lo / 4 - TICKS_FROM_US(12);
    const struct spa_bank_choice choice = {&plans[1], rate, first_falls};
    if (!slp_visit_launch(v, g, &plans[0], guard_time, &choice))
        return false;
    v->parity = run->line & 1;
    r->started = run->s.edge[0];
    r->checksum = run->s.edge[1];
    slt_verify(r, image);
    slp_check_status(v);
    if (!run->automatic)
        while (TICKS_READ() - run->resume_hi < TICKS_FROM_MS(45)) {}
    for (unsigned n = 3; n < 6; ++n)
        if (!spr_sample(row, &samples[n], g, cell, rate, n))
            return false;
    if (!spr_fit(&rates, samples, 6))
        return false;

    v->rises = run->guard_line = spa_line(g, run->guard.upper, rate);
    const struct local_bound guard = spr_project(samples, 6, &rates, v->rises);
    const uint32_t nominal = g->base + v->rises * g->period;
    if (guard.lo > 4 * (int32_t)(run->guard.upper - nominal) + 8 ||
        guard.hi < 4 * (int32_t)(run->guard.lower - nominal) - 8 ||
        v->rises - guard_line > 2 || v->rises >= run->line ||
        ((run->line - v->rises) & 1u) != first_falls) {
        run->flags |= SLP_BAD_POLARITY;
        return false;
    }

    spr_bound_edge(run->edge, run->line, run, g, samples, &rates);
    spr_bound_edge(v->edge_last, run->line + (v->edges == 2), run, g, samples, &rates);
    v->period[0] = 4 * g->period + local_delta(rates.low, 1, false);
    v->period[1] = 4 * g->period + local_delta(rates.high, 1, true);
    if (!spr_finite(run->edge) || !spr_finite(v->edge_last) ||
        run->edge[0] <= 0 || run->edge[1] + 8 >= v->period[0] ||
        run->edge[0] + (int32_t)(v->edges ? v->edges : 1) * v->period[0] <= 2 * (int32_t)run->clocks + 8 ||
        (v->edges && v->edge_last[1] + 8 >= 2 * (int32_t)run->clocks) ||
        (!v->edges && run->edge[0] <= 2 * (int32_t)run->clocks + 8)) {
        run->flags |= LOCAL_BAD_FIT;
        return false;
    }
    /* With restoration running, the raw BANK bit after the train is
       an additional check on its final projected edge. */
    if (run->automatic && v->edges &&
        !!(run->s.ri[1] & RI_BANK) == (first_falls ^ (v->edges == 2))) {
        run->flags |= SLP_BAD_POLARITY;
        return false;
    }
    return true;
}

static void spr_restore(void)
{
    struct spr_packet *const p = &SPR_PACKET;
    spa_resume();
    if (p->saved)
        p->restored = slt_restore_memories(p->original_image, p->original_data);
    spa_cleanup();
}

#include "ifetch_sp_paired_opportunity_timing.h"

static void spr_capture(struct accu_result *result)
{
    struct spr_packet *const p = &SPR_PACKET;
    if (!p->restored || p->complete != p->expected)
        p->header.flags |= SCR_BAD_RESTORE;
    spa_finish(&p->header, result);
    if (!p->header.flags && result->kind != ACCU_FAULT) {
        for (unsigned i = 0; i < p->complete; ++i) {
            struct slt_row *const r = &p->rows[i].body;
            r->quiet = slt_quiet(r);
            r->visit.expected = spr_expected(r, p->header.profile >= SPR_SINGLE_FORWARD);
            slm_grade(result, r);
        }
    }
    accu_probe_capture(PROBE_ID, p, offsetof(struct spr_packet, rows) + p->complete * sizeof p->rows[0]);
}

static void spr_run(struct accu_result *result, unsigned profile)
{
    if (!spa_selected(profile)) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    struct spr_packet *const p = &SPR_PACKET;
    const bool single = profile >= SPR_SINGLE_FORWARD;
    unsigned total = REFRESH_NTSC_TOTAL;
    if (profile == SPR_SHORT_FORWARD || profile == SPR_SHORT_REVERSE)
        total -= 2;
    if (profile == SPR_LONG_FORWARD || profile == SPR_LONG_REVERSE)
        total += 2;
    accu_probe_clear_buffers(p, sizeof *p);
    p->header = (struct spa_header){.magic = SLT_MAGIC, .version = 3, .profile = profile};
    p->expected = SPR_SUBJECT_ROWS + SPR_QUIET_ROWS + (single ? 0 : SPR_PREFIX_ROWS);
    p->stride = sizeof p->rows[0];
    if (!spa_prepare(result, &p->header, spr_capture))
        return;
    accu_on_cleanup(spr_restore);
    slt_save_memories(p->original_image, p->original_data);
    p->saved = true;

    struct spa_clock *const g = &p->clock;
    struct refresh_vi_horizontal saved;
    if (!spa_train_waveform(g, &SPR_FIT, &saved, total)) {
        p->header.flags |= g->flags;
        refresh_vi_restore_horizontal(&saved);
        return;
    }
    const int64_t rate = spa_rate(g);
    const unsigned period = (rate + (1 << (SPA_RATE_SHIFT - 1))) >> SPA_RATE_SHIFT;
    for (unsigned i = 0; i < p->expected; ++i) {
        const unsigned cell = profile & 1u ? p->expected - 1 - i : i;
        struct spr_row *const row = &p->rows[p->complete++];
        struct slt_row *const r = &row->body;
        struct slp_row *const v = &r->visit;
        uint32_t image[SLT_IMAGE_WORDS] = {0};
        const unsigned half_age = spr_coordinates(r, cell, single, period);
        slt_stage(r, image);
        if (!spr_visit(row, g, image, cell, rate, half_age, single) && !v->run.flags)
            v->run.flags = LOCAL_BAD_MARKER;
        p->header.flags |= v->run.flags;
    }
    refresh_vi_restore_horizontal(&saved);
}
