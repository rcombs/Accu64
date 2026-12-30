/* Follow the SRW1 dirty demand at its original PC. The delay-slot
   Count tap can stall with the destination's first instruction.
   Measure the issue clock in a separate successor-PC cut. */
enum { FETCH_SHAM_EARLY = 1, FETCH_SHAM_LATE, FETCH_CLEAN_EARLY, FETCH_CLEAN_LATE, FETCH_DIRTY };
enum { FETCH_GROUPS = FETCH_DIRTY + FETCH_DENSE + 1 };

extern const uint32_t accu_sri_record[], accu_sri_witness_address[], accu_sri_prime_address[], accu_sri_return[];
extern const uint32_t accu_sri_target[], accu_sri_resume[], accu_sri_launch[];

_Static_assert(FETCH_ROWS == (1 + (FETCH_GROUPS - 1) * FETCH_FOLLOWERS) * PHASES &&
               SRI_CODE + SRI_OPEN_OFF == SRV_CODE + SRV_OPEN_OFF &&
               SRI_AUDIT >= ACCU_SCRATCH_BASE &&
               SRI_CODE + SRI_CODE_BYTES == SRW_CODE + ACCU_refresh_field_code_BYTES &&
               SRI_I_LINE % 32 == 0 && SRI_I_LINE + SRI_I_BYTES <= ACCU_SCRATCH_BASE + ACCU_SCRATCH_BYTES &&
               (SRI_I_LINE & 0x7ff800) == (PEER & 0x7ff800) &&
               ((SRI_I_LINE ^ SRF_LINE) & 0x700000) && ((SRI_I_LINE ^ SRV_VICTIM) & 0x700000) &&
               (SRI_I_LINE & 0x3fff) + SRI_I_BYTES <= (SRI_AUDIT & 0x3fff),
               "SRW1 fetch placement, bank roles and capture capacity");

static uint32_t fetch_jump(unsigned target)
{
    return 0x08000000u | ((target >> 2) & 0x03ffffffu);
}

static void fetch_install(unsigned bytes, unsigned gap, unsigned demand, unsigned follower, bool own_row)
{
    uint32_t image[SRI_CODE_BYTES / 4];
    memcpy(image, accu_sri_image, bytes);
    uint32_t *const issue = image + (accu_sri_demand - accu_sri_image);
    uint32_t *const record = image + (accu_sri_record - accu_sri_image);
    uint32_t *const ret = image + (accu_sri_return - accu_sri_image);
    const int audit = (int32_t)(SRI_AUDIT - (SRI_CODE + 4 * (ret - image + 1))) / 4;
    *ret = 0x10000000u | (audit & 0xffffu);
    if (own_row)
        memcpy(image + (accu_sri_prime_address - accu_sri_image), accu_srv_own_prime, 8);
    if (follower == POST_SP)
        memcpy(image + (accu_sri_witness_address - accu_sri_image), accu_srf_sp_address, 8);

    /* VR4300 UM §§4.6.5 and 11.3.1. The demand and its use precede
       every successor. A separate cut closes at the successor PC
       to give its issue phase without tapping the active path. */
    unsigned close = POST_SLOT;
    if (demand != POST_CUT) {
        issue[0] = demand == POST_SW ? *accu_srd_allocate : accu_srw_ops[demand == POST_LW ? 2 : 1];
        issue[1] = *accu_srd_use;
        uint32_t *const successor = issue + 2 + gap;
        close = POST_SLOT + 2 + gap;
        if (follower >= FETCH_HOT) {
            successor[0] = fetch_jump(SRI_I_ENTRY);
            successor[1] = *accu_sri_launch;
        } else if (follower != POST_ALONE) {
            successor[0] = accu_srw_ops[4];
            successor[1] = accu_srw_ops[5];
            close += 2;
        }
    }
    if (follower < FETCH_HOT && close < SRQ_CLOSE) {
        uint32_t *const stamp = issue + (close - POST_SLOT);
        memcpy(stamp, accu_sri_close, 7 * sizeof *stamp);
        stamp[7] = 0x10000000u | ((record - (stamp + 8)) & 0xffffu);
        stamp[8] = 0;
    }
    accu_install_code((void *)SRI_CODE, image, bytes);
}

static bool fetch_i_tag(uint32_t tag, bool resident)
{
    const uint32_t expect = ((SRI_I_LINE & 0x1ffff000u) >> 4) | 0x80;
    return resident ? (tag & 0x0fffff80u) == expect : !(tag & 0x80);
}

static void fetch_visit(struct packet *p, unsigned state, unsigned gap, unsigned demand,
                        unsigned follower, unsigned phase, bool own_row)
{
    const unsigned cell = p->count++;
    struct row *const r = &p->fetch_rows[cell];
    struct fetch_witness *const w = &p->fetch[cell];
    *r = (struct row){.sink = state, .gap = gap, .first = demand, .witness = follower, .phase = phase};
    post_capture(p, r, &w->post, own_row ? AFTER_GUARD : VICTIM_PEER_WORD);
    memcpy(w->ibefore, LIVE.ibefore, sizeof w->ibefore);
    memcpy(w->iafter, LIVE.iafter, sizeof w->iafter);
    w->redirect_tap = LIVE.redirect_tap;
    if (!fetch_i_tag(w->ibefore[0], follower != FETCH_COLD) ||
        !fetch_i_tag(w->ibefore[1], true) || !fetch_i_tag(w->iafter[0], true) ||
        !fetch_i_tag(w->iafter[1], true))
        r->flags |= BAD_CACHE;
    p->flags |= r->flags;
}

static void fetch_sweep(struct packet *p, unsigned bytes)
{
    const unsigned audit_bytes = 4 * (accu_srp_audit_end - accu_srp_audit);
    if (audit_bytes > SRI_CODE - SRI_AUDIT) {
        p->flags |= BAD_SETUP;
        return;
    }
    accu_install_code((void *)SRI_AUDIT, accu_srp_audit, audit_bytes);
    uint32_t target[SRI_I_BYTES / 4];
    memcpy(target, accu_sri_target, sizeof target);
    target[accu_sri_resume - accu_sri_target] =
        fetch_jump(SRI_CODE + 4 * (accu_sri_record - accu_sri_image));
    accu_install_code((void *)SRI_I_LINE, target, sizeof target);
    p->early = p->store + 8;
    p->late = SRI_I_ENTRY;

    const unsigned profile = p->profile - FETCH_SW_PEER_FORWARD;
    const bool reverse = profile & 1, own_row = profile & 2;
    const unsigned allocating = profile & 4 ? POST_LW : POST_SW;
    for (unsigned g = 0; g < FETCH_GROUPS; ++g) {
        const unsigned group = ordered(g, FETCH_GROUPS, reverse);
        const unsigned state = group == FETCH_CLEAN_EARLY || group == FETCH_CLEAN_LATE ? CLEAN : DIRTY;
        const unsigned demand = group == 0 ? POST_CUT : group < FETCH_CLEAN_EARLY ? POST_SHAM : allocating;
        const unsigned gap = group == FETCH_SHAM_LATE || group == FETCH_CLEAN_LATE || group == FETCH_GROUPS - 1 ?
                             SRW_QUIET_GAP : group < FETCH_DIRTY ? 0 : group - FETCH_DIRTY;
        const unsigned followers = demand == POST_CUT ? 1 : FETCH_FOLLOWERS;
        for (unsigned f = 0; f < followers; ++f) {
            const unsigned follower = ordered(f, followers, reverse);
            fetch_install(bytes, gap, demand, follower, own_row);
            for (unsigned i = 0; i < PHASES; ++i)
                fetch_visit(p, state, gap, demand, follower, ordered(i, PHASES, reverse), own_row);
        }
    }
}

static const struct row *fetch_row(const struct packet *p, unsigned group, unsigned follower, unsigned phase)
{
    const unsigned cell = (group ? 1 + (group - 1) * FETCH_FOLLOWERS + follower : 0) * PHASES + phase;
    return &p->fetch_rows[ordered(cell, FETCH_ROWS, (p->profile - FETCH_SW_PEER_FORWARD) & 1)];
}

static int fetch_service(unsigned follower, unsigned phase)
{
    switch (follower) {
    case POST_ALONE:
        return 0;
    case FETCH_HOT:
        return 2;
    case FETCH_COLD:
        return phase == 0 ? 46 : 45;
    default:
        return 3 + read_penalty(follower == POST_MI ? MI : SP, phase);
    }
}

static int fetch_expected(const struct row *r, bool own_row)
{
    if (r->first == POST_CUT)
        return POST_SLOT;
    const int delay = post_expected(&(struct row){.sink = r->sink, .phase = r->phase, .first = r->first}) - POST_CLOSE;
    const int ready = POST_SLOT + 2 + r->gap + delay;
    int release = ready;
    if (r->sink == DIRTY && r->first >= POST_LW) {
        int hold = 0;
        if (r->witness == FETCH_COLD)
            hold = dirty_register_hold(MI, r->first, own_row) - 4;
        else if (r->witness == POST_MI || r->witness == POST_SP)
            hold = dirty_register_hold(r->witness == POST_MI ? MI : SP, r->first, own_row);
        if (hold > (int)r->gap)
            release += hold - r->gap;
    }
    return release + fetch_service(r->witness, (r->phase + release) % 3);
}

static void fetch_score(struct accu_result *result, struct packet *p)
{
    const bool own_row = (p->profile - FETCH_SW_PEER_FORWARD) & 2;
    for (unsigned i = 0; i < p->count; ++i) {
        const struct row *const r = &p->fetch_rows[i];
        const int expected = fetch_expected(r, own_row);
        accu_timing_check(result, clocks(r), expected, expected);
        if (r->witness >= FETCH_HOT) {
            const int prior = 1 - half(r->stamp + 3);
            accu_timing_check(result, r->stamp[3] - p->fetch[i].redirect_tap, prior, prior);
        }
    }

    for (unsigned group = FETCH_CLEAN_EARLY; group < FETCH_GROUPS; ++group)
        for (unsigned phase = 0; phase < PHASES; ++phase) {
            const struct row *const cut = fetch_row(p, 0, POST_ALONE, phase);
            const struct row *const alone = fetch_row(p, group, POST_ALONE, phase);
            const int ready = clocks(alone);
            const int issue_phase = (phase + ready) % PHASES;
            const int want_phase = (phase + fetch_expected(alone, own_row)) % PHASES;
            accu_timing_check(result, issue_phase, want_phase, want_phase);

            /* Use the nearer sham launch in the same BANK aperture,
               then choose the opening residue that gives this issue phase. */
            const bool late = ready >= POST_SLOT + 2 + SRW_QUIET_GAP / 2;
            const unsigned sham_group = late ? FETCH_SHAM_LATE : FETCH_SHAM_EARLY;
            const int sham_slot = POST_SLOT + 2 + (late ? SRW_QUIET_GAP : 0);
            const unsigned sham_phase = (issue_phase + PHASES - sham_slot % PHASES) % PHASES;
            const struct row *const empty = fetch_row(p, sham_group, POST_ALONE, sham_phase);
            const struct row *const hot = fetch_row(p, group, FETCH_HOT, phase);
            const struct row *const sham_hot = fetch_row(p, sham_group, FETCH_HOT, sham_phase);
            for (unsigned follower = POST_MI; follower < FETCH_FOLLOWERS; ++follower) {
                if (follower == FETCH_HOT)
                    continue;
                const struct row *const arm = fetch_row(p, group, follower, phase);
                const struct row *const sham = fetch_row(p, sham_group, follower, sham_phase);
                const bool cold = follower == FETCH_COLD;
                const struct row *const control = cold ? hot : alone;
                const struct row *const sham_control = cold ? sham_hot : empty;
                const struct row *const match[] = {cut, alone, arm, control, empty, sham, sham_control};
                if (!matched(match, (const int[]){ready, ready, ready, ready, sham_slot, sham_slot, sham_slot}, 7)) {
                    p->flags |= BAD_MATCH;
                    continue;
                }
                const int baseline = fetch_service(follower, want_phase % 3) -
                                     (cold ? fetch_service(FETCH_HOT, want_phase % 3) : 0);
                const int isolated = clocks(sham) - clocks(sham_control);
                const int excess = fetch_expected(arm, own_row) - fetch_expected(control, own_row) - baseline;
                accu_timing_check(result, isolated, baseline, baseline);
                accu_timing_check(result, clocks(arm) - clocks(control) - isolated, excess, excess);
            }
        }
    if (p->flags)
        accu_exact(result, p->flags, 0);
}
