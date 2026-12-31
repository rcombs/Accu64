/* The same two issue slots now cross SP local memory with different peers.
 * VR4300 UM §§4.9, 12.2.3–5, 12.6.3–4 describe the CPU interface. These
 * witnesses measure the destinations after release, not internal grants. */
enum {
    SPP_TEST_ID = 4104, SPP_MAGIC = 0x53505031, /* SPP1 */
    SPP_AI_MASK = 4, SPP_MI_CLEAR_AI = 0x10, SPP_MI_SET_AI = 0x20,
    SPP_VI_SEED = 0x3fe, SPP_VI_DATA = 0x3ff,
    SPP_SEM_DATA = 0x5e80, SPP_BAD_PEER = 0x100,
};

enum spp_form {
    SPP_FIRST, SPP_SECOND, SPP_DD, SPP_DI, SPP_RAM, SPP_MI, SPP_VI, SPP_SEM,
    SPP_RAM_FIRST, SPP_VI_FIRST, SPP_BUSY_FIRST, SPP_BUSY_TAIL, SPP_FORMS,
};
enum spp_peer { SPP_NO_PEER, SPP_RDRAM, SPP_MI_MASK, SPP_VI_COMPARE, SPP_SP_SEMAPHORE };
static const struct sdp_peer spp_targets[] = {
    [SPP_RDRAM] = {SIP_RAM, SDP_RAM_WORD},
    [SPP_MI_MASK] = {0xa430000cu, SPP_MI_SET_AI},
    [SPP_VI_COMPARE] = {0xa440000cu, SPP_VI_DATA},
    [SPP_SP_SEMAPHORE] = {0xa404001cu, SPP_SEM_DATA},
};

static const struct spp_case {
    enum spp_peer peer;
    uint8_t sp_slot, peer_slot;
} spp_cases[] = {
    [SPP_FIRST] = {SPP_NO_PEER, 0, 0}, [SPP_SECOND] = {SPP_NO_PEER, 1, 0},
    [SPP_DD] = {SPP_NO_PEER, 0, 0}, [SPP_DI] = {SPP_NO_PEER, 0, 0},
    [SPP_RAM] = {SPP_RDRAM, 0, 1}, [SPP_MI] = {SPP_MI_MASK, 0, 1},
    [SPP_VI] = {SPP_VI_COMPARE, 0, 1}, [SPP_SEM] = {SPP_SP_SEMAPHORE, 0, 1},
    [SPP_RAM_FIRST] = {SPP_RDRAM, 1, 0}, [SPP_VI_FIRST] = {SPP_VI_COMPARE, 1, 0},
};
static const uint16_t spp_leads[] = {SDP_NO_DMA, 0, 32, 72, 76, 78, 80, 82, 84, SIP_LEAD};
enum { SPP_LEADS = sizeof spp_leads / sizeof spp_leads[0],
       SPP_ROWS = SPP_LEADS * SPP_FORMS * PHASES };

struct spp_row {
    struct sdp_row post;
    uint32_t mi_mask, vi_compare, semaphore, pending;
};
struct spp_packet {
    uint32_t magic, version, stride, id, profile, origin, count, expected, flags, elapsed;
    uint32_t local, first_pc, pending_before, pending_after, saved_mask, saved_sem, halted;
    struct spp_row rows[SPP_ROWS];
};
#define SPP_PACKET (*(struct spp_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof SPP_PACKET + 64 <= ACCU_probe_packet_BYTES &&
               sizeof(struct spp_row) == 148 && offsetof(struct spp_packet, rows) == 68 &&
               offsetof(struct live, peer_addr) == SPP_PEER_ADDR &&
               offsetof(struct live, peer_data) == SPP_PEER_DATA,
               "SPP1 packet and copied sampler layout");

extern const uint32_t accu_spp_peer_setup[], accu_spp_peer_setup_end[], accu_spp_peer_load[];

static void spp_install(bool dma, unsigned form, unsigned bytes)
{
    uint32_t image[ACCU_grant_release_code_BYTES / 4];
    memcpy(image, accu_sip_start, bytes);
    if (!dma)
        image[accu_sip_offer - accu_sip_start] = 0;
    image[accu_sdp_first_data - accu_sip_start] = accu_sdp_ops[0];
    image[accu_sdp_last_data - accu_sip_start] = accu_sdp_ops[1];

    /* Address and data are resident registers before the unchanged gate.
       Patch only the preparation slots in this copy of the SIP1 image. */
    uint32_t *const setup = image + (accu_spp_peer_setup - accu_sip_start);
    memset(setup, 0, 4 * (accu_spp_peer_setup_end - accu_spp_peer_setup));
    memcpy(setup, accu_spp_peer_load, 2 * sizeof *setup);
    uint32_t *const slots = image + (accu_sip_first - accu_sip_start);
    if (form >= SPP_BUSY_FIRST) {
        const unsigned slot = form == SPP_BUSY_FIRST ? 0 : 2;
        slots[slot] = accu_sdp_ops[5];
        slots[slot + 1] = 0; /* Keep the slot after SP_STATUS empty. */
    } else {
        const struct spp_case *const arm = &spp_cases[form];
        slots[arm->sp_slot] = accu_sdp_ops[2];
        if (form == SPP_DD || form == SPP_DI)
            slots[1] = accu_sdp_ops[3] | (form == SPP_DI ? SDP_IMEM : 0);
        if (arm->peer)
            slots[arm->peer_slot] = accu_sdp_ops[4];
    }
    install_cut(image, slots + 4, bytes);
}

static void spp_restore(void)
{
    const struct spp_packet *const p = &SPP_PACKET;
    uint32_t mask = 0;
    for (unsigned i = 0; i < 6; ++i)
        mask |= (p->saved_mask & (1u << i) ? 2u : 1u) << (2 * i);
    *words(spp_targets[SPP_MI_MASK].addr) = mask;
    sp[7] = 0;
    if (p->saved_sem)
        (void)sp[7];
    accu_probe_restore_sp_video();
}

static void spp_readback(struct sdp_row *post, unsigned local, enum spp_peer peer)
{
    const unsigned f = post->sample.form;
    const unsigned posts = f >= SPP_BUSY_FIRST ? 0 : f == SPP_DD || f == SPP_DI ? SDP_BOTH : 1;
    const struct sdp_form form = {.posts = posts, .last_bank = f == SPP_DI, .ram = peer == SPP_RDRAM};
    sdp_read_posts(post, &form);
    if (verify_dma(local, post->sample.lead == SDP_NO_DMA ? 0 : DMA_MAX))
        post->sample.flags |= BAD_DMA;
    sdp_read_ram(post, &form);
}

static void spp_visit(struct spp_packet *p, unsigned lead, unsigned f, unsigned phase)
{
    const enum spp_peer peer = f < SPP_BUSY_FIRST ? spp_cases[f].peer : SPP_NO_PEER;
    volatile uint32_t *const mask = words(spp_targets[SPP_MI_MASK].addr);
    volatile uint32_t *const compare = words(spp_targets[SPP_VI_COMPARE].addr);
    /* AI has no active buffer and CPU interrupts are masked. The raw
       pending bits and every other enable must stay fixed. */
    *mask = SPP_MI_CLEAR_AI;
    *compare = SPP_VI_SEED;   /* Both compare values lie beyond the NTSC field. */
    (void)sp[7];              /* Reads set the semaphore before the timed clear. */
    sdp_prepare(p->local);
    struct spp_row *const r = &p->rows[p->count++];
    memset(r, 0, sizeof *r);
    sdp_acquire(&r->post.sample, p->local, p->origin, lead, phase, f, DMA_MAX, false,
                spp_targets[peer]);
    r->mi_mask = *mask;
    r->vi_compare = *compare;
    r->semaphore = sp[7];
    r->pending = *mi;
    if (!(r->post.sample.end_status & DMA_FLAGS))
        spp_readback(&r->post, p->local, peer);
}

static unsigned spp_grade(const struct spp_row *r, uint32_t halted, uint32_t pending, uint32_t saved_mask)
{
    const struct sdp_sample *const sample = &r->post.sample;
    const unsigned f = sample->form;
    if (sample->end_status != halted || r->pending != pending)
        return BAD_IRQ;
    const enum spp_peer peer = f < SPP_BUSY_FIRST ? spp_cases[f].peer : SPP_NO_PEER;
    const uint32_t mask = (saved_mask & ~SPP_AI_MASK) | (peer == SPP_MI_MASK ? SPP_AI_MASK : 0u);
    if (r->mi_mask != mask ||
        r->vi_compare != (peer == SPP_VI_COMPARE ? SPP_VI_DATA : SPP_VI_SEED) ||
        r->semaphore != (peer == SPP_SP_SEMAPHORE ? 0u : 1u))
        return SPP_BAD_PEER;
    if (f >= SPP_BUSY_FIRST) {
        const unsigned release = f == SPP_BUSY_FIRST ? 84 : 82;
        const bool busy = sample->lead < release;
        if (sample->value != (halted | (busy ? 4u : 0u)))
            return BAD_RETURN;
        return sdp_post_check(&r->post, &sdp_forms[SDP_DD], SDP_SEEDS);
    }
    if (f == SPP_DD || f == SPP_DI) {
        const struct sdp_form *const pair = &sdp_forms[f == SPP_DD ? SDP_DD : SDP_DI];
        const enum sdp_publication publication =
            sdp_expected_pair(sample, pair->first_bank, pair->last_bank, pair->ram);
        return sdp_post_check(&r->post, pair, publication);
    }
    const enum sdp_publication publication = f == SPP_SEM && sample->lead < 76 ? SDP_SEEDS : SDP_FIRST;
    return sdp_post_check(&r->post, &sdp_forms[SDP_FIRST_D], publication);
}

static unsigned spp_clocks(const struct sdp_sample *r)
{
    if (r->form < SPP_BUSY_FIRST)
        return 5;
    const unsigned residue = r->form == SPP_BUSY_FIRST ? 0 : 1;
    return 26 + (r->phase % 3 == residue);
}

static bool spp_default(unsigned lead, unsigned form)
{
    if (lead == SDP_NO_DMA || lead == 0 || lead == 76 || lead == 82 || lead == 84)
        return true;
    if (lead == 72)
        return form == SPP_FIRST || form == SPP_SEM;
    return lead == 78 && (form == SPP_DD || form == SPP_DI);
}

static void spp_score_packet(struct accu_result *result, struct spp_packet *p)
{
    if (p->count != p->expected)
        p->flags |= BAD_SETUP;
    for (unsigned i = 0; i < p->count; ++i) {
        struct spp_row *const r = &p->rows[i];
        if (!r->post.sample.flags)
            r->post.sample.flags |= spp_grade(r, p->halted, p->pending_before, p->saved_mask);
        p->flags |= r->post.sample.flags;
    }
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        for (unsigned i = 0; i < p->count; ++i) {
            const struct sdp_sample *const r = &p->rows[i].post.sample;
            const unsigned expected = spp_clocks(r);
            accu_timing_check(result, r->clocks, expected, expected);
        }
}

static void test_sp_post_peer(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const unsigned profile = accu_test_argument();
    const bool reverse = profile == REVERSE;
    const unsigned bytes = 4 * (accu_sip_end - accu_sip_start);
    struct spp_packet *const p = &SPP_PACKET;
    memset(p, 0, offsetof(struct spp_packet, rows));
    p->magic = SPP_MAGIC;
    p->version = 2;
    p->stride = sizeof p->rows[0];
    p->id = SPP_TEST_ID;
    p->profile = profile;
    p->elapsed = TICKS_READ();
    p->first_pc = pc(accu_sip_first);
    p->local = DMA_DEST;
    for (unsigned i = 0; i < SPP_LEADS; ++i)
        for (unsigned f = 0; f < SPP_FORMS; ++f)
            if (profile || spp_default(spp_leads[i], f))
                p->expected += PHASES;
    C0_WRITE_STATUS(C0_STATUS() & ~0xff01u);
    p->saved_mask = *words(spp_targets[SPP_MI_MASK].addr);
    if (bytes > ACCU_grant_release_code_BYTES || (p->saved_mask & ~0x3fu) ||
        !accu_guard_rcp_origin(&p->origin) || (*ri & ~RI_BANK) != RI_CONFIG ||
        accu_refresh_devices_busy() || !accu_probe_claim_sp_video(result)) {
        p->flags = BAD_SETUP;
        goto finish;
    }

    p->saved_sem = sp[7];
    accu_on_cleanup(spp_restore);
    *words(spp_targets[SPP_VI_COMPARE].addr) = SPP_VI_SEED;
    if (!accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        goto finish;
    }
    p->halted = sp[4];
    p->pending_before = *mi;
    seed_memory();
    for (unsigned i = 0; i < SPP_LEADS; ++i) {
        const unsigned lead = spp_leads[ordered(i, SPP_LEADS, reverse)];
        for (unsigned j = 0; j < SPP_FORMS; ++j) {
            const unsigned f = ordered(j, SPP_FORMS, reverse);
            if (!profile && !spp_default(lead, f))
                continue;
            spp_install(lead != SDP_NO_DMA, f, bytes);
            for (unsigned k = 0; k < PHASES; ++k) {
                spp_visit(p, lead, f, ordered(k, PHASES, reverse));
                if (p->rows[p->count - 1].post.sample.end_status & DMA_FLAGS)
                    goto settled;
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
        spp_score_packet(result, p);
    accu_probe_capture(SPP_TEST_ID, p, offsetof(struct spp_packet, rows) + p->count * sizeof p->rows[0]);
}

static const struct accu_parameter_range spp_ranges[] = {
    {FORWARD, REVERSE, 1, "Peer-isolation matrix in forward or reverse order"},
};
static const struct accu_parameters spp_parameters = {.ranges = spp_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_4104 = {.parameters = &spp_parameters};
