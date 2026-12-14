#define TEXTURE_EMPTY_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.47.raster_texture_empty")))

enum {
    MTE_NOP, MTE_FLAT, MTE_TEXTURED, MTE_TEXTURED_Z,
    MTE_MAGIC = 0x4d544531, /* MTE1 */
};
enum {
    MTE_DRAWS = 4, MTE_UPLOADS = 2, MTE_TRIANGLE_WORDS = 44,
    MTE_GROUP_WORDS = 4 + MTC_TRIANGLES * MTE_TRIANGLE_WORDS,
    MTE_WORDS = 2 + MTC_GROUPS * MTE_GROUP_WORDS + 2,
    MTE_MODES = MTE_DRAWS * MTE_UPLOADS * RIGHT_OBSERVERS,
    MTE_ARMS = 2 * MTE_MODES, MTE_RENDER_MODE = 0x00552048,
};

struct texture_empty_packet {
    uint32_t magic, version, completed, errors, count, stride, command, scan, texture, sampler;
    uint32_t phase, age, step, cut1, cut2, words, scan_hash;
    struct texture_scanout_result runs[VISITS][MTE_ARMS];
};

#define texture_empty_report (*(struct texture_empty_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(offsetof(struct texture_empty_packet, runs) == 68 &&
               sizeof texture_empty_report <= NARROW_LIVE_OFFSET &&
               COMMAND_OFFSET + MTE_WORDS * 4 <= ACCU_PROBE_PACKET_OFFSET,
               "MTE1 report, live sampler and largest command list must be disjoint");

static TEXTURE_EMPTY_CODE void texture_empty_stage(struct footprint_result *r, unsigned draw, bool upload)
{
    /* The primer has already set tile 7 with TMEM base zero. Its render
       tile also makes S=T=0 valid in visits with the timed upload masked. */
    COMMANDS[0] = 0xfd100000; /* Width-one RGBA16, matching MTC1. */
    COMMANDS[1] = FOOTPRINT_TEXELS;
    for (unsigned group = 0; group < MTC_GROUPS; ++group) {
        uint32_t words[MTE_GROUP_WORDS] = {0xe6000000, 0};
        if (upload) {
            words[2] = 0xf3000000;
            words[3] = 0x073ff100;
        }
        if (draw != MTE_NOP)
            for (unsigned i = 0; i < MTC_TRIANGLES; ++i) {
                const unsigned shape = i & 1;
                const unsigned x = X + shape * MTC_X_STRIDE;
                const unsigned y = (Y + shape * MTC_Y_STRIDE) * 4;
                uint32_t *const tri = words + 4 + i * MTE_TRIANGLE_WORDS;
                const unsigned opcode = draw == MTE_FLAT ? 0x08 : draw == MTE_TEXTURED ? 0x0e : 0x0f;
                tri[0] = (opcode << 24) | 0x00800000 | y;
                tri[1] = (y << 16) | y;
                tri[2] = tri[6] = (x + MTC_WIDTH) << 16;
                tri[4] = x << 16;
                if (draw >= MTE_TEXTURED) {
                    tri[8] = 0x00f00000; /* Shade R. */
                    tri[9] = 0x000000ff; /* Shade alpha. */
                    tri[25] = 0x40000000; /* Fixed W, S=T=0. */
                }
                if (draw == MTE_TEXTURED_Z)
                    tri[40] = 0x59000000; /* Legal Z with zero gradients. */
                /* Remaining qwords encode NoOps in the shorter slots. */
            }
        memcpy(COMMANDS + 2 + group * MTE_GROUP_WORDS, words, sizeof words);
    }
    COMMANDS[MTE_WORDS - 2] = 0xe9000000;
    COMMANDS[MTE_WORDS - 1] = 0;
    r->command_hash = hash(COMMANDS, MTE_WORDS);
    data_cache_hit_writeback(COMMANDS, MTE_WORDS * 4);
    r->sample.endpoints.start = PhysicalAddr(COMMANDS);
    r->sample.endpoints.end = PhysicalAddr(COMMANDS) + MTE_WORDS * 4;
}

static TEXTURE_EMPTY_CODE void texture_empty_depth(struct footprint_result *r)
{
    const volatile uint16_t *const depth = UncachedAddr(footprint_surface(r->depth));
    for (unsigned i = 0; i < WIDTH * HEIGHT; ++i)
        r->depth_touched += depth[GUARDS + i] != FAR_Z;
    for (unsigned i = 0; i < GUARDS; ++i)
        r->guards += depth[i] != GUARD || depth[GUARDS + WIDTH * HEIGHT + i] != GUARD;
    r->depth_pixel = depth[GUARDS + Y * WIDTH + X];
    r->depth_hash = hash((const volatile uint32_t *)depth, SURFACE_BYTES / 4);
    if (r->depth_touched || r->guards)
        r->errors |= BAD_RENDER;
}

static TEXTURE_EMPTY_CODE void texture_empty_trial(struct texture_scanout_result *entry)
{
    struct composition_result *const data = &entry->composition;
    struct footprint_result *const r = &data->run;
    const bool status = data->observer == RIGHT_EDGE_EARLY;
    const bool upload = r->arm & 1;
    const uint32_t origin = PhysicalAddr(SCAN);
    if (!quiet() || !texture_scanout_video(origin, r->h_start) || !footprint_prime(r) ||
        !composition_install(status)) {
        r->errors |= BAD_SETUP;
        return;
    }
    r->prefix_hash = hash(UncachedAddr(PRIMER), (dp[1] - dp[0]) / 4);
    texture_empty_stage(r, r->arm / MTE_UPLOADS, upload);
    data->tmem_before = dp[MTC_TMEM_COUNTER];
    if (status)
        composition_status(r);
    else
        right_observe(r, data->observer, RASTER_PHASE, RIGHT_EDGE_LIMIT);

    const uint32_t lo = TICKS_READ();
    const uint32_t beam = vi[4];
    const uint32_t hi = TICKS_READ();
    entry->beam_lo = lo;
    entry->beam = beam;
    entry->beam_hi = hi;
    const struct raster_sample *const s = &r->sample.endpoints;
    const uint32_t closing = status ? r->sample.cuts[1].hi :
                             data->observer == RIGHT_EDGE_CURRENT ? s->cursor_hi : s->irq_hi;
    if (lo - closing > 1024 || hi - lo >= 128 || (beam & 0x3fe) < RASTER_PHASE ||
        (beam & 0x3fe) >= (V_WINDOW & 0xffff))
        r->errors |= BAD_PHASE;

    composition_finish(data, origin, MTE_WORDS);
    entry->vi_width = vi[2];
    entry->x_scale = vi[12];
    entry->y_scale = vi[13];
    if (entry->vi_width != 320 || entry->x_scale != 512 || entry->y_scale != 1024)
        r->errors |= BAD_PHASE;
    if (!(r->errors & (BAD_DMA | BAD_IRQ))) {
        composition_surface(data, false);
        texture_empty_depth(r);
    }
}

static TEXTURE_EMPTY_CODE void texture_empty_pairs(struct texture_empty_packet *p)
{
    const struct footprint_result *const first = &p->runs[0][0].composition.run;
    for (unsigned v = 0; v < VISITS; ++v) {
        struct count_window shared = {0, INT32_MAX};
        for (unsigned i = 0; i < MTE_ARMS; ++i) {
            const struct footprint_result *const r = &p->runs[v][i].composition.run;
            const struct footprint_result *const list = &p->runs[0][r->arm * RIGHT_OBSERVERS].composition.run;
            const struct raster_sample *const s = &r->sample.endpoints;
            const int32_t lo = s->offer_lo - s->edge_hi, hi = s->offer_hi - s->edge_lo;
            if (lo > shared.lo)
                shared.lo = lo;
            if (hi < shared.hi)
                shared.hi = hi;
            if (r->command_hash != list->command_hash || r->prefix_hash != first->prefix_hash ||
                r->color_hash != first->color_hash || r->depth_hash != first->depth_hash ||
                r->texture_hash != first->texture_hash || r->color_touched || r->depth_touched || r->guards)
                p->errors |= BAD_PAIR;
        }
        if (shared.lo > shared.hi)
            p->errors |= BAD_PAIR;
    }
}

static TEXTURE_EMPTY_CODE void raster_texture_empty(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct texture_empty_packet *const p = &texture_empty_report;
    memset(p, 0, sizeof *p);
    p->magic = MTE_MAGIC;
    p->version = 1;
    p->count = MTE_ARMS * VISITS;
    p->stride = sizeof(struct texture_scanout_result);
    p->command = PhysicalAddr(COMMANDS);
    p->scan = PhysicalAddr(SCAN);
    p->texture = FOOTPRINT_TEXELS;
    p->sampler = RASTER_CODE;
    p->phase = RASTER_PHASE;
    p->age = RASTER_AGE;
    p->step = RIGHT_EDGE_STEP;
    p->cut1 = RIGHT_EDGE_CUT_1;
    p->cut2 = RIGHT_EDGE_CUT_2;
    p->words = MTE_WORDS;

    narrow_seed();
    const volatile uint32_t *const scan = UncachedAddr(SCAN);
    p->scan_hash = hash(scan, SCAN_WORDS);
    uint32_t *const source = (void *)(0x80000000u | FOOTPRINT_TEXELS);
    for (unsigned i = 0; i < MTC_TEXTURE_BYTES / 4; ++i)
        source[i] = (i + 1) * 0x13579bdfu;
    const uint32_t texture_hash = hash(source, MTC_TEXTURE_BYTES / 4);
    data_cache_hit_writeback(source, MTC_TEXTURE_BYTES);

    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned i = 0; i < MTE_ARMS; ++i) {
            const unsigned index = v ? MTE_ARMS - 1 - i : i;
            struct texture_scanout_result *const entry = &p->runs[v][index];
            struct footprint_result *const r = &entry->composition.run;
            *r = (struct footprint_result){
                .sequence = v * MTE_ARMS + i + 1, .visit = v,
                .arm = (index % MTE_MODES) / RIGHT_OBSERVERS,
                .color = FOOTPRINT_COLOR + 2 * GUARDS, .depth = FOOTPRINT_DEPTH + 2 * GUARDS,
                .clear = FAR_Z, .mode = MTE_RENDER_MODE,
                .width = MTC_WIDTH, .rows = 0, .groups = MTC_GROUPS,
                .h_start = index >= MTE_MODES ? H_OPEN : 0,
            };
            entry->composition.observer = index % RIGHT_OBSERVERS;
            texture_empty_trial(entry);
            if (!(r->errors & BAD_SETUP) && r->texture_hash != texture_hash)
                r->errors |= BAD_RENDER;
            p->errors |= r->errors;
            ++p->completed;
            if (r->errors & (BAD_SETUP | BAD_DMA | BAD_IRQ))
                goto finished;
        }
    texture_empty_pairs(p);
    if (hash(scan, SCAN_WORDS) != p->scan_hash)
        p->errors |= BAD_RENDER;
finished:
    data_cache_hit_writeback(p, sizeof *p);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p, sizeof *p);
    accu_exact(result, p->errors, 0);
}
