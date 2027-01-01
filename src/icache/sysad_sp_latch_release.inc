/* CRW1's copied A/RAM/status path isolates the SP input latch from the
 * dependent return time. VR4300 UM §§12.6–7 separates CPU write issue
 * from the following read. RCP SP_STATUS exposes IO_FULL and DMA_BUSY
 * at different bits. */
enum {
    IFL_ID = 4122, IFL_MAGIC = 0x49464c31, /* IFL1 */
    IFL_FULL = 0x10, IFL_BUSY = 4, IFL_SAMPLE_MASK = IFL_FULL | IFL_BUSY,
    IFL_BAD_FULL = 0x400, IFL_BAD_BUSY = 0x800, IFL_BAD_AGE = 0x1000,
    IFL_ROWS = 1590, IFL_SPILL_SLOT = 24, IFL_MAX_SPACING = 78, IFL_LONG_SHIFT = 21,
};
enum ifl_post { IFL_NEUTRAL, IFL_DMEM, IFL_IMEM, IFL_POSTS };
enum ifl_mode { IFL_SINGLE, IFL_SECOND_ONLY, IFL_DOUBLE, IFL_WRITE_B };
enum ifl_transfer { IFL_QUIET, IFL_TERMINAL, IFL_SUCCESSOR, IFL_SETTLED, IFL_LONG, IFL_TRANSFERS };
static const uint16_t ifl_lengths[] = {0, 128, 136, 136, 256};

struct ifl_row {
    struct sig_row sig;
    uint8_t transfer, spacing, post, mode;
    uint32_t status2, tap[2];
};
struct ifl_packet {
    uint32_t magic, version, stride, id, profile, origin, count, expected, flags, elapsed;
    uint32_t local, first_pc, pending_before, pending_after, halted;
    struct ifl_row rows[IFL_ROWS];
};
#define IFL_PACKET (*(struct ifl_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof IFL_PACKET + 64 <= ACCU_probe_packet_BYTES &&
               offsetof(struct ifl_packet, rows) == 60 && sizeof(struct ifl_row) == 164 &&
               IFL_SPILL_SLOT >= 4 && CRW_LEAD + IFL_SPILL_SLOT + 9 < SIP_LEAD &&
               IFL_MAX_SPACING + 6 <= CRW_PRIME_SLOT &&
               offsetof(struct live, launch) == AOW_LAUNCH &&
               offsetof(struct live, release_lo) == AOW_RELEASE_LO,
               "IFL1 packet and deferred observation slots");

extern const uint32_t accu_ifl_taps[], accu_ifl_taps_end[], accu_ifl_save[], accu_ifl_save_end[];

static void ifl_install_at(unsigned transfer, unsigned post, unsigned mode,
                           unsigned spacing, unsigned bytes, int primer_slot, unsigned close_slot)
{
    uint32_t image[ACCU_grant_release_code_BYTES / 4];
    grt_init_image(image, transfer != IFL_QUIET, GRT_SP, bytes);
    sig_patch_prelude(image, primer_slot, NULL, 0, true);
    uint32_t *const slots = image + (accu_sip_first - accu_sip_start);
    if (post == IFL_NEUTRAL)
        slots[0] = 0;
    if (post == IFL_IMEM)
        slots[0] |= SDP_IMEM;

    const uint32_t load = slots[2], use = slots[3];
    slots[2] = slots[3] = 0;
    if (mode == IFL_SINGLE) {
        slots[2 + spacing] = load;
        slots[3 + spacing] = use;
    }
    if (mode == IFL_WRITE_B) {
        image[accu_sdp_last_data - accu_sip_start] = accu_sdp_ops[1];
        slots[2 + spacing] = accu_sdp_ops[3] | (post == IFL_IMEM ? 0 : SDP_IMEM);
    }

    if (mode == IFL_SECOND_ONLY || mode == IFL_DOUBLE) {
        if (mode == IFL_DOUBLE) {
            slots[2] = load;
            slots[3] = use;
        }
        memcpy(slots + spacing - 3, accu_ifl_taps, 4 * (accu_ifl_taps_end - accu_ifl_taps));

        /* The late load/use pair can approach the primer image. Move
           the close and spill into the warmed, unused lead-six runway. */
        uint32_t *const save = image + (accu_sip_open - accu_sip_start)
                                     - CRW_LEAD - IFL_SPILL_SLOT;
        uint32_t *const close = save - 9;
        memcpy(save, accu_ifl_save, 4 * (accu_ifl_save_end - accu_ifl_save));
        save[2] = sig_jump(pc(accu_sip_spill));
        save[3] = 0;
        memcpy(close, accu_sip_close, 7 * sizeof *close);
        close[7] = sig_jump(SIP_CODE + 4 * (save - image));
        close[8] = 0;
        slots[4 + spacing] = sig_jump(SIP_CODE + 4 * (close - image));
        slots[5 + spacing] = 0;
        accu_install_code((void *)SIP_CODE, image, bytes);
    } else {
        install_cut(image, slots + close_slot, bytes);
    }
}

static void ifl_install(unsigned transfer, unsigned post, unsigned mode,
                        unsigned spacing, unsigned bytes)
{
    ifl_install_at(transfer, post, mode, spacing, bytes, CRW_PRIME_SLOT, CRW_CLOSE_SLOT);
}

static void ifl_visit(struct ifl_packet *p, unsigned transfer, unsigned post,
                      unsigned mode, unsigned placement, unsigned spacing, unsigned phase)
{
    const unsigned length = ifl_lengths[transfer];
    const unsigned lead = transfer == IFL_SETTLED ? SIP_LEAD : length ? CRW_LEAD : SDP_NO_DMA;
    const enum sig_peer peer = placement ? SIG_CONFLICT : SIG_SAME;
    const struct sig_fixture fixture = {
        p->origin, p->halted, DMA_SOURCE & PHYS_MASK, length ? length : DMA_MAX,
    };
    struct ifl_row *const r = &p->rows[p->count++];
    sig_prepare();
    sig_acquire(&r->sig, &fixture, lead, GRT_SP, phase, peer);
    r->transfer = transfer;
    r->post = post;
    r->mode = mode;
    r->spacing = spacing;
    struct sdp_sample *const s = &r->sig.post.sample;
    s->accepted = placement;
    r->status2 = mode == IFL_SECOND_ONLY || mode == IFL_DOUBLE ? LIVE.drain : 0;
    r->tap[0] = mode == IFL_SECOND_ONLY || mode == IFL_DOUBLE ? LIVE.launch : 0;
    r->tap[1] = mode == IFL_SECOND_ONLY || mode == IFL_DOUBLE ? LIVE.release_lo : 0;
    if (!(s->end_status & DMA_FLAGS)) {
        sig_readback_peers(&r->sig, peer);
        if (verify_dma(DMA_DEST, length))
            s->flags |= BAD_DMA;
    }
}

/* BEGIN IFL1 SCORE */
static unsigned ifl_busy_edge(unsigned placement, unsigned phase)
{
    static const uint8_t busy_fall[2][3] = {{55, 54, 55}, {54, 53, 53}};
    return busy_fall[placement][phase % 3];
}

static unsigned ifl_full_edge(unsigned placement, unsigned post, unsigned phase)
{
    static const uint8_t imem_fall[2][3] = {{63, 62, 62}, {61, 60, 61}};
    return post == IFL_IMEM ? imem_fall[placement][phase % 3] : ifl_busy_edge(placement, phase) + 3;
}

static unsigned ifl_bits(unsigned transfer, unsigned placement, unsigned post,
                         unsigned phase, unsigned spacing)
{
    if (transfer != IFL_SUCCESSOR && transfer != IFL_LONG)
        return 0;
    /* The 120 additional bytes move both sampled DMEM edges by
       21 CPU slots. The longer descriptor is used for the read pair. */
    const unsigned delta = transfer == IFL_LONG ? IFL_LONG_SHIFT : 0;
    return (spacing < ifl_busy_edge(placement, phase) + delta ? IFL_BUSY : 0) |
           (post && spacing < ifl_full_edge(placement, post, phase) + delta ? IFL_FULL : 0);
}

static unsigned ifl_age(const struct ifl_row *r)
{
    const uint32_t *const start = r->sig.post.sample.stamp;
    return 2 * (r->tap[0] - start[2]) + (r->tap[1] - r->tap[0]) - (start[1] - start[0]) + 5;
}

static unsigned ifl_grade(const struct ifl_row *r, unsigned halted)
{
    const struct sdp_sample *const s = &r->sig.post.sample;
    const bool paired = r->mode == IFL_SECOND_ONLY || r->mode == IFL_DOUBLE;
    const bool first = r->mode == IFL_SINGLE || r->mode == IFL_DOUBLE;
    const unsigned base = halted & ~IFL_SAMPLE_MASK;
    unsigned bad = 0;
    unsigned bit_difference = 0;
    if (first ? (s->value & ~IFL_SAMPLE_MASK) != base : s->value != SDP_FIRST_WORD)
        bad |= BAD_RETURN;
    if (first)
        bit_difference |= s->value ^ ifl_bits(r->transfer, s->accepted, r->post, s->phase,
                                             paired ? 0 : r->spacing);
    if (paired) {
        if ((r->status2 & ~IFL_SAMPLE_MASK) != base)
            bad |= BAD_RETURN;
        unsigned spacing = r->spacing;
        if (r->mode == IFL_DOUBLE) {
            const unsigned residue = s->phase % 3;
            /* The first read/use delays the second tap by the part of
               its fixed close curve beyond the five unstalled slots. */
            const unsigned quiet = r->post ? grt_clocks[s->accepted][0].quiet[residue] :
                                           sif_neutral_quiet[s->accepted][0][residue];
            spacing += r->transfer == IFL_QUIET ? quiet - 5 :
                                                ifl_busy_edge(s->accepted, s->phase) + 12;
        }
        if (r->tap[1] - r->tap[0] < 1 || r->tap[1] - r->tap[0] > 2 || ifl_age(r) != spacing + 3)
            bad |= IFL_BAD_AGE;
        bit_difference |= r->status2 ^ ifl_bits(r->transfer, s->accepted, r->post, s->phase, spacing);
    }
    if (bit_difference & IFL_FULL)
        bad |= IFL_BAD_FULL;
    if (bit_difference & IFL_BUSY)
        bad |= IFL_BAD_BUSY;

    const struct sdp_form *form = &sdp_forms[r->post == IFL_IMEM ? SDP_ID : SDP_DI];
    if (r->mode == IFL_WRITE_B) {
        static const uint8_t b_loss[2][3] = {{58, 57, 57}, {56, 55, 56}};
        static const uint8_t b_recovery[2][2][3] = {
            {{61, 60, 60}, {65, 64, 65}},
            {{59, 58, 59}, {64, 63, 63}},
        };
        static const uint8_t imem_redirect[2][3] = {{62, 61, 62}, {61, 60, 60}};
        const unsigned residue = s->phase % 3;
        const bool survives = r->post && (r->transfer != IFL_SUCCESSOR ||
            r->spacing > ifl_full_edge(s->accepted, r->post, s->phase));
        const bool last = !r->post || r->transfer != IFL_SUCCESSOR ||
            r->spacing < b_loss[s->accepted][residue] ||
            r->spacing >= b_recovery[s->accepted][r->post == IFL_IMEM][residue];
        enum sdp_publication map = SDP_SEEDS;
        if (last)
            map = survives ? SDP_PAIR : SDP_LAST;
        else if (survives)
            map = SDP_FIRST;
        /* A narrow window replaces the data at A's address. Earlier
           IMEM cases can leave both words at their seeds. */
        else if (r->post == IFL_DMEM || r->spacing >= imem_redirect[s->accepted][residue])
            map = SDP_LAST_AT_FIRST;
        bad |= sdp_post_check(&r->sig.post, form, map);
    } else {
        bad |= sdp_post_check(&r->sig.post, form, r->post ? SDP_FIRST : SDP_SEEDS);
    }
    return bad;
}

static void ifl_score(struct accu_result *result, struct ifl_packet *p)
{
    if (!p->count || p->count != p->expected)
        p->flags |= BAD_SETUP;
    for (unsigned i = 0; i < p->count; ++i) {
        struct ifl_row *const r = &p->rows[i];
        if (!r->sig.post.sample.flags)
            r->sig.post.sample.flags = ifl_grade(r, p->halted);
        p->flags |= r->sig.post.sample.flags;
    }
    accu_exact(result, p->flags, 0);
}
/* END IFL1 SCORE */

static bool ifl_selected(unsigned profile, unsigned transfer, unsigned mode,
                         unsigned post, unsigned spacing)
{
    const bool successor = transfer == IFL_SUCCESSOR;
    if (!profile) {
        if (mode == IFL_SINGLE)
            return transfer != IFL_LONG &&
                (spacing == 54 || (successor && (spacing == 0 || spacing == 62)));
        if (mode == IFL_WRITE_B)
            return successor && post && (spacing == 54 || spacing == (post == IFL_IMEM ? 63 : 58));
        return transfer == IFL_LONG && post == IFL_DMEM &&
            (mode == IFL_DOUBLE ? spacing == 9 : spacing >= 74 && spacing <= 76);
    }
    if (profile <= 2)
        return mode == IFL_SINGLE && transfer != IFL_LONG &&
            (spacing == 0 || spacing == 54 || spacing == 62 ||
            (successor && (spacing == 34 || spacing == 44 || (spacing >= 45 && spacing <= 64) || spacing == 70)));
    if (profile <= 4) {
        if ((mode != IFL_SECOND_ONLY && mode != IFL_DOUBLE) || post == IFL_IMEM)
            return false;
        if (transfer == IFL_QUIET)
            return spacing == 60;
        if (!successor && transfer != IFL_LONG)
            return false;
        if (mode == IFL_DOUBLE)
            return spacing >= 7 && spacing <= 15;
        return (successor && spacing >= 50 && spacing <= 64) ||
               (spacing >= 74 && spacing <= IFL_MAX_SPACING);
    }
    return mode == IFL_WRITE_B && transfer != IFL_LONG &&
        ((successor && (spacing <= 2 || spacing == 4 || spacing == 8 ||
                       spacing == 16 || spacing == 24 || spacing == 34 ||
                       (spacing >= 44 && spacing <= 70))) ||
         (!successor && (spacing == 0 || spacing == 54)));
}

static void test_sp_latch_release(struct accu_result *result)
{
    const unsigned profile = accu_test_argument();
    const bool reverse = profile && !(profile & 1);
    const unsigned bytes = 4 * (accu_sip_end - accu_sip_start);
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~0xff01u);
    struct ifl_packet *const p = &IFL_PACKET;
    memset(p, 0, offsetof(struct ifl_packet, rows));
    p->magic = IFL_MAGIC;
    p->version = 1;
    p->stride = sizeof p->rows[0];
    p->id = IFL_ID;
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
    sig_seed();
    for (unsigned j = 0; j < 2; ++j) {
        const unsigned placement = ordered(j, 2, reverse);
        for (unsigned d = 0; d < IFL_TRANSFERS; ++d) {
            const unsigned transfer = ordered(d, IFL_TRANSFERS, reverse);
            for (unsigned i = 0; i <= IFL_MAX_SPACING; ++i) {
                const unsigned spacing = ordered(i, IFL_MAX_SPACING + 1, reverse);
                for (unsigned a = 0; a < IFL_POSTS; ++a) {
                    const unsigned post = ordered(a, IFL_POSTS, reverse);
                    for (unsigned m = 0; m <= IFL_WRITE_B; ++m) {
                        const unsigned mode = ordered(m, IFL_WRITE_B + 1, reverse);
                        if (!ifl_selected(profile, transfer, mode, post, spacing))
                            continue;
                        if (p->count + PHASES > IFL_ROWS) {
                            p->flags |= BAD_SETUP;
                            goto settled;
                        }
                        ifl_install(transfer, post, mode, spacing, bytes);
                        p->expected += PHASES;
                        for (unsigned k = 0; k < PHASES; ++k) {
                            ifl_visit(p, transfer, post, mode, placement, spacing, ordered(k, PHASES, reverse));
                            if (p->rows[p->count - 1].sig.post.sample.end_status & DMA_FLAGS)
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
        ifl_score(result, p);
    accu_probe_capture(IFL_ID, p, offsetof(struct ifl_packet, rows) + p->count * sizeof p->rows[0]);
}

static const struct accu_parameter_range ifl_ranges[] = {
    {1, 2, 1, "Single SP_STATUS cuts, forward/reverse"},
    {3, 4, 1, "First read present and omitted, forward/reverse"},
    {5, 6, 1, "Second SP local post, forward/reverse"},
};
static const struct accu_parameters ifl_parameters = {.ranges = ifl_ranges, .range_count = 3};
const struct accu_test_meta accu_meta_4122 = {.parameters = &ifl_parameters};
