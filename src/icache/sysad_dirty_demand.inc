/* The existing SRW1 no-post demand and zero-gap follower keep their
   instruction positions and closing cut. Longer gaps move only the
   follower and, if necessary, the close so no timer splits the path. */
enum {
    LW_MI = 1, LW_SP = 2, SW_MI = 4, SW_SP = 8,
    BOTH_MI = LW_MI | SW_MI, BOTH_SP = LW_SP | SW_SP, BOTH = BOTH_MI | BOTH_SP,
};
struct dirty_cut {
    uint8_t gap, pairs;
};

/* Keep all four anchors and take consecutive single-clock cuts for
   each pair around the first zero residual and the first later close. */
static const struct dirty_cut dirty_cuts[][14] = {
    {
        {0, BOTH}, {1, BOTH}, {3, BOTH},
        {19, SW_SP}, {20, SW_SP}, {21, SW_SP}, {22, LW_SP | SW_MI | SW_SP},
        {23, LW_SP | SW_MI}, {24, LW_SP | SW_MI}, {25, LW_MI | LW_SP | SW_MI},
        {26, LW_MI}, {27, LW_MI}, {28, LW_MI}, {48, BOTH},
    }, {
        {0, BOTH}, {1, BOTH}, {3, BOTH},
        {12, SW_SP}, {13, SW_SP}, {14, SW_SP}, {15, LW_SP | SW_MI | SW_SP},
        {16, LW_SP | SW_MI}, {17, LW_SP | SW_MI}, {18, LW_MI | LW_SP | SW_MI},
        {19, LW_MI}, {20, LW_MI}, {21, LW_MI}, {48, BOTH},
    },
};
extern const uint32_t accu_srq_record[], accu_srq_witness_address[], accu_srq_prime_address[], accu_srq_return[];
extern const uint32_t accu_srd_allocate[], accu_srd_use[];

_Static_assert(SRQ_DEMAND == POST_SLOT &&
               SRV_CODE + DIRTY_CODE_BYTES == ACCU_SCRATCH_BASE + ACCU_refresh_field_code_OFFSET +
                                           ACCU_refresh_field_code_BYTES,
               "SRW1 dirty-demand layout");

static bool dirty_selected(unsigned pairs, unsigned demand, unsigned follower)
{
    if (demand == POST_CUT)
        return follower == POST_ALONE;
    if (demand == POST_LW)
        pairs &= LW_MI | LW_SP;
    if (demand == POST_SW)
        pairs &= SW_MI | SW_SP;
    if (follower == POST_ALONE)
        return pairs != 0;
    return (pairs & (follower == POST_MI ? BOTH_MI : BOTH_SP)) != 0;
}

static unsigned dirty_close_slot(unsigned gap)
{
    const unsigned after_use = POST_SLOT + 4 + gap;
    return after_use > POST_CLOSE ? after_use : POST_CLOSE;
}

static void dirty_install(unsigned bytes, unsigned gap, unsigned demand, unsigned follower, bool own_row)
{
    uint32_t image[DIRTY_CODE_BYTES / 4];
    memcpy(image, accu_srq_image, bytes);
    uint32_t *const issue = image + (accu_srq_demand - accu_srq_image);
    uint32_t *const record = image + (accu_srq_record - accu_srq_image);
    uint32_t *const ret = image + (accu_srq_return - accu_srq_image);
    const int audit = (int32_t)(SRP_AUDIT - (SRV_CODE + 4 * (ret - image + 1))) / 4;
    *ret = 0x10000000u | (audit & 0xffffu);
    if (own_row)
        memcpy(image + (accu_srq_prime_address - accu_srq_image), accu_srv_own_prime, 8);
    if (follower == POST_SP)
        memcpy(image + (accu_srq_witness_address - accu_srq_image), accu_srf_sp_address, 8);

    unsigned close = POST_SLOT;
    if (demand != POST_CUT) {
        issue[0] = demand == POST_SW ? *accu_srd_allocate : accu_srw_ops[demand == POST_LW ? 2 : 1];
        issue[1] = *accu_srd_use;
        issue[2 + gap] = accu_srw_ops[follower == POST_ALONE ? 3 : 4];
        issue[3 + gap] = accu_srw_ops[5];
        close = dirty_close_slot(gap);
    }
    if (close < SRQ_CLOSE) {
        uint32_t *const stamp = issue + (close - POST_SLOT);
        memcpy(stamp, accu_srq_close, 7 * sizeof *stamp);
        /* Jump to the same audit after all three close readings. */
        stamp[7] = 0x10000000u | ((record - (stamp + 8)) & 0xffffu);
        stamp[8] = 0;
    }
    accu_install_code((void *)SRV_CODE, image, bytes);
}

static unsigned dirty_row_count(unsigned profile)
{
    const struct dirty_cut *const cuts = dirty_cuts[profile >= DIRTY_OWN_FORWARD];
    unsigned count = 0;
    for (unsigned g = 0; g < sizeof dirty_cuts[0] / sizeof *cuts; ++g)
        for (unsigned d = 0; d < POST_DEMANDS; ++d)
            for (unsigned f = 0; f < POST_FOLLOWERS; ++f)
                if (dirty_selected(cuts[g].pairs, d, f))
                    count += PHASES;
    return 2 * count;
}

static void dirty_sweep(struct packet *p, unsigned bytes)
{
    const bool own_row = p->profile >= DIRTY_OWN_FORWARD;
    const bool reverse = !(p->profile & 1);
    const struct dirty_cut *const cuts = dirty_cuts[own_row];
    const unsigned cut_count = sizeof dirty_cuts[0] / sizeof *cuts;
    const unsigned audit_bytes = 4 * (accu_srp_audit_end - accu_srp_audit);
    if (p->expected > DIRTY_ROWS || audit_bytes > SRV_CODE - SRP_AUDIT) {
        p->flags |= BAD_SETUP;
        return;
    }
    accu_install_code((void *)SRP_AUDIT, accu_srp_audit, audit_bytes);
    p->early = p->store + 8;
    p->late = SRV_CODE + SRV_OPEN_OFF + 4 * POST_CLOSE;
    for (unsigned s = 0; s < 2; ++s)
        for (unsigned g = 0; g < cut_count; ++g) {
            const struct dirty_cut cut = cuts[ordered(g, cut_count, reverse)];
            for (unsigned d = 0; d < POST_DEMANDS; ++d) {
                const unsigned state = CLEAN + ordered(s, 2, reverse);
                const unsigned demand = ordered(d, POST_DEMANDS, reverse);
                for (unsigned f = 0; f < POST_FOLLOWERS; ++f) {
                    const unsigned follower = ordered(f, POST_FOLLOWERS, reverse);
                    if (!dirty_selected(cut.pairs, demand, follower))
                        continue;
                    dirty_install(bytes, cut.gap, demand, follower, own_row);
                    for (unsigned i = 0; i < PHASES; ++i) {
                        const unsigned cell = p->count++;
                        struct row *const r = &p->dirty_rows[cell];
                        *r = (struct row){.sink = state, .gap = cut.gap, .first = demand,
                            .witness = follower, .phase = ordered(i, PHASES, reverse)};
                        post_capture(p, r, &p->dirty_post[cell], own_row ? AFTER_GUARD : VICTIM_PEER_WORD);
                    }
                }
            }
        }
}

static int dirty_register_hold(unsigned port, unsigned demand, bool own_row)
{
    return (own_row ? 19 : 27) - (port == SP ? 3 : 0) - (demand == POST_SW ? 3 : 0);
}

static int dirty_expected(const struct row *r, bool own_row)
{
    if (r->first == POST_CUT)
        return POST_SLOT;

    /* The parent cut gives the isolated demand cost. The dirty victim
       holds the follower through an absolute release slot, then the port
       takes its normal service time at the resulting three-clock phase. */
    int delay = post_expected(&(struct row){.sink = r->sink, .phase = r->phase, .first = r->first}) - POST_CLOSE;
    const int close = dirty_close_slot(r->gap);
    if (r->witness == POST_ALONE)
        return close + delay;

    const unsigned port = r->witness == POST_MI ? MI : SP;
    if (r->sink == DIRTY && r->first >= POST_LW) {
        const int hold = dirty_register_hold(port, r->first, own_row);
        if (hold > (int)r->gap)
            delay += hold - r->gap;
    }
    const unsigned issue = (r->phase + POST_SLOT + 2 + r->gap + delay) % 3;
    return close + delay + read_penalty(port, issue) + 1;
}

static void dirty_score(struct accu_result *result, struct packet *p)
{
    const bool own_row = p->profile >= DIRTY_OWN_FORWARD;
    for (unsigned start = 0; start < p->count;) {
        const struct row *cells[POST_DEMANDS][POST_FOLLOWERS][PHASES] = {0};
        const struct row *const first = &p->dirty_rows[start];
        unsigned end = start;
        for (; end < p->count; ++end) {
            const struct row *const r = &p->dirty_rows[end];
            if (r->sink != first->sink || r->gap != first->gap)
                break;
            const int expected = dirty_expected(r, own_row);
            accu_timing_check(result, clocks(r), expected, expected);
            cells[r->first][r->witness][r->phase] = r;
        }
        const int slot = POST_SLOT + 2 + first->gap;
        for (unsigned i = start; i < end; ++i) {
            const struct row *const r = &p->dirty_rows[i];
            if (r->first < POST_LW || r->witness == POST_ALONE)
                continue;
            const struct row *const cut = cells[POST_CUT][POST_ALONE][r->phase];
            const struct row *const alone = cells[r->first][POST_ALONE][r->phase];
            const int delay = clocks(alone) - (int)dirty_close_slot(r->gap);
            const int ready = slot + delay;
            const unsigned sham_phase = ((int)r->phase + delay % PHASES + PHASES) % PHASES;
            const struct row *const empty = cells[POST_SHAM][POST_ALONE][sham_phase];
            const struct row *const sham = cells[POST_SHAM][r->witness][sham_phase];
            const struct row *const match[] = {cut, alone, r, empty, sham};
            if (!matched(match, (const int[]){ready, ready, ready, slot, slot}, 5)) {
                p->flags |= BAD_MATCH;
                continue;
            }
            const int expected = dirty_expected(r, own_row) - dirty_expected(alone, own_row) -
                                 (dirty_expected(sham, own_row) - dirty_expected(empty, own_row));
            accu_timing_check(result, clocks(r) - clocks(alone) - (clocks(sham) - clocks(empty)), expected, expected);
        }
        start = end;
    }
    if (p->flags)
        accu_exact(result, p->flags, 0);
}
