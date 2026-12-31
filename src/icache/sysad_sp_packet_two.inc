/* Dense opening-age follow-up to GSW1. The CPU store targets one word
 * at a time. VR4300 UM §§12.2.3–5 and 12.6 distinguish a posted CPU
 * request from a later transfer that samples the stored word. */
enum { P2W_ID = 4112, P2W_MAGIC = 0x50325731, P2W_DENSE_LAST = 32 }; /* P2W1 */
enum { P2W_MAIN, P2W_HOLDOUT, P2W_FIRST, P2W_THIRD, P2W_ADJACENT, P2W_GEOMETRIES };

static const uint8_t p2w_early[] = {0, 16, 24, 32};
static const uint8_t p2w_late[] = {38, 39, 40, 48, 49, 50, 56};
static const uint16_t p2w_offsets[P2W_GEOMETRIES] = {152, 248, 24, 280, DMA_MAX};

static uint32_t p2w_address(unsigned offset)
{
    return KSEG1 | ((DMA_SOURCE + offset) & PHYS_MASK);
}

static void p2w_restore_source(void)
{
    gsw_restore_source();
    static const uint16_t extra[] = {24, 248};
    for (unsigned i = 0; i < sizeof extra / sizeof *extra; ++i)
        *words(p2w_address(extra[i])) = seed(0x204 + extra[i] / 4);
}

static void p2w_visit(struct gsw_packet *p, unsigned geometry, unsigned lead, bool posts, unsigned phase)
{
    const struct aow_fixture fixture = {p->origin, p2w_address(p2w_offsets[geometry]), SDP_RAM_WORD};
    struct gsw_row *const r = &p->rows[p->count++];
    p2w_restore_source();
    aow_acquire(&r->aow, &fixture, lead, AOW_PARKED, phase);
    struct sdp_sample *const s = &r->aow.sig.post.sample;
    s->form = posts;
    s->accepted = geometry;
    if ((s->end_status & (HALT | DMA_FLAGS)) == HALT)
        gsw_readback(r, fixture.address);
}

/* BEGIN P2W1 SCORE */
static bool p2w_copies_store(const struct sdp_sample *s)
{
    if (s->accepted <= P2W_HOLDOUT) {
        const unsigned residue = s->phase % 3;
        const unsigned edge = s->form ? 11u + (residue == 2) : 20u + (residue != 0);
        return s->lead < edge;
    }
    return s->accepted == P2W_THIRD && s->lead < gsw_release_edge(s);
}

static unsigned p2w_grade_row(const struct gsw_row *r)
{
    const struct sdp_sample *const s = &r->aow.sig.post.sample;
    const uint32_t target = p2w_address(p2w_offsets[s->accepted]);
    const enum sdp_publication map = !s->form ? SDP_SEEDS :
                                     s->lead >= gsw_release_edge(s) ? SDP_PAIR : SDP_LAST;
    return aow_grade_report(&r->aow, AOW_PARKED) | gsw_grade_words(r, target, p2w_copies_store(s)) |
           sdp_post_check(&r->aow.sig.post, &sdp_forms[SDP_DD], map);
}

static void p2w_score(struct accu_result *result, struct gsw_packet *p)
{
    if (!p->count || p->count != p->expected)
        p->flags |= BAD_SETUP;
    for (unsigned i = 0; i < p->count; ++i) {
        struct gsw_row *const r = &p->rows[i];
        struct sdp_sample *const s = &r->aow.sig.post.sample;
        if (!s->flags)
            s->flags = p2w_grade_row(r);
        p->flags |= s->flags;
    }
    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;
    for (unsigned i = 0; i < p->count; ++i)
        accu_timing_check(result, p->rows[i].aow.sig.post.sample.clocks, 5, 5);
}
/* END P2W1 SCORE */

static bool p2w_selected(unsigned geometry, unsigned lead, bool posts, bool compact)
{
    if (lead == SDP_NO_DMA || lead == SIP_LEAD)
        return !compact || geometry == P2W_MAIN || geometry == P2W_THIRD;
    if (compact) {
        if (geometry <= P2W_HOLDOUT)
            return lead == 0 || (posts ? lead >= 10 && lead <= 12 : lead >= 19 && lead <= 21);
        if (geometry == P2W_THIRD)
            return lead == 0 || (lead >= 38 && lead <= 40) || (lead >= 48 && lead <= 50);
        return lead == 0 || lead == 32;
    }
    if (geometry <= P2W_HOLDOUT)
        return lead <= P2W_DENSE_LAST || lead == 38 || lead == 40 || lead == 50;
    for (unsigned i = 0; i < sizeof p2w_early; ++i)
        if (lead == p2w_early[i])
            return true;
    for (unsigned i = 0; i < sizeof p2w_late; ++i)
        if (lead == p2w_late[i])
            return true;
    return false;
}

static void test_sp_packet_two(struct accu_result *result)
{
    const unsigned profile = accu_test_argument();
    const bool reverse = profile && !(profile & 1);
    const unsigned first = !profile || profile <= 2 ? P2W_MAIN : profile <= 4 ? P2W_HOLDOUT : P2W_FIRST;
    const unsigned count = !profile ? P2W_GEOMETRIES : profile <= 4 ? 1 : 3;
    const unsigned leads = 59; /* Quiet, 0–56, settled. */
    const unsigned bytes = 4 * (accu_sip_end - accu_sip_start);
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~0xff01u);
    struct gsw_packet *const p = &GSW_PACKET;
    memset(p, 0, offsetof(struct gsw_packet, rows));
    p->magic = P2W_MAGIC;
    p->version = 1;
    p->stride = sizeof p->rows[0];
    p->id = P2W_ID;
    p->profile = profile;
    p->elapsed = TICKS_READ();
    p->local = DMA_DEST;
    p->first_pc = pc(accu_sip_first);
    p->worker_words = accu_aow_worker_end - accu_aow_worker;
    p->sample_pc = 4 * (accu_aow_samples - accu_aow_worker);
    if (profile > 6 || bytes > ACCU_grant_release_code_BYTES ||
        4 * p->worker_words > (SIP_DMEM & 0xfff) - 4 ||
        !accu_guard_rcp_origin(&p->origin) || (*ri & ~RI_BANK) != RI_CONFIG ||
        accu_refresh_devices_busy() || !accu_probe_claim_sp_video(result)) {
        p->flags = BAD_SETUP;
        goto finish;
    }
    *words(sig_registers[SIG_VI]) = SIG_VI_SEED;
    if (!accu_probe_quiet_ntsc_video() || !aow_install_rsp(p->worker_words, AOW_PARKED)) {
        p->flags = BAD_SETUP;
        goto finish;
    }
    p->initial_status = sp[4];
    sig_seed();
    for (unsigned g = 0; g < count; ++g) {
        const unsigned geometry = first + ordered(g, count, reverse);
        for (unsigned i = 0; i < leads; ++i) {
            const unsigned index = ordered(i, leads, reverse);
            const unsigned lead = !index ? SDP_NO_DMA : index + 1 == leads ? SIP_LEAD : index - 1;
            for (unsigned f = 0; f < 2; ++f) {
                const bool posts = ordered(f, 2, reverse);
                if (!p2w_selected(geometry, lead, posts, !profile))
                    continue;
                if (p->expected + PHASES > GSW_ROWS) {
                    p->flags |= BAD_SETUP;
                    goto finish;
                }
                p->expected += PHASES;
                aow_install_cpu(lead != SDP_NO_DMA, SIG_SAME, posts, bytes);
                for (unsigned k = 0; k < PHASES; ++k) {
                    p2w_visit(p, geometry, lead, posts, ordered(k, PHASES, reverse));
                    if (p->rows[p->count - 1].aow.sig.post.sample.end_status & DMA_FLAGS)
                        goto finish;
                }
            }
        }
    }
finish:
    p->elapsed = TICKS_READ() - p->elapsed;
    if (result->kind != ACCU_FAULT)
        p2w_score(result, p);
    accu_probe_capture(P2W_ID, p, offsetof(struct gsw_packet, rows) + p->count * sizeof p->rows[0]);
}

static const struct accu_parameter_range p2w_ranges[] = {
    {1, 2, 1, "Packet-two +152 dense sweep, reciprocal orders"},
    {3, 4, 1, "Packet-two +248 dense holdout, reciprocal orders"},
    {5, 6, 1, "Packet-one, packet-three and same-page nonalias controls, reciprocal orders"},
};
static const struct accu_parameters p2w_parameters = {.ranges = p2w_ranges, .range_count = 3};
const struct accu_test_meta accu_meta_4112 = {.parameters = &p2w_parameters};
