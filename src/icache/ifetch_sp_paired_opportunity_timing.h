#ifndef ACCU64_IFETCH_SP_PAIRED_OPPORTUNITY_TIMING_H
#define ACCU64_IFETCH_SP_PAIRED_OPPORTUNITY_TIMING_H

static bool spr_quiet_first(const int32_t edge[2])
{
    return slm_inside(edge, 3908, 3921) || slm_inside(edge, 3928, 3944);
}

static int spr_expected(const struct slt_row *r, bool single)
{
    const struct slp_row *const v = &r->visit;
    if (!v->edges)
        return r->quiet;
    const bool quiet_first = spr_quiet_first(v->run.edge);
    if (v->edges == 1 && !single) {
        if (quiet_first)
            return r->quiet;
        if (slm_inside(v->run.edge, 3900, 3903) || slm_inside(v->run.edge, 3924, 3925))
            return r->quiet + 3;
        return -1;
    }
    if (!single && !quiet_first)
        return -1;

    const int32_t stride = 2 * slp_pair_clocks(SLP_DEPENDENT) * r->pair;
    const int32_t subject[] = {v->edge_last[0] - stride, v->edge_last[1] - stride};
    const bool displaced = r->arm == SLT_DISPLACED;
    if (slm_inside(subject, 1425, 1432) || slm_inside(subject, displaced ? 1448 : 1445, 1455))
        return r->quiet;
    /* The translated first edge can also expose a larger loss near the
       late seam. Require it to sit inside the earlier three-clock band. */
    if (slm_inside(subject, single ? 1434 : 1433, single && !displaced ? 1437 : 1438))
        return r->quiet + (displaced ? 0 : 3);
    return -1;
}

#endif
