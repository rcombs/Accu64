#define SBC_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.116.span_buffer_coherency")))
#define SBC_DATA __attribute__((section(".rodata.accu64.after_scopes.final.116.span_buffer_coherency")))

enum {
    SBC_MAGIC = 0x53424331, /* SBC1 */
    SBC_MULTI = 0xef082c3f, SBC_COHERENT_BIT = 1 << 23, SBC_BLEND = 0x005045c8,
    SBC_SHORT = 12, SBC_LONG = 48, SBC_COLUMNS = 12, SBC_ROWS = 12,
    SBC_X = 4, SBC_Y = 8, SBC_DX = 26, SBC_DY = 14,
    SBC_PAIR_X = 28, SBC_PAIR_Y = 24,
    SBC_WATCH_DRAW = 8, SBC_CROSS_DRAW = 8, SBC_MODE_SLOT = NCC_LEADING,
    SBC_DRAW_OFFSET = (SBC_MODE_SLOT + 1) * 8,
    SBC_CROSS_OFFSET = SBC_DRAW_OFFSET + SBC_CROSS_DRAW * PTP_TRIANGLE_WORDS * 4 + 8,
    SBC_VIDEO = 2, SBC_MODES = 2, SBC_TIMINGS = 5, SBC_BLEND_TIMINGS = 2,
    SBC_PER_MODE = 2 * SBC_TIMINGS + 2 * SBC_BLEND_TIMINGS,
    SBC_PER_VISIT = SBC_VIDEO * SBC_MODES * SBC_PER_MODE,
    SBC_VISITS = VISITS * SBC_PER_VISIT,
};

enum { SBC_TRAIN_SHORT, SBC_TRAIN_LONG, SBC_OVERLAP, SBC_TOP_ONLY, SBC_PROFILES };
static const struct ncc_cut sbc_train[] SBC_DATA = {
    {96, NCC_CURRENT}, {96, NCC_CREDIT_1}, {128, NCC_EARLY}, {128, NCC_TERMINAL}, {128, NCC_IRQ},
};
static const struct ncc_cut sbc_blend[] SBC_DATA = {{128, NCC_TERMINAL}, {128, NCC_IRQ}};

struct sbc_row {
    struct ncc_row sample;
    uint32_t profile, coherent, draws, mode_high, mode_low, witness[2], painted, normalized;
};
struct sbc_header {
    uint32_t magic, version, count, complete, flags, stride, per_visit, start, end, color, scan, source, code;
    uint32_t multi, bit, opaque_low, blend_low, mode_offset, shared_cut, watch_address;
    uint32_t overlap_address, overlap_other, pitch, height, rows, columns, phase, age, step;
    uint32_t primer_hash, scan_hash, source_hash;
    uint32_t normalized[SBC_PROFILES], settled_hash[SBC_VIDEO][SBC_MODES][SBC_PROFILES];
};
struct sbc_packet {
    struct sbc_header header;
    struct sbc_row rows[SBC_VISITS];
};
#define sbc_report (*(struct sbc_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof(struct sbc_row) == 172 && sizeof(struct sbc_header) == 208 &&
               sizeof sbc_report <= NARROW_LIVE_OFFSET &&
               SBC_DRAW_OFFSET + SBC_LONG * PTP_TRIANGLE_WORDS * 4 + 8 <= NCC_LIST_BYTES &&
               SBC_X + (SBC_COLUMNS - 1) * SBC_DX + SBC_ROWS * NCC_SLOPE < PTP_PITCH &&
               SBC_Y + (SBC_LONG / SBC_COLUMNS - 1) * SBC_DY + SBC_ROWS < PTP_HEIGHT &&
               SBC_DX > SBC_ROWS * NCC_SLOPE && SBC_DY > SBC_ROWS &&
               sizeof sbc_train / sizeof *sbc_train == SBC_TIMINGS &&
               sizeof sbc_blend / sizeof *sbc_blend == SBC_BLEND_TIMINGS,
               "SBC1 nonoverlapping tiles and fixed list and report");

static inline uint32_t sbc_address(unsigned x, unsigned y)
{
    return PTP_COLOR + 2 * (y * PTP_PITCH + x);
}

static inline unsigned sbc_x(unsigned primitive)
{
    return SBC_X + (primitive % SBC_COLUMNS) * SBC_DX;
}

static inline unsigned sbc_y(unsigned primitive)
{
    return SBC_Y + (primitive / SBC_COLUMNS) * SBC_DY;
}

static SBC_CODE uint32_t sbc_list(struct sbc_row *r)
{
    memset(COMMANDS, 0, NCC_LIST_BYTES);
    uint32_t *const mode = COMMANDS + SBC_MODE_SLOT * 2;
    uint32_t *const body = COMMANDS + SBC_DRAW_OFFSET / 4;
    mode[0] = SBC_MULTI;
    mode[1] = r->mode_low;
    if (r->profile < SBC_OVERLAP) {
        for (unsigned i = 0; i < r->draws; ++i)
            ncc_draw(body + i * PTP_TRIANGLE_WORDS, sbc_x(i), sbc_y(i), SBC_ROWS, 0);
    } else {
        /* The top-only control leaves the green primitive at the same
           command address and changes the preceding red triangle to NOPs. */
        if (r->profile == SBC_OVERLAP) {
            ncc_draw(body, SBC_PAIR_X, SBC_PAIR_Y, SBC_ROWS, 0);
            body[9] = 0x80;
        }
        uint32_t *const top = body + PTP_TRIANGLE_WORDS;
        ncc_draw(top, SBC_PAIR_X, SBC_PAIR_Y, SBC_ROWS, 1);
        top[9] = 0x80;
    }
    COMMANDS[NCC_LIST_BYTES / 4 - 2] = 0xe9000000;
    COMMANDS[-1] = COMMANDS[NCC_LIST_BYTES / 4] = NCC_LIST_GUARD;
    r->normalized = hash(COMMANDS, NCC_LIST_BYTES / 4);
    mode[0] = r->mode_high;
    data_cache_hit_writeback(COMMANDS - 1, NCC_LIST_BYTES + 8);
    return hash(UncachedAddr(COMMANDS), NCC_LIST_BYTES / 4);
}

static SBC_CODE void sbc_color(const struct sbc_header *p, struct sbc_row *r)
{
    const volatile uint16_t *const backing = footprint_surface(PTP_COLOR);
    const volatile uint16_t *const pixels = backing + GUARDS;
    const bool train = r->profile < SBC_OVERLAP;
    bool valid = true;
    for (unsigned i = 0; i < GUARDS; ++i)
        valid &= backing[i] == GUARD && backing[PTP_PIXELS + GUARDS + i] == GUARD;

    for (unsigned y = 0; y < PTP_HEIGHT; ++y)
        for (unsigned x = 0; x < PTP_PITCH; ++x) {
            const unsigned dy = y - (train ? SBC_Y : SBC_PAIR_Y);
            const unsigned row = train ? dy % SBC_DY : dy;
            const unsigned dx = x - (train ? SBC_X : SBC_PAIR_X);
            const unsigned column = train ? dx / SBC_DX : 0;
            const unsigned primitive = dy / SBC_DY * SBC_COLUMNS + column;
            const unsigned local_x = train ? dx % SBC_DX : dx;
            const bool tile = train ? x >= SBC_X && column < SBC_COLUMNS && primitive < r->draws :
                              x >= SBC_PAIR_X;
            const bool covered = tile && y >= (train ? SBC_Y : SBC_PAIR_Y) && row < SBC_ROWS &&
                                 local_x < (SBC_ROWS - row) * NCC_SLOPE;
            const uint16_t value = pixels[y * PTP_PITCH + x];
            const bool painted = value != BG;
            r->painted += painted;
            valid &= painted == covered;
            if (train && painted)
                valid &= (value & 0xf800u) >= 0xc000u;
        }

    const uint32_t address = train ? p->watch_address : p->overlap_address;
    const uint32_t other = train ? address + 8 : p->overlap_other;
    const volatile uint32_t *const words = (const volatile uint32_t *)pixels;
    r->witness[0] = words[(address - PTP_COLOR) / 4];
    r->witness[1] = words[(other - PTP_COLOR) / 4];
    if (!valid || r->painted != (train ? r->draws : 1) * SBC_ROWS * (SBC_ROWS + 1) ||
        r->witness[0] == NCC_CLEAR || r->witness[1] == NCC_CLEAR)
        r->sample.flags |= BAD_RENDER;
    r->sample.color_hash = hash((const volatile uint32_t *)backing, PTP_BYTES / 4);
}

static SBC_CODE bool sbc_visit(struct sbc_header *p, struct ncc_header *base, struct sbc_row *r)
{
    struct ncc_row *const sample = &r->sample;
    if (!ncc_prime(base, sample, PTP_HEIGHT))
        return false;
    p->primer_hash = base->primer_hash;
    const uint32_t expected = sbc_list(r);
    const uint32_t address = sample->observer == NCC_EARLY ? p->watch_address : 0;
    if (address)
        sample->target = NCC_CLEAR + 1;
    else if (sample->observer == NCC_CREDIT_1)
        sample->target = p->shared_cut;
    else if (sample->observer == NCC_TERMINAL)
        sample->target = p->end;
    else if (sample->observer == NCC_IRQ)
        sample->target = MI_DP;

    const bool complete = ncc_measure(base, sample, address, expected);
    if (!complete)
        return false;
    if (address && sample->value < sample->target)
        sample->flags |= BAD_RENDER;
    sbc_color(p, r);

    uint32_t *const normalized = &p->normalized[r->profile];
    uint32_t *const color = &p->settled_hash[sample->visible][r->coherent][r->profile];
    if (!*normalized)
        *normalized = r->normalized;
    if (!*color)
        *color = sample->color_hash;
    if (*normalized != r->normalized || *color != sample->color_hash)
        sample->flags |= BAD_PAIR;
    return true;
}

static SBC_CODE void raster_span_buffer_coherency(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;

    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    struct sbc_header *const p = &sbc_report.header;
    const uint32_t start = PhysicalAddr(COMMANDS);
    *p = (struct sbc_header){
        .magic = SBC_MAGIC, .version = 1, .count = SBC_VISITS, .stride = sizeof(struct sbc_row), .per_visit = SBC_PER_VISIT,
        .start = start, .end = start + NCC_LIST_BYTES, .color = PTP_COLOR, .scan = PhysicalAddr(SCAN),
        .source = PTP_SOURCE, .code = RASTER_CODE, .multi = SBC_MULTI, .bit = SBC_COHERENT_BIT,
        .opaque_low = MTE_RENDER_MODE, .blend_low = SBC_BLEND, .mode_offset = SBC_MODE_SLOT * 8,
        .shared_cut = start + SBC_CROSS_OFFSET,
        .watch_address = sbc_address(sbc_x(SBC_WATCH_DRAW) + 2, sbc_y(SBC_WATCH_DRAW) + 2),
        .overlap_address = sbc_address(SBC_PAIR_X + 2, SBC_PAIR_Y + 2),
        .overlap_other = sbc_address(SBC_PAIR_X + 4, SBC_PAIR_Y + 4),
        .pitch = PTP_PITCH, .height = PTP_HEIGHT, .rows = SBC_ROWS, .columns = SBC_COLUMNS,
        .phase = RASTER_PHASE, .age = RASTER_AGE, .step = NCC_STEP,
    };
    narrow_seed();
    p->scan_hash = hash(UncachedAddr(SCAN), SCAN_WORDS);
    p->source_hash = ptp_source();
    struct ncc_header base = {.list = p->start, .end = p->end, .scan = p->scan, .source_hash = p->source_hash};
    accu_install_code(ACCU_SCRATCH(narrow_offer_code), accu_no_z_credit_poll, RIGHT_EDGE_CODE_BYTES);

    unsigned last_visible = SBC_VIDEO;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned j = 0; j < SBC_PER_VISIT; ++j) {
            const unsigned key = visit ? SBC_PER_VISIT - 1 - j : j;
            const unsigned arm = key / SBC_PER_MODE;
            const unsigned visible = arm / SBC_MODES, coherent = arm % SBC_MODES;
            const unsigned obs = key % SBC_PER_MODE;
            const bool train = obs < 2 * SBC_TIMINGS;
            const unsigned profile = train ? obs / SBC_TIMINGS : SBC_OVERLAP + (obs - 2 * SBC_TIMINGS) / SBC_BLEND_TIMINGS;
            const struct ncc_cut cut = train ? sbc_train[obs % SBC_TIMINGS] : sbc_blend[(obs - 2 * SBC_TIMINGS) % SBC_BLEND_TIMINGS];
            if (last_visible != visible && !texture_scanout_video(p->scan, visible ? H_OPEN : 0)) {
                p->flags |= BAD_SETUP;
                goto export;
            }
            last_visible = visible;
            struct sbc_row *const r = &sbc_report.rows[p->complete++];
            *r = (struct sbc_row){
                .sample = {.sequence = p->complete, .visit = visit, .visible = visible,
                           .observer = cut.observer, .age = cut.age},
                .profile = profile, .coherent = coherent,
                .draws = train ? (profile == SBC_TRAIN_SHORT ? SBC_SHORT : SBC_LONG) :
                         (profile == SBC_OVERLAP ? 2 : 1),
                .mode_high = SBC_MULTI | (coherent ? SBC_COHERENT_BIT : 0),
                .mode_low = train ? MTE_RENDER_MODE : SBC_BLEND,
            };
            const bool complete = sbc_visit(p, &base, r);
            p->flags |= r->sample.flags;
            if (!complete)
                goto export;
        }

    for (unsigned v = 0; v < SBC_VIDEO; ++v)
        for (unsigned k = SBC_TRAIN_SHORT; k <= SBC_TRAIN_LONG; ++k)
            if (p->settled_hash[v][0][k] != p->settled_hash[v][1][k])
                p->flags |= BAD_PAIR;
    if (hash(UncachedAddr(SCAN), SCAN_WORDS) != p->scan_hash)
        p->flags |= BAD_RENDER;
export:
    C0_WRITE_STATUS(status);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p, sizeof *p + p->complete * p->stride);
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        accu_exact(result, p->complete, p->count);
}

#undef SBC_CODE
#undef SBC_DATA
