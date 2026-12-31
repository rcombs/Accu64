/* The two Count triplets identify both halves of the opening and close. */
static int mrr_clocks(const struct mrr_row *r)
{
    return (int)(2 * (r->stamp[3] - r->stamp[0]) + half(r->stamp + 3) - half(r->stamp));
}

static bool mrr_matched(const struct mrr_row *a, const struct mrr_row *b)
{
    if (!a || !b || a->bank[2] != b->bank[2])
        return false;
    const int a_lo = (int)(2 * (a->stamp[0] - a->bank[1]) + half(a->stamp)) - 1;
    const int b_lo = (int)(2 * (b->stamp[0] - b->bank[1]) + half(b->stamp)) - 1;
    const int a_hi = (int)(2 * (a->stamp[0] - a->bank[0]) + half(a->stamp));
    const int b_hi = (int)(2 * (b->stamp[0] - b->bank[0]) + half(b->stamp));
    return a_lo <= b_hi && b_lo <= a_hi;
}

/* The hardware train matches the isolated SRW1 cost for each demand
   after projecting its issue phase through the preceding replies. */
static unsigned mrr_train_extra(unsigned gap, unsigned length, unsigned phase)
{
    unsigned extra = 0;
    for (unsigned i = 0; i < length; ++i)
        extra += mi_penalty((phase + MRR_FIRST_SLOT + i * (gap + 1) + extra) % 3);
    return extra;
}

static int mrr_endpoint_delta(unsigned gap, unsigned length, unsigned phase)
{
    const unsigned first = mrr_train_extra(gap, length - 1, phase);
    const unsigned offer = (phase + MRR_FIRST_SLOT + (length - 1) * (gap + 1) + first) % 3;
    return read_penalty(SP, offer) - mi_penalty(offer);
}

static int mrr_consumer_delta(unsigned gap, unsigned phase)
{
    /* The adjacent pair's immediate second-word use adds one clock.
       Consuming the first word for address formation can also move
       the second demand into the next phase. */
    return gap == 0 ? 1 : 1 + (phase % 3 == 2);
}

static void mrr_score(struct accu_result *result, struct mrr_packet *p)
{
    const struct mrr_row *visits[MRR_GAPS][MRR_MAX_READS + 1][2][PHASES] = {0};
    for (unsigned i = 0; i < p->count; ++i) {
        const struct mrr_row *const r = &p->rows[i];
        visits[r->gap][r->length][r->arm][r->phase] = r;
    }
    for (unsigned i = 0; i < p->count; ++i) {
        const struct mrr_row *const r = &p->rows[i];
        const bool train = p->mode == MRR_TRAIN;
        const unsigned gap = r->gap, length = r->length, phase = r->phase;
        if (train && !r->arm) {
            const int expected = SRW_ALU_CLOCKS + mrr_train_extra(gap, length, phase);
            accu_timing_check(result, mrr_clocks(r), expected, expected);
        }
        if (train ? !length : !r->arm)
            continue;
        const bool prefix = train && !r->arm;
        const struct mrr_row *const control = visits[gap][length - prefix][0][phase];
        if (!mrr_matched(control, r)) {
            p->flags |= BAD_MATCH;
            continue;
        }
        const int expected = prefix ? (int)mrr_train_extra(gap, length, phase) -
                                      (int)mrr_train_extra(gap, length - 1, phase) :
                             p->mode == MRR_ENDPOINT ? mrr_endpoint_delta(gap, length, phase) :
                             mrr_consumer_delta(gap, phase);
        accu_timing_check(result, mrr_clocks(r) - mrr_clocks(control), expected, expected);
    }
    if (p->flags)
        accu_exact(result, p->flags, 0);
}
static unsigned mrr_inspect(const struct mrr_packet *p, const struct mrr_row *r)
{
    unsigned flags = srw_aperture(p->origin, r->phase, r->stamp, r->bank) ? 0 : BAD_OPEN;
    if (r->bad_tags)
        flags |= BAD_CACHE;
    if (r->seeds[0] != PEER_SEED || r->seeds[1] != RAM_SEED)
        flags |= BAD_WORD;
    for (unsigned i = 0; i < MRR_MAX_READS; ++i) {
        const uint32_t target = p->mode == MRR_ENDPOINT && r->arm && i + 1 == r->length
                                ? p->sp_status : VERSION_WORD;
        if (r->words[i] != (i < r->length ? target : 0))
            flags |= BAD_WORD;
    }
    return flags;
}
