/* Older uncached DMEM posts precede an allocating CPU demand. The
   victim and demand reuse SRW1's conflicting index and separate banks.
   R4300 Spec §§5.4, 5.7 and VR4300 UM Tables 11-1, 11-2 describe the
   buffer and external transfers, without giving the observed admission
   latency of this instruction sequence. */
enum { POST_CUT, POST_SHAM, POST_LW, POST_SW, POST_DEMANDS };
enum { POST_ALONE, POST_MI, POST_SP, POST_FOLLOWERS };
enum {
    POST_SLOT = SRW_STORE_SLOT + 24,
    POST_CLOSE = SRW_STORE_SLOT + SRW_DRAIN_GAP + 4,
    POST_DMEM = DMEM - 4,
};
static const uint8_t post_counts[] = {0, 2, 3, 4, 2, 3, 4};
enum { POST_COHORT = (1 + (POST_DEMANDS - 1) * POST_FOLLOWERS) * PHASES };
extern const uint32_t accu_srv_return[], accu_srp_audit[], accu_srp_audit_end[];

_Static_assert(POST_ROWS == sizeof post_counts * 3 * POST_COHORT &&
               POST_SLOT - 72 > 7 && POST_SLOT + 6 < POST_CLOSE &&
               SRP_AUDIT >= ACCU_SCRATCH_BASE && SRP_AUDIT % 32 == 0,
               "SRW1 posted-demand layout");

static void post_install(unsigned bytes, unsigned group, unsigned demand, unsigned follower)
{
    uint32_t image[SRV_CODE_BYTES / 4];
    memcpy(image, accu_srv_image, bytes);
    uint32_t *const open = image + SRV_OPEN_OFF / 4;
    uint32_t *const issue = open + POST_SLOT;
    uint32_t *const close = open + POST_CLOSE;
    uint32_t *const ret = image + (accu_srv_return - accu_srv_image);
    const int back = (int32_t)(SRP_AUDIT - (SRV_CODE + (ret - image) * 4 + 4)) / 4;
    *ret = 0x10000000 | (back & 0xffff);

    /* $a1 is the guarded DMEM span base. The post PCs stay fixed for
       each spacing. The final slots are used as the train grows. */
    open[7] = accu_srw_ops[1]; /* Zero $t8 for store and ALU shams. */
    const unsigned count = post_counts[group];
    const bool spaced = group >= 4;
    for (unsigned i = 0; i < count; ++i) {
        const int previous = count - 1 - i;
        const int distance = spaced ? 48 + 8 * previous : 1 + previous;
        issue[-distance] = accu_srw_ops[0] | (4 * i);
    }
    if (demand == POST_CUT) {
        /* Replace the fixed demand slot with the closing Count triplet
           in a separate matched visit. No observer runs before it. */
        memcpy(issue, close, 7 * sizeof *issue);
        for (unsigned i = 0; i < 7; ++i)
            close[i] = 0;
    } else {
        const uint32_t store = (accu_srw_ops[0] & ~0x03e00000u) | (6u << 21); /* sw v1,0(a2) */
        issue[0] = demand == POST_SW ? store : accu_srw_ops[demand == POST_LW ? 2 : 1];
        issue[1] = 0x0300c025u; /* or t8,t8,zero */
        if (follower == POST_SP)
            memcpy(image + (accu_srv_witness_address - accu_srv_image), accu_srf_sp_address, 8);
        issue[2] = accu_srw_ops[follower == POST_ALONE ? 3 : 4];
        issue[3] = accu_srw_ops[5];
    }
    accu_install_code((void *)SRV_CODE, image, bytes);
}

static unsigned post_inspect(const struct packet *p, const struct row *r, const struct post_witness *w,
                             uint32_t expected_prime)
{
    const struct victim_witness *const v = &w->victim;
    const bool allocate = r->first == POST_LW || r->first == POST_SW;
    const bool store = r->first == POST_SW;
    const bool hit = r->sink == HIT;
    const uint32_t load = r->first == POST_LW ? line_data[0] : 0;
    const uint32_t result = store ? SRW_PATTERN : line_data[0];
    unsigned flags = inspect_window(p, r);
    if (!victim_tag(v->data.tag_before, r->sink) || !victim_tag(v->data.tag_after, allocate ? HIT : r->sink))
        flags |= BAD_CACHE;
    const uint32_t follower = r->witness == POST_MI ? VERSION_WORD : r->witness == POST_SP ? p->sp_status :
                              r->first == POST_CUT || (p->version == 10 && r->witness == POST_ALONE) ?
                              MI_VERSION_ADDR : 0;
    if (r->words[0] != load || v->data.first_high != (load ? UINT32_MAX : 0) || r->words[1] != follower ||
        r->seeds[0] != PEER_SEED || r->seeds[1] != RAM_SEED || v->prime != expected_prime ||
        v->backing_before != SRV_MARKER || v->cached_before != (hit ? line_data[0] : victim_words[0]) ||
        w->backing != line_data[0] || w->cached != (hit || allocate ? result : 0))
        flags |= BAD_WORD;
    if (r->settled[0] != BEFORE_GUARD || r->settled[5] != AFTER_GUARD ||
        w->demand[0] != BEFORE_GUARD || w->demand[5] != AFTER_GUARD ||
        r->settled[1] != (r->sink == DIRTY && allocate ? victim_words[0] : SRV_MARKER) ||
        w->demand[1] != result)
        flags |= BAD_WORD;
    for (unsigned i = 1; i < 4; ++i)
        if (r->settled[i + 1] != victim_words[i] || w->demand[i + 1] != line_data[i])
            flags |= BAD_WORD;
    for (unsigned i = 0; i < 6; ++i) {
        const uint32_t expected = i > 0 && i <= r->write ? SRW_PATTERN : initial_word(i);
        if (w->dmem[i] != expected)
            flags |= BAD_WORD;
    }
    return flags;
}

static void post_capture(struct packet *p, struct row *r, struct post_witness *w, uint32_t expected_prime)
{
    volatile uint32_t *const dmem = word(DMEM) - 2;
    volatile uint32_t *const line = word(SRF_LINE | 0x20000000u);
    for (unsigned i = 0; i < 6; ++i)
        dmem[i] = initial_word(i);

    victim_run(p, r, &w->victim, POST_DMEM, r->sink == HIT || r->first >= POST_LW);
    w->backing = LIVE.post_backing;
    w->cached = LIVE.post_cached;
    for (unsigned i = 0; i < 6; ++i) {
        w->dmem[i] = dmem[i];
        w->demand[i] = (line - 1)[i];
    }
    if (r->first == POST_SW)
        line[0] = line_data[0];
    r->flags = post_inspect(p, r, w, expected_prime);
    p->flags |= r->flags;
}

static void post_visit(struct packet *p, unsigned state, unsigned group, unsigned demand,
                       unsigned follower, unsigned phase)
{
    const unsigned index = p->count++;
    struct row *const r = &p->post_rows[index];
    *r = (struct row){.sink = state, .gap = group >= 4, .first = demand, .write = post_counts[group],
                      .witness = follower, .phase = phase};
    post_capture(p, r, &p->post[index], VICTIM_PEER_WORD);
}

static void post_sweep(struct packet *p, unsigned bytes)
{
    const unsigned audit_bytes = 4 * (accu_srp_audit_end - accu_srp_audit);
    if (audit_bytes > SRV_CODE - SRP_AUDIT) {
        p->flags |= BAD_SETUP;
        return;
    }
    accu_install_code((void *)SRP_AUDIT, accu_srp_audit, audit_bytes);
    p->store = SRV_CODE + SRV_OPEN_OFF + 4 * POST_SLOT;
    p->early = p->store + 8;
    p->late = SRV_CODE + SRV_OPEN_OFF + 4 * POST_CLOSE;
    const bool reverse = p->profile == POST_REVERSE;
    for (unsigned s = 0; s < 3; ++s)
        for (unsigned g = 0; g < sizeof post_counts; ++g)
            for (unsigned d = 0; d < POST_DEMANDS; ++d) {
                const unsigned state = CLEAN + ordered(s, 3, reverse);
                const unsigned group = ordered(g, sizeof post_counts, reverse);
                const unsigned demand = ordered(d, POST_DEMANDS, reverse);
                const unsigned ports = demand == POST_CUT ? 1 : POST_FOLLOWERS;
                for (unsigned f = 0; f < ports; ++f) {
                    const unsigned follower = ordered(f, ports, reverse);
                    post_install(bytes, group, demand, follower);
                    for (unsigned i = 0; i < PHASES; ++i)
                        post_visit(p, state, group, demand, follower, ordered(i, PHASES, reverse));
                }
            }
}

static const struct row *post_row(const struct packet *p, unsigned state, unsigned group, unsigned demand,
                                  unsigned follower, unsigned phase)
{
    const unsigned arm = demand ? 1 + (demand - 1) * POST_FOLLOWERS + follower : 0;
    const unsigned cell = ((state - CLEAN) * sizeof post_counts + group) * POST_COHORT + arm * PHASES + phase;
    return &p->post_rows[ordered(cell, POST_ROWS, p->profile == POST_REVERSE)];
}

static int post_expected(const struct row *r)
{
    /* The two original-console orders agree on the complete spans.
       Post pressure follows the three-clock bus residue. LW includes
       its dependent use; the allocating SW recovers three clocks later. */
    static const uint8_t pressure[5][3] = {
        [2] = {15, 15, 15}, [3] = {25, 24, 24}, [4] = {34, 35, 33},
    };
    static const uint8_t posted_hold[5][2][3] = {
        [2] = {{15, 17, 16}, {12, 13, 14}},
        [3] = {{26, 26, 25}, {22, 22, 23}},
        [4] = {{35, 36, 34}, {31, 33, 32}},
    };
    if (r->first == POST_CUT)
        return POST_SLOT;

    const unsigned phase = r->phase % 3;
    const unsigned posts = r->gap ? 0 : r->write;
    const bool allocating = r->sink != HIT && r->first >= POST_LW;
    int delay = r->first == POST_LW;
    if (allocating)
        delay = read_penalty(FILL_FIRST, (phase + POST_SLOT) % 3) + (r->first == POST_LW ? 1 : 4) +
                pressure[posts][phase];
    if (!r->witness)
        return POST_CLOSE + delay;

    const unsigned port = r->witness == POST_MI ? MI : SP;
    if (posts && !allocating) {
        /* Once the uncached follower waits for the older train, the
           one-cycle dependent hit fits within that same drain. */
        const unsigned issue = (phase + POST_SLOT + 2) % 3;
        return POST_CLOSE + 1 + read_penalty(port, issue) + posted_hold[posts][r->witness - 1][phase];
    }
    if (allocating && r->sink == DIRTY)
        delay += (port == MI ? 27 : 24) - (r->first == POST_SW ? 3 : 0);
    const unsigned issue = (phase + POST_SLOT + 2 + delay) % 3;
    return POST_CLOSE + delay + read_penalty(port, issue) + 1;
}

static void post_compare(struct accu_result *result, struct packet *p, const struct row *first,
                         const struct row *second)
{
    const struct row *const pair[] = {first, second};
    if (!matched(pair, (const int[]){0, 0}, 2)) {
        p->flags |= BAD_MATCH;
        return;
    }
    const int expected = post_expected(first) - post_expected(second);
    accu_timing_check(result, clocks(first) - clocks(second), expected, expected);
}

static void post_score(struct accu_result *result, struct packet *p)
{
    for (unsigned i = 0; i < p->count; ++i) {
        const struct row *const r = &p->post_rows[i];
        const int expected = post_expected(r);
        accu_timing_check(result, clocks(r), expected, expected);
    }

    for (unsigned s = CLEAN; s <= HIT; ++s)
        for (unsigned g = 0; g < sizeof post_counts; ++g)
            for (unsigned phase = 0; phase < PHASES; ++phase) {
                const struct row *const cut = post_row(p, s, g, POST_CUT, POST_ALONE, phase);
                for (unsigned f = 0; f < POST_FOLLOWERS; ++f) {
                    const struct row *const sham = post_row(p, s, g, POST_SHAM, f, phase);
                    const struct row *const load = post_row(p, s, g, POST_LW, f, phase);
                    const struct row *const store = post_row(p, s, g, POST_SW, f, phase);
                    post_compare(result, p, sham, cut);
                    post_compare(result, p, load, sham);
                    post_compare(result, p, store, load);
                    if (s == DIRTY)
                        for (unsigned d = POST_LW; d <= POST_SW; ++d)
                            post_compare(result, p, post_row(p, s, g, d, f, phase),
                                         post_row(p, CLEAN, g, d, f, phase));
                    if (g > 0 && g < 4)
                        for (unsigned d = POST_SHAM; d <= POST_SW; ++d)
                            post_compare(result, p, post_row(p, s, g, d, f, phase),
                                         post_row(p, s, g + 3, d, f, phase));
                }
            }
    if (p->flags)
        accu_exact(result, p->flags, 0);
}
