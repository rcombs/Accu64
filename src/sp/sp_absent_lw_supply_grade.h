#ifndef ACCU_SP_ABSENT_LW_SUPPLY_GRADE_H
#define ACCU_SP_ABSENT_LW_SUPPLY_GRADE_H

static inline bool supply_values_match(const struct supply_row *r, struct supply_case c)
{
    const uint32_t demand = c.mapped ? SRT_DATA + 4 : RIP_LOCAL + 4;
    const uint32_t consumed = c.cut > 1u + c.gap ? rip_seed[2] : SUPPLY_SENTINEL;
    const uint32_t stored = c.store ? SRT_START_WORD : rip_seed[1];
    return r->entry == supply_entry(c.issuer) &&
           r->fetched == (c.cut ? rip_seed[2] : demand) && r->consumed == consumed &&
           r->late == stored && r->store == stored && r->prime == rip_seed[4];
}

/* The first post-LW close includes the data and instruction supply
 * interaction. Later cuts append ordinary issue slots and any interlock.
 * See docs/qualification/memory-map.md#lcs1-external-load-use-and-instruction-supply. */
static inline unsigned supply_cached_close(struct supply_case c, unsigned residue)
{
    static const uint8_t before_lw[2][3] MIX_DATA = {
        {60, 60, 59}, {103, 104, 103},
    };
    static const uint8_t after_lw[2][4][3] MIX_DATA = {
        {{88, 89, 88}, {100, 99, 98}, {93, 93, 92}, {105, 104, 103}},
        {{132, 132, 131}, {142, 144, 143}, {136, 137, 136}, {147, 149, 148}},
    };
    const bool cold = c.issuer == SUPPLY_COLD;
    if (!c.cut)
        return before_lw[cold][residue];
    const unsigned use = c.use && !c.gap && c.cut > 1;
    return after_lw[cold][2 * c.mapped + c.store][residue] + c.cut - 1 + use;
}

static inline unsigned supply_uncached_close(struct supply_case c, unsigned start)
{
    const bool sp = c.issuer == SUPPLY_SP;
    if (!c.cut)
        return start + (sp ? 492 : 531) + c.store * (sp ? 10 : 11);
    const unsigned store = c.store * (sp || c.mapped ? 12 : 9);
    const unsigned use = sp && c.mapped && c.use && !c.gap && c.cut > 1 ? 3 : 0;
    return start + (sp ? 549 : 594) + (sp ? 30 : 33) * (c.cut - 1) + 3 * c.mapped + store + use;
}

static inline bool supply_timing_matches(const struct supply_row *r, struct supply_case c)
{
    const unsigned residue = c.phase % 3;
    const unsigned half = r->stamps[1] - r->stamps[0] - 1;
    const unsigned close_half = r->stamps[4] - r->stamps[3] - 1;
    const bool cached = c.issuer == SUPPLY_HOT || c.issuer == SUPPLY_COLD;
    const unsigned entry = cached ? 9 : c.issuer == SUPPLY_SP ? 95 : 114;
    const unsigned start = cached ? entry : entry + (residue == 2) - (residue == 1);
    const unsigned close = cached ? supply_cached_close(c, residue) : supply_uncached_close(c, start);
    const unsigned ordered = close + 8;
    const unsigned load = ordered + 4;
    const unsigned returned = load + 36 - ((residue + load) % 3 == 1);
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
