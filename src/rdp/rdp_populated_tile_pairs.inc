#define PTP_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.93.populated_tile_pairs")))

enum {
    PTP_MAGIC = 0x50545031, /* PTP1 */
    PTP_PITCH = 320, PTP_HEIGHT = 96,
    PTP_X = 16, PTP_Y = 12, PTP_WIDTH = 80, PTP_ROWS = 20, PTP_COLUMNS = 3,
    PTP_SHORT = 4, PTP_LONG = 12, PTP_TRIANGLE_WORDS = 40,
    PTP_GROUP_WORDS = 6 + 2 * PTP_TRIANGLE_WORDS,
    PTP_COLOR = FOOTPRINT_COLOR, PTP_SOURCE = LB_PAGE + LB_SHIFT_1,
    PTP_PIXELS = PTP_PITCH * PTP_HEIGHT, PTP_BYTES = (PTP_PIXELS + 2 * GUARDS) * 2,
    PTP_BLANK_LINE = 24, PTP_RGBA16 = 0xff100000 | (PTP_PITCH - 1),
};
enum { PTP_CLOSED, PTP_VISIBLE, PTP_BLANK_START, PTP_VIDEO_MODES };
enum { PTP_UPLOAD = 1, PTP_POPULATED = 2, PTP_WORKLOADS = 4 };
enum { PTP_ARMS = PTP_VIDEO_MODES * 2 * PTP_WORKLOADS * RIGHT_OBSERVERS, PTP_VISITS = PTP_ARMS * VISITS };

struct ptp_row {
    struct composition_result sample;
    uint32_t video, phase, words, primer_hash, source_hash, source_guards;
    uint32_t red_tiles, green_tiles;
};

struct ptp_packet {
    uint32_t magic, version, completed, errors, count, stride;
    uint32_t command, color, scan, source, sampler, load_bytes, dxt, group_bytes;
    uint32_t short_groups, long_groups, age, step, cut1, cut2, scan_hash, source_hash;
    struct ptp_row rows[PTP_VISITS];
};
#define ptp_report (*(struct ptp_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(offsetof(struct ptp_packet, rows) == 88 && sizeof(struct ptp_row) == 320 &&
               sizeof ptp_report <= NARROW_LIVE_OFFSET &&
               COMMAND_OFFSET + (PTP_LONG * PTP_GROUP_WORDS + 2) * 4 <= ACCU_PROBE_PACKET_OFFSET,
               "PTP1 list, report and inherited observer are disjoint");
_Static_assert(PTP_COLOR % 2048 == 0 && PTP_SOURCE % 8 == 0 &&
               PTP_SOURCE + LB_LONG_BYTES + 8 < FOOTPRINT_TEXELS &&
               PTP_COLOR - 2 * GUARDS >= FOOTPRINT_TEXELS + MTC_TEXTURE_BYTES &&
               PTP_COLOR + PTP_BYTES < FOOTPRINT_DEPTH &&
               PTP_X + PTP_COLUMNS * PTP_WIDTH < PTP_PITCH &&
               PTP_Y + (PTP_LONG / PTP_COLUMNS) * PTP_ROWS < PTP_HEIGHT &&
               PTP_WIDTH == 4 * PTP_ROWS && PTP_BLANK_LINE < (V_WINDOW >> 16),
               "PTP1 aligned, guarded backing and adjacent patch geometry");

static PTP_CODE uint32_t ptp_source(void)
{
    uint32_t *const source = pressure_ram(PTP_SOURCE);
    const unsigned words = LB_LONG_BYTES / 4;
    source[-2] = source[-1] = source[words] = source[words + 1] = LB_SOURCE_GUARD;
    for (unsigned i = 0; i < words; ++i)
        source[i] = i < 2 ? 0xffffffffu : (i + 1) * 0x13579bdfu;
    data_cache_hit_writeback_invalidate(source - 2, LB_LONG_BYTES + 16);
    return hash(UncachedAddr(source), words);
}

static PTP_CODE bool ptp_prime_height(uint32_t *primer_hash, unsigned height)
{
    const uint32_t extent = (((PTP_PITCH - 1) * 4) << 12) | ((height - 1) * 4);
    const uint64_t combiner = RDPQ_COMBINER_TEX_SHADE;
    const uint32_t commands[] = {
        0xe7000000, 0, 0xed000000, (PTP_PITCH * 4 << 12) | height * 4,
        0xef300000, 0, PTP_RGBA16, PTP_COLOR,
        0xf7000000, BG * 0x10001u, 0xf6000000 | extent, 0,
        0xe7000000, 0, 0xef882c3f, MTE_RENDER_MODE,
        0xfd100000, PTP_SOURCE, 0xf5100000, 0x07000000,
        0xe6000000, 0, 0xf3000000, 0x07000000 | ((LB_LONG_BYTES / 2 - 1) << 12) | LB_LONG_DXT,
        0xe7000000, 0, 0xf5100400, 0x00080200, 0xf2000000, 0x0001c01c,
        0xfc000000 | ((combiner >> 32) & 0xffffff), (uint32_t)combiner, 0xe9000000, 0,
    };
    _Static_assert(sizeof commands <= FOOTPRINT_FILL_COMMANDS * 8, "PTP1 primer capacity");
    uint16_t *const color = footprint_surface(PTP_COLOR);
    data_cache_hit_writeback_invalidate(color, (PTP_PITCH * height + 2 * GUARDS) * 2);
    volatile uint16_t *const c = UncachedAddr(color);
    for (unsigned i = 0; i < GUARDS; ++i)
        c[i] = c[GUARDS + PTP_PITCH * height + i] = GUARD;
    memcpy(PRIMER, commands, sizeof commands);
    data_cache_hit_writeback(PRIMER, sizeof commands);
    *primer_hash = hash(UncachedAddr(PRIMER), sizeof commands / 4);
    fence();
    dp[0] = PhysicalAddr(PRIMER);
    dp[1] = PhysicalAddr(PRIMER) + sizeof commands;
    fence();
    if (!accu_rdp_wait_dp())
        return false;
    *mi_mode = 0x800;
    fence();
    return !(*mi & MI_DP) && dp[2] == PhysicalAddr(PRIMER) + sizeof commands &&
           !(dp[3] & (DPC_IDLE_MASK | MTC_TMEM_BUSY)) && c[GUARDS] == BG;
}

static inline bool ptp_prime(uint32_t *primer_hash)
{
    return ptp_prime_height(primer_hash, PTP_HEIGHT);
}

static PTP_CODE void ptp_triangle(uint32_t *out, unsigned x, unsigned y, bool left, bool populated)
{
    const unsigned end = y + (populated ? PTP_ROWS : 0);
    const unsigned right = x + PTP_WIDTH;
    /* The left triangle has a vertical left major edge. Reversing the
       major side makes the second triangle follow the same descending
       diagonal from the right and fill the complementary half. */
    out[0] = 0x0e000000 | (left ? 0x800000 : 0) | end * 4;
    out[1] = (end * 4 << 16) | (y * 4);
    out[2] = x << 16;
    out[4] = (left ? x : right) << 16;
    out[6] = right << 16;
    out[7] = (uint32_t)(-4 * 65536); /* Upper minor edge dX/dY. */
    out[8] = left ? 0x00ff0000 : 0x000000ff; /* Solid red or green shade. */
    out[9] = 0x000000ff;
    out[25] = 0x40000000; /* Fixed W, S=T=0. */
}

static PTP_CODE void ptp_list(struct ptp_row *row)
{
    struct footprint_result *const r = &row->sample.run;
    const bool populated = r->arm & PTP_POPULATED;
    const bool upload = r->arm & PTP_UPLOAD;
    row->words = r->groups * PTP_GROUP_WORDS + 2;
    memset(COMMANDS, 0, row->words * 4);
    for (unsigned group = 0; group < r->groups; ++group) {
        uint32_t *const out = COMMANDS + group * PTP_GROUP_WORDS;
        const unsigned x = PTP_X + group % PTP_COLUMNS * PTP_WIDTH;
        const unsigned y = PTP_Y + group / PTP_COLUMNS * PTP_ROWS;
        out[0] = 0xe7000000; /* PipeSync stays at the start of each group. */
        out[2] = 0xe6000000; /* LoadSync stays in the masked list. */
        if (upload) {
            out[4] = 0xf3000000;
            out[5] = 0x07000000 | ((LB_LONG_BYTES / 2 - 1) << 12) | LB_LONG_DXT;
        }
        ptp_triangle(out + 6, x, y, !(group & 1), populated);
        ptp_triangle(out + 6 + PTP_TRIANGLE_WORDS, x, y, group & 1, populated);
    }
    COMMANDS[row->words - 2] = 0xe9000000;
    data_cache_hit_writeback(COMMANDS, row->words * 4);
    r->command_hash = hash(UncachedAddr(COMMANDS), row->words);
    r->prefix_hash = hash(UncachedAddr(COMMANDS), PTP_SHORT * PTP_GROUP_WORDS);
    r->sample.endpoints.start = PhysicalAddr(COMMANDS);
    r->sample.endpoints.end = PhysicalAddr(COMMANDS) + row->words * 4;
    fence();
}

static PTP_CODE void ptp_render(struct ptp_row *row)
{
    struct footprint_result *const r = &row->sample.run;
    const bool populated = r->arm & PTP_POPULATED;
    const volatile uint16_t *const c = UncachedAddr(footprint_surface(PTP_COLOR));
    const volatile uint16_t *const pixels = c + GUARDS;
    for (unsigned i = 0; i < GUARDS; ++i)
        r->guards += c[i] != GUARD || c[GUARDS + PTP_PIXELS + i] != GUARD;
    for (unsigned y = 0; y < PTP_HEIGHT; ++y)
        for (unsigned x = 0; x < PTP_PITCH; ++x) {
            const bool inside = x >= PTP_X && x < PTP_X + PTP_COLUMNS * PTP_WIDTH && y >= PTP_Y &&
                (y - PTP_Y) / PTP_ROWS * PTP_COLUMNS + (x - PTP_X) / PTP_WIDTH < r->groups;
            const bool changed = pixels[y * PTP_PITCH + x] != BG;
            r->color_touched += changed;
            r->guards += changed && !(inside && populated);
        }
    if (populated)
        for (unsigned i = 0; i < r->groups; ++i) {
            const unsigned x = PTP_X + i % PTP_COLUMNS * PTP_WIDTH;
            const unsigned y = PTP_Y + i / PTP_COLUMNS * PTP_ROWS;
            const uint16_t red = pixels[(y + 4) * PTP_PITCH + x + 24];
            const uint16_t green = pixels[(y + 16) * PTP_PITCH + x + 56];
            if ((red & 0xf800) >= 0xc000 && (red & 0x07fe) < 0x0100)
                row->red_tiles |= 1u << i;
            if ((green & 0x07c0) >= 0x0600 && (green & 0xf83e) < 0x0800)
                row->green_tiles |= 1u << i;
        }
    r->color_hash = hash((const volatile uint32_t *)c, PTP_BYTES / 4);
    r->color_pixel = pixels[(PTP_Y + 4) * PTP_PITCH + PTP_X + 24];
    row->sample.second_pixel = pixels[(PTP_Y + 16) * PTP_PITCH + PTP_X + 56];
    const unsigned painted = populated ? r->groups * PTP_WIDTH * PTP_ROWS : 0;
    const unsigned both = populated ? (1u << r->groups) - 1 : 0;
    if (r->guards || r->color_touched != painted || row->red_tiles != both || row->green_tiles != both)
        r->errors |= BAD_RENDER;
}

static PTP_CODE void ptp_trial(struct ptp_row *row, uint32_t source_hash)
{
    struct composition_result *const data = &row->sample;
    struct footprint_result *const r = &data->run;
    const uint32_t origin = PhysicalAddr(SCAN);
    if (!quiet() || !texture_scanout_video(origin, r->h_start) || !ptp_prime(&row->primer_hash) ||
        !height_install(row->phase)) {
        r->errors |= BAD_SETUP;
        return;
    }
    ptp_list(row);
    data->tmem_before = dp[MTC_TMEM_COUNTER];
    right_observe(r, data->observer, row->phase, HEIGHT_LIMIT);
    if (data->observer == RIGHT_EDGE_EARLY && r->sample.endpoints.offer_hi)
        while (TICKS_READ() - r->sample.endpoints.offer_hi < HEIGHT_LIMIT) {}
    composition_finish(data, origin, row->words);
    if (vi[2] != 320 || vi[12] != 512 || vi[13] != 1024)
        r->errors |= BAD_PHASE;
    if (!(r->arm & PTP_UPLOAD) && load_clock_ticks(data))
        r->errors |= BAD_DMA;
    const volatile uint32_t *const source = UncachedAddr(pressure_ram(PTP_SOURCE));
    const unsigned words = LB_LONG_BYTES / 4;
    row->source_hash = hash(source, words);
    row->source_guards = (source[-2] ^ LB_SOURCE_GUARD) | (source[-1] ^ LB_SOURCE_GUARD) |
                         (source[words] ^ LB_SOURCE_GUARD) | (source[words + 1] ^ LB_SOURCE_GUARD);
    if (row->source_guards || row->source_hash != source_hash)
        r->errors |= BAD_RENDER;
    if (!(r->errors & (BAD_DMA | BAD_IRQ)))
        ptp_render(row);
}

static PTP_CODE void ptp_pairs(struct ptp_packet *p)
{
    struct count_window common[PTP_VIDEO_MODES][VISITS] = {
        {{0, INT32_MAX}, {0, INT32_MAX}},
        {{0, INT32_MAX}, {0, INT32_MAX}},
        {{0, INT32_MAX}, {0, INT32_MAX}},
    };
    for (unsigned i = 0; i < p->completed; ++i) {
        struct ptp_row *const row = &p->rows[i];
        struct footprint_result *const r = &row->sample.run;
        const unsigned profile = (r->groups == PTP_LONG ? PTP_WORKLOADS : 0) + r->arm;
        const struct footprint_result *const same = &p->rows[profile * RIGHT_OBSERVERS].sample.run;
        const struct footprint_result *const resident = &p->rows[(profile & ~PTP_UPLOAD) * RIGHT_OBSERVERS].sample.run;
        const struct footprint_result *const short_run = &p->rows[r->arm * RIGHT_OBSERVERS].sample.run;
        if (row->primer_hash != p->rows[0].primer_hash || r->command_hash != same->command_hash ||
            r->color_hash != resident->color_hash || r->prefix_hash != short_run->prefix_hash)
            r->errors |= BAD_PAIR;
        const struct raster_sample *const s = &r->sample.endpoints;
        struct count_window *const launch = &common[row->video][r->visit];
        const int32_t lo = s->offer_lo - s->edge_hi, hi = s->offer_hi - s->edge_lo;
        if (lo > launch->lo)
            launch->lo = lo;
        if (hi < launch->hi)
            launch->hi = hi;
        p->errors |= r->errors;
    }
    for (unsigned visit = 0; visit < VISITS; ++visit)
        if (common[PTP_CLOSED][visit].lo > common[PTP_CLOSED][visit].hi ||
            common[PTP_VISIBLE][visit].lo > common[PTP_VISIBLE][visit].hi ||
            common[PTP_BLANK_START][visit].lo > common[PTP_BLANK_START][visit].hi ||
            !overlaps(common[PTP_CLOSED][visit], common[PTP_VISIBLE][visit]))
            p->errors |= BAD_PHASE;
}

static PTP_CODE void raster_populated_tile_pairs(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    struct ptp_packet *const p = &ptp_report;
    *p = (struct ptp_packet){
        .magic = PTP_MAGIC, .version = 1, .count = PTP_VISITS, .stride = sizeof(struct ptp_row),
        .command = PhysicalAddr(COMMANDS), .color = PTP_COLOR, .scan = PhysicalAddr(SCAN),
        .source = PTP_SOURCE, .sampler = RASTER_CODE, .load_bytes = LB_LONG_BYTES, .dxt = LB_LONG_DXT,
        .group_bytes = PTP_GROUP_WORDS * 4, .short_groups = PTP_SHORT, .long_groups = PTP_LONG,
        .age = RASTER_AGE, .step = RIGHT_EDGE_STEP, .cut1 = RIGHT_EDGE_CUT_1, .cut2 = RIGHT_EDGE_CUT_2,
    };
    narrow_seed();
    /* The inherited settled reader scans this scratch region too. */
    uint32_t *const scratch_texture = pressure_ram(FOOTPRINT_TEXELS);
    memset(scratch_texture, 0, MTC_TEXTURE_BYTES);
    data_cache_hit_writeback(scratch_texture, MTC_TEXTURE_BYTES);
    p->source_hash = ptp_source();
    const volatile uint32_t *const scan = UncachedAddr(SCAN);
    p->scan_hash = hash(scan, SCAN_WORDS);
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < PTP_ARMS; ++i) {
            const unsigned index = visit ? PTP_ARMS - 1 - i : i;
            const unsigned arm = index / RIGHT_OBSERVERS;
            struct ptp_row *const row = &p->rows[p->completed++];
            row->video = arm / (2 * PTP_WORKLOADS);
            row->phase = row->video == PTP_BLANK_START ? PTP_BLANK_LINE : RASTER_PHASE;
            row->sample.observer = index % RIGHT_OBSERVERS;
            struct footprint_result *const r = &row->sample.run;
            *r = (struct footprint_result){
                .sequence = p->completed, .visit = visit, .arm = arm % PTP_WORKLOADS,
                .color = PTP_COLOR, .mode = MTE_RENDER_MODE, .clear = BG, .width = PTP_WIDTH, .rows = PTP_ROWS,
                .groups = arm / PTP_WORKLOADS % 2 ? PTP_LONG : PTP_SHORT,
                .h_start = row->video == PTP_CLOSED ? 0 : H_OPEN,
            };
            ptp_trial(row, p->source_hash);
            p->errors |= r->errors;
            if (r->errors & (BAD_SETUP | BAD_DMA | BAD_IRQ) || !r->sample.endpoints.offer_hi)
                goto done;
        }
    ptp_pairs(p);
done:
    if (hash(scan, SCAN_WORDS) != p->scan_hash)
        p->errors |= BAD_RENDER;
    C0_WRITE_STATUS(status);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p,
                       offsetof(struct ptp_packet, rows) + p->completed * sizeof(struct ptp_row));
    accu_exact(result, p->errors, 0);
}

#undef PTP_CODE
