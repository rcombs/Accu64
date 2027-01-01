/* GRT1's fixed A and RAM stores with the dependent read moved through
 * warmed NOPs. The close stays fixed. VR4300 UM §§12.6–7 distinguishes
 * the write and read protocols; this measures their whole CPU cut. */
enum {
    SRT_ID = 4114, SRT_MAGIC = 0x53525431, /* SRT1 */
    SRT_MAX_SPACING = 70, SRT_CLOSE_SLOT = SRT_MAX_SPACING + 4,
    SRT_PRIME_SLOT = 84, SRT_ROWS = (SRT_MAX_SPACING + 1) * 4 * PHASES,
};
enum srt_receiver { SRT_MI, SRT_VI, SRT_RECEIVERS };

struct srt_case {
    struct sbb_geometry dma;
    uint8_t lead;
    enum sig_peer peer;
    bool post;
};

static const struct srt_case srt_cases[] = {
    {{DMA_SOURCE, 320}, 6, SIG_SAME, true},
    {{DMA_SOURCE, 320}, 24, SIG_SAME, true},
    {{DMA_SOURCE, 320}, 48, SIG_SAME, true},
    {{DMA_SOURCE, 352}, 48, SIG_SAME, true},
    {{DMA_SOURCE, 320}, 24, SIG_CONFLICT, true},
    {{DMA_SOURCE, 320}, 24, SIG_SAME, false},
    {{DMA_SOURCE, 352}, 6, SIG_SAME, true},
};
enum { SRT_CASES = sizeof srt_cases / sizeof *srt_cases };

struct srt_row {
    struct sig_row sig;
    uint32_t spacing;
};

struct srt_packet {
    uint32_t magic, version, stride, id, profile, origin, count, expected, flags, elapsed;
    uint32_t local, first_pc, pending_before, pending_after, halted;
    struct srt_row rows[SRT_ROWS];
};
#define SRT_PACKET (*(struct srt_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof SRT_PACKET + 64 <= ACCU_probe_packet_BYTES &&
               sizeof(struct srt_row) == 152 && offsetof(struct srt_packet, rows) == 60 &&
               SRT_CLOSE_SLOT + 9 <= SRT_PRIME_SLOT && SRT_PRIME_SLOT < SIP_SLOTS,
               "SRT1 capture and disjoint timed and primer slots");

static void srt_install(bool dma, bool post, unsigned receiver, unsigned spacing, unsigned bytes)
{
    uint32_t image[ACCU_grant_release_code_BYTES / 4];
    sig_init_image(image, dma, bytes);
    sig_patch_prelude(image, SRT_PRIME_SLOT, NULL, 0, true);
    image[accu_sdp_last_data - accu_sip_start] = accu_grt_ops[0];
    uint32_t *const slots = image + (accu_sip_first - accu_sip_start);
    if (post)
        slots[0] = accu_sdp_ops[2];
    slots[1] = accu_sdp_ops[4];
    slots[2 + spacing] = accu_grt_ops[2 + receiver];
    slots[3 + spacing] = accu_sip_ops[9];
    install_cut(image, slots + SRT_CLOSE_SLOT, bytes);
}

static void srt_visit(struct srt_packet *p, unsigned geometry, unsigned lead, unsigned receiver,
                      unsigned spacing, unsigned phase)
{
    const struct srt_case *const c = &srt_cases[geometry];
    const struct sig_fixture fixture = {p->origin, p->halted, c->dma.source & PHYS_MASK, c->dma.bytes};
    struct srt_row *const r = &p->rows[p->count++];
    words(sig_ram_targets[1])[0] = sig_guard(1, 4);
    sbb_prepare(&c->dma);
    sig_acquire(&r->sig, &fixture, lead, receiver, phase, c->peer);
    struct sdp_sample *const s = &r->sig.post.sample;
    s->accepted = geometry;
    r->spacing = spacing;
    if (!(s->end_status & DMA_FLAGS)) {
        sig_readback_peers(&r->sig, c->peer);
        if (!sbb_dma_matches(&c->dma, lead != SDP_NO_DMA))
            s->flags |= BAD_DMA;
    }
}

/* BEGIN SRT1 SCORE */
/* The two terms are measured with the load/use at the end of the cut
   and with the pre-load padding removed from the steady-state rate.
   Restore the post-use padding to score the original closing taps. */
static const uint8_t srt_free_read[SRT_RECEIVERS][3] = {{17, 17, 16}, {27, 28, 27}};
static const uint8_t srt_quiet_plateau[][SRT_RECEIVERS][3] = {
    {{41, 41, 40}, {48, 49, 48}},
    {{48, 49, 48}, {56, 56, 55}},
    {{32, 31, 31}, {39, 38, 39}},
};
static const uint8_t srt_live_plateau[SRT_CASES][SRT_RECEIVERS][3] = {
    {{62, 61, 61}, {72, 71, 72}},
    {{72, 71, 72}, {83, 82, 82}},
    {{65, 64, 64}, {72, 71, 72}},
    {{71, 70, 70}, {78, 77, 78}},
    {{74, 73, 73}, {81, 80, 81}},
    {{72, 71, 72}, {83, 82, 82}},
    {{62, 61, 61}, {72, 71, 72}},
};

static unsigned srt_clock(const struct srt_row *r)
{
    const struct sdp_sample *const s = &r->sig.post.sample;
    const struct srt_case *const c = &srt_cases[s->accepted];
    const unsigned residue = s->phase % 3;
    const unsigned receiver = s->form;
    const bool dma = s->lead != SDP_NO_DMA;
    const unsigned family = !c->post ? 2 : c->peer == SIG_CONFLICT;
    const unsigned blocked = dma ? srt_live_plateau[s->accepted][receiver][residue] :
                                   srt_quiet_plateau[family][receiver][residue];
    unsigned ready = r->spacing + srt_free_read[receiver][(residue + r->spacing) % 3];
    if (dma && receiver == SRT_VI && c->lead == 6) {
        /* Once the first plateau releases, the lead-6 VI curve has a
           second delay. Both tested final packet lengths share it. */
        static const uint8_t start[3] = {54, 53, 53};
        static const uint8_t held[3] = {58, 57, 58};
        static const uint8_t release[3] = {90, 89, 90};
        if (r->spacing >= held[residue]) {
            if (ready < release[residue])
                ready = release[residue];
        } else if (r->spacing >= start[residue]) {
            ready += 3;
        }
    }
    return (ready > blocked ? ready : blocked) + SRT_MAX_SPACING - r->spacing;
}

static unsigned srt_grade_row(const struct srt_row *r, const struct srt_packet *p)
{
    const struct sdp_sample *const s = &r->sig.post.sample;
    const struct srt_case *const c = &srt_cases[s->accepted];
    const uint32_t expected = s->form == SRT_MI ? p->pending_before : SIG_VI_SEED;
    if (s->value != expected)
        return BAD_RETURN;
    return sdp_post_check(&r->sig.post, &sdp_forms[SDP_DI], c->post ? SDP_FIRST : SDP_SEEDS);
}

static void srt_score(struct accu_result *result, struct srt_packet *p)
{
    if (!p->count || p->count != p->expected)
        p->flags |= BAD_SETUP;
    for (unsigned i = 0; i < p->count; ++i) {
        struct srt_row *const r = &p->rows[i];
        struct sdp_sample *const s = &r->sig.post.sample;
        if (!s->flags)
            s->flags = srt_grade_row(r, p);
        p->flags |= s->flags;
    }
    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;
    for (unsigned i = 0; i < p->count; ++i) {
        const struct srt_row *const r = &p->rows[i];
        const unsigned expected = srt_clock(r);
        accu_timing_check(result, r->sig.post.sample.clocks, expected, expected);
    }
}
/* END SRT1 SCORE */

static bool srt_selected(unsigned geometry, unsigned spacing, bool compact)
{
    static const uint8_t cuts[SRT_CASES][5] = {
        {0, 45, 54, 58, 64},
        {0, 54, 58, 255, 255},
        {0, 48, 255, 255, 255},
        {0, 48, 255, 255, 255},
        {255, 255, 255, 255, 255},
        {255, 255, 255, 255, 255},
        {54, 62, 255, 255, 255},
    };
    if (!compact)
        return true;
    for (unsigned i = 0; i < sizeof cuts[0]; ++i)
        if (spacing == cuts[geometry][i])
            return true;
    return false;
}

static void test_sp_staged_return(struct accu_result *result)
{
    const unsigned profile = accu_test_argument();
    const bool reverse = profile && !(profile & 1);
    const unsigned first = profile ? (profile - 1) / 2 : 0;
    const unsigned count = profile ? 1 : SRT_CASES;
    const unsigned bytes = 4 * (accu_sip_end - accu_sip_start);
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~0xff01u);
    struct srt_packet *const p = &SRT_PACKET;
    memset(p, 0, offsetof(struct srt_packet, rows));
    p->magic = SRT_MAGIC;
    p->version = 2;
    p->stride = sizeof p->rows[0];
    p->id = SRT_ID;
    p->profile = profile;
    p->elapsed = TICKS_READ();
    p->local = DMA_DEST;
    p->first_pc = pc(accu_sip_first);
    if (first + count > SRT_CASES || bytes > ACCU_grant_release_code_BYTES ||
        SRT_PRIME_SLOT + (accu_sig_prime_end - accu_sig_prime) +
            (accu_sig_gate - accu_sig_gate_setup) + 2 > accu_sip_close - accu_sip_first ||
        !accu_guard_rcp_origin(&p->origin) || (*ri & ~RI_BANK) != RI_CONFIG ||
        accu_refresh_devices_busy() || !accu_probe_claim_sp_video(result)) {
        p->flags = BAD_SETUP;
        goto finish;
    }
    *words(sig_registers[SIG_VI]) = SIG_VI_SEED;
    if (!accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        goto finish;
    }
    p->pending_before = *mi;
    p->halted = sp[4];
    sig_seed();
    sbb_seed(&srt_cases[0].dma);
    for (unsigned g = 0; g < count; ++g) {
        const unsigned geometry = first + ordered(g, count, reverse);
        const struct srt_case *const c = &srt_cases[geometry];
        const unsigned spacings = geometry == SRT_CASES - 1 ? SRT_MAX_SPACING + 1 : 65;
        for (unsigned i = 0; i < spacings; ++i) {
            const unsigned spacing = ordered(i, spacings, reverse);
            if (!srt_selected(geometry, spacing, !profile))
                continue;
            for (unsigned j = 0; j < 2; ++j) {
                const bool dma = ordered(j, 2, reverse);
                const unsigned lead = dma ? c->lead : SDP_NO_DMA;
                for (unsigned f = 0; f < SRT_RECEIVERS; ++f) {
                    const unsigned receiver = ordered(f, SRT_RECEIVERS, reverse);
                    p->expected += PHASES;
                    srt_install(dma, c->post, receiver, spacing, bytes);
                    for (unsigned k = 0; k < PHASES; ++k) {
                        srt_visit(p, geometry, lead, receiver, spacing, ordered(k, PHASES, reverse));
                        if (p->rows[p->count - 1].sig.post.sample.end_status & DMA_FLAGS)
                            goto settled;
                    }
                }
            }
        }
    }
settled:
    p->pending_after = *mi;
    if (p->pending_before != p->pending_after || accu_refresh_devices_busy())
        p->flags |= BAD_IRQ;
finish:
    p->elapsed = TICKS_READ() - p->elapsed;
    if (result->kind != ACCU_FAULT)
        srt_score(result, p);
    accu_probe_capture(SRT_ID, p, offsetof(struct srt_packet, rows) + p->count * sizeof p->rows[0]);
}

static const struct accu_parameter_range srt_ranges[] = {
    {1, 2, 1, "320-byte lead 6, reciprocal orders"},
    {3, 4, 1, "320-byte lead 24, reciprocal orders"},
    {5, 6, 1, "320-byte lead 48, reciprocal orders"},
    {7, 8, 1, "352-byte lead 48, reciprocal orders"},
    {9, 10, 1, "Conflicting-page store at lead 24, reciprocal orders"},
    {11, 12, 1, "Neutral A slot at lead 24, reciprocal orders"},
    {13, 14, 1, "352-byte lead 6, reciprocal orders"},
};
static const struct accu_parameters srt_parameters = {.ranges = srt_ranges, .range_count = SRT_CASES};
const struct accu_test_meta accu_meta_4114 = {.parameters = &srt_parameters};
