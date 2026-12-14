#define MIXED_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.48.raster_mixed_z")))

enum {
    MIXED_MAGIC = 0x5a574d31, /* ZWM1 */
    MIXED_WIDTH = 32, MIXED_ROWS = 32, MIXED_QWORDS = MIXED_WIDTH / 4,
    MIXED_COLOR = RIGHT_OBSERVERS, MIXED_Z, MIXED_OBSERVERS,
    MIXED_ALTERNATE = 1, MIXED_INVERT = 2, MIXED_SPLIT = 4, MIXED_VISIBLE = 8,
    MIXED_ARMS = 16 * MIXED_OBSERVERS,
    MIXED_SURFACE_ROW = Y, MIXED_FIRST_WORD = 1, MIXED_SECOND_WORD = 4,
    MIXED_NEAR = 0, MIXED_FINAL_Z = 0x3540, MIXED_MODE = 0x00442478,
};

struct mixed_live {
    struct right_live right;
    uint32_t source;
    uint64_t words[2];
};
#define MIXED_LIVE (*(struct mixed_live *)(ACCU_SCRATCH(probe_packet) + NARROW_LIVE_OFFSET))

struct mixed_result {
    struct footprint_result run;
    uint32_t observer, mask, seed_hash, primer_hash, settled_mi, settled_count;
    uint32_t color_qwords, depth_qwords, vi_width, x_scale, y_scale, source;
    uint64_t taps[2], color[MIXED_QWORDS], depth[MIXED_QWORDS];
};

struct mixed_packet {
    uint32_t magic, version, completed, errors, count, stride, command, scan, texture, sampler;
    uint32_t phase, age, step, cut1, cut2, sampled_row, first_qword, second_qword, scan_hash, reserved;
    struct mixed_result runs[VISITS][MIXED_ARMS];
};
#define mixed_report (*(struct mixed_packet *)ACCU_SCRATCH(probe_packet))

extern const uint32_t accu_right_edge_pre_tap[], accu_right_edge_cut_1_save[], accu_right_edge_cut_2_save[];

_Static_assert(offsetof(struct mixed_live, source) == 112 && offsetof(struct mixed_live, words) == 120 &&
               offsetof(struct mixed_packet, runs) == 80 && sizeof(struct mixed_result) == 456 &&
               sizeof mixed_report <= NARROW_LIVE_OFFSET &&
               NARROW_LIVE_OFFSET + sizeof MIXED_LIVE <= ACCU_probe_packet_BYTES &&
               X % 4 == 0 && WIDTH % 4 == 0 && MIXED_SURFACE_ROW < Y + MIXED_ROWS,
               "ZWM1 uses the fixed, disjoint right-edge sampler and two aligned 64-bit taps");

static MIXED_CODE bool mixed_install(bool surface)
{
    if (!surface) {
        accu_install_code(ACCU_SCRATCH(narrow_offer_code), accu_raster_right_edge_poll, RIGHT_EDGE_CODE_BYTES);
        return true;
    }
    const struct patch { const uint32_t *site; uint32_t before, after; } patches[] = {
        {accu_right_edge_pre_tap, 0, 0x8c830070}, /* lw v1,112(a0), before the Count gate */
        {accu_right_edge_cut_1_read, 0x8e6a0008, 0xdc6a0000 | MIXED_FIRST_WORD * 8},
        {accu_right_edge_cut_2_read, 0x8e6d0008, 0xdc6d0000 | MIXED_SECOND_WORD * 8},
        {accu_right_edge_cut_1_save, 0xac8a004c, 0xfc8a0078}, /* sd t2,120(a0), after both reads */
        {accu_right_edge_cut_2_save, 0xac8d0060, 0xfc8d0080},
    };
    uint32_t image[RIGHT_EDGE_CODE_BYTES / 4];
    memcpy(image, accu_raster_right_edge_poll, sizeof image);
    for (unsigned i = 0; i < sizeof patches / sizeof *patches; ++i) {
        const unsigned slot = patches[i].site - accu_raster_right_edge_poll;
        if (slot >= sizeof image / sizeof *image || image[slot] != patches[i].before)
            return false;
        image[slot] = patches[i].after;
    }
    accu_install_code(ACCU_SCRATCH(narrow_offer_code), image, sizeof image);
    return true;
}

static uint32_t mixed_mask(unsigned arm)
{
    return ((arm & MIXED_ALTERNATE) ? 0x55 : 0x0f) ^ ((arm & MIXED_INVERT) ? 0xff : 0);
}

static MIXED_CODE void mixed_seed_depth(struct mixed_result *entry)
{
    struct footprint_result *const r = &entry->run;
    volatile uint32_t *const z = UncachedAddr(footprint_surface(r->depth));
    for (unsigned y = Y; y < Y + MIXED_ROWS; ++y) {
        volatile uint32_t *const line = z + (GUARDS + y * WIDTH + X) / 2;
        for (unsigned i = 0; i < MIXED_QWORDS; ++i) {
            const uint32_t half = entry->mask & (1u << i) ? FAR_Z : MIXED_NEAR;
            line[i * 2] = line[i * 2 + 1] = half * 0x10001u;
        }
    }
    fence();
    uint32_t h = 2166136261u;
    for (unsigned y = Y; y < Y + MIXED_ROWS; ++y) {
        const volatile uint32_t *const line = z + (GUARDS + y * WIDTH + X) / 2;
        for (unsigned i = 0; i < MIXED_QWORDS * 2; ++i) {
            const uint32_t word = line[i];
            const uint32_t half = entry->mask & (1u << (i / 2)) ? FAR_Z : MIXED_NEAR;
            if (word != half * 0x10001u)
                r->errors |= BAD_RENDER;
            h = (h ^ word) * 16777619u;
        }
    }
    entry->seed_hash = h;
}

static MIXED_CODE void mixed_surface_taps(struct mixed_result *entry)
{
    struct footprint_result *const r = &entry->run;
    const unsigned plane = entry->observer == MIXED_COLOR ? r->color : r->depth;
    entry->source = plane + (MIXED_SURFACE_ROW * WIDTH + X) * 2;
    r->ri_before = *(const volatile uint32_t *)FOOTPRINT_RI;
    MIXED_LIVE = (struct mixed_live){{r->sample, RIGHT_EDGE_EARLY}, entry->source | 0xa0000000u, {0, 0}};
    ((void (*)(struct mixed_live *))(uintptr_t)RASTER_CODE)(&MIXED_LIVE);
    r->sample = MIXED_LIVE.right.sample;
    memcpy(entry->taps, MIXED_LIVE.words, sizeof entry->taps);
    const struct raster_sample *const s = &r->sample.endpoints;
    if ((s->previous & 0x3fe) != RASTER_PHASE - 2 || (s->line & 0x3fe) != RASTER_PHASE ||
        (s->beam & 0x3fe) != RASTER_PHASE || s->edge_hi - s->edge_lo >= 128 ||
        s->offer_lo - s->edge_hi < RASTER_AGE || s->offer_lo - s->edge_hi >= RASTER_AGE + 64 ||
        s->offer_hi - s->offer_lo >= 64 || s->polls != 2)
        r->errors |= BAD_PHASE;
    for (unsigned i = 0; i < 2; ++i) {
        const struct footprint_cut *const cut = &r->sample.cuts[i];
        const unsigned age = i ? RIGHT_EDGE_CUT_2 : RIGHT_EDGE_CUT_1;
        const unsigned word = i ? MIXED_SECOND_WORD : MIXED_FIRST_WORD;
        if (cut->lo - s->offer_hi < age || cut->lo - s->offer_hi >= age + 32 ||
            cut->hi - cut->lo >= RIGHT_EDGE_STEP)
            r->errors |= BAD_PHASE;
        if (!(entry->mask & (1u << word))) {
            const uint64_t expected = entry->observer == MIXED_COLOR ? BG : MIXED_NEAR;
            if (entry->taps[i] != expected * 0x0001000100010001ull)
                r->errors |= BAD_RENDER;
        }
    }
}

static MIXED_CODE void mixed_surface(struct mixed_result *entry)
{
    struct footprint_result *const r = &entry->run;
    const volatile uint16_t *const color = UncachedAddr(footprint_surface(r->color));
    const volatile uint16_t *const depth = UncachedAddr(footprint_surface(r->depth));
    for (unsigned y = 0; y < HEIGHT; ++y)
        for (unsigned x = 0; x < WIDTH; x += 4) {
            const unsigned offset = GUARDS + y * WIDTH + x;
            const bool inside = y >= Y && y < Y + MIXED_ROWS && x >= X && x < X + MIXED_WIDTH;
            const bool accepted = inside && (entry->mask & (1u << ((x - X) / 4)));
            const unsigned before = inside && !accepted ? MIXED_NEAR : FAR_Z;
            unsigned colors = 0, depths = 0;
            for (unsigned i = 0; i < 4; ++i) {
                const uint16_t z = depth[offset + i], c = color[offset + i];
                colors += c != BG;
                depths += z != before;
                if (z != (accepted ? MIXED_FINAL_Z : before))
                    r->errors |= BAD_RENDER;
            }
            if (colors != (accepted ? 4 : 0) || depths != colors)
                r->errors |= BAD_RENDER;
            r->color_touched += colors;
            r->depth_touched += depths;
            entry->color_qwords += colors != 0;
            entry->depth_qwords += depths != 0;
        }
    for (unsigned i = 0; i < GUARDS; ++i) {
        const unsigned tail = GUARDS + WIDTH * HEIGHT + i;
        r->guards += color[i] != GUARD || color[tail] != GUARD || depth[i] != GUARD || depth[tail] != GUARD;
    }
    if (r->guards || r->color_touched != 512 || r->depth_touched != 512 ||
        entry->color_qwords != 128 || entry->depth_qwords != 128)
        r->errors |= BAD_RENDER;
    r->color_hash = hash((const volatile uint32_t *)color, SURFACE_BYTES / 4);
    r->depth_hash = hash((const volatile uint32_t *)depth, SURFACE_BYTES / 4);
    const unsigned row = GUARDS + MIXED_SURFACE_ROW * WIDTH + X;
    r->color_pixel = color[row];
    r->depth_pixel = depth[row];
    for (unsigned i = 0; i < MIXED_QWORDS; ++i) {
        entry->color[i] = ((const volatile uint64_t *)(color + row))[i];
        entry->depth[i] = ((const volatile uint64_t *)(depth + row))[i];
    }
}

static MIXED_CODE void mixed_trial(struct mixed_result *entry)
{
    struct footprint_result *const r = &entry->run;
    const bool surface = entry->observer >= MIXED_COLOR;
    if (!narrow_begin(r) || !mixed_install(surface)) {
        r->errors |= BAD_SETUP;
        return;
    }
    entry->primer_hash = hash(UncachedAddr(PRIMER), (dp[1] - dp[0]) / 4);
    mixed_seed_depth(entry);
    narrow_stage(r, true);
    if (surface)
        mixed_surface_taps(entry);
    else
        right_observe(r, entry->observer, RASTER_PHASE, RIGHT_EDGE_LIMIT);
    right_finish(r, RIGHT_EDGE_LIMIT, &entry->settled_count, &entry->settled_mi);
    entry->vi_width = vi[2];
    entry->x_scale = vi[12];
    entry->y_scale = vi[13];
    if (entry->vi_width != 320 || entry->x_scale != 512 || entry->y_scale != 1024)
        r->errors |= BAD_PHASE;
    if (!(r->errors & (BAD_DMA | BAD_IRQ)))
        mixed_surface(entry);
}

static MIXED_CODE void mixed_pairs(struct mixed_packet *p)
{
    const struct footprint_result *const first = &p->runs[0][0].run;
    for (unsigned v = 0; v < VISITS; ++v) {
        struct count_window shared = {0, INT32_MAX};
        for (unsigned i = 0; i < MIXED_ARMS; ++i) {
            const struct mixed_result *const e = &p->runs[v][i];
            const struct footprint_result *const r = &e->run;
            const struct mixed_result *const same_mask = &p->runs[0][(r->arm & 3) * MIXED_OBSERVERS];
            const struct mixed_result *const same_primer = &p->runs[0][(r->arm & MIXED_SPLIT) * MIXED_OBSERVERS];
            const struct raster_sample *const s = &r->sample.endpoints;
            const int32_t lo = s->offer_lo - s->edge_hi, hi = s->offer_hi - s->edge_lo;
            if (lo > shared.lo)
                shared.lo = lo;
            if (hi < shared.hi)
                shared.hi = hi;
            if (r->command_hash != first->command_hash || r->prefix_hash != first->prefix_hash ||
                r->texture_hash != first->texture_hash || e->primer_hash != same_primer->primer_hash ||
                e->seed_hash != same_mask->seed_hash || r->color_hash != same_mask->run.color_hash ||
                r->depth_hash != same_mask->run.depth_hash)
                p->errors |= BAD_PAIR;
        }
        if (shared.lo > shared.hi)
            p->errors |= BAD_PAIR;
    }
}

static MIXED_CODE void mixed_score(struct accu_result *result, const struct mixed_packet *p)
{
    /* Both cold pilots put the lowest paired bounds at +7473 terminal
       and +7577 raw IRQ. Keep a common floor below both across placements,
       polarities and beam states while reporting the actual Count bound. */
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned a = 0; a < MIXED_ARMS; a += 2 * MIXED_OBSERVERS)
            for (unsigned obs = RIGHT_EDGE_CURRENT; obs <= RIGHT_EDGE_IRQ; ++obs) {
                const struct raster_sample *const cluster = &p->runs[v][a + obs].run.sample.endpoints;
                const struct raster_sample *const alternate = &p->runs[v][a + MIXED_OBSERVERS + obs].run.sample.endpoints;
                const struct count_window delta = edge_difference(right_elapsed(cluster, obs),
                                                                  right_elapsed(alternate, obs));
                accu_timing_check(result, delta.lo, 7000, INT32_MAX);
            }
}

static MIXED_CODE void raster_mixed_z(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct mixed_packet *const p = &mixed_report;
    memset(p, 0, sizeof *p);
    p->magic = MIXED_MAGIC;
    p->version = 1;
    p->count = VISITS * MIXED_ARMS;
    p->stride = sizeof(struct mixed_result);
    p->command = PhysicalAddr(COMMANDS);
    p->scan = PhysicalAddr(SCAN);
    p->texture = FOOTPRINT_TEXELS;
    p->sampler = RASTER_CODE;
    p->phase = RASTER_PHASE;
    p->age = RASTER_AGE;
    p->step = RIGHT_EDGE_STEP;
    p->cut1 = RIGHT_EDGE_CUT_1;
    p->cut2 = RIGHT_EDGE_CUT_2;
    p->sampled_row = MIXED_SURFACE_ROW;
    p->first_qword = MIXED_FIRST_WORD;
    p->second_qword = MIXED_SECOND_WORD;
    narrow_seed();
    p->scan_hash = hash(UncachedAddr(SCAN), SCAN_WORDS);
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned i = 0; i < MIXED_ARMS; ++i) {
            const unsigned index = v ? MIXED_ARMS - 1 - i : i;
            const unsigned arm = index / MIXED_OBSERVERS;
            struct mixed_result *const e = &p->runs[v][index];
            struct footprint_result *const r = &e->run;
            *r = (struct footprint_result){
                .sequence = v * MIXED_ARMS + i + 1, .visit = v, .arm = arm, .mode = MIXED_MODE,
                .color = FOOTPRINT_COLOR + 2 * GUARDS, .width = MIXED_WIDTH, .rows = MIXED_ROWS,
                .depth = FOOTPRINT_DEPTH + 2 * GUARDS + (arm & MIXED_SPLIT ? FOOTPRINT_REGION : 0),
                .clear = FAR_Z, .groups = NARROW_GROUPS, .h_start = arm & MIXED_VISIBLE ? H_OPEN : 0,
            };
            e->observer = index % MIXED_OBSERVERS;
            e->mask = mixed_mask(arm);
            mixed_trial(e);
            p->errors |= r->errors;
            ++p->completed;
            if (r->errors & (BAD_SETUP | BAD_DMA | BAD_IRQ))
                goto finished;
        }
    mixed_pairs(p);
    if (hash(UncachedAddr(SCAN), SCAN_WORDS) != p->scan_hash)
        p->errors |= BAD_RENDER;
finished:
    data_cache_hit_writeback(p, sizeof *p);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p, sizeof *p);
    accu_exact(result, p->errors, 0);
    if (!p->errors)
        mixed_score(result, p);
}
