/* STT1's short terminal packet across the launch-relative and CPU
 * issue regions. Only the A slot changes between the paired images.
 * VR4300 UM §§12.6–7 separates the write and dependent read protocols. */
enum {
    SIF_ID = 4118, SIF_MAGIC = 0x53494631, /* SIF1 */
    SIF_FIRST_LEAD = 32, SIF_DENSE_LAST = 84, SIF_LAST_LEAD = 93, SIF_ROWS = 1400,
};
static const unsigned sif_lengths[] = {264, 320, 384};
/* One adjacent triplet around each placement's quiet-floor crossover,
   by alternate descriptor and A treatment. */
static const uint8_t sif_controls[2][2][6] = {
    {{75, 76, 77, 79, 80, 81}, {65, 66, 67, 70, 71, 72}},
    {{85, 86, 87, 91, 92, 93}, {76, 77, 78, 82, 83, 84}},
};
enum { SIF_LENGTHS = sizeof sif_lengths / sizeof *sif_lengths };

struct sif_packet {
    uint32_t magic, version, stride, id, profile, origin, count, expected, flags, elapsed;
    uint32_t local, first_pc, pending_before, pending_after, halted;
    struct sig_row rows[SIF_ROWS];
};
#define SIF_PACKET (*(struct sif_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof SIF_PACKET + 64 <= ACCU_probe_packet_BYTES &&
               offsetof(struct sif_packet, rows) == 60 && sizeof(struct sig_row) == 148,
               "SIF1 capture layout");

static void sif_install(bool dma, bool post, unsigned receiver, unsigned bytes)
{
    uint32_t image[ACCU_grant_release_code_BYTES / 4];
    grt_init_image(image, dma, receiver, bytes);
    sig_patch_prime(image, NULL, 0);
    uint32_t *const slots = image + (accu_sip_first - accu_sip_start);
    if (!post)
        slots[0] = 0;
    install_cut(image, slots + 4, bytes);
}

static void sif_visit(struct sif_packet *p, unsigned descriptor, bool post,
                      unsigned placement, unsigned lead, unsigned receiver, unsigned phase)
{
    const unsigned length = sif_lengths[descriptor];
    const enum sig_peer peer = placement ? SIG_CONFLICT : SIG_SAME;
    const struct sig_fixture fixture = {p->origin, p->halted, DMA_SOURCE & PHYS_MASK, length};
    struct sig_row *const r = &p->rows[p->count++];
    sig_prepare_span(STT_CAPACITY);
    sig_acquire(r, &fixture, lead, receiver, phase, peer);
    struct sdp_sample *const s = &r->post.sample;
    s->accepted = 4 * descriptor + 2 * post + placement;
    if (!(s->end_status & DMA_FLAGS)) {
        sig_readback_peers(r, peer);
        if (verify_dma_span(DMA_DEST, lead == SDP_NO_DMA ? 0 : length, STT_CAPACITY))
            s->flags |= BAD_DMA;
    }
}

/* BEGIN SIF1 SCORE */
/* Closing intercepts with the CPU runway added back, by descriptor,
   RAM placement, receiver (VI/MI) and launch residue. The earlier
   intercept is the shared GRT1 middle region. */
static const uint8_t sif_terminal[SIF_LENGTHS][2][2][3] = {
    {{{116, 115, 115}, {108, 107, 108}}, {{123, 122, 123}, {116, 115, 115}}},
    {{{120, 119, 120}, {113, 112, 112}}, {{123, 122, 123}, {116, 115, 115}}},
    {{{132, 131, 132}, {125, 124, 124}}, {{134, 133, 133}, {126, 125, 126}}},
};
static const uint8_t sif_neutral_quiet[2][2][3] = {
    {{39, 38, 39}, {32, 31, 31}},
    {{47, 46, 46}, {39, 38, 39}},
};

static int sif_clock(const struct sdp_sample *s)
{
    const unsigned descriptor = s->accepted / 4;
    const bool post = s->accepted & 2;
    const unsigned placement = s->accepted & 1;
    const bool mi_read = s->form == GRT_MI;
    const struct grt_clock_family *const family = &grt_clocks[placement][mi_read];
    const unsigned residue = s->phase % 3;
    const int quiet = post ? family->quiet[residue] : sif_neutral_quiet[placement][mi_read][residue];
    if (s->lead == SDP_NO_DMA || s->lead == SIP_LEAD)
        return quiet;
    const unsigned edge = post ? 40u - (residue == 1) : 49u + (residue == 1);
    const unsigned launch = (residue + 3 - s->lead % 3) % 3;
    const int intercept = s->lead < edge ? family->close[1][launch] :
                                          sif_terminal[descriptor][placement][mi_read][launch];
    const int delayed = intercept - s->lead;
    return delayed > quiet ? delayed : quiet;
}

static unsigned sif_grade_row(const struct sig_row *r, const struct sif_packet *p)
{
    const struct sdp_sample *const s = &r->post.sample;
    if (s->value != (s->form == GRT_MI ? p->pending_before : SIG_VI_SEED))
        return BAD_RETURN;
    return sdp_post_check(&r->post, &sdp_forms[SDP_DI],
                          s->accepted & 2 ? SDP_FIRST : SDP_SEEDS);
}

static void sif_score(struct accu_result *result, struct sif_packet *p)
{
    if (!p->count || p->count != p->expected)
        p->flags |= BAD_SETUP;
    for (unsigned i = 0; i < p->count; ++i) {
        struct sig_row *const r = &p->rows[i];
        struct sdp_sample *const s = &r->post.sample;
        if (!s->flags)
            s->flags = sif_grade_row(r, p);
        p->flags |= s->flags;
    }
    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;
    for (unsigned i = 0; i < p->count; ++i) {
        const struct sdp_sample *const s = &p->rows[i].post.sample;
        const int expected = sif_clock(s);
        accu_timing_check(result, s->clocks, expected, expected);
    }
}
/* END SIF1 SCORE */

static bool sif_selected(unsigned descriptor, bool post, unsigned lead, bool compact)
{
    if (lead == SDP_NO_DMA)
        return true;
    if (lead == SIP_LEAD)
        return !compact;
    if (compact) {
        if (post)
            return (lead >= 38 && lead <= 40) || lead == 48 || (lead >= 65 && lead <= 67);
        return (lead >= 48 && lead <= 50) || (lead >= 75 && lead <= 77);
    }
    if (!descriptor)
        return lead <= SIF_DENSE_LAST;
    if ((lead >= 38 && lead <= 40) || (lead >= 48 && lead <= 50))
        return true;
    const uint8_t *const cuts = sif_controls[descriptor - 1][post];
    for (unsigned i = 0; i < sizeof sif_controls[0][0]; ++i)
        if (lead == cuts[i])
            return true;
    return false;
}

static void test_sp_issue_floor(struct accu_result *result)
{
    const unsigned profile = accu_test_argument();
    const bool reverse = profile && !(profile & 1);
    const unsigned first_descriptor = profile >= 5;
    const unsigned descriptors = profile >= 5 ? SIF_LENGTHS - 1 : 1;
    const unsigned first_post = profile == 3 || profile == 4;
    const unsigned posts = !profile || profile >= 5 ? 2 : 1;
    const unsigned leads = SIF_LAST_LEAD - SIF_FIRST_LEAD + 3;
    const unsigned bytes = 4 * (accu_sip_end - accu_sip_start);
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~0xff01u);
    struct sif_packet *const p = &SIF_PACKET;
    memset(p, 0, offsetof(struct sif_packet, rows));
    p->magic = SIF_MAGIC;
    p->version = 1;
    p->stride = sizeof p->rows[0];
    p->id = SIF_ID;
    p->profile = profile;
    p->elapsed = TICKS_READ();
    p->local = DMA_DEST;
    p->first_pc = pc(accu_sip_first);
    if (profile > 6 || bytes > ACCU_grant_release_code_BYTES ||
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
    sig_seed_span(STT_CAPACITY);
    for (unsigned g = 0; g < descriptors; ++g) {
        const unsigned descriptor = first_descriptor + ordered(g, descriptors, reverse);
        for (unsigned a = 0; a < posts; ++a) {
            const bool post = first_post + ordered(a, posts, reverse);
            for (unsigned i = 0; i < leads; ++i) {
                const unsigned index = ordered(i, leads, reverse);
                const unsigned lead = !index ? SDP_NO_DMA :
                                      index + 1 == leads ? SIP_LEAD : SIF_FIRST_LEAD + index - 1;
                if (!sif_selected(descriptor, post, lead, !profile))
                    continue;
                for (unsigned f = 0; f < 2; ++f) {
                    const unsigned receiver = GRT_MI + ordered(f, 2, reverse);
                    sif_install(lead != SDP_NO_DMA, post, receiver, bytes);
                    for (unsigned j = 0; j < 2; ++j) {
                        const unsigned placement = ordered(j, 2, reverse);
                        if (p->expected + PHASES > SIF_ROWS) {
                            p->flags |= BAD_SETUP;
                            goto settled;
                        }
                        p->expected += PHASES;
                        for (unsigned k = 0; k < PHASES; ++k) {
                            sif_visit(p, descriptor, post, placement, lead, receiver,
                                      ordered(k, PHASES, reverse));
                            if (p->rows[p->count - 1].post.sample.end_status & DMA_FLAGS)
                                goto settled;
                        }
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
        sif_score(result, p);
    accu_probe_capture(SIF_ID, p, offsetof(struct sif_packet, rows) + p->count * sizeof p->rows[0]);
}

static const struct accu_parameter_range sif_ranges[] = {
    {1, 2, 1, "264-byte dense sweep with neutral A, reciprocal orders"},
    {3, 4, 1, "264-byte dense sweep with A present, reciprocal orders"},
    {5, 6, 1, "320- and 384-byte matched controls, reciprocal orders"},
};
static const struct accu_parameters sif_parameters = {.ranges = sif_ranges, .range_count = 3};
const struct accu_test_meta accu_meta_4118 = {.parameters = &sif_parameters};
