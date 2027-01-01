/* GRT1's third-slot cut at fixed runways. The contested packet stays
 * full-sized when the descriptor adds an eight-byte successor. */
enum { GLB_ID = 4116, GLB_MAGIC = 0x474c4231, GLB_CAPACITY = 392 }; /* GLB1 */
enum { GLB_FIRST_LEAD = 6, GLB_SECOND_LEAD = 24, GLB_THIRD_LEAD = 48 };
static const struct glb_geometry {
    uint16_t lead, length;
} glb_geometries[] = {
    {SDP_NO_DMA, GLB_CAPACITY},
    {GLB_FIRST_LEAD, 128}, {GLB_FIRST_LEAD, 136}, {GLB_FIRST_LEAD, 256}, {GLB_FIRST_LEAD, 320},
    {GLB_SECOND_LEAD, 256}, {GLB_SECOND_LEAD, 264}, {GLB_SECOND_LEAD, 320},
    {GLB_THIRD_LEAD, 384}, {GLB_THIRD_LEAD, 392},
    {SIP_LEAD, GLB_CAPACITY},
};
enum {
    GLB_GEOMETRIES = sizeof glb_geometries / sizeof glb_geometries[0],
    GLB_ROWS = GLB_GEOMETRIES * 2 * 2 * PHASES,
};

struct glb_row {
    struct sig_row sig;
    uint32_t length;
};
struct glb_packet {
    uint32_t magic, version, stride, id, profile, origin, count, expected, flags, elapsed;
    uint32_t local, first_pc, pending_before, pending_after, halted;
    struct glb_row rows[GLB_ROWS];
};
#define GLB_PACKET (*(struct glb_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof GLB_PACKET + 64 <= ACCU_probe_packet_BYTES &&
               offsetof(struct glb_packet, rows) == 60 && sizeof(struct glb_row) == 152 &&
               DMA_DEST + GLB_CAPACITY + 8 < (SIP_DMEM & 0xfff) - 8 &&
               GLB_CAPACITY + 40 <= ACCU_memory_dma_BYTES,
               "GLB1 wire layout and non-overlapping DMA guards");

static void glb_visit(struct glb_packet *p, const struct glb_geometry *g, unsigned placement,
                      unsigned receiver, unsigned phase)
{
    const enum sig_peer peer = placement ? SIG_CONFLICT : SIG_SAME;
    const struct sig_fixture fixture = {p->origin, p->halted, DMA_SOURCE & PHYS_MASK, g->length};
    struct glb_row *const r = &p->rows[p->count++];
    struct sdp_sample *const s = &r->sig.post.sample;
    sig_prepare_span(GLB_CAPACITY);
    sig_acquire(&r->sig, &fixture, g->lead, receiver, phase, peer);
    r->length = g->length;
    s->accepted = placement;
    if (!(s->end_status & DMA_FLAGS)) {
        sig_readback_peers(&r->sig, peer);
        if (verify_dma_span(DMA_DEST, g->lead == SDP_NO_DMA ? 0 : g->length, GLB_CAPACITY))
            s->flags |= BAD_DMA;
    }
}

/* BEGIN GLB1 SCORE */
/* Absolute clocks with a queued successor, by packet, RAM placement,
 * receiver (VI/MI), and realized opening residue. Only the same-page
 * VI read changes when the descriptor ends at the contested packet. */
static const uint8_t glb_continued[][2][2][3] = {
    {{{72, 71, 72}, {62, 61, 61}}, {{71, 70, 70}, {63, 62, 63}}},
    {{{83, 82, 82}, {72, 71, 72}}, {{81, 80, 81}, {74, 73, 73}}},
    {{{87, 86, 87}, {77, 76, 76}}, {{86, 85, 85}, {78, 77, 78}}},
};

static int glb_clock(const struct glb_row *r)
{
    const struct sdp_sample *const s = &r->sig.post.sample;
    const unsigned packet = s->lead == GLB_FIRST_LEAD ? 0 : s->lead == GLB_SECOND_LEAD ? 1 : 2;
    const bool terminal_hit_vi = r->length == 128 * (packet + 1) && !s->accepted && s->form == GRT_VI;
    return glb_continued[packet][s->accepted][s->form == GRT_MI][s->phase % 3] -
        (terminal_hit_vi ? 3 : 0);
}

static void glb_score(struct accu_result *result, struct glb_packet *p)
{
    uint16_t quiet[2][2][PHASES] = {0};
    if (p->count != p->expected)
        p->flags |= BAD_SETUP;
    for (unsigned i = 0; i < p->count; ++i) {
        struct glb_row *const r = &p->rows[i];
        struct sdp_sample *const s = &r->sig.post.sample;
        if (!s->flags) {
            if (s->value != (s->form == GRT_MI ? p->pending_before : SIG_VI_SEED))
                s->flags |= BAD_RETURN;
            s->flags |= sdp_post_check(&r->sig.post, &sdp_forms[SDP_DI], SDP_FIRST);
            if (s->lead == SDP_NO_DMA)
                quiet[s->accepted][s->form == GRT_MI][s->phase] = s->clocks;
        }
        p->flags |= s->flags;
    }
    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;
    for (unsigned i = 0; i < p->count; ++i) {
        const struct glb_row *const r = &p->rows[i];
        const struct sdp_sample *const s = &r->sig.post.sample;
        const bool mi_read = s->form == GRT_MI;
        const int base = grt_clocks[s->accepted][mi_read].quiet[s->phase % 3];
        if (s->lead == SDP_NO_DMA || s->lead == SIP_LEAD) {
            accu_timing_check(result, s->clocks, base, base);
        } else {
            const int observed = (int)s->clocks - quiet[s->accepted][mi_read][s->phase];
            const int expected = glb_clock(r) - base;
            accu_timing_check(result, observed, expected, expected);
        }
    }
}
/* END GLB1 SCORE */

static void test_sp_gap_last_beat(struct accu_result *result)
{
    const unsigned profile = accu_test_argument();
    const bool reverse = profile == REVERSE;
    const unsigned bytes = 4 * (accu_sip_end - accu_sip_start);
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~0xff01u);
    struct glb_packet *const p = &GLB_PACKET;
    memset(p, 0, offsetof(struct glb_packet, rows));
    p->magic = GLB_MAGIC;
    p->version = 1;
    p->stride = sizeof p->rows[0];
    p->id = GLB_ID;
    p->profile = profile;
    p->elapsed = TICKS_READ();
    p->local = DMA_DEST;
    p->first_pc = pc(accu_sip_first);
    p->expected = GLB_ROWS;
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
    sig_seed_span(GLB_CAPACITY);
    for (unsigned j = 0; j < 2; ++j) {
        const unsigned placement = ordered(j, 2, reverse);
        for (unsigned i = 0; i < GLB_GEOMETRIES; ++i) {
            const struct glb_geometry *const g = &glb_geometries[ordered(i, GLB_GEOMETRIES, reverse)];
            for (unsigned f = 0; f < 2; ++f) {
                const unsigned receiver = GRT_MI + ordered(f, 2, reverse);
                grt_install(g->lead != SDP_NO_DMA, receiver, bytes);
                for (unsigned k = 0; k < PHASES; ++k) {
                    glb_visit(p, g, placement, receiver, ordered(k, PHASES, reverse));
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
        glb_score(result, p);
    accu_probe_capture(GLB_ID, p, offsetof(struct glb_packet, rows) + p->count * sizeof p->rows[0]);
}

static const struct accu_parameter_range glb_ranges[] = {
    {FORWARD, REVERSE, 1, "Both RAM placements and read receivers, reciprocal orders"},
};
static const struct accu_parameters glb_parameters = {.ranges = glb_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_4116 = {.parameters = &glb_parameters};
