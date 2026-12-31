#ifndef ACCU_SP_ABSENT_STORE_TRAIN_GRADE_H
#define ACCU_SP_ABSENT_STORE_TRAIN_GRADE_H

/* Every included later store adds three CPU clocks to settled closure.
 * Its immediate closure exposes one further clock. */
static inline unsigned train_later_store(unsigned cut, unsigned slot)
{
    return cut > slot ? 3 + (cut == slot + 1) : 0;
}

/* See the reciprocal hardware apertures in
 * docs/qualification/memory-map.md#stl1-store-train-during-sp-fetch. */
static inline bool train_timing_matches(const struct train_row *r, struct train_case c)
{
    const unsigned residue = c.phase % 3;
    const unsigned half = r->stamps[1] - r->stamps[0] - 1;
    const unsigned close_half = r->stamps[4] - r->stamps[3] - 1;
    const unsigned start = residue == 1 ? 94 : residue == 2 ? 96 : 95;
    const unsigned split = c.schedule != TRAIN_ADJACENT;
    const unsigned source = c.source != 0 ? 3 : 0;
    const unsigned use = c.schedule == TRAIN_DEPENDENT && c.cut > 2 ? source : 0;
    const unsigned seed = c.stores >= 1 ? 6 : 0;
    const unsigned first = c.stores >= 2 ? train_later_store(c.cut, 2 + split) : 0;
    const unsigned second = c.stores >= 3 ? train_later_store(c.cut, 3 + split) : 0;
    const unsigned close = start + 150 + 30 * c.cut + source + use + seed + first + second;
    const unsigned ordered = close + 8;
    const unsigned load = ordered + 4;
    const unsigned returned = load + 31 + ((residue + load) % 3 == 0);

    const uint32_t open = r->stamps[0];
    bool pass = fetch_check_count(r->body[0] - open, half, start);
    pass &= fetch_check_count(r->body[1] - open, half, close - 3);
    const int64_t observed_close = 2 * (int64_t)(r->stamps[3] - open) + close_half - half;
    pass &= accu_timing_in_range(observed_close, close, close);
    pass &= fetch_check_count(r->ordered - open, half, ordered);
    pass &= fetch_check_count(r->load - open, half, load);
    pass &= fetch_check_count(r->returned - open, half, returned);
    return pass;
}

#endif
