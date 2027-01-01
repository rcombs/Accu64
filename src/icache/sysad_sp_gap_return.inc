/* The A and RAM writes stay fixed while a dependent third-slot load
 * selects the SP, MI or stopped VI receiver. VR4300 UM §§12.6–7
 * specifies the separate processor bus write and read protocols. */
enum { GRT_ID = 4113, GRT_MAGIC = 0x47525431, GRT_ROWS = 1700 }; /* GRT1 */
enum grt_receiver { GRT_SP, GRT_MI, GRT_VI, GRT_RECEIVERS };

extern const uint32_t accu_grt_ops[];

static void grt_init_image(uint32_t *image, bool dma, unsigned receiver, unsigned bytes)
{
    sig_init_image(image, dma, bytes);
    image[accu_sdp_last_data - accu_sip_start] = accu_grt_ops[0];
    uint32_t *const slots = image + (accu_sip_first - accu_sip_start);
    slots[0] = accu_sdp_ops[2];
    slots[1] = accu_sdp_ops[4];
    slots[2] = accu_grt_ops[receiver + 1];
    slots[3] = accu_sip_ops[9];
}

static void grt_install(bool dma, unsigned receiver, unsigned bytes)
{
    uint32_t image[ACCU_grant_release_code_BYTES / 4];
    grt_init_image(image, dma, receiver, bytes);
    sig_patch_prime(image, NULL, 0);
    install_cut(image, image + (accu_sip_first - accu_sip_start) + 4, bytes);
}

struct grt_packet {
    uint32_t magic, version, stride, id, profile, origin, count, expected, flags, elapsed;
    uint32_t local, first_pc, pending_before, pending_after, halted;
    struct sig_row rows[GRT_ROWS];
};
#define GRT_PACKET (*(struct grt_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof GRT_PACKET + 64 <= ACCU_probe_packet_BYTES &&
               offsetof(struct grt_packet, rows) == 60, "GRT1 capture layout");

static void grt_visit(struct grt_packet *p, unsigned placement, unsigned lead, unsigned receiver,
                      unsigned phase)
{
    const enum sig_peer peer = placement ? SIG_CONFLICT : SIG_SAME;
    const struct sig_fixture fixture = {p->origin, p->halted, DMA_SOURCE & PHYS_MASK, DMA_MAX};
    struct sig_row *const r = &p->rows[p->count++];
    sig_prepare();
    sig_acquire(r, &fixture, lead, receiver, phase, peer);
    struct sdp_sample *const s = &r->post.sample;
    s->accepted = placement;
    if (!(s->end_status & DMA_FLAGS)) {
        sig_readback_peers(r, peer);
        if (verify_dma(DMA_DEST, lead == SDP_NO_DMA ? 0 : DMA_MAX))
            s->flags |= BAD_DMA;
    }
}

/* BEGIN GRT1 SCORE */
struct grt_clock_family {
    uint8_t quiet[3];
    uint8_t close[3][3];
};

/* SP and stopped VI share the measured curve. MI has its own receiver
   cost. Within each runway region the closing clock plus the runway
   length is constant at the launch phase. This scores the whole cut. */
static const struct grt_clock_family grt_clocks[2][2] = {
    {
        {{48, 49, 48}, {{78, 77, 78}, {107, 106, 106}, {120, 119, 120}}},
        {{41, 41, 40}, {{68, 67, 67}, {96, 95, 96}, {113, 112, 112}}},
    },
    {
        {{56, 56, 55}, {{77, 76, 76}, {105, 104, 105}, {123, 122, 123}}},
        {{48, 49, 48}, {{69, 68, 69}, {98, 97, 97}, {116, 115, 115}}},
    },
};

static bool grt_sp_busy(const struct sdp_sample *s)
{
    return s->lead < 40u - (s->phase % 3 == 1);
}

static int grt_clock(const struct sdp_sample *s, unsigned placement)
{
    const struct grt_clock_family *const family = &grt_clocks[placement][s->form == GRT_MI];
    const unsigned residue = s->phase % 3;
    if (s->lead == SDP_NO_DMA || s->lead == SIP_LEAD)
        return family->quiet[residue];
    const unsigned launch = (residue + 3 - s->lead % 3) % 3;
    const unsigned region = s->lead < 11u + (residue == 2) ? 0 : grt_sp_busy(s) ? 1 : 2;
    return family->close[region][launch] - s->lead;
}

static unsigned grt_grade_row(const struct sig_row *r, const struct grt_packet *p)
{
    const struct sdp_sample *const s = &r->post.sample;
    if (s->form == GRT_MI && s->value != p->pending_before)
        return BAD_RETURN;
    if (s->form == GRT_VI && s->value != SIG_VI_SEED)
        return BAD_RETURN;
    const unsigned expected = (p->halted & ~0x10u) | (grt_sp_busy(s) ? 4u : 0);
    if (s->form == GRT_SP && (s->value & ~0x10u) != expected)
        return BAD_RETURN;
    return sdp_post_check(&r->post, &sdp_forms[SDP_DI], SDP_FIRST);
}

static void grt_score(struct accu_result *result, struct grt_packet *p)
{
    uint16_t quiet[2][GRT_RECEIVERS][PHASES] = {0};
    if (!p->count || p->count != p->expected)
        p->flags |= BAD_SETUP;
    for (unsigned i = 0; i < p->count; ++i) {
        struct sig_row *const r = &p->rows[i];
        struct sdp_sample *const s = &r->post.sample;
        if (!s->flags) {
            s->flags = grt_grade_row(r, p);
            if (s->lead == SDP_NO_DMA)
                quiet[s->accepted][s->form][s->phase] = s->clocks;
        }
        p->flags |= s->flags;
    }
    for (unsigned i = 0; i < p->count; ++i) {
        const struct sdp_sample *const s = &p->rows[i].post.sample;
        if (!s->flags && !quiet[s->accepted][s->form][s->phase])
            p->flags |= BAD_SETUP;
    }
    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;
    for (unsigned i = 0; i < p->count; ++i) {
        const struct sdp_sample *const s = &p->rows[i].post.sample;
        const int expected = grt_clock(s, s->accepted);
        if (s->lead == SDP_NO_DMA || s->lead == SIP_LEAD) {
            accu_timing_check(result, s->clocks, expected, expected);
        } else {
            const int measured = (int)s->clocks - quiet[s->accepted][s->form][s->phase];
            const int delta = expected - grt_clocks[s->accepted][s->form == GRT_MI].quiet[s->phase % 3];
            accu_timing_check(result, measured, delta, delta);
        }
    }
}
/* END GRT1 SCORE */

static bool grt_selected(unsigned lead, bool compact)
{
    if (lead == SDP_NO_DMA || lead == SIP_LEAD)
        return true;
    if (compact)
        return (lead >= 10 && lead <= 12) || lead == 20 ||
            (lead >= 38 && lead <= 40) || lead == 50;
    return lead <= 32 || (lead >= 38 && lead <= 41) || (lead >= 48 && lead <= 56) || lead == 60;
}

static void test_sp_gap_return(struct accu_result *result)
{
    const unsigned profile = accu_test_argument();
    const bool reverse = profile && !(profile & 1);
    const unsigned first = profile >= 3;
    const unsigned count = profile ? 1 : 2;
    const unsigned leads = 63; /* Quiet, 0–60, settled. */
    const unsigned bytes = 4 * (accu_sip_end - accu_sip_start);
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~0xff01u);
    struct grt_packet *const p = &GRT_PACKET;
    memset(p, 0, offsetof(struct grt_packet, rows));
    p->magic = GRT_MAGIC;
    p->version = 1;
    p->stride = sizeof p->rows[0];
    p->id = GRT_ID;
    p->profile = profile;
    p->elapsed = TICKS_READ();
    p->local = DMA_DEST;
    p->first_pc = pc(accu_sip_first);
    if (profile > 4 || bytes > ACCU_grant_release_code_BYTES ||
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
    for (unsigned g = 0; g < count; ++g) {
        const unsigned placement = first + ordered(g, count, reverse);
        for (unsigned i = 0; i < leads; ++i) {
            const unsigned index = ordered(i, leads, reverse);
            const unsigned lead = !index ? SDP_NO_DMA : index + 1 == leads ? SIP_LEAD : index - 1;
            if (!grt_selected(lead, !profile))
                continue;
            for (unsigned f = 0; f < GRT_RECEIVERS; ++f) {
                const unsigned receiver = ordered(f, GRT_RECEIVERS, reverse);
                p->expected += PHASES;
                grt_install(lead != SDP_NO_DMA, receiver, bytes);
                for (unsigned k = 0; k < PHASES; ++k) {
                    grt_visit(p, placement, lead, receiver, ordered(k, PHASES, reverse));
                    if (p->rows[p->count - 1].post.sample.end_status & DMA_FLAGS)
                        goto settled;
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
        grt_score(result, p);
    accu_probe_capture(GRT_ID, p, offsetof(struct grt_packet, rows) + p->count * sizeof p->rows[0]);
}

static const struct accu_parameter_range grt_ranges[] = {
    {1, 2, 1, "Same-page RAM and three read receivers, reciprocal orders"},
    {3, 4, 1, "Conflicting-page RAM and three read receivers, reciprocal orders"},
};
static const struct accu_parameters grt_parameters = {.ranges = grt_ranges, .range_count = 2};
const struct accu_test_meta accu_meta_4113 = {.parameters = &grt_parameters};
