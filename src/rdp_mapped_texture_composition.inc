#define COMPOSITION_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.9.raster_z_texture_composition")))

enum {
    MTC_MAGIC = 0x4d544331, /* MTC1 */
    MTC_GROUPS = 16, MTC_TRIANGLES = 4, MTC_TEXTURE_BYTES = 2048,
    MTC_LOAD_ONLY = 0, MTC_ZERO_AREA = 1, MTC_FLAT = 2,
    MTC_DRAW_MODES = 3, MTC_ARMS = MTC_DRAW_MODES * 2 * RIGHT_OBSERVERS,
    MTC_GROUP_WORDS = 4 + MTC_TRIANGLES * 8,
    MTC_WORDS = MTC_GROUPS * MTC_GROUP_WORDS + 2,
    MTC_TMEM_BUSY = 0x10, MTC_TMEM_COUNTER = 7, MTC_RED = 0xf801,
    MTC_BAD_TERMINAL_TIME = 0x1000, MTC_BAD_IRQ_TIME = 0x2000,
    MTC_WIDTH = 16, MTC_ROWS = 4, MTC_X_STRIDE = 32, MTC_Y_STRIDE = 8,
};

struct composition_result {
    struct footprint_result run;
    uint32_t observer, settled_mi, settled_count, tmem_before, tmem_after, second_pixel;
};

struct composition_packet {
    uint32_t magic, version, completed, errors, count, stride, command, scan, texture, sampler;
    uint32_t phase, age, step, cut1, cut2;
    struct composition_result runs[VISITS][MTC_ARMS];
};
#define composition_report (*(struct composition_packet *)ACCU_SCRATCH(probe_packet))

extern const uint32_t accu_right_edge_cut_1_read[], accu_right_edge_cut_2_read[];

_Static_assert(offsetof(struct composition_packet, runs) == 60 && sizeof(struct composition_result) == 288 &&
               sizeof composition_report <= NARROW_LIVE_OFFSET &&
               MTC_WORDS <= LONG * GROUP_WORDS &&
               FOOTPRINT_TEXELS % MTC_TEXTURE_BYTES == 0 &&
               FOOTPRINT_TEXELS + MTC_TEXTURE_BYTES <= FOOTPRINT_COLOR,
               "MTC1 shares the raster sampler, command arena and Expansion Pak planes");

static COMPOSITION_CODE bool composition_install(bool status)
{
    uint32_t image[RIGHT_EDGE_CODE_BYTES / 4];
    const uint32_t *const slots[] = {accu_right_edge_cut_1_read, accu_right_edge_cut_2_read};
    const uint32_t loads[] = {0x8e6a0008, 0x8e6d0008};
    memcpy(image, accu_raster_right_edge_poll, sizeof image);
    for (unsigned i = 0; i < 2; ++i) {
        const size_t word = slots[i] - accu_raster_right_edge_poll;
        if (word >= sizeof image / sizeof *image || image[word] != loads[i])
            return false;
        /* DPC_STATUS occupies the same instruction slot as DPC_CURRENT. */
        if (status)
            image[word] += 4;
    }
    accu_install_code(ACCU_SCRATCH(narrow_offer_code), image, sizeof image);
    return true;
}

static COMPOSITION_CODE bool composition_prime(struct footprint_result *r)
{
    const uint32_t extent = (((WIDTH - 1) * 4) << 12) | (HEIGHT - 1) * 4;
    const uint64_t combiner = RDPQ_COMBINER_FLAT;
    const uint32_t commands[] = {
        0xe7000000, 0, 0xed000000, (WIDTH * 4 << 12) | HEIGHT * 4,
        0xef300000, 0, 0xff100000 | (WIDTH - 1), r->color,
        0xf7000000, (BG << 16) | BG, 0xf6000000 | extent, 0,
        0xe7000000, 0, 0xef000000, r->mode,
        0xfa000000, 0xff0000ff,
        0xfc000000 | ((combiner >> 32) & 0xffffff), (uint32_t)combiner,
        0xfd100000, FOOTPRINT_TEXELS, /* Width-one RGBA16. */
        0xf5100000, 0x07000000,     /* Load tile 7, TMEM origin zero. */
        0xe9000000, 0,
    };
    uint16_t *const color = footprint_surface(r->color);
    data_cache_hit_writeback_invalidate(color, SURFACE_BYTES);
    volatile uint16_t *const pixels = UncachedAddr(color);
    for (unsigned i = 0; i < GUARDS; ++i)
        pixels[i] = pixels[GUARDS + WIDTH * HEIGHT + i] = GUARD;
    memcpy(PRIMER, commands, sizeof commands);
    const unsigned words = sizeof commands / sizeof *commands;
    r->prefix_hash = hash(PRIMER, words);
    data_cache_hit_writeback(PRIMER, sizeof commands);
    fence();
    dp[0] = PhysicalAddr(PRIMER);
    dp[1] = PhysicalAddr(PRIMER) + sizeof commands;
    fence();
    if (!accu_rdp_wait_dp())
        return false;
    *mi_mode = 0x800;
    fence();
    return !(*mi & MI_DP) && dp[2] == PhysicalAddr(PRIMER) + sizeof commands &&
           !(dp[3] & (DPC_IDLE_MASK | MTC_TMEM_BUSY)) && pixels[GUARDS] == BG &&
           hash(UncachedAddr(PRIMER), words) == r->prefix_hash;
}

static COMPOSITION_CODE void composition_stage(struct footprint_result *r, unsigned draw, bool upload)
{
    for (unsigned group = 0; group < MTC_GROUPS; ++group) {
        uint32_t words[MTC_GROUP_WORDS] = {0xe6000000, 0};
        if (upload) {
            words[2] = 0xf3000000;
            words[3] = 0x073ff100; /* Tile 7, 1024 texels, DXT=256. */
        }
        /* The two shapes are repeated in every group. Equal Y edges make
           the zero-area commands use the same triangle slots and X edges. */
        if (draw != MTC_LOAD_ONLY)
            for (unsigned i = 0; i < MTC_TRIANGLES; ++i) {
                const unsigned shape = i & 1;
                const unsigned x = X + shape * MTC_X_STRIDE, y = Y + shape * MTC_Y_STRIDE;
                const unsigned bottom = (y + (draw == MTC_FLAT ? MTC_ROWS : 0)) * 4;
                uint32_t *const tri = words + 4 + i * 8;
                tri[0] = 0x08800000 | bottom;
                tri[1] = (bottom << 16) | (y * 4);
                tri[2] = tri[6] = (x + MTC_WIDTH) << 16;
                tri[4] = x << 16;
            }
        memcpy(COMMANDS + group * MTC_GROUP_WORDS, words, sizeof words);
    }
    COMMANDS[MTC_WORDS - 2] = 0xe9000000;
    COMMANDS[MTC_WORDS - 1] = 0;
    r->command_hash = hash(COMMANDS, MTC_WORDS);
    data_cache_hit_writeback(COMMANDS, MTC_WORDS * 4);
    r->sample.endpoints.start = PhysicalAddr(COMMANDS);
    r->sample.endpoints.end = PhysicalAddr(COMMANDS) + MTC_WORDS * 4;
}

static COMPOSITION_CODE void composition_status(struct footprint_result *r)
{
    r->ri_before = *(const volatile uint32_t *)FOOTPRINT_RI;
    right_sample = (struct right_live){r->sample, RIGHT_EDGE_EARLY};
    ((void (*)(struct right_live *))(uintptr_t)RASTER_CODE)(&right_sample);
    r->sample = right_sample.sample;
    const struct raster_sample *const s = &r->sample.endpoints;
    if ((s->previous & 0x3fe) != RASTER_PHASE - 2 || (s->line & 0x3fe) != RASTER_PHASE ||
        (s->beam & 0x3fe) != RASTER_PHASE || s->edge_hi - s->edge_lo >= 128 ||
        s->offer_lo - s->edge_hi < RASTER_AGE || s->offer_lo - s->edge_hi >= RASTER_AGE + 64 ||
        s->offer_hi - s->offer_lo >= 64 || s->polls != 2)
        r->errors |= BAD_PHASE;
    for (unsigned i = 0; i < 2; ++i) {
        const struct footprint_cut *const cut = &r->sample.cuts[i];
        const unsigned age = i ? RIGHT_EDGE_CUT_2 : RIGHT_EDGE_CUT_1;
        if (cut->lo - s->offer_hi < age || cut->lo - s->offer_hi >= age + 32 ||
            cut->hi - cut->lo >= RIGHT_EDGE_STEP)
            r->errors |= BAD_PHASE;
    }
}

static COMPOSITION_CODE void composition_surface(struct composition_result *entry, bool flat)
{
    struct footprint_result *const r = &entry->run;
    const volatile uint16_t *const pixels = UncachedAddr(footprint_surface(r->color));
    for (unsigned y = 0; y < HEIGHT; ++y) {
        for (unsigned x = 0; x < WIDTH; ++x) {
            const bool first = x >= X && x < X + MTC_WIDTH && y >= Y && y < Y + MTC_ROWS;
            const unsigned x2 = X + MTC_X_STRIDE, y2 = Y + MTC_Y_STRIDE;
            const bool second = x >= x2 && x < x2 + MTC_WIDTH && y >= y2 && y < y2 + MTC_ROWS;
            const unsigned value = pixels[GUARDS + y * WIDTH + x];
            r->color_touched += value != BG;
            if (value != (flat && (first || second) ? MTC_RED : BG))
                r->errors |= BAD_RENDER;
        }
    }
    for (unsigned i = 0; i < GUARDS; ++i)
        r->guards += pixels[i] != GUARD || pixels[GUARDS + WIDTH * HEIGHT + i] != GUARD;
    if (r->guards)
        r->errors |= BAD_RENDER;
    r->color_hash = hash((const volatile uint32_t *)pixels, SURFACE_BYTES / 4);
    r->color_pixel = pixels[GUARDS + Y * WIDTH + X];
    entry->second_pixel = pixels[GUARDS + (Y + MTC_Y_STRIDE) * WIDTH + X + MTC_X_STRIDE];
}

static COMPOSITION_CODE void composition_finish(struct composition_result *entry, uint32_t origin, unsigned words)
{
    struct footprint_result *const r = &entry->run;
    const struct raster_sample *const s = &r->sample.endpoints;
    const uint32_t begin = s->offer_hi ? s->offer_hi : TICKS_READ();
    while (TICKS_READ() - begin < RIGHT_EDGE_LIMIT) {}
    entry->settled_count = TICKS_READ();
    entry->settled_mi = *mi;
    entry->tmem_after = dp[MTC_TMEM_COUNTER];
    r->final_start = dp[0];
    r->final_end = dp[1];
    r->final_current = dp[2];
    r->status = dp[3];
    *mi_mode = 0x800;
    fence();
    r->mi_after_ack = *mi;
    r->ri_after = *(const volatile uint32_t *)FOOTPRINT_RI;
    r->sp = *sp;
    r->ai_len = ai[1];
    r->ai_status = ai[3];
    r->pi = *pi;
    r->si = *si;
    r->final_beam = vi[4];
    r->vi_control = vi[0];
    r->vi_origin = vi[1];
    r->final_h_start = vi[9];
    r->final_v_start = vi[10];
    r->texture_hash = hash((const uint32_t *)(0xa0000000u | FOOTPRINT_TEXELS), MTC_TEXTURE_BYTES / 4);
    if (hash(UncachedAddr(COMMANDS), words) != r->command_hash)
        r->errors |= BAD_RENDER;
    if (r->final_start != s->start || r->final_end != s->end || r->final_current != s->end ||
        (r->status & (DPC_IDLE_MASK | MTC_TMEM_BUSY)) || !quiet())
        r->errors |= BAD_DMA;
    if (!(entry->settled_mi & MI_DP) || r->mi_after_ack & MI_DP)
        r->errors |= BAD_IRQ;
    if (r->vi_control != VI_CONTROL || r->vi_origin != origin ||
        r->final_h_start != r->h_start || r->final_v_start != V_WINDOW || !(r->ri_before & r->ri_after & 0x20000))
        r->errors |= BAD_PHASE;
}

static COMPOSITION_CODE void composition_pairs(struct composition_packet *p)
{
    for (unsigned v = 0; v < VISITS; ++v) {
        struct count_window shared = {0, INT32_MAX};
        for (unsigned i = 0; i < MTC_ARMS; ++i) {
            const struct footprint_result *const r = &p->runs[v][i].run;
            const struct footprint_result *const list = &p->runs[0][i - i % RIGHT_OBSERVERS].run;
            const struct footprint_result *const surface = &p->runs[0][i - i % (2 * RIGHT_OBSERVERS)].run;
            const struct raster_sample *const s = &r->sample.endpoints;
            const int32_t lo = s->offer_lo - s->edge_hi, hi = s->offer_hi - s->edge_lo;
            if (lo > shared.lo)
                shared.lo = lo;
            if (hi < shared.hi)
                shared.hi = hi;
            if (r->command_hash != list->command_hash || r->color_hash != surface->color_hash ||
                r->prefix_hash != p->runs[0][0].run.prefix_hash || r->texture_hash != p->runs[0][0].run.texture_hash)
                p->errors |= BAD_PAIR;
        }
        if (shared.lo > shared.hi)
            p->errors |= BAD_PAIR;
    }
}

static COMPOSITION_CODE void composition_score(struct composition_packet *p)
{
    /* Bounds from cold MTC1 pilots after intersecting the END apertures.
       Sparse STATUS, counter variation and draw interactions stay raw. */
    const struct count_window bands[2][2] = {
        {{9400, 9800}, {10100, 10450}},  /* Triangle slots masked. */
        {{9600, 10000}, {10200, 10550}}, /* Zero-area or flat triangles. */
    };
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned draw = 0; draw < MTC_DRAW_MODES; ++draw)
            for (unsigned obs = RIGHT_EDGE_CURRENT; obs <= RIGHT_EDGE_IRQ; ++obs) {
                const unsigned i = draw * 2 * RIGHT_OBSERVERS + obs;
                const struct raster_sample *const masked = &p->runs[v][i].run.sample.endpoints;
                const struct raster_sample *const upload = &p->runs[v][i + RIGHT_OBSERVERS].run.sample.endpoints;
                const struct count_window delta = edge_difference(right_elapsed(masked, obs),
                                                                  right_elapsed(upload, obs));
                if (!ACCU_TIMING_WINDOW(delta, bands[draw != MTC_LOAD_ONLY][obs - RIGHT_EDGE_CURRENT]))
                    p->errors |= obs == RIGHT_EDGE_CURRENT ? MTC_BAD_TERMINAL_TIME : MTC_BAD_IRQ_TIME;
            }
}

static COMPOSITION_CODE void raster_texture_composition(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct composition_packet *const p = &composition_report;
    memset(p, 0, sizeof *p);
    p->magic = MTC_MAGIC;
    p->version = 1;
    p->count = MTC_ARMS * VISITS;
    p->stride = sizeof(struct composition_result);
    p->command = PhysicalAddr(COMMANDS);
    p->scan = PhysicalAddr(SCAN);
    p->texture = FOOTPRINT_TEXELS;
    p->sampler = RASTER_CODE;
    p->phase = RASTER_PHASE;
    p->age = RASTER_AGE;
    p->step = RIGHT_EDGE_STEP;
    p->cut1 = RIGHT_EDGE_CUT_1;
    p->cut2 = RIGHT_EDGE_CUT_2;

    narrow_seed();
    uint32_t *const source = (uint32_t *)(0x80000000u | FOOTPRINT_TEXELS);
    for (unsigned i = 0; i < MTC_TEXTURE_BYTES / 4; ++i)
        source[i] = (i + 1) * 0x13579bdfu;
    const uint32_t texture_hash = hash(source, MTC_TEXTURE_BYTES / 4);
    data_cache_hit_writeback(source, MTC_TEXTURE_BYTES);

    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned i = 0; i < MTC_ARMS; ++i) {
            const unsigned index = v ? MTC_ARMS - 1 - i : i;
            const unsigned treatment = index / RIGHT_OBSERVERS;
            const unsigned draw = treatment / 2;
            const bool upload = treatment & 1;
            struct composition_result *const entry = &p->runs[v][index];
            struct footprint_result *const r = &entry->run;
            *r = (struct footprint_result){
                .sequence = v * MTC_ARMS + i + 1, .visit = v, .arm = treatment,
                .color = FOOTPRINT_COLOR + 2 * GUARDS, .width = MTC_WIDTH, .rows = MTC_ROWS, .groups = MTC_GROUPS,
            };
            entry->observer = index % RIGHT_OBSERVERS;
            const bool status = entry->observer == RIGHT_EDGE_EARLY;
            if (!quiet() || !video(0) || !composition_prime(r) || !composition_install(status)) {
                p->errors |= r->errors = BAD_SETUP;
                goto finished;
            }
            composition_stage(r, draw, upload);
            entry->tmem_before = dp[MTC_TMEM_COUNTER];
            if (status)
                composition_status(r);
            else
                right_observe(r, entry->observer, RASTER_PHASE, RIGHT_EDGE_LIMIT);
            composition_finish(entry, PhysicalAddr(SCAN), MTC_WORDS);
            if (!(r->errors & (BAD_DMA | BAD_IRQ)))
                composition_surface(entry, draw == MTC_FLAT);
            if (r->texture_hash != texture_hash)
                r->errors |= BAD_RENDER;
            p->errors |= r->errors;
            ++p->completed;
            if (r->errors & (BAD_DMA | BAD_IRQ))
                goto finished;
        }
    composition_pairs(p);
    if (!p->errors)
        composition_score(p);
finished:
    data_cache_hit_writeback(p, sizeof *p);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p, sizeof *p);
    accu_exact_scored(result, p->errors, MTC_BAD_TERMINAL_TIME | MTC_BAD_IRQ_TIME);
}
