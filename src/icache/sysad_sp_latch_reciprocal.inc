/* IFL1's CPU A, RAM store and status/B slots with the DMA destination
 * mirrored. The RSP stays halted. SGI RSP Programmer's Guide p. 95
 * describes single-ported SP memories. The sampled CPU-visible states
 * do not identify the port's private acceptance clock. */
enum {
    IFX_ID = 4127, IFX_MAGIC = 0x49465831, /* IFX1 */
    IFX_ROWS = 1650, IFX_LAST_SPACING = 88, IFX_LONG_CLOSE = 92, IFX_LONG_PRIMER = 52,
};
enum ifx_group { IFX_QUIET, IFX_SAME, IFX_CONFLICT, IFX_LONG, IFX_GROUPS };
enum ifx_observer { IFX_STATUS, IFX_B, IFX_OBSERVERS };

struct ifx_row {
    struct sig_row sig;
    uint8_t group, spacing, post, observer, bank, reserved[3];
};
struct ifx_packet {
    uint32_t magic, version, stride, id, profile, origin, count, expected, flags, elapsed;
    uint32_t local[2], first_pc, pending_before, pending_after, halted;
    struct ifx_row rows[IFX_ROWS];
};
#define IFX_PACKET (*(struct ifx_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof IFX_PACKET + 64 <= ACCU_probe_packet_BYTES &&
               offsetof(struct ifx_packet, rows) == 64 && sizeof(struct ifx_row) == 156 &&
               IFX_LAST_SPACING + 3 < IFX_LONG_CLOSE && IFX_LONG_CLOSE + 9 <= SIP_SLOTS + 4 &&
               IFX_LONG_PRIMER > CRW_LEAD + 16 && IFX_LONG_PRIMER < SIP_LEAD,
               "IFX1 record size and fixed sampler slots");

static void ifx_visit(struct ifx_packet *p, unsigned group, unsigned bank, unsigned post,
                      unsigned observer, unsigned spacing, unsigned phase)
{
    const unsigned local = p->local[bank];
    const unsigned length = group == IFX_QUIET ? 0 : group == IFX_LONG ? 256 : 136;
    const unsigned lead = group == IFX_QUIET ? SDP_NO_DMA : CRW_LEAD;
    const enum sig_peer peer = group == IFX_CONFLICT ? SIG_CONFLICT : SIG_SAME;
    const struct sig_fixture fixture = {p->origin, p->halted, DMA_SOURCE & PHYS_MASK, length ? length : DMA_MAX};
    struct ifx_row *const r = &p->rows[p->count++];
    sig_prepare();
    /* Both ranges are seeded in a fixed order, including the inactive
       bank. Only the final SP_MEM_ADDR selection depends on the arm. */
    sdp_prepare_dma_span_at(p->local[1], DMA_MAX, fixture.source);
    sp[0] = local;
    __asm__ volatile("sync" ::: "memory");
    (void)sp[4];

    sig_acquire_at(&r->sig, &fixture, lead, GRT_SP, phase, peer, true, local);
    r->group = group;
    r->post = post;
    r->observer = observer;
    r->spacing = spacing;
    r->bank = bank;
    struct sdp_sample *const s = &r->sig.post.sample;
    s->accepted = peer == SIG_CONFLICT;
    if (!(s->end_status & DMA_FLAGS)) {
        sig_readback_peers(&r->sig, peer);
        if (verify_dma(local, length) || verify_dma(p->local[bank ^ 1], 0))
            s->flags |= BAD_DMA;
    }
}

static unsigned ifx_grade(const struct ifx_row *r, unsigned halted)
{
    const unsigned mode = r->observer == IFX_STATUS ? IFL_SINGLE : IFL_WRITE_B;
    const bool long_dma = r->group == IFX_LONG;
    /* The 256-byte control uses the same BUSY and IO_FULL edge shift
       as IFL1. Its separately measured post map agrees at the same
       shifted ages. Neither score is indexed by DMA destination. */
    const struct ifl_row sample = {
        .sig = r->sig, .post = r->post, .mode = mode,
        .transfer = r->group == IFX_QUIET ? IFL_QUIET :
                    long_dma && mode == IFL_SINGLE ? IFL_LONG : IFL_SUCCESSOR,
        .spacing = long_dma && mode == IFL_WRITE_B ? r->spacing - IFL_LONG_SHIFT : r->spacing,
    };
    return ifl_grade(&sample, halted);
}

static void ifx_score(struct accu_result *result, struct ifx_packet *p)
{
    if (!p->count || p->count != p->expected)
        p->flags |= BAD_SETUP;
    for (unsigned i = 0; i < p->count; ++i) {
        struct ifx_row *const r = &p->rows[i];
        r->sig.post.sample.flags |= ifx_grade(r, p->halted);
        p->flags |= r->sig.post.sample.flags;
    }
    if (result->kind != ACCU_FAULT)
        accu_exact(result, p->flags, 0);
}

static bool ifx_selected(unsigned profile, unsigned group, unsigned post, unsigned observer, unsigned spacing)
{
    if (profile == 3 && group != IFX_LONG)
        return false;
    if (group == IFX_QUIET)
        return spacing == 54;
    if (observer == IFX_B && post == IFL_NEUTRAL)
        return spacing == 55 || (profile && spacing == 66);
    if (group == IFX_LONG) {
        if (profile)
            return spacing == 72 || spacing == 78 || spacing == 84 || spacing == 88;
        return spacing == 78 || (observer == IFX_STATUS ? spacing == 72 || spacing == 88 : spacing == 84);
    }
    if (group == IFX_CONFLICT) {
        if (profile)
            return spacing == 53 || spacing == 58 || spacing == 64;
        return spacing == 58 || (observer == IFX_STATUS && spacing == 53);
    }
    if (profile)
        return spacing >= 51 && spacing <= 68;
    if (observer == IFX_STATUS)
        return spacing == 53 || spacing == 60 || spacing == 64;
    return post == IFL_DMEM ? spacing == 58 || spacing == 59 || spacing == 61 :
                              spacing == 58 || spacing == 62 || spacing == 63 || spacing == 65;
}

static void test_sp_latch_reciprocal(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const unsigned profile = accu_test_argument();
    const unsigned bytes = 4 * (accu_sip_end - accu_sip_start);
    const bool reverse = profile == 2;
    C0_WRITE_STATUS(C0_STATUS() & ~0xff01u);
    struct ifx_packet *const p = &IFX_PACKET;
    memset(p, 0, offsetof(struct ifx_packet, rows));
    p->magic = IFX_MAGIC;
    p->version = 2;
    p->stride = sizeof p->rows[0];
    p->id = IFX_ID;
    p->profile = profile;
    p->elapsed = TICKS_READ();
    p->local[0] = DMA_DEST;
    p->local[1] = DMA_DEST + SDP_IMEM;
    p->first_pc = pc(accu_sip_first);
    if (profile > 3 || bytes > ACCU_grant_release_code_BYTES ||
        !accu_guard_rcp_origin(&p->origin) || (*ri & ~RI_BANK) != RI_CONFIG ||
        accu_refresh_devices_busy() || !accu_probe_claim_sp_video(result)) {
        p->flags = BAD_SETUP;
        goto capture;
    }
    *words(sig_registers[SIG_VI]) = SIG_VI_SEED;
    if (!accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        goto capture;
    }
    p->pending_before = *mi;
    p->halted = sp[4];
    sig_seed();
    const unsigned phases = profile ? PHASES : PHASES / 2;
    for (unsigned g = 0; g < IFX_GROUPS; ++g) {
        const unsigned group = ordered(g, IFX_GROUPS, reverse);
        const unsigned transfer = group == IFX_QUIET ? IFL_QUIET : IFL_SUCCESSOR;
        for (unsigned i = 0; i <= IFX_LAST_SPACING; ++i) {
            const unsigned spacing = ordered(i, IFX_LAST_SPACING + 1, reverse);
            for (unsigned a = 0; a < IFL_POSTS; ++a) {
                const unsigned post = ordered(a, IFL_POSTS, reverse);
                for (unsigned m = 0; m < IFX_OBSERVERS; ++m) {
                    const unsigned observer = ordered(m, IFX_OBSERVERS, reverse);
                    if (!ifx_selected(profile, group, post, observer, spacing))
                        continue;
                    if (p->count + 2 * phases > IFX_ROWS) {
                        p->flags |= BAD_SETUP;
                        goto settled;
                    }
                    const unsigned mode = observer == IFX_STATUS ? IFL_SINGLE : IFL_WRITE_B;
                    if (group == IFX_LONG) {
                        const int primer = (accu_sip_open - accu_sip_first) - IFX_LONG_PRIMER;
                        ifl_install_at(transfer, post, mode, spacing, bytes, primer, IFX_LONG_CLOSE);
                    } else {
                        ifl_install(transfer, post, mode, spacing, bytes);
                    }
                    p->expected += 2 * phases;
                    for (unsigned b = 0; b < 2; ++b)
                        for (unsigned k = 0; k < phases; ++k) {
                            ifx_visit(p, group, ordered(b, 2, reverse), post, observer, spacing,
                                      ordered(k, phases, reverse));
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
capture:
    p->elapsed = TICKS_READ() - p->elapsed;
    ifx_score(result, p);
    accu_probe_capture(IFX_ID, p, offsetof(struct ifx_packet, rows) + p->count * sizeof p->rows[0]);
}

static const struct accu_parameter_range ifx_ranges[] = {
    {1, 2, 1, "Reciprocal SP DMA destination with status and post cuts"},
    {3, 3, 1, "256-byte DMA destination holdout"},
};
static const struct accu_parameters ifx_parameters = {.ranges = ifx_ranges, .range_count = 2};
const struct accu_test_meta accu_meta_4127 = {.parameters = &ifx_parameters};
