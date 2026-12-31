#ifndef ACCU_SP_ABSENT_RI_PREFIX_GRADE_H
#define ACCU_SP_ABSENT_RI_PREFIX_GRADE_H

static inline bool rip_values_match(const struct rip_row *r, struct rip_case c)
{
    const unsigned lead_word[] = {1, 1, 1, 0, 2};
    const bool lead_ram = c.lead >= RIP_SAME_WORD, tail_ram = c.tail >= RIP_RAM_FIRST;
    uint32_t expected[2][3] = {
        {rip_seed[1], rip_seed[2], rip_seed[3]},
        {rip_seed[1], rip_seed[2], rip_seed[3]},
    };
    if (rip_store_executes(c, 0))
        expected[lead_ram][lead_word[c.lead]] = SRT_START_WORD;
    const uint32_t read = c.cut > 1 ? expected[1][1] : SRT_DATA + 4;
    if (rip_store_executes(c, 1))
        expected[tail_ram][0] = SRT_TAIL_FIRST;
    if (rip_store_executes(c, 2))
        expected[tail_ram][0] = SRT_TAIL_LAST;
    for (unsigned space = 0; space < 2; ++space)
        for (unsigned i = 0; i < 3; ++i)
            if (r->words[space][i] != expected[space][i])
                return false;
    const uint32_t alu = c.consumer && c.cut > 1 + c.consumer ? read : rip_leads[c.lead];
    return r->readback == read && r->alu == alu && r->late == expected[1][0] && r->prime == rip_seed[4];
}

/* Compare each prefix before restoring the aggregate timing result. The
 * primer and lead-in are common. A lead store has a distinct immediate
 * excess, and each tail store's first cut exposes one extra CPU clock.
 * See docs/qualification/memory-map.md#rip1-store-placement-and-load-use. */
static inline bool rip_timing_matches(const struct rip_row *r, struct rip_case c)
{
    const unsigned residue = c.phase % 3;
    const unsigned half = r->stamps[1] - r->stamps[0] - 1;
    const unsigned close_half = r->stamps[4] - r->stamps[3] - 1;
    const unsigned start = residue == 1 ? 94 : residue == 2 ? 96 : 95;
    const unsigned load_cost = c.cut > 1 ? 30 : 0;
    const unsigned lead = rip_store_executes(c, 0) ?
        (c.lead == RIP_LOCAL_LEAD ? 0 : 6) + (c.cut == 1 ? 4 : 6) : 0;
    const unsigned slot = rip_first_slot(c);
    const unsigned store_cost = c.tail >= RIP_RAM_FIRST ? 9 : 3;
    const unsigned first = rip_store_executes(c, 1) ? store_cost + (c.cut == slot + 1) : 0;
    const unsigned second = rip_store_executes(c, 2) ? store_cost + (c.cut == slot + 2) : 0;
    const unsigned use = c.consumer == RIP_IMMEDIATE && c.cut > 2 ? 3 : 0;
    const unsigned close = start + 252 + 30 * c.cut + load_cost + lead + first + second + use;
    const unsigned ordered = close + 8;
    const unsigned load = ordered + 4;
    const unsigned returned = load + 36;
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
