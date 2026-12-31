#ifndef ACCU_SP_ABSENT_FETCH_HANDOFF_GRADE_H
#define ACCU_SP_ABSENT_FETCH_HANDOFF_GRADE_H

static inline bool fetch_common_bank_age(const struct fetch_row quartet[FETCH_ARMS])
{
    unsigned latest = 0, earliest = UINT32_MAX;
    for (unsigned i = 0; i < FETCH_ARMS; ++i) {
        const struct fetch_row *const r = &quartet[i];
        const unsigned lo = r->stamps[0] - r->bank[1], hi = r->stamps[0] - r->bank[0];
        if (lo > latest)
            latest = lo;
        if (hi < earliest)
            earliest = hi;
    }
    return latest <= earliest;
}

/* Complementary Count halves recover the CPU clocks for all five taps.
 * Both SP banks and paths admit the same tuple. Each extra SP fetch costs
 * 30 CPU clocks, while the warmed cached path takes one clock per word.
 * See docs/qualification/memory-map.md#sfh1-continuing-sp-fetch. */
static inline bool fetch_check_count(uint32_t elapsed, unsigned half, unsigned expected)
{
    /* A single MFC0 gives the lower end of a two-CPU-clock aperture. */
    const int64_t observed = 2 * (int64_t)elapsed - half;
    return accu_timing_in_range(observed, expected - 1, expected);
}

static inline bool fetch_timing_matches(const struct fetch_row *r)
{
    const unsigned residue = r->phase % 3;
    const unsigned half = r->stamps[1] - r->stamps[0] - 1;
    const unsigned close_half = r->stamps[4] - r->stamps[3] - 1;
    const bool cached = r->issuer == FETCH_CACHED;
    const unsigned sp_entry = residue == 1 ? 94 : residue == 2 ? 96 : 95;
    const unsigned write = r->arm == FETCH_NO_WRITE ? 0 : r->arm == FETCH_DMEM_WORD ? 3 : 9;
    const unsigned body_open = cached ? 9 : sp_entry;
    const unsigned body_close = cached ? 17 + r->gap : sp_entry + 240 + 30 * r->gap + write;
    const unsigned close = body_close + 3;
    const unsigned ordered = close + 8;
    const unsigned load = ordered + 4;
    const unsigned returned = load + 31 + ((residue + load) % 3 == 0);
    const uint32_t open = r->stamps[0];
    bool pass = fetch_check_count(r->body[0] - open, half, body_open);
    pass &= fetch_check_count(r->body[1] - open, half, body_close);
    const int64_t observed_close = 2 * (int64_t)(r->stamps[3] - open) + close_half - half;
    pass &= accu_timing_in_range(observed_close, close, close);
    pass &= fetch_check_count(r->ordered - open, half, ordered);
    pass &= fetch_check_count(r->load - open, half, load);
    pass &= fetch_check_count(r->returned - open, half, returned);
    return pass;
}

#endif
