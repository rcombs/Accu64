/* Lead six with either a terminal full packet or an admitted successor.
 * Slide the load/use pair through NOPs while preserving both stores,
 * the clean GRT1 primer, and the SRT1 closing slot. */
enum {
    CRW_ID = 4119, CRW_MAGIC = 0x43525731, /* CRW1 */
    CRW_LEAD = 6, CRW_MAX_SPACING = 70, CRW_CLOSE_SLOT = CRW_MAX_SPACING + 4,
    CRW_PRIME_SLOT = 84, CRW_SPLIT = 35, CRW_ROWS = 1720,
};
static const uint16_t crw_lengths[] = {0, 128, 136, 256};
enum { CRW_LENGTHS = sizeof crw_lengths / sizeof crw_lengths[0] };

struct crw_row {
    struct sig_row sig;
    uint16_t length, spacing;
};
struct crw_packet {
    uint32_t magic, version, stride, id, profile, origin, count, expected, flags, elapsed;
    uint32_t local, first_pc, pending_before, pending_after, halted;
    struct crw_row rows[CRW_ROWS];
};
#define CRW_PACKET (*(struct crw_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof CRW_PACKET + 64 <= ACCU_probe_packet_BYTES &&
               sizeof(struct crw_row) == 152 && offsetof(struct crw_packet, rows) == 60 &&
               CRW_CLOSE_SLOT + 9 <= CRW_PRIME_SLOT && CRW_PRIME_SLOT < SIP_SLOTS,
               "CRW1 capture layout and distinct closing and primer slots");

static void crw_install(bool dma, unsigned receiver, unsigned spacing, unsigned bytes,
                        unsigned primer_slot, const uint32_t *prefix, unsigned prefix_words)
{
    uint32_t image[ACCU_grant_release_code_BYTES / 4];
    grt_init_image(image, dma, receiver, bytes);
    sig_patch_prelude(image, primer_slot, prefix, prefix_words, true);
    uint32_t *const slots = image + (accu_sip_first - accu_sip_start);
    const uint32_t load = slots[2], use = slots[3];
    slots[2] = slots[3] = 0;
    slots[2 + spacing] = load;
    slots[3 + spacing] = use;
    install_cut(image, slots + CRW_CLOSE_SLOT, bytes);
}

static void crw_visit(struct crw_packet *p, unsigned placement, unsigned length,
                      unsigned receiver, unsigned spacing, unsigned phase)
{
    const enum sig_peer peer = placement ? SIG_CONFLICT : SIG_SAME;
    const struct sig_fixture fixture = {
        p->origin, p->halted, DMA_SOURCE & PHYS_MASK, length ? length : DMA_MAX,
    };
    struct crw_row *const r = &p->rows[p->count++];
    struct sdp_sample *const s = &r->sig.post.sample;
    sig_prepare();
    sig_acquire(&r->sig, &fixture, length ? CRW_LEAD : SDP_NO_DMA, receiver, phase, peer);
    r->length = length;
    r->spacing = spacing;
    s->accepted = placement;
    if (!(s->end_status & DMA_FLAGS)) {
        sig_readback_peers(&r->sig, peer);
        if (verify_dma(DMA_DEST, length))
            s->flags |= BAD_DMA;
    }
}

/* BEGIN CRW1 SCORE */
static bool crw_busy(const struct crw_row *r)
{
    const struct sdp_sample *const s = &r->sig.post.sample;
    /* These landmarks only grade the selected SP_STATUS visits. The
       alternate 136-byte status at 54 resolves by placement and phase. */
    return r->length == 256 || (r->length == 136 &&
        (r->spacing <= 44 || (r->spacing == 54 && !s->accepted && s->phase % 3 != 1)));
}

static int crw_clock(const struct crw_row *r)
{
    const struct sdp_sample *const s = &r->sig.post.sample;
    const unsigned receiver = s->form == GRT_MI ? SRT_MI : SRT_VI;
    const unsigned phase = (s->phase + r->spacing) % 3;
    const int ready = r->spacing + srt_free_read[receiver][phase];
    /* The fixed return floor holds until the delayed load's own
       issue-to-use cost dominates. Only a terminal same-page SP or
       VI return has a floor three clocks below the GRT1 cut. */
    const bool terminal_hit = r->length == 128 && !s->accepted && s->form != GRT_MI;
    const int floor = grt_clock(s, s->accepted) - (terminal_hit ? 3 : 0);
    return (ready > floor ? ready : floor) + CRW_MAX_SPACING - r->spacing;
}

static unsigned crw_grade_row(const struct crw_row *r, const struct crw_packet *p)
{
    const struct sdp_sample *const s = &r->sig.post.sample;
    if (s->form == GRT_MI && s->value != p->pending_before)
        return BAD_RETURN;
    if (s->form == GRT_VI && s->value != SIG_VI_SEED)
        return BAD_RETURN;
    if (s->form == GRT_SP) {
        const unsigned status = (p->halted & ~0x14u) | (crw_busy(r) ? 4 : 0);
        if ((s->value & ~0x10u) != status)
            return BAD_RETURN;
    }
    return sdp_post_check(&r->sig.post, &sdp_forms[SDP_DI], SDP_FIRST);
}

static void crw_score(struct accu_result *result, struct crw_packet *p)
{
    if (!p->count || p->count != p->expected)
        p->flags |= BAD_SETUP;
    for (unsigned i = 0; i < p->count; ++i) {
        struct crw_row *const r = &p->rows[i];
        struct sdp_sample *const s = &r->sig.post.sample;
        if (!s->flags)
            s->flags = crw_grade_row(r, p);
        p->flags |= s->flags;
    }
    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;
    for (unsigned i = 0; i < p->count; ++i) {
        const struct crw_row *const r = &p->rows[i];
        const int expected = crw_clock(r);
        accu_timing_check(result, r->sig.post.sample.clocks, expected, expected);
    }
}
/* END CRW1 SCORE */

static bool crw_selected(unsigned length, unsigned receiver, unsigned gap, bool compact)
{
    if (compact)
        return gap == 0 || gap == 54 || (gap == 44 && receiver != GRT_SP && length != 256);
    if (receiver == GRT_SP) {
        if (length == 256)
            return gap == 0 || gap == 34 || gap == 54 || gap == 70;
        return gap == 0 || gap == 34 || gap == 44 || gap == 54 || gap == 62 || gap == 70;
    }
    if (length != 256)
        return true;
    return gap == 0 || gap == 1 || gap == 12 || gap == 24 || gap == 33 || gap == 34 ||
        (gap >= 41 && gap <= 65) || gap == 70;
}

static void test_sp_continuation_return(struct accu_result *result)
{
    const unsigned profile = accu_test_argument();
    const bool reverse = profile && !(profile & 1);
    const unsigned first_placement = profile > 4;
    const unsigned first_spacing = profile && ((profile - 1) & 2) ? CRW_SPLIT : 0;
    const unsigned spacings = !profile ? CRW_MAX_SPACING + 1 :
        first_spacing ? CRW_MAX_SPACING + 1 - CRW_SPLIT : CRW_SPLIT;
    const unsigned bytes = 4 * (accu_sip_end - accu_sip_start);
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~0xff01u);
    struct crw_packet *const p = &CRW_PACKET;
    memset(p, 0, offsetof(struct crw_packet, rows));
    p->magic = CRW_MAGIC;
    p->version = 1;
    p->stride = sizeof p->rows[0];
    p->id = CRW_ID;
    p->profile = profile;
    p->elapsed = TICKS_READ();
    p->local = DMA_DEST;
    p->first_pc = pc(accu_sip_first);
    if (profile > 8 || bytes > ACCU_grant_release_code_BYTES ||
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
    for (unsigned j = 0; j < (profile ? 1u : 2u); ++j) {
        const unsigned placement = first_placement + j;
        for (unsigned i = 0; i < spacings; ++i) {
            const unsigned spacing = first_spacing + ordered(i, spacings, reverse);
            for (unsigned f = 0; f < GRT_RECEIVERS; ++f) {
                const unsigned receiver = ordered(f, GRT_RECEIVERS, reverse);
                for (unsigned d = 0; d < CRW_LENGTHS; ++d) {
                    const unsigned length = crw_lengths[ordered(d, CRW_LENGTHS, reverse)];
                    if (!crw_selected(length, receiver, spacing, !profile))
                        continue;
                    if (p->count + PHASES > CRW_ROWS) {
                        p->flags |= BAD_SETUP;
                        goto settled;
                    }
                    crw_install(length != 0, receiver, spacing, bytes, CRW_PRIME_SLOT, NULL, 0);
                    p->expected += PHASES;
                    for (unsigned k = 0; k < PHASES; ++k) {
                        crw_visit(p, placement, length, receiver, spacing, ordered(k, PHASES, reverse));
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
        crw_score(result, p);
    accu_probe_capture(CRW_ID, p, offsetof(struct crw_packet, rows) + p->count * sizeof p->rows[0]);
}

static const struct accu_parameter_range crw_ranges[] = {
    {1, 2, 1, "Same page spacings 0-34, forward/reverse"},
    {3, 4, 1, "Same page spacings 35-70, forward/reverse"},
    {5, 6, 1, "Conflicting page spacings 0-34, forward/reverse"},
    {7, 8, 1, "Conflicting page spacings 35-70, forward/reverse"},
};
static const struct accu_parameters crw_parameters = {.ranges = crw_ranges, .range_count = 4};
const struct accu_test_meta accu_meta_4119 = {.parameters = &crw_parameters};
