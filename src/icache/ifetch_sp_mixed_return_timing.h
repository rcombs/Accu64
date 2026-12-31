#ifndef ACCU64_IFETCH_SP_MIXED_RETURN_TIMING_H
#define ACCU64_IFETCH_SP_MIXED_RETURN_TIMING_H

static bool slm_inside(const int32_t edge[2], int32_t start, int32_t end)
{
    return edge[0] >= start && edge[1] <= end;
}

static int slm_expected(struct slt_row *r, const struct spa_clock *g)
{
    struct slp_row *const v = &r->visit;
    const int quiet = slt_expected(r, g);
    if (quiet >= 0 || g->horizontal != REFRESH_NTSC_TOTAL)
        return quiet;

    /* In the mixed prefix the first opportunity is already behind
       the subject. Translate the subject by its quiet pair stride.
       Keep the two independent edge bounds, including duty parity. */
    const int32_t offset = 2 * slp_pair_clocks(SLP_DEPENDENT) * r->pair;
    const int32_t subject[] = {v->edge_last[0] - offset, v->edge_last[1] - offset};
    const bool falling = (v->run.line + v->edges - 1 - v->rises) & 1;

    if (v->edges == 1 && subject[1] < 1000 && slm_inside(v->run.edge, 3908, 3921))
        return r->quiet;
    if (v->edges == 1 && v->run.automatic) {
        /* At the translated subject a register-only suffix retains
           the same penalty as the early cut. The displaced load puts
           its dependent use beyond this interval. */
        if (r->slot == 15 && r->shape == SLT_SUFFIX && slm_inside(subject, 1436, 1440) &&
            (r->arm != SLT_DISPLACED || !falling))
            return r->quiet + (r->arm == SLT_DISPLACED ? 0 : 3);
        if (r->shape == SLT_CHAIN && subject[1] <= 1433)
            return r->quiet;
        return -1;
    }

    if (v->edges != 2)
        return -1;
    if (r->shape == SLT_CHAIN && v->run.automatic && v->run.edge[1] <= 3916 && subject[1] <= 1430)
        return r->quiet;
    if (!slm_inside(v->run.edge, 3915, 3921))
        return -1;

    /* The prefix control locates a no-loss first-edge interval.
       The later dependent cut keeps the elapsed penalty when the
       quiet suffix separates the Count read from the subject. */
    if (r->slot == 17 && r->shape == SLT_SUFFIX && r->arm == SLP_DEPENDENT &&
        v->run.automatic && slm_inside(subject, 1433, 1438))
        return r->quiet + 3;
    if (v->run.automatic && r->slot == 15 && r->shape == SLT_SUFFIX &&
        slm_inside(subject, 1433, 1438))
        return r->quiet + (r->arm == SLT_DISPLACED ? 0 : 3);
    if (v->run.automatic && r->slot == 14) {
        if (r->shape == SLT_CHAIN && r->arm != SLP_INDEPENDENT && slm_inside(subject, 1431, 1434))
            return r->quiet;
        if (r->shape == SLT_SUFFIX && r->arm == SLT_DISPLACED && slm_inside(subject, 1431, 1438))
            return r->quiet;
    }
    return -1;
}

static void slm_grade(struct accu_result *result, const struct slt_row *r)
{
    const struct spa_visit *const v = &r->visit.run;
    const int expected = r->visit.expected;
    if (expected < 0)
        return;
    accu_timing_check(result, v->clocks, expected, expected);

    /* The snap at tail slot 4 precedes the warm return by 93 clocks.
       From a quiet continuation, the first tail tap precedes it by
       another four full IMEM fetches. Convert with the opening half
       rather than rounding a difference of unlike Count halves. */
    const int terminal = (expected - 93 + (int)v->half) / 2;
    accu_timing_check(result, v->terminal - v->s.open[2], terminal, terminal);
    if (r->shape >= SLT_SUFFIX) {
        const int suffix = (expected - 213 + (int)v->half) / 2;
        accu_timing_check(result, v->s.early - v->s.open[2], suffix, suffix);
    }
}

#endif
