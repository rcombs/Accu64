/* Use the SDP1 offer PC and three-slot train for both DMA directions.
 * VR4300 UM §§12.6.3–4 distinguishes CPU writes from acceptance.
 * The post map and sampled SP_STATUS are the observable endpoints. */
enum {
    SDR_ID = 4106, SDR_MAGIC = 0x53445231, /* SDR1 */
    SDR_LONG = 512, SDR_ROWS = 1650,
    SDR_FIRST_SCOPE = 1, SDR_LAST_SCOPE = 8,
    SDR_RAM_DATA = 1, SDR_RAM_GUARD = 2, SDR_SP_DATA = 4, SDR_SP_GUARD = 8,
};

struct sdr_geometry { uint16_t bytes; bool outward; };
extern const uint32_t accu_sdr_write_offer[];
static const struct sdr_geometry sdr_geometry[] = {
    {DMA_MAX, false}, {DMA_MAX, true}, {SDR_LONG, false}, {SDR_LONG, true},
};

struct sdr_row {
    struct sdp_row post;
    uint16_t bytes;
    uint8_t outward, bank;
    uint32_t dma_flags, dram_edge[2], sp_edge[2];
};
struct sdr_packet {
    uint32_t magic, version, stride, id, profile, origin, count, expected, flags, elapsed;
    uint32_t dma_address, first_pc, pending_before, pending_after;
    struct sdr_row rows[SDR_ROWS];
};
#define SDR_PACKET (*(struct sdr_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(SDR_LONG % 8 == 0 && SDR_LONG + 32 < ACCU_memory_dma_BYTES &&
               DMA_DEST + SDR_LONG + 8 < (SIP_DMEM & 0xfff) - 4 &&
               sizeof SDR_PACKET + 64 <= ACCU_probe_packet_BYTES &&
               sizeof(struct sdr_row) == 156 && offsetof(struct sdr_packet, rows) == 56,
               "SDR1 disjoint DMA ranges and packet layout");

static volatile uint32_t *sdr_ram(void)
{
    return words(KSEG1 | (DMA_SOURCE & PHYS_MASK));
}

static volatile uint32_t *sdr_local(unsigned local)
{
    return words(0xa4000000u + local);
}

static uint32_t sdr_dram_seed(int word)
{
    return seed(0x204 + word);
}

static uint32_t sdr_sp_seed(int word)
{
    return seed(0x102 + word);
}

static void sdr_prepare(unsigned local)
{
    sdp_prepare_posts();
    *words(SIP_RAM) = seed(0x404);
    volatile uint32_t *const dram = sdr_ram(), *const target = sdr_local(local);
    for (int i = -4; i < SDR_LONG / 4 + 4; ++i)
        dram[i] = sdr_dram_seed(i);
    for (int i = -2; i < SDR_LONG / 4 + 2; ++i)
        target[i] = sdr_sp_seed(i);
    sp[0] = local;
    sp[1] = DMA_SOURCE & PHYS_MASK;
    __asm__ volatile("sync" ::: "memory");
    (void)sp[4];
}

static uint32_t sdr_expected_dram(int word, unsigned bytes, bool outward)
{
    return outward && word >= 0 && word * 4 < (int)bytes ? sdr_sp_seed(word) : sdr_dram_seed(word);
}

static uint32_t sdr_expected_sp(int word, unsigned bytes, bool outward)
{
    /* Preserve SDP1's transferred data pattern at the published offsets. */
    return !outward && word >= 0 && word * 4 < (int)bytes ? sdr_dram_seed(word) : sdr_sp_seed(word);
}

static void sdr_read_dma(struct sdr_row *r, unsigned local)
{
    const unsigned bytes = r->post.sample.lead == SDP_NO_DMA ? 0 : r->bytes;
    const volatile uint32_t *const dram = sdr_ram(), *const target = sdr_local(local);
    for (int i = -4; i < SDR_LONG / 4 + 4; ++i)
        if (dram[i] != sdr_expected_dram(i, bytes, r->outward))
            r->dma_flags |= i >= 0 && i * 4 < (int)bytes ? SDR_RAM_DATA : SDR_RAM_GUARD;
    for (int i = -2; i < SDR_LONG / 4 + 2; ++i)
        if (target[i] != sdr_expected_sp(i, bytes, r->outward))
            r->dma_flags |= i >= 0 && i * 4 < (int)bytes ? SDR_SP_DATA : SDR_SP_GUARD;
    const unsigned last = r->bytes / 4 - 1;
    r->dram_edge[0] = dram[0];
    r->dram_edge[1] = dram[last];
    r->sp_edge[0] = target[0];
    r->sp_edge[1] = target[last];
    if (r->dma_flags)
        r->post.sample.flags |= BAD_DMA;
}

static void sdr_visit(struct sdr_packet *p, unsigned lead, unsigned form,
                      unsigned phase, unsigned geometry, unsigned bank)
{
    const struct sdr_geometry g = sdr_geometry[geometry];
    const unsigned local = DMA_DEST + bank * SDP_IMEM;
    struct sdr_row *const r = &p->rows[p->count];
    *r = (struct sdr_row){.bytes = g.bytes, .outward = g.outward, .bank = bank};
    sdr_prepare(local);
    sdp_acquire(&r->post.sample, local, p->origin, lead, phase, form, g.bytes,
                sdp_forms[form].posts == SDP_STATUS, (struct sdp_peer){0});
    if (!(r->post.sample.end_status & DMA_FLAGS)) {
        sdp_read_posts(&r->post, &sdp_forms[form]);
        sdp_read_ram(&r->post, &sdp_forms[form]);
        sdr_read_dma(r, local);
    }
    p->flags |= r->post.sample.flags;
    p->count++;
}

struct sdr_release {
    uint8_t dmem[3], imem[3];
};

struct sdr_timing {
    uint8_t first_edge, first_pair, ram_edge, late_ram;
    uint8_t busy_through[2][3];
    const struct sdr_release *release;
};

/* At these measured openings the post address and data can separate.
   An IMEM anomaly publishes the neighbor copy for II and no words
   for ID. The DMA's direction and size select the measured aperture. */
#define SDR_THREE(value) {value, value, value}
/* The tables below have entries for the two-clock steps between the
   first affected pair and the first fully settled pair. */

static const struct sdr_release sdr_in_320[] = {
    {SDR_THREE(SDP_LAST_AT_FIRST), SDR_THREE(SDP_IMEM_LAST_WITH_COPIED_NEIGHBOR)},
    {{SDP_FIRST, SDP_PAIR, SDP_FIRST}, SDR_THREE(SDP_IMEM_LAST_WITH_COPIED_NEIGHBOR)},
    {SDR_THREE(SDP_PAIR), {SDP_LAST_AT_FIRST, SDP_LAST_AT_FIRST, SDP_IMEM_LAST_WITH_COPIED_NEIGHBOR}},
    {SDR_THREE(SDP_PAIR), SDR_THREE(SDP_FIRST)},
};

/* The 320-byte outward and 512-byte inward release maps agree
   after their independently measured 60-clock displacement. */
static const struct sdr_release sdr_shared_release[] = {
    {{SDP_LAST_AT_FIRST, SDP_LAST_AT_FIRST, SDP_LAST},
     {SDP_IMEM_LAST_WITH_COPIED_NEIGHBOR, SDP_IMEM_LAST_WITH_COPIED_NEIGHBOR, SDP_LAST}},
    {SDR_THREE(SDP_FIRST), SDR_THREE(SDP_IMEM_LAST_WITH_COPIED_NEIGHBOR)},
    {SDR_THREE(SDP_PAIR), {SDP_IMEM_LAST_WITH_COPIED_NEIGHBOR, SDP_LAST_AT_FIRST,
                         SDP_IMEM_LAST_WITH_COPIED_NEIGHBOR}},
    {SDR_THREE(SDP_PAIR), {SDP_FIRST, SDP_FIRST, SDP_LAST_AT_FIRST}},
};

static const struct sdr_release sdr_out_512[] = {
    {{SDP_LAST_AT_FIRST, SDP_FIRST, SDP_LAST_AT_FIRST}, SDR_THREE(SDP_IMEM_LAST_WITH_COPIED_NEIGHBOR)},
    {{SDP_PAIR, SDP_PAIR, SDP_FIRST}, SDR_THREE(SDP_IMEM_LAST_WITH_COPIED_NEIGHBOR)},
    {SDR_THREE(SDP_PAIR), SDR_THREE(SDP_LAST_AT_FIRST)},
    {SDR_THREE(SDP_PAIR), {SDP_FIRST, SDP_PAIR, SDP_FIRST}},
};

static const struct sdr_timing sdr_timing[] = {
    {76, 84, 40, 0, {{82, 82, 82}, {80, 80, 80}}, sdr_in_320},
    {56, 64, 34, 0, {{62, 64, 62}, {60, 60, 62}}, sdr_shared_release},
    {116, 124, 68, 1 << 2, {{122, 124, 122}, {120, 120, 122}}, sdr_shared_release},
    {96, 104, 60, (1 << 0) | (1 << 2), {{102, 102, 102}, {100, 100, 100}}, sdr_out_512},
};
#undef SDR_THREE

static unsigned sdr_index(const struct sdr_row *r)
{
    return 2 * (r->bytes == SDR_LONG) + r->outward;
}

static enum sdp_publication sdr_pair(const struct sdr_row *r, const struct sdp_form *form)
{
    const struct sdr_timing *const g = &sdr_timing[sdr_index(r)];
    const unsigned lead = r->post.sample.lead, residue = r->post.sample.phase % 3;
    if (lead >= g->first_pair)
        return SDP_PAIR;
    if (form->ram)
        return lead >= g->ram_edge + 2u * !!(g->late_ram & (1u << residue)) ? SDP_PAIR : SDP_LAST;
    if (lead < g->first_edge)
        return SDP_LAST;

    const struct sdr_release *const edge = &g->release[(lead - g->first_edge) / 2];
    const unsigned state = form->first_bank ? edge->imem[residue] : edge->dmem[residue];
    return state == SDP_IMEM_LAST_WITH_COPIED_NEIGHBOR && !form->last_bank ? SDP_SEEDS : state;
}

static unsigned sdr_score(const struct sdr_row *r)
{
    const struct sdp_row *const post = &r->post;
    const struct sdp_form *const form = &sdp_forms[post->sample.form];
    const unsigned bad_dma = r->dma_flags ? BAD_DMA : 0;
    if (form->posts == SDP_STATUS) {
        const struct sdr_timing *const g = &sdr_timing[sdr_index(r)];
        const bool busy = post->sample.lead <= g->busy_through[!!form->last_slot][post->sample.phase % 3];
        return bad_dma | sdp_post_check(post, form, SDP_SEEDS) | (!!(post->sample.value & 4) != busy ? BAD_RETURN : 0);
    }
    const enum sdp_publication map = form->posts == SDP_BOTH ? sdr_pair(r, form) : form->posts;
    return bad_dma | sdp_post_check(post, form, map);
}

enum {
    SDR_STATUS_FORMS = (1u << SDP_BUSY_FIRST) | (1u << SDP_BUSY_THIRD),
    SDR_SINGLE_FORMS = ((1u << SDP_DD) - 1) & ~SDR_STATUS_FORMS,
    SDR_PAIR_FORMS = ((1u << SDP_DI_GAP) - 1) & ~((1u << SDP_DD) - 1),
    SDR_GAP_FORMS = ((1u << SDP_FORMS) - 1) & ~((1u << SDP_DI_GAP) - 1),
    SDR_ALL_FORMS = (1u << SDP_FORMS) - 1,
    SDR_ALL_PHASES = (1u << PHASES) - 1,
    SDR_TRIPLET = (1u << 3) - 1,
};

struct sdr_block {
    uint16_t first, last, forms;
    uint8_t phases, geometry, bank;
};

static void sdr_block(struct sdr_packet *p, const struct sdr_block *b, unsigned code_bytes, bool reverse)
{
    const unsigned leads = 1 + (b->last - b->first) / 2;
    unsigned count = leads * __builtin_popcount(b->forms) * __builtin_popcount(b->phases);
    if (count > SDR_ROWS - p->expected) {
        p->flags |= BAD_SETUP;
        return;
    }
    p->expected += count;
    for (unsigned i = 0; i < leads && !p->flags; ++i) {
        const unsigned lead = b->first + 2 * ordered(i, leads, reverse);
        const uint32_t offer = lead != SDP_NO_DMA ?
            (sdr_geometry[b->geometry].outward ? *accu_sdr_write_offer : *accu_sip_offer) : 0;
        for (unsigned j = 0; j < SDP_FORMS && !p->flags; ++j) {
            const unsigned form = ordered(j, SDP_FORMS, reverse);
            if (!(b->forms & (1u << form)))
                continue;
            sdp_install_offer(offer, &sdp_forms[form], code_bytes);
            for (unsigned k = 0; k < PHASES && !p->flags; ++k) {
                const unsigned phase = ordered(k, PHASES, reverse);
                if (b->phases & (1u << phase))
                    sdr_visit(p, lead, form, phase, b->geometry, b->bank);
            }
        }
    }
}

static void sdr_scope(struct sdr_packet *p, unsigned geometry, unsigned code_bytes, bool reverse)
{
    const struct sdr_timing *const g = &sdr_timing[geometry];
    const unsigned edge = g->first_edge, settled = g->first_pair;
    const unsigned gap = g->ram_edge;
    const unsigned long_forms = sdr_geometry[geometry].bytes == SDR_LONG ? SDR_PAIR_FORMS | SDR_STATUS_FORMS : 0;
    const struct sdr_block blocks[] = {
        {SDP_NO_DMA, SDP_NO_DMA, SDR_ALL_FORMS, SDR_ALL_PHASES, geometry, 0},
        {0, 0, SDR_ALL_FORMS, SDR_ALL_PHASES, geometry, 0},
        {16, 16, SDR_ALL_FORMS, SDR_ALL_PHASES, geometry, 0},
        {56, 56, long_forms, 1, geometry, 0},
        {gap - 2, gap + 2, SDR_GAP_FORMS, SDR_ALL_PHASES, geometry, 0},
        {edge - 2, edge - 2, SDR_SINGLE_FORMS, SDR_ALL_PHASES, geometry, 0},
        {edge - 2, settled + 4, SDR_PAIR_FORMS | SDR_STATUS_FORMS | SDR_GAP_FORMS, SDR_ALL_PHASES, geometry, 0},
        {SIP_LEAD, SIP_LEAD, SDR_ALL_FORMS, SDR_ALL_PHASES, geometry, 0},
        {0, 0, SDR_ALL_FORMS, SDR_TRIPLET, geometry, 1},
        {gap, gap, SDR_GAP_FORMS, SDR_TRIPLET, geometry, 1},
        {edge, settled + 4, SDR_PAIR_FORMS | SDR_STATUS_FORMS, SDR_TRIPLET, geometry, 1},
        {SIP_LEAD, SIP_LEAD, SDR_ALL_FORMS, SDR_TRIPLET, geometry, 1},
    };
    const unsigned count = sizeof blocks / sizeof blocks[0];
    for (unsigned i = 0; i < count && !p->flags; ++i)
        sdr_block(p, &blocks[ordered(i, count, reverse)], code_bytes, reverse);
}

static void sdr_compact(struct sdr_packet *p, unsigned code_bytes)
{
    const struct sdr_block sham = {SDP_NO_DMA, SDP_NO_DMA, SDR_ALL_FORMS, 1, 0, 0};
    sdr_block(p, &sham, code_bytes, false);
    for (unsigned geometry = 0; geometry < 4 && !p->flags; ++geometry) {
        const struct sdr_timing *const g = &sdr_timing[geometry];
        const unsigned edge = g->first_edge, settled = g->first_pair, gap = g->ram_edge;
        const unsigned late_forms = (1u << SDP_ID) | (1u << SDP_II) | SDR_STATUS_FORMS;
        /* Hold the launch age at 56 while extending the busy plateau
           with length. Short transfers already cover their own edge. */
        if (sdr_geometry[geometry].bytes == SDR_LONG) {
            const struct sdr_block long_live = {56, 56, SDR_PAIR_FORMS | SDR_STATUS_FORMS, 1, geometry, 0};
            sdr_block(p, &long_live, code_bytes, false);
        }
        const struct sdr_block blocks[] = {
            {0, 0, SDR_ALL_FORMS, 1, geometry, 0},
            {gap, gap, SDR_GAP_FORMS, g->late_ram ? SDR_TRIPLET : 1, geometry, 0},
            {edge, edge, SDR_PAIR_FORMS, SDR_TRIPLET, geometry, 0},
            {settled - 2, settled - 2, late_forms, SDR_TRIPLET, geometry, 0},
            {settled + 2, settled + 2, SDR_PAIR_FORMS | SDR_STATUS_FORMS, 1, geometry, 0},
        };
        for (unsigned i = 0; i < sizeof blocks / sizeof blocks[0] && !p->flags; ++i)
            sdr_block(p, &blocks[i], code_bytes, false);
    }
}

static void sdr_run(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct sdr_packet *const p = &SDR_PACKET;
    memset(p, 0, offsetof(struct sdr_packet, rows));
    const unsigned profile = accu_test_argument();
    const unsigned code_bytes = 4 * (accu_sip_end - accu_sip_start);
    p->magic = SDR_MAGIC;
    p->version = 1;
    p->stride = sizeof p->rows[0];
    p->id = SDR_ID;
    p->profile = profile;
    p->elapsed = TICKS_READ();
    p->first_pc = pc(accu_sip_first);
    p->dma_address = DMA_SOURCE & PHYS_MASK;
    C0_WRITE_STATUS(C0_STATUS() & ~0xff01u);
    if (profile > SDR_LAST_SCOPE || code_bytes > ACCU_grant_release_code_BYTES ||
        !accu_guard_rcp_origin(&p->origin) ||
        (*ri & ~RI_BANK) != RI_CONFIG || accu_refresh_devices_busy() ||
        !accu_probe_claim_sp_video(result) || !accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
    } else {
        p->pending_before = *mi;
        seed_memory();
        data_cache_hit_writeback_invalidate((void *)(DMA_SOURCE - 16), SDR_LONG + 32);
        if (profile)
            sdr_scope(p, (profile - 1) / 2, code_bytes, !(profile & 1));
        else
            sdr_compact(p, code_bytes);
        p->pending_after = *mi;
        if (p->pending_after != p->pending_before || accu_refresh_devices_busy())
            p->flags |= BAD_IRQ;
    }
    p->elapsed = TICKS_READ() - p->elapsed;
    if (result->kind != ACCU_FAULT) {
        if (!p->flags)
            for (unsigned i = 0; i < p->count; ++i) {
                struct sdr_row *const r = &p->rows[i];
                r->post.sample.flags |= sdr_score(r);
                p->flags |= r->post.sample.flags;
            }
        if (p->count != p->expected)
            p->flags |= BAD_SETUP;
        accu_exact(result, p->flags, 0);
    }
    accu_probe_capture(SDR_ID, p, offsetof(struct sdr_packet, rows) + p->count * sizeof p->rows[0]);
}

static const struct accu_parameter_range sdr_ranges[] = {
    {SDR_FIRST_SCOPE, SDR_LAST_SCOPE, 1, "Both SP DMA directions and lengths in reciprocal orders"},
};
static const struct accu_parameters sdr_parameters = {
    .ranges = sdr_ranges, .range_count = sizeof sdr_ranges / sizeof sdr_ranges[0],
};
const struct accu_test_meta accu_meta_4106 = {.parameters = &sdr_parameters};

#undef SDR_PACKET
