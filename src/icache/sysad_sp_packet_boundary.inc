/* SIG1's same-page RAM interposition with independent DMA geometry.
 * The pre-offer primer and the cached A/gap/B PCs are shared. VR4300
 * UM §§12.2.3–5 and 12.6–7 distinguish processor presentation from the
 * subsequent read response. The SP packet grants themselves are not
 * observed by these CPU slots. */
enum {
    SBB_ID = 4110, SBB_MAGIC = 0x53424231, /* SBB1 */
    SBB_SOURCE_PAGE = DMA_SOURCE & ~0x7ffu,
    SBB_MAX_DMA = 352, SBB_ROWS = 1750, SBB_LAST_LEAD = 120,
};
enum sbb_form { SBB_PAIR, SBB_HEAD, SBB_TAIL, SBB_A, SBB_B, SBB_FORMS };

struct sbb_geometry {
    uint32_t source, bytes;
};

static const struct sbb_geometry sbb_geometries[] = {
    {DMA_SOURCE, 320}, {DMA_SOURCE, 288},
    {DMA_SOURCE, 352}, {SBB_SOURCE_PAGE + 64, 320},
    {SBB_SOURCE_PAGE + 0x800 - 64, 320}, {SBB_SOURCE_PAGE + 0x800 - 64, 256},
    {SBB_SOURCE_PAGE + 0x800 - 96, 320}, {SBB_SOURCE_PAGE + 0x800 - 96, 288},
};
enum { SBB_GEOMETRIES = sizeof sbb_geometries / sizeof *sbb_geometries };

/* First CPU runway length with both posts visible, or with BUSY clear
   in the corresponding status-only visit, indexed by opening phase. */
static const uint8_t sbb_edges[SBB_GEOMETRIES][SBB_TAIL + 1][3] = {
    {{40, 39, 40}, {83, 84, 84}, {40, 39, 40}},
    {{40, 39, 40}, {77, 78, 78}, {40, 39, 40}},
    {{40, 39, 40}, {89, 90, 90}, {40, 39, 40}},
    {{40, 39, 40}, {83, 84, 84}, {40, 39, 40}},
    {{37, 36, 37}, {92, 93, 93}, {37, 36, 37}},
    {{37, 36, 37}, {80, 81, 81}, {37, 36, 37}},
    {{41, 41, 42}, {91, 92, 91}, {41, 41, 42}},
    {{41, 41, 42}, {85, 86, 85}, {41, 41, 42}},
};

struct sbb_packet {
    uint32_t magic, version, stride, id, profile, origin, count, expected, flags, elapsed;
    uint32_t local, first_pc, pending_before, pending_after, halted;
    struct sig_row rows[SBB_ROWS];
};
#define SBB_PACKET (*(struct sbb_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof SBB_PACKET + 64 <= ACCU_probe_packet_BYTES &&
               offsetof(struct sbb_packet, rows) == 60 &&
               0x800 + SBB_MAX_DMA + 32 < ACCU_memory_dma_BYTES &&
               DMA_DEST + SBB_MAX_DMA + 8 < (SIP_DMEM & 0xfff) - 8,
               "SBB1 capture and disjoint guarded DMA region");

static void sbb_install(bool dma, unsigned form, unsigned bytes)
{
    static const uint8_t posts[] = {SDP_PAIR, SDP_SEEDS, SDP_FIRST, SDP_FIRST, SDP_LAST};
    const int observer = form == SBB_HEAD ? 0 : form == SBB_TAIL ? 2 : -1;
    sig_install_train(dma, false, SIG_SAME, posts[form], form != SBB_HEAD, observer, bytes);
}

static volatile uint32_t *sbb_source(unsigned source)
{
    return words(KSEG1 | ((source - 16) & PHYS_MASK));
}

static void sbb_seed(const struct sbb_geometry *g)
{
    data_cache_hit_writeback_invalidate((void *)(g->source - 16), SBB_MAX_DMA + 32);
    for (unsigned i = 0; i < (SBB_MAX_DMA + 32) / 4; ++i)
        sbb_source(g->source)[i] = seed(0x200 + i);
}

static void sbb_prepare(const struct sbb_geometry *g)
{
    *words(sig_registers[SIG_VI]) = SIG_VI_SEED;
    *words(SIP_RAM) = sig_guard(0, 4);
    for (unsigned i = 0; i < 5; ++i)
        for (unsigned bank = 0; bank < 2; ++bank)
            sdp_bank(bank)[i] = sdp_seed(bank, i);
    for (unsigned i = 0; i < (SBB_MAX_DMA + 16) / 4; ++i)
        words(0xa4000000u + DMA_DEST - 8)[i] = seed(0x100 + i);
    sp[0] = DMA_DEST;
    sp[1] = g->source & PHYS_MASK;
    __asm__ volatile("sync" ::: "memory");
    (void)sp[4];
}

static bool sbb_dma_matches(const struct sbb_geometry *g, bool dma)
{
    const unsigned copied = dma ? g->bytes / 4 : 0;
    for (unsigned i = 0; i < (SBB_MAX_DMA + 32) / 4; ++i)
        if (sbb_source(g->source)[i] != seed(0x200 + i))
            return false;
    for (unsigned i = 0; i < (SBB_MAX_DMA + 16) / 4; ++i) {
        const uint32_t expected = i >= 2 && i < 2 + copied ? seed(0x202 + i) : seed(0x100 + i);
        if (words(0xa4000000u + DMA_DEST - 8)[i] != expected)
            return false;
    }
    return true;
}

static void sbb_visit(struct sbb_packet *p, unsigned geometry, unsigned lead,
                      unsigned form, unsigned phase)
{
    const struct sbb_geometry *const g = &sbb_geometries[geometry];
    const struct sig_fixture fixture = {p->origin, p->halted, g->source & PHYS_MASK, g->bytes};
    struct sig_row *const r = &p->rows[p->count++];
    sbb_prepare(g);
    sig_acquire(r, &fixture, lead, form, phase, SIG_SAME);
    struct sdp_sample *const s = &r->post.sample;
    /* The publication map is kept as ten words. SIG1 leaves the
       separate accepted-mask byte unused, so it records geometry here. */
    s->accepted = geometry;
    if (!(s->end_status & DMA_FLAGS)) {
        sig_readback_peers(r, form == SBB_HEAD ? SIG_NOP : SIG_SAME);
        if (!sbb_dma_matches(g, lead != SDP_NO_DMA))
            s->flags |= BAD_DMA;
    }
}

/* BEGIN SBB1 SCORE */
static bool sbb_status(unsigned form)
{
    return form == SBB_HEAD || form == SBB_TAIL;
}

static unsigned sbb_grade_visit(const struct sig_row *r, unsigned halted)
{
    const struct sdp_sample *const s = &r->post.sample;
    const struct sdp_form *const pair = &sdp_forms[SDP_DI];
    if (s->accepted >= SBB_GEOMETRIES || s->form >= SBB_FORMS || s->phase >= PHASES)
        return BAD_SETUP;
    const bool early = s->form <= SBB_TAIL &&
        s->lead < sbb_edges[s->accepted][s->form][s->phase % 3];
    enum sdp_publication map = SDP_PAIR;
    if (sbb_status(s->form)) {
        const unsigned expected = (halted & ~0x10u) | (early ? 4u : 0);
        if ((s->value & ~0x10u) != expected)
            return BAD_RETURN;
    }
    switch (s->form) {
    case SBB_PAIR:
        map = early ? SDP_LAST : SDP_PAIR;
        break;
    case SBB_HEAD:
        map = SDP_SEEDS;
        break;
    case SBB_A:
    case SBB_TAIL:
        map = SDP_FIRST;
        break;
    case SBB_B:
        map = SDP_LAST;
        break;
    default:
        return BAD_SETUP;
    }
    return sdp_post_check(&r->post, pair, map);
}

static void sbb_score(struct accu_result *result, struct sbb_packet *p)
{
    if (!p->count || p->count != p->expected)
        p->flags |= BAD_SETUP;
    for (unsigned i = 0; i < p->count; ++i) {
        struct sig_row *const r = &p->rows[i];
        r->post.sample.flags |= sbb_grade_visit(r, p->halted);
        p->flags |= r->post.sample.flags;
    }
    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;
    for (unsigned i = 0; i < p->count; ++i) {
        const struct sdp_sample *const s = &p->rows[i].post.sample;
        if (!sbb_status(s->form))
            accu_timing_check(result, s->clocks, 5, 5);
    }
}
/* END SBB1 SCORE */

static bool sbb_selected(unsigned geometry, unsigned lead, unsigned form, bool compact)
{
    if (lead == SDP_NO_DMA)
        return !compact || (geometry == 0 && form <= SBB_TAIL);
    if (lead == SIP_LEAD)
        return !compact || (geometry == 0 && form == SBB_PAIR);
    if (form == SBB_A || form == SBB_B)
        return (lead == 56 && (!compact || geometry == 0)) ||
            (!compact && (lead == 0 || lead == 32));
    const uint8_t *const edges = sbb_edges[geometry][form];
    unsigned first = edges[0], last = edges[0];
    for (unsigned p = 1; p < 3; ++p) {
        if (edges[p] < first)
            first = edges[p];
        if (edges[p] > last)
            last = edges[p];
    }
    if (compact)
        return lead == first - 1 || lead == last ||
            (lead == first && (form == SBB_PAIR || geometry == 0));
    return (lead >= first - 4 && lead <= last + 4) ||
        lead == 0 || lead == 28 || lead == 32 || lead == 40 ||
        lead == 56 || lead == 64 || lead == 80 || lead == 96;
}

static void test_sp_packet_boundary(struct accu_result *result)
{
    const unsigned profile = accu_test_argument();
    const bool reverse = profile && !(profile & 1);
    const unsigned first = profile >= 3 ? 4 : 0;
    const unsigned count = profile ? 4 : SBB_GEOMETRIES;
    const unsigned lead_count = SBB_LAST_LEAD + 3;
    const unsigned bytes = 4 * (accu_sip_end - accu_sip_start);
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~0xff01u);
    struct sbb_packet *const p = &SBB_PACKET;
    memset(p, 0, offsetof(struct sbb_packet, rows));
    p->magic = SBB_MAGIC;
    p->version = 1;
    p->stride = sizeof p->rows[0];
    p->id = SBB_ID;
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
        const unsigned geometry = first + ordered(g, count, reverse);
        sbb_seed(&sbb_geometries[geometry]);
        for (unsigned i = 0; i < lead_count; ++i) {
            const unsigned index = ordered(i, lead_count, reverse);
            const unsigned lead = !index ? SDP_NO_DMA : index + 1 == lead_count ? SIP_LEAD : index - 1;
            for (unsigned j = 0; j < SBB_FORMS; ++j) {
                const unsigned f = ordered(j, SBB_FORMS, reverse);
                if (!sbb_selected(geometry, lead, f, !profile))
                    continue;
                if (p->expected + PHASES > SBB_ROWS) {
                    p->flags |= BAD_SETUP;
                    goto settled;
                }
                p->expected += PHASES;
                sbb_install(lead != SDP_NO_DMA, f, bytes);
                for (unsigned k = 0; k < PHASES; ++k) {
                    sbb_visit(p, geometry, lead, f, ordered(k, PHASES, reverse));
                    if (p->rows[p->count - 1].post.sample.end_status & DMA_FLAGS)
                        goto settled;
                }
            }
        }
    }
settled:
    p->pending_after = *mi;
    if (p->pending_after != p->pending_before || accu_refresh_devices_busy())
        p->flags |= BAD_IRQ;
finish:
    p->elapsed = TICKS_READ() - p->elapsed;
    if (result->kind != ACCU_FAULT)
        sbb_score(result, p);
    accu_probe_capture(SBB_ID, p, offsetof(struct sbb_packet, rows) + p->count * sizeof p->rows[0]);
}

static const struct accu_parameter_range sbb_ranges[] = {
    {1, 2, 1, "Final-length sweep and source-alignment control, reciprocal orders"},
    {3, 4, 1, "2 KiB boundary placements and matched totals, reciprocal orders"},
};
static const struct accu_parameters sbb_parameters = {.ranges = sbb_ranges, .range_count = 2};
const struct accu_test_meta accu_meta_4110 = {.parameters = &sbb_parameters};
