/* GRT1's timed A/SW/LW body with a fixed gap destination. Only the
 * last RDRAM access in the separate primer changes. */
enum {
    GRR_ID = 4115, GRR_MAGIC = 0x47525231, /* GRR1 */
    GRR_BAD_TAG = 0x400, GRR_BAD_BACKING = 0x800, GRR_BAD_DWELL = 0x1000,
    GRR_RI_AGE = SIP_RI_AGE - 56,
};
enum grr_mode { GRR_HIT, GRR_CLEAN, GRR_DIRTY, GRR_REMOTE, GRR_MODES };
enum { GRR_SAME_LINE = SIG_PRIME, GRR_OTHER_LINE = SIG_PRIME + 0x800,
       GRR_REMOTE_LINE = 0xa0201a10u };
static const unsigned grr_addresses[] = {
    [GRR_HIT] = GRR_SAME_LINE, [GRR_CLEAN] = GRR_OTHER_LINE,
    [GRR_DIRTY] = GRR_OTHER_LINE, [GRR_REMOTE] = GRR_REMOTE_LINE,
};
enum { GRR_SP_BIT = 1 << GRT_SP, GRR_MI_BIT = 1 << GRT_MI, GRR_VI_BIT = 1 << GRT_VI,
       GRR_ALL_READS = GRR_SP_BIT | GRR_MI_BIT | GRR_VI_BIT };
/* These receiver/lead families match in both primer-duration classes.
 * A short primer also admits the exact GRT1 curve at the other cuts. */
static const struct grr_cut { uint16_t lead, timing; } grr_cuts[] = {
    {SDP_NO_DMA, GRR_ALL_READS},
    {6, GRR_SP_BIT | GRR_MI_BIT},
    {10, GRR_SP_BIT | GRR_VI_BIT}, {11, GRR_VI_BIT}, {12, GRR_SP_BIT | GRR_VI_BIT},
    {24, 0}, {38, GRR_MI_BIT},
    {39, GRR_VI_BIT}, {40, GRR_SP_BIT | GRR_VI_BIT}, {41, GRR_SP_BIT | GRR_VI_BIT},
    {48, GRR_MI_BIT}, {SIP_LEAD, GRR_ALL_READS},
};
enum { GRR_LEADS = sizeof grr_cuts / sizeof grr_cuts[0],
       GRR_ROWS = GRR_LEADS * GRR_MODES * GRT_RECEIVERS * PHASES };

struct grr_row {
    struct sig_row sig;
    uint32_t tag_before, tag_after, cached, backing[4];
};
struct grr_packet {
    uint32_t magic, version, stride, id, profile, origin, count, expected, flags, elapsed;
    uint32_t local, first_pc, pending_before, pending_after, halted;
    struct grr_row rows[GRR_ROWS];
};
#define GRR_PACKET (*(struct grr_packet *)ACCU_SCRATCH(probe_packet))
#define GRR_LIVE_INDEX (ACCU_cop1_zero_live_OFFSET & 0x1fffu)
#define GRR_DISJOINT(address) (((address) & 0x1fffu) + 16 <= GRR_LIVE_INDEX || \
                               ((address) & 0x1fffu) >= GRR_LIVE_INDEX + sizeof LIVE)
_Static_assert(sizeof GRR_PACKET + 64 <= ACCU_probe_packet_BYTES &&
               sizeof(struct grr_row) == 176 && offsetof(struct grr_packet, rows) == 60 &&
               offsetof(struct live, launch) == GRR_TAG_BEFORE &&
               offsetof(struct live, release_lo) == GRR_TAG_AFTER &&
               offsetof(struct live, release_hi) == GRR_CACHED &&
               GRR_DISJOINT(GRR_SAME_LINE) && GRR_DISJOINT(GRR_OTHER_LINE) &&
               GRR_DISJOINT(GRR_REMOTE_LINE), "GRR1 packet and disjoint live cache lines");

extern const uint32_t accu_grr_prime[], accu_grr_dirty[], accu_grr_prime_end[];
extern const uint32_t accu_sip_ri_age[];

static void grr_install(bool dma, enum grr_mode mode, unsigned receiver, unsigned bytes)
{
    const unsigned address = grr_addresses[mode] & 0xdfffffffu;
    uint32_t image[ACCU_grant_release_code_BYTES / 4];
    grt_init_image(image, dma, receiver, bytes);
    /* Start the longer prelude earlier to recover GRT1's RI offer age. */
    const unsigned ri_age_slot = accu_sip_ri_age - accu_sip_start;
    image[ri_age_slot] = (image[ri_age_slot] & 0xffff0000u) | GRR_RI_AGE;
    sig_patch_prelude(image, SIG_HELPER_SLOT, accu_grr_prime, accu_grr_prime_end - accu_grr_prime, false);
    uint32_t *const slots = image + (accu_sip_first - accu_sip_start);
    uint32_t *const prime = slots + SIG_HELPER_SLOT;
    prime[0] = (prime[0] & 0xffff0000u) | (address >> 16);
    prime[1] = (prime[1] & 0xffff0000u) | (address & 0xffffu);
    if (mode != GRR_DIRTY)
        prime[accu_grr_dirty - accu_grr_prime] = 0;
    install_cut(image, slots + 4, bytes);
}

static uint32_t grr_expected_word(unsigned word)
{
    return seed(0x680 + word);
}

static void grr_visit(struct grr_packet *p, enum grr_mode mode, unsigned lead,
                      unsigned receiver, unsigned phase)
{
    const unsigned address = grr_addresses[mode];
    void *const cached = (void *)(address & 0xdfffffffu);
    volatile uint32_t *const line = words(address);
    data_cache_hit_writeback_invalidate(cached, 16);
    for (unsigned i = 0; i < 4; ++i)
        line[i] = grr_expected_word(i);
    sig_prepare();
    const struct sig_fixture fixture = {p->origin, p->halted, DMA_SOURCE & PHYS_MASK, DMA_MAX};
    struct grr_row *const r = &p->rows[p->count++];
    sig_acquire_cut(&r->sig, &fixture, lead, receiver, phase, SIG_SAME, false);
    struct sdp_sample *const s = &r->sig.post.sample;
    s->accepted = mode;
    r->tag_before = LIVE.launch;
    r->tag_after = LIVE.release_lo;
    r->cached = LIVE.release_hi;
    if (!(s->end_status & DMA_FLAGS)) {
        sig_readback_peers(&r->sig, SIG_SAME);
        if (verify_dma(DMA_DEST, lead == SDP_NO_DMA ? 0 : DMA_MAX))
            s->flags |= BAD_DMA;
        for (unsigned i = 0; i < 4; ++i)
            r->backing[i] = line[i];
    }
    data_cache_hit_invalidate(cached, 16);
}

/* BEGIN GRR1 SCORE */
static unsigned grr_data(const struct grr_row *r, const struct grr_packet *p)
{
    const struct sdp_sample *const s = &r->sig.post.sample;
    const unsigned mode = s->accepted;
    const uint32_t tag = ((grr_addresses[mode] & 0x1ffff000u) >> 4) | 0xc0u;
    unsigned flags = sdp_post_check(&r->sig.post, &sdp_forms[SDP_DI], SDP_FIRST);
    if ((r->tag_before & 0x0fffffc0u) != tag || (r->tag_after & 0x0fffffc0u) != tag)
        flags |= GRR_BAD_TAG;
    if (r->cached != grr_expected_word(0) || r->sig.prime[2] != grr_expected_word(1))
        flags |= GRR_BAD_BACKING;
    for (unsigned i = 0; i < 4; ++i) {
        const uint32_t expected = mode == GRR_DIRTY && i == 1 ?
                                  (uint32_t)GRR_DIRTY_HI << 16 : grr_expected_word(i);
        if (r->backing[i] != expected)
            flags |= GRR_BAD_BACKING;
    }
    const uint32_t dwell = s->offer[0] - r->sig.prime[1];
    if (dwell < 24 || dwell > 110 || r->sig.prime[1] - r->sig.prime[0] > 80 ||
        r->sig.prime[0] - s->bank[1] < GRR_RI_AGE)
        flags |= GRR_BAD_DWELL;
    if (s->form == GRT_MI && s->value != p->pending_before)
        flags |= BAD_RETURN;
    if (s->form == GRT_VI && s->value != SIG_VI_SEED)
        flags |= BAD_RETURN;
    const uint32_t sp_status = (p->halted & ~0x10u) | (grt_sp_busy(s) ? 4u : 0u);
    if (s->form == GRT_SP && (s->value & ~0x10u) != sp_status)
        flags |= BAD_RETURN;
    return flags;
}

static bool grr_expected_clocks(const struct grr_row *r, int *clocks)
{
    const struct sdp_sample *const s = &r->sig.post.sample;
    if (s->accepted == GRR_REMOTE)
        return false;
    /* The independent backing-read/writeback bracket separates the
       ordinary primer from the longer service class before the offer. */
    const uint32_t span = r->sig.prime[1] - r->sig.prime[0];
    const bool ordinary_primer = span <= (s->accepted == GRR_DIRTY ? 24u : 21u);
    for (unsigned i = 0; i < GRR_LEADS; ++i) {
        if (grr_cuts[i].lead != s->lead ||
            (!ordinary_primer && !(grr_cuts[i].timing & (1u << s->form))))
            continue;
        *clocks = grt_clock(s, s->accepted != GRR_HIT) + (s->accepted == GRR_DIRTY ? 3 : 0);
        return true;
    }
    return false;
}

static void grr_score(struct accu_result *result, struct grr_packet *p)
{
    if (!p->count || p->count != p->expected)
        p->flags |= BAD_SETUP;
    for (unsigned i = 0; i < p->count; ++i) {
        struct grr_row *const r = &p->rows[i];
        if (!r->sig.post.sample.flags)
            r->sig.post.sample.flags = grr_data(r, p);
        p->flags |= r->sig.post.sample.flags;
    }
    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;
    for (unsigned i = 0; i < p->count; ++i) {
        const struct grr_row *const r = &p->rows[i];
        int clocks;
        if (grr_expected_clocks(r, &clocks))
            accu_timing_check(result, r->sig.post.sample.clocks, clocks, clocks);
    }
}
/* END GRR1 SCORE */

static bool grr_selected(unsigned lead, enum grr_mode mode, bool compact)
{
    if (!compact)
        return true;
    return mode != GRR_REMOTE && (lead == SDP_NO_DMA || lead == SIP_LEAD ||
                                  lead == 6 || lead == 24 || lead == 39 || lead == 48);
}

static void test_sp_gap_row_release(struct accu_result *result)
{
    const unsigned profile = accu_test_argument();
    const bool reverse = profile == REVERSE;
    const unsigned bytes = 4 * (accu_sip_end - accu_sip_start);
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~0xff01u);
    struct grr_packet *const p = &GRR_PACKET;
    memset(p, 0, offsetof(struct grr_packet, rows));
    p->magic = GRR_MAGIC;
    p->version = 1;
    p->stride = sizeof p->rows[0];
    p->id = GRR_ID;
    p->profile = profile;
    p->elapsed = TICKS_READ();
    p->local = DMA_DEST;
    p->first_pc = pc(accu_sip_first);
    if (bytes > ACCU_grant_release_code_BYTES || !accu_guard_rcp_origin(&p->origin) ||
        (*ri & ~RI_BANK) != RI_CONFIG || accu_refresh_devices_busy() ||
        !accu_probe_claim_sp_video(result)) {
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
    for (unsigned m = 0; m < GRR_MODES; ++m) {
        const enum grr_mode mode = ordered(m, GRR_MODES, reverse);
        for (unsigned i = 0; i < GRR_LEADS; ++i) {
            const unsigned lead = grr_cuts[ordered(i, GRR_LEADS, reverse)].lead;
            if (!grr_selected(lead, mode, !profile))
                continue;
            for (unsigned f = 0; f < GRT_RECEIVERS; ++f) {
                const unsigned receiver = ordered(f, GRT_RECEIVERS, reverse);
                grr_install(lead != SDP_NO_DMA, mode, receiver, bytes);
                p->expected += PHASES;
                for (unsigned k = 0; k < PHASES; ++k) {
                    grr_visit(p, mode, lead, receiver, ordered(k, PHASES, reverse));
                    if (p->rows[p->count - 1].sig.post.sample.end_status & DMA_FLAGS)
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
        grr_score(result, p);
    accu_probe_capture(GRR_ID, p, offsetof(struct grr_packet, rows) + p->count * sizeof p->rows[0]);
}

static const struct accu_parameter_range grr_ranges[] = {
    {FORWARD, REVERSE, 1, "Full primer and receiver matrix, reciprocal orders"},
};
static const struct accu_parameters grr_parameters = {.ranges = grr_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_4115 = {.parameters = &grr_parameters};
