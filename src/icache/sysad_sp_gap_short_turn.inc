/* Keep GLB1's third-slot read and vary descriptor length independently
 * of its end. Source and destination guards use the prepared byte span. */
enum { STT_ID = 4117, STT_MAGIC = 0x53545431, STT_CAPACITY = 448 };
enum { STT_SETTLED = SDP_NO_DMA - 1 };
static const struct stt_geometry {
    uint16_t lead, length, offset;
} stt_geometries[] = {
    {SDP_NO_DMA, 384, 0},
    {6, 64, 0}, {6, 96, 0}, {6, 120, 0}, {6, 128, 0},
    {24, 192, 0}, {24, 224, 0}, {24, 248, 0}, {24, 256, 0},
    {48, 264, 0}, {48, 272, 0}, {48, 280, 0}, {48, 288, 0},
    {48, 296, 0}, {48, 304, 0}, {48, 312, 0}, {48, 320, 0},
    {48, 328, 0}, {48, 336, 0}, {48, 344, 0}, {48, 352, 0},
    {48, 360, 0}, {48, 368, 0}, {48, 376, 0}, {48, 384, 0},
    {48, 264, 8}, {48, 312, 8}, {48, 320, 8}, {48, 344, 8}, {48, 376, 8},
    {48, 256, 64}, {48, 264, 64}, {48, 288, 64}, {48, 320, 64},
    {STT_SETTLED, 384, 0},
};
enum { STT_GEOMETRIES = sizeof stt_geometries / sizeof stt_geometries[0],
       STT_ROWS = STT_GEOMETRIES * 2 * 2 * PHASES };

struct stt_row {
    struct sig_row sig;
    uint32_t length, offset;
};
struct stt_packet {
    uint32_t magic, version, stride, id, profile, origin, count, expected, flags, elapsed;
    uint32_t local, first_pc, pending_before, pending_after, halted;
    struct stt_row rows[STT_ROWS];
};
#define STT_PACKET (*(struct stt_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof STT_PACKET + 64 <= ACCU_probe_packet_BYTES &&
               offsetof(struct stt_packet, rows) == 60 && sizeof(struct stt_row) == 156 &&
               DMA_DEST + STT_CAPACITY + 8 < (SIP_DMEM & 0xfff) - 8 &&
               STT_CAPACITY + 32 <= ACCU_memory_dma_BYTES &&
               (DMA_SOURCE & 0x7ff) + STT_CAPACITY <= 0x800,
               "STT1 packet, disjoint DMEM and contained source page");

static bool stt_selected(const struct stt_geometry *g, bool compact)
{
    if (!compact)
        return true;
    if (g->offset)
        return false;
    return g->lead == SDP_NO_DMA || g->lead == STT_SETTLED ||
           (g->lead == 6 && (g->length == 64 || g->length == 128)) ||
           (g->lead == 24 && (g->length == 192 || g->length == 256)) ||
           (g->lead == 48 && (g->length == 264 || g->length == 320 ||
                             g->length == 352 || g->length == 376 || g->length == 384));
}

static bool stt_visit(struct stt_packet *p, const struct stt_geometry *g, unsigned placement,
                      unsigned receiver, unsigned phase)
{
    const enum sig_peer peer = placement ? SIG_CONFLICT : SIG_SAME;
    const struct sig_fixture fixture = {p->origin, p->halted,
                                        (DMA_SOURCE & PHYS_MASK) + g->offset, g->length};
    struct stt_row *const r = &p->rows[p->count++];
    sig_prepare_span_at(STT_CAPACITY, fixture.source);
    const bool settled = g->lead == STT_SETTLED;
    if (settled) {
        /* The quiet control needs a primer after the transfer. Complete
           the DMA before the copied sampler warms and finds its BANK edge. */
        sp[2] = fixture.length - 1;
        __asm__ volatile("sync" ::: "memory");
        const uint32_t start = TICKS_READ();
        while ((sp[4] & DMA_FLAGS) && TICKS_READ() - start < TICKS_FROM_MS(2)) {}
        const uint32_t status = sp[4], mem = sp[0], dram = sp[1];
        if (status != fixture.halted || mem != DMA_DEST + fixture.length ||
            dram != fixture.source + fixture.length) {
            *r = (struct stt_row){
                .sig.post.sample = {.lead = g->lead, .form = receiver, .requested_phase = phase,
                    .accepted = placement, .flags = BAD_DMA,
                    .end_status = status, .end_mem = mem, .end_dram = dram},
                .length = g->length, .offset = g->offset,
            };
            return false;
        }
    }
    sig_acquire(&r->sig, &fixture, settled ? SDP_NO_DMA : g->lead, receiver, phase, peer);
    r->length = g->length;
    r->offset = g->offset;
    struct sdp_sample *const s = &r->sig.post.sample;
    s->lead = g->lead;
    s->accepted = placement;
    if (!(s->end_status & DMA_FLAGS)) {
        sig_readback_peers(&r->sig, peer);
        if (verify_dma_offset(DMA_DEST, g->lead == SDP_NO_DMA ? 0 : g->length,
                              STT_CAPACITY, g->offset))
            s->flags |= BAD_DMA;
    }
    return !(s->end_status & DMA_FLAGS);
}

/* BEGIN STT1 SCORE */
static int stt_clock(const struct stt_row *r)
{
    const struct sdp_sample *const s = &r->sig.post.sample;
    if (s->lead == SDP_NO_DMA || s->lead == STT_SETTLED)
        return grt_clocks[s->accepted][s->form == GRT_MI].quiet[s->phase % 3];

    /* A compact description of the qualified terminal cases. Work
       in half CPU clocks until projecting the measured opening phase. */
    static const int terminal_base[] = {87, 96, 105};
    static const int ordered_floor[] = {102, 159, 216};
    const unsigned packet = (r->length - 1) / 128;
    const int terminal = terminal_base[packet] + 3 * (r->length / 8) + 3 * s->accepted;
    const int floor = ordered_floor[packet] + 15 * s->accepted;
    const int half = (terminal > floor ? terminal : floor) - 2 * s->lead + (s->form == GRT_VI ? 15 : 0);
    const unsigned residue = s->phase % 3;
    return (half + 1) / 2 - (residue == 1) - (residue == 2 && (half & 1));
}

static void stt_score(struct accu_result *result, struct stt_packet *p)
{
    if (!p->count || p->count != p->expected)
        p->flags |= BAD_SETUP;
    for (unsigned i = 0; i < p->count; ++i) {
        struct stt_row *const r = &p->rows[i];
        struct sdp_sample *const s = &r->sig.post.sample;
        if (!s->flags) {
            if (s->value != (s->form == GRT_MI ? p->pending_before : SIG_VI_SEED))
                s->flags |= BAD_RETURN;
            s->flags |= sdp_post_check(&r->sig.post, &sdp_forms[SDP_DI], SDP_FIRST);
        }
        p->flags |= s->flags;
    }
    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;
    for (unsigned i = 0; i < p->count; ++i) {
        const struct stt_row *const r = &p->rows[i];
        const int clocks = stt_clock(r);
        accu_timing_check(result, r->sig.post.sample.clocks, clocks, clocks);
    }
}
/* END STT1 SCORE */

static void test_sp_gap_short_turn(struct accu_result *result)
{
    const unsigned profile = accu_test_argument();
    const bool reverse = profile == REVERSE;
    const unsigned bytes = 4 * (accu_sip_end - accu_sip_start);
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~0xff01u);
    struct stt_packet *const p = &STT_PACKET;
    memset(p, 0, offsetof(struct stt_packet, rows));
    p->magic = STT_MAGIC;
    p->version = 2;
    p->stride = sizeof p->rows[0];
    p->id = STT_ID;
    p->profile = profile;
    p->elapsed = TICKS_READ();
    p->local = DMA_DEST;
    p->first_pc = pc(accu_sip_first);
    if (profile > REVERSE || bytes > ACCU_grant_release_code_BYTES ||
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
    for (unsigned j = 0; j < 2; ++j) {
        const unsigned placement = ordered(j, 2, reverse);
        for (unsigned i = 0; i < STT_GEOMETRIES; ++i) {
            const struct stt_geometry *const g = &stt_geometries[ordered(i, STT_GEOMETRIES, reverse)];
            if (!stt_selected(g, !profile))
                continue;
            for (unsigned f = 0; f < 2; ++f) {
                const unsigned receiver = GRT_MI + ordered(f, 2, reverse);
                grt_install(g->lead != SDP_NO_DMA && g->lead != STT_SETTLED, receiver, bytes);
                p->expected += PHASES;
                for (unsigned k = 0; k < PHASES; ++k)
                    if (!stt_visit(p, g, placement, receiver, ordered(k, PHASES, reverse)))
                        goto settled;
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
        stt_score(result, p);
    accu_probe_capture(STT_ID, p, offsetof(struct stt_packet, rows) + p->count * sizeof p->rows[0]);
}

static const struct accu_parameter_range stt_ranges[] = {
    {FORWARD, REVERSE, 1, "Packet lengths and equal-end source offsets, reciprocal orders"},
};
static const struct accu_parameters stt_parameters = {.ranges = stt_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_4117 = {.parameters = &stt_parameters};
