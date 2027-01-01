/* Vary the length and source address while holding the timed CRW1
 * instruction slots fixed. SP_STATUS exposes BUSY separately from
 * the closing clocks, with stopped VI as a second external receiver. */
enum {
    SRE_ID = 4120, SRE_MAGIC = 0x53524531, /* SRE1 */
    SRE_FIRST_GAP = 44, SRE_LAST_GAP = CRW_MAX_SPACING,
    SRE_PAGE_PRIME_SLOT = 83,
    SRE_PROBE_LAST = 70, SRE_PROBE_BASE = 13, SRE_SP_ONLY = GRT_RECEIVERS,
    SRE_BAD_BUSY = 0x400, SRE_BAD_CLOCK = 0x800,
    SRE_PAGE_PRIME = ((uint32_t)SRE_SOURCE_PRIME_HI << 16) | SRE_SOURCE_PRIME_LO,
};
enum sre_source { SRE_ORIGINAL, SRE_INTERIOR, SRE_CROSSING, SRE_SOURCES };
static const uint32_t sre_sources[SRE_SOURCES] = {
    DMA_SOURCE, SBB_SOURCE_PAGE + 0x700, SBB_SOURCE_PAGE + 0x780,
};
static const uint16_t sre_lengths[] = {0, 128, 136, 144};
enum {
    SRE_LENGTHS = sizeof sre_lengths / sizeof sre_lengths[0],
    SRE_GAPS = SRE_LAST_GAP - SRE_FIRST_GAP + 2,
    SRE_ROWS = SRE_GAPS * 2 * SRE_LENGTHS * PHASES,
    SRE_PROBE_ROWS = (1 + (SRE_LENGTHS - 1) * (SRE_PROBE_LAST + 1)) * PHASES,
};

extern const uint32_t accu_sre_source_prime[], accu_sre_source_prime_end[];

struct sre_row {
    struct sig_row sig;
    uint16_t length, spacing;
    uint32_t source_prime;
};
struct sre_packet {
    uint32_t magic, version, stride, id, profile, origin, count, expected, flags, elapsed;
    uint32_t local, first_pc, pending_before, pending_after, halted;
    uint32_t sources[SRE_SOURCES];
    struct sre_row rows[SRE_ROWS];
};
#define SRE_PACKET (*(struct sre_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof SRE_PACKET + 64 <= ACCU_probe_packet_BYTES &&
               SRE_PROBE_ROWS <= SRE_ROWS &&
               sizeof(struct sre_row) == 156 && offsetof(struct sre_packet, rows) == 72 &&
               offsetof(struct live, source_prime_word) == SRE_SOURCE_PRIME_WORD &&
               SRE_PAGE_PRIME == (KSEG1 | ((SBB_SOURCE_PAGE + 0x400u) & PHYS_MASK)) &&
               CRW_CLOSE_SLOT + 9 <= SRE_PAGE_PRIME_SLOT && SRE_PAGE_PRIME_SLOT < SIP_SLOTS,
               "SRE1 packet, primer and closing slot layout");

static void sre_install_status(bool dma, unsigned bytes, unsigned primer_slot,
                               const uint32_t *prefix, unsigned prefix_words)
{
    uint32_t image[ACCU_grant_release_code_BYTES / 4];
    sig_init_image(image, dma, bytes);
    sig_patch_prelude(image, primer_slot, prefix, prefix_words, true);
    uint32_t *const slots = image + (accu_sip_first - accu_sip_start);
    slots[0] = accu_grt_ops[GRT_SP + 1];
    slots[1] = accu_sip_ops[9];
    install_cut(image, slots + 2, bytes);
}

static void sre_visit(struct sre_packet *p, unsigned geometry, unsigned placement,
                      unsigned length, unsigned receiver, unsigned spacing, unsigned phase,
                      unsigned lead)
{
    const enum sig_peer peer = placement ? SIG_CONFLICT : SIG_SAME;
    const struct sbb_geometry dma = {sre_sources[geometry], length ? length : DMA_MAX};
    const struct sig_fixture fixture = {p->origin, p->halted, dma.source & PHYS_MASK, dma.bytes};
    struct sre_row *const r = &p->rows[p->count++];
    struct sdp_sample *const s = &r->sig.post.sample;
    words(sig_ram_targets[1])[0] = sig_guard(1, 4);
    sbb_prepare(&dma);
    sig_acquire(&r->sig, &fixture, lead, receiver, phase, peer);
    r->length = length;
    r->spacing = spacing;
    r->source_prime = LIVE.source_prime_word;
    s->accepted = geometry * 2 + placement;
    if (!(s->end_status & DMA_FLAGS)) {
        sig_readback_peers(&r->sig, receiver == SRE_SP_ONLY ? SIG_NOP : peer);
        if (!sbb_dma_matches(&dma, length != 0))
            s->flags |= BAD_DMA;
    }
}

/* BEGIN SRE1 SCORE */
/* Spacing-zero closing floors indexed by source, clean RAM placement,
   terminal/continued DMA, and realized opening residue. */
static const uint8_t sre_floors[SRE_SOURCES][2][2][3] = {
    {{{69, 68, 69}, {72, 71, 72}}, {{71, 70, 70}, {71, 70, 70}}},
    {{{62, 61, 61}, {74, 73, 73}}, {{63, 62, 63}, {81, 80, 81}}},
    {{{62, 61, 61}, {81, 80, 81}}, {{63, 62, 63}, {89, 88, 88}}},
};

static int sre_clock(const struct sre_row *r)
{
    const struct sdp_sample *const s = &r->sig.post.sample;
    const unsigned placement = s->accepted % 2;
    const unsigned phase = s->phase % 3;
    const int ready = r->spacing + srt_free_read[SRT_VI][(phase + r->spacing) % 3];
    const int floor = r->length
        ? sre_floors[s->accepted / 2][placement][r->length > 128][phase]
        : grt_clock(s, placement);
    return (ready > floor ? ready : floor) + CRW_MAX_SPACING - r->spacing;
}

static bool sre_ordered_busy(const struct sre_row *r)
{
    const struct sdp_sample *const s = &r->sig.post.sample;
    static const uint8_t idle[2][3] = {{55, 54, 55}, {54, 53, 53}};
    return s->accepted / 2 == SRE_ORIGINAL && r->length > 128 &&
        r->spacing < idle[s->accepted % 2][s->phase % 3];
}

static bool sre_probe_busy(const struct sre_row *r)
{
    const struct sdp_sample *const s = &r->sig.post.sample;
    /* First idle lead for the terminal and short continuation reads. */
    static const uint8_t idle[SRE_SOURCES][2][3] = {
        {{38, 39, 39}, {46, 47, 46}},
        {{31, 32, 31}, {38, 39, 39}},
        {{31, 32, 31}, {46, 47, 46}},
    };
    return r->length && s->lead < idle[s->accepted / 2][r->length > 128][s->phase % 3];
}

static int sre_probe_clock(const struct sre_row *r)
{
    const struct sdp_sample *const s = &r->sig.post.sample;
    const unsigned phase = s->phase % 3;
    const int quiet = phase ? 25 : 26;
    if (r->length <= 128)
        return quiet;
    /* The aligned source geometries share the same short early delay.
       Their later BUSY edges differ. Index timing by lead and opening
       phase without consulting the sampled BUSY bit. */
    static const struct {
        uint8_t first_lead;
        uint8_t extra[9];
    } window[2][3] = {
        {
            {16, {3, 3, 3, 3, 4, 4, 3, 1, 1}},
            {17, {3, 3, 3, 3, 4, 4, 3, 1, 1}},
            {16, {3, 3, 3, 3, 3, 5, 3, 3, 2}},
        },
        {
            {8, {3, 3, 3, 3, 3, 4, 3, 3, 1}},
            {9, {3, 3, 3, 3, 3, 4, 3, 3, 1}},
            {9, {3, 3, 3, 3, 5, 5, 3, 2, 2}},
        },
    };
    const unsigned geometry = s->accepted / 2 != SRE_ORIGINAL;
    const unsigned step = s->lead - window[geometry][phase].first_lead;
    return quiet + (step < sizeof window[0][0].extra ? window[geometry][phase].extra[step] : 0);
}

static unsigned sre_grade_row(const struct sre_row *r, const struct sre_packet *p)
{
    const struct sdp_sample *const s = &r->sig.post.sample;
    unsigned flags = sdp_post_check(&r->sig.post, &sdp_forms[SDP_DI],
                                    s->form == SRE_SP_ONLY ? SDP_SEEDS : SDP_FIRST);
    if (r->source_prime != (s->accepted / 2 == SRE_ORIGINAL ? 0 : seed(0x690)))
        flags |= SIG_BAD_PRIME;
    if (s->form == GRT_VI && s->value != SIG_VI_SEED)
        flags |= BAD_RETURN;
    if (s->form != GRT_VI && ((s->value ^ p->halted) & ~0x14u))
        flags |= BAD_RETURN;
    if (s->form == GRT_SP && !!(s->value & 4u) != sre_ordered_busy(r))
        flags |= SRE_BAD_BUSY;
    if (s->form == SRE_SP_ONLY && !!(s->value & 4u) != sre_probe_busy(r))
        flags |= SRE_BAD_BUSY;
    return flags;
}

static void sre_score(struct accu_result *result, struct sre_packet *p)
{
    struct accu_result timing;
    accu_exact(&timing, 0, 0);
    if (!p->count || p->count != p->expected)
        p->flags |= BAD_SETUP;
    for (unsigned i = 0; i < p->count; ++i) {
        struct sre_row *const r = &p->rows[i];
        struct sdp_sample *const s = &r->sig.post.sample;
        if (!s->flags) {
            s->flags = sre_grade_row(r, p);
            const int expected = s->form == SRE_SP_ONLY ? sre_probe_clock(r) : sre_clock(r);
            accu_timing_check(&timing, s->clocks, expected, expected);
            if ((int)s->clocks != expected)
                s->flags |= SRE_BAD_CLOCK;
        }
        p->flags |= s->flags;
    }
    if (p->flags & ~SRE_BAD_CLOCK)
        accu_exact(result, p->flags, 0);
    else
        *result = timing;
}
/* END SRE1 SCORE */

static bool sre_compact(unsigned geometry, unsigned length, unsigned gap)
{
    if (gap == 0)
        return length != 144;
    if (geometry == SRE_ORIGINAL)
        return gap == 54 && (length == 0 || length == 136);
    return gap == 56 && length == 136;
}

static bool sre_probe_status(struct sre_packet *p, unsigned geometry, bool reverse, bool compact,
                             unsigned bytes, unsigned primer_slot, const uint32_t *prefix,
                             unsigned prefix_words)
{
    for (unsigned i = 0; i < SRE_LENGTHS; ++i) {
        const unsigned length = sre_lengths[ordered(i, SRE_LENGTHS, reverse)];
        const unsigned leads = length ? SRE_PROBE_LAST + 1 : 1;
        if (compact && length == 128)
            continue;
        sre_install_status(length != 0, bytes, primer_slot, prefix, prefix_words);
        for (unsigned j = 0; j < leads; ++j) {
            const unsigned lead = length ? ordered(j, leads, reverse) : SDP_NO_DMA;
            if (compact && length && lead != 40 && !(length == 136 && lead == 13))
                continue;
            p->expected += PHASES;
            for (unsigned k = 0; k < PHASES; ++k) {
                sre_visit(p, geometry, 0, length, SRE_SP_ONLY, 0, ordered(k, PHASES, reverse), lead);
                if (p->rows[p->count - 1].sig.post.sample.end_status & DMA_FLAGS)
                    return false;
            }
        }
    }
    return true;
}

static void test_sp_gap_restart(struct accu_result *result)
{
    const unsigned profile = accu_test_argument();
    const bool reverse = profile && !(profile & 1);
    const bool status_only = profile >= SRE_PROBE_BASE;
    const unsigned first_geometry = status_only ? (profile - SRE_PROBE_BASE) / 2 :
        profile ? (profile - 1) / 4 : 0;
    const unsigned first_placement = profile ? ((profile - 1) / 2) % 2 : 0;
    const unsigned bytes = 4 * (accu_sip_end - accu_sip_start);
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~0xff01u);
    struct sre_packet *const p = &SRE_PACKET;
    memset(p, 0, offsetof(struct sre_packet, rows));
    p->magic = SRE_MAGIC;
    p->version = 1;
    p->stride = sizeof p->rows[0];
    p->id = SRE_ID;
    p->profile = profile;
    p->elapsed = TICKS_READ();
    p->local = DMA_DEST;
    p->first_pc = pc(accu_sip_first);
    for (unsigned i = 0; i < SRE_SOURCES; ++i)
        p->sources[i] = sre_sources[i] & PHYS_MASK;
    if (profile >= SRE_PROBE_BASE + 2 * SRE_SOURCES || bytes > ACCU_grant_release_code_BYTES ||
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
    data_cache_hit_writeback_invalidate((void *)(SRE_PAGE_PRIME & 0xdfffffffu), 16);
    *words(SRE_PAGE_PRIME) = seed(0x690);
    for (unsigned g = 0; g < (profile ? 1u : SRE_SOURCES); ++g) {
        const unsigned geometry = first_geometry + g;
        const bool prime_source = geometry != SRE_ORIGINAL;
        const uint32_t *const prefix = prime_source ? accu_sre_source_prime : NULL;
        const unsigned prefix_words = prime_source ? accu_sre_source_prime_end - accu_sre_source_prime : 0;
        const unsigned primer_slot = prime_source ? SRE_PAGE_PRIME_SLOT : CRW_PRIME_SLOT;
        sbb_seed(&(const struct sbb_geometry){sre_sources[geometry], 0});
        if (status_only) {
            sre_probe_status(p, geometry, reverse, false, bytes, primer_slot, prefix, prefix_words);
            goto settled;
        }
        for (unsigned j = 0; j < (profile ? 1u : 2u); ++j) {
            const unsigned placement = first_placement + j;
            for (unsigned i = 0; i < SRE_GAPS; ++i) {
                const unsigned gap_index = ordered(i, SRE_GAPS, reverse);
                const unsigned spacing = gap_index ? SRE_FIRST_GAP + gap_index - 1 : 0;
                for (unsigned f = 0; f < 2; ++f) {
                    const unsigned receiver = ordered(f, 2, reverse) ? GRT_VI : GRT_SP;
                    for (unsigned d = 0; d < SRE_LENGTHS; ++d) {
                        const unsigned length = sre_lengths[ordered(d, SRE_LENGTHS, reverse)];
                        if (!profile && !sre_compact(geometry, length, spacing))
                            continue;
                        if (p->expected + PHASES > SRE_ROWS) {
                            p->flags |= BAD_SETUP;
                            goto settled;
                        }
                        crw_install(length != 0, receiver, spacing, bytes, primer_slot, prefix, prefix_words);
                        p->expected += PHASES;
                        for (unsigned k = 0; k < PHASES; ++k) {
                            sre_visit(p, geometry, placement, length, receiver, spacing,
                                      ordered(k, PHASES, reverse), length ? CRW_LEAD : SDP_NO_DMA);
                            if (p->rows[p->count - 1].sig.post.sample.end_status & DMA_FLAGS)
                                goto settled;
                        }
                    }
                }
            }
        }
        if (!profile && prime_source &&
            !sre_probe_status(p, geometry, false, true, bytes, primer_slot, prefix, prefix_words))
            goto settled;
    }
settled:
    p->pending_after = *mi;
    if (p->pending_before != p->pending_after || accu_refresh_devices_busy())
        p->flags |= BAD_IRQ;
finish:
    p->elapsed = TICKS_READ() - p->elapsed;
    if (result->kind != ACCU_FAULT)
        sre_score(result, p);
    accu_probe_capture(SRE_ID, p, offsetof(struct sre_packet, rows) + p->count * sizeof p->rows[0]);
}

static const struct accu_parameter_range sre_ranges[] = {
    {1, 2, 1, "Original source, same page, forward/reverse"},
    {3, 4, 1, "Original source, clean conflict, forward/reverse"},
    {5, 6, 1, "Aligned same-page successor, same page, forward/reverse"},
    {7, 8, 1, "Aligned same-page successor, clean conflict, forward/reverse"},
    {9, 10, 1, "Cross-page successor, same page, forward/reverse"},
    {11, 12, 1, "Cross-page successor, clean conflict, forward/reverse"},
    {13, 14, 1, "Original source, status-only lead sweep, forward/reverse"},
    {15, 16, 1, "Aligned same-page successor, status-only lead sweep, forward/reverse"},
    {17, 18, 1, "Cross-page successor, status-only lead sweep, forward/reverse"},
};
static const struct accu_parameters sre_parameters = {
    .ranges = sre_ranges, .range_count = sizeof sre_ranges / sizeof sre_ranges[0],
};
const struct accu_test_meta accu_meta_4120 = {.parameters = &sre_parameters};
