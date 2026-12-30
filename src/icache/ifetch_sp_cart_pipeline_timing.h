#ifndef ACCU64_IFETCH_SP_CART_PIPELINE_TIMING_H
#define ACCU64_IFETCH_SP_CART_PIPELINE_TIMING_H

enum { CPD_QUIET = 1, CPD_SCORED = 2, CPD_REPEAT = 4, CPD_SLOPE = 8 };

static unsigned cpd_copy_handoff(const struct cpd_visit *v)
{
    return cpd_loads(v->arm) && cpd_stores(v->arm) && !v->gap ? 3 : 0;
}

static unsigned cpd_word_clocks(const struct cpd_visit *v)
{
    /* CWH1's 30-clock IMEM instruction service, PI tuple and isolated
       store step. Only the loop inserts fetches between six-slot trips. */
    return CPD_TRIP * 30 + (v->layout == CPD_LOOP ? 30 * v->gap : 0) +
           (cpd_loads(v->arm) ? 213 : 0) + (cpd_stores(v->arm) ? 3 : 0) +
           cpd_copy_handoff(v);
}

static unsigned cpd_return_clocks(const struct cpd_sample *s)
{
    const unsigned open_half = s->open[1] - s->open[0] - 1;
    const unsigned close_half = s->close[1] - s->close[0] - 1;
    return 2 * (s->close[0] - s->open[2]) + close_half - open_half;
}

static unsigned cpd_expected_return(const struct cpd_visit *v, unsigned phase)
{
    static const uint8_t bias[] = {0, 2, 1};
    if (v->cut == CPD_WHOLE) {
        /* Entry, common tail and cached landing. The extra gap fetches
           and the adjacent PI handoff only occur between words. */
        const unsigned last = (v->layout == CPD_LOOP ? 30 * v->gap : 0) + cpd_copy_handoff(v);
        return 182 + bias[phase % 3] + v->words * cpd_word_clocks(v) - last;
    }

    /* The direct cut omits the two exit branch slots. Its prefix is
       one trip through the first store, plus intervening fetches;
       continuing through the second LW adds one fetch and PI return. */
    const bool first_fetch = v->cut == CPD_FETCH || (v->cut == CPD_LOAD && !v->gap);
    const int pads = v->layout == CPD_LOOP && !first_fetch ? v->gap :
                     v->layout == CPD_STRAIGHT && first_fetch ? -(int)v->gap : 0;
    unsigned clocks = 122 + bias[phase % 3] + 393 + 30 * pads;
    if (v->cut == CPD_AFTER)
        clocks += 30 + 213;
    if (cpd_stores(v->arm)) {
        /* The first Count in the slot after SW retains the additional
           clock at that tap. Later cuts retain the three-clock fetch
           shift and, beyond an adjacent LW, the three-clock handoff. */
        clocks += first_fetch ? 4 : 3;
        if (v->cut == CPD_AFTER)
            clocks += cpd_copy_handoff(v);
    }
    return clocks;
}

static void cpd_grade_duration(struct cpd_row *row, bool qualified_cart)
{
    const struct cpd_visit *const v = &row->visit;
    const struct cpd_sample *const s = &row->s;
    if (row->flags || (cpd_loads(v->arm) && !qualified_cart) ||
        v->age != CPD_QUIET_AGE || v->words == SCS_WORDS)
        return;

    const unsigned phase = row->actual_phase;
    const unsigned clocks = cpd_expected_return(v, phase);
    const unsigned half = phase & 1;
    const unsigned end_half = (clocks + half) & 1;
    /* Use the predicted end in this eligibility check so a slow result
       cannot avoid its score by running into the next BANK interval. */
    if (s->open[0] - s->edge[1] < CPD_BANK_MARGIN ||
        s->open[2] - s->edge[0] + (clocks + half + 9) / 2 >= CPD_PERIOD - CPD_BANK_MARGIN)
        return;

    static const uint8_t entry[] = {44, 46, 45, 45, 45, 45};
    row->coverage |= CPD_SCORED;
    if (s->entry - s->open[2] != entry[phase] ||
        s->terminal - s->open[2] != (clocks - 3 + half) / 2 ||
        cpd_return_clocks(s) != clocks ||
        s->drain[0] - s->close[0] != (end_half + 7) / 2 ||
        s->drain[1] - s->close[0] != (end_half + 9) / 2)
        row->flags |= CBI_BAD_TIMING;
}

static void cpd_grade_difference(struct cpd_row *a, struct cpd_row *b, unsigned expected, unsigned kind)
{
    if (!(a->coverage & b->coverage & CPD_SCORED))
        return;
    b->coverage |= kind;
    if (cpd_return_clocks(&b->s) - cpd_return_clocks(&a->s) != expected)
        b->flags |= CBI_BAD_TIMING;
}

#endif
