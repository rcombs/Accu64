#define EDGE_ALIGN_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.8.raster_edge_alignment")))

enum {
    EDGE_ALIGN_MAGIC = 0x54455733, /* TEW3 */
    EDGE_ALIGN_Y = 1, EDGE_ALIGN_GROUPS = 128,
    EDGE_ALIGN_WORDS = 10, EDGE_ALIGN_ROI = WIDTH * EDGE_ALIGN_Y + X - 4,
    EDGE_ALIGN_BASE_ARMS = 64, EDGE_ALIGN_ARMS = EDGE_ALIGN_BASE_ARMS + 4,
    EDGE_ALIGN_ORIGINAL = 0, EDGE_ALIGN_NO_READ = 1, EDGE_ALIGN_NO_AA = 2,
    EDGE_ALIGN_PASS = 1, EDGE_ALIGN_INSET = 2, EDGE_ALIGN_READ_OFF = 4,
    EDGE_ALIGN_LANE = 8, EDGE_ALIGN_SHIFT = 16, EDGE_ALIGN_LONG = 32,
    EDGE_ALIGN_BAD_ADDRESS = 256, EDGE_ALIGN_BAD_PROGRESS = 512,
};

struct edge_align_trial {
    struct edge_result edge;
    uint32_t stride, color_first, depth_first;
    uint32_t color[EDGE_ALIGN_WORDS], depth[EDGE_ALIGN_WORDS];
};
struct edge_align_packet {
    uint32_t magic, version, completed, errors, count, stride, command, scan, texture, sampler;
    uint32_t phase, age, step, cut1, cut2;
    struct edge_coverage_result legacy;
    struct edge_align_trial runs[VISITS][EDGE_ALIGN_ARMS];
};
#define edge_align_report (*(struct edge_align_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(offsetof(struct edge_align_packet, legacy) == 60 &&
               sizeof(struct edge_align_trial) == 384 &&
               sizeof edge_align_report <= NARROW_LIVE_OFFSET &&
               EDGE_ALIGN_ROI % 4 == 0 &&
               COMMAND_OFFSET + (EDGE_ALIGN_GROUPS * GROUP_WORDS + 2) * 4 <= ACCU_PROBE_PACKET_OFFSET,
               "TEW3 uses the existing sampler, live block and disjoint command range");

static EDGE_ALIGN_CODE bool edge_align_stride(const struct edge_align_trial *entry)
{
    /* Keep the original fill, texture, Z base and OtherModes. Only the
       color width changes after that primer. The RDP shares it with Z. */
    const uint32_t commands[] = {
        0xe7000000, 0, 0xff100000 | (entry->stride - 1), entry->edge.run.color, 0xe9000000, 0,
    };
    const uint32_t base = PhysicalAddr(PRIMER);
    memcpy(PRIMER, commands, sizeof commands);
    data_cache_hit_writeback(PRIMER, sizeof commands);
    fence();
    dp[0] = base;
    dp[1] = base + sizeof commands;
    fence();
    if (!accu_rdp_wait_dp())
        return false;
    *mi_mode = 0x800;
    fence();
    return dp[2] == base + sizeof commands && !(dp[3] & DPC_IDLE_MASK) && !(*mi & MI_DP);
}

static EDGE_ALIGN_CODE void edge_align_stage(struct edge_result *e)
{
    struct footprint_result *const r = &e->run;
    for (unsigned i = 0; i < r->groups; ++i) {
        uint32_t *const group = COMMANDS + i * GROUP_WORDS;
        narrow_group(group, r->width, EDGE_ALIGN_Y, EDGE_ALIGN_Y + 1, i);
        group[4] = group[8] = e->right;
        group[6] = e->left;
    }
    const unsigned words = r->groups * GROUP_WORDS;
    COMMANDS[words] = 0xe9000000;
    COMMANDS[words + 1] = 0;
    data_cache_hit_writeback(COMMANDS, (words + 2) * 4);
    fence();
    r->sample.endpoints.start = PhysicalAddr(COMMANDS);
    r->sample.endpoints.end = r->sample.endpoints.start + (words + 2) * 4;
    r->command_hash = hash(UncachedAddr(COMMANDS), words + 2);
    r->prefix_hash = hash(UncachedAddr(COMMANDS), words);
}

static EDGE_ALIGN_CODE void edge_align_render(struct edge_align_trial *entry)
{
    struct edge_result *const e = &entry->edge;
    struct footprint_result *const r = &e->run;
    const volatile uint16_t *const c = UncachedAddr(footprint_surface(r->color));
    const volatile uint16_t *const z = UncachedAddr(footprint_surface(r->depth));
    const unsigned first = GUARDS + (entry->color_first - r->color) / 2;
    const unsigned end = first + r->width;
    const unsigned middle = first + r->width / 2;
    const bool pass = r->clear == FAR_Z;
    const volatile uint32_t *const cw = (const volatile uint32_t *)(c + GUARDS + EDGE_ALIGN_ROI);
    const volatile uint32_t *const zw = (const volatile uint32_t *)(z + GUARDS + EDGE_ALIGN_ROI);

    r->color_pixel = c[middle];
    r->depth_pixel = z[middle];
    e->left_guard = edge_marker(c, z, first - 1);
    e->first = edge_marker(c, z, first);
    e->last = edge_marker(c, z, end - 1);
    e->right_guard = edge_marker(c, z, end);
    r->color_hash = hash((const volatile uint32_t *)c, SURFACE_BYTES / 4);
    r->depth_hash = hash((const volatile uint32_t *)z, SURFACE_BYTES / 4);
    for (unsigned j = 0; j < EDGE_ALIGN_WORDS; ++j) {
        entry->color[j] = cw[j];
        entry->depth[j] = zw[j];
    }
    for (unsigned i = 0; i < SURFACE_BYTES / 2; ++i) {
        const uint16_t pixel = c[i], depth = z[i];
        const bool guard = i < GUARDS || i >= GUARDS + WIDTH * HEIGHT;
        const bool painted = pass && i >= first && i < end;
        r->color_touched += !guard && pixel != BG;
        r->depth_touched += !guard && depth != r->clear;
        r->guards += pixel != (guard ? GUARD : painted ? r->color_pixel : BG) ||
                     depth != (guard ? GUARD : painted ? r->depth_pixel : r->clear);
    }
    const unsigned painted = pass ? r->width : 0;
    if (r->guards || r->color_touched != painted || r->depth_touched != painted)
        r->errors |= BAD_RENDER;
}

static EDGE_ALIGN_CODE void edge_align_measure(struct edge_align_trial *entry)
{
    struct edge_result *const e = &entry->edge;
    struct footprint_result *const r = &e->run;
    if (!narrow_begin(r) || !edge_align_stride(entry)) {
        r->errors |= BAD_SETUP;
        return;
    }
    edge_align_stage(e);
    narrow_observe(r, RASTER_PHASE);
    narrow_settled_state(r);
    const struct raster_sample *const s = &r->sample.endpoints;
    if (s->last_active && (s->last_active < s->start || s->last_active >= s->end || (s->last_active & 7)))
        r->errors |= BAD_DMA;
    if (!(r->errors & (BAD_DMA | BAD_IRQ)))
        edge_align_render(entry);
}

static EDGE_ALIGN_CODE void edge_align_trial(struct edge_align_trial *entry, unsigned v, unsigned i, unsigned index)
{
    const bool aa_control = index >= EDGE_ALIGN_BASE_ARMS;
    const bool pass = index & EDGE_ALIGN_PASS;
    const bool inset = index & EDGE_ALIGN_INSET;
    const unsigned mode = aa_control ? EDGE_ALIGN_NO_AA :
                          index & EDGE_ALIGN_READ_OFF ? EDGE_ALIGN_NO_READ : EDGE_ALIGN_ORIGINAL;
    const unsigned lane = aa_control || (index & EDGE_ALIGN_LANE);
    const unsigned shift = aa_control || (index & EDGE_ALIGN_SHIFT);
    const unsigned width = !aa_control && (index & EDGE_ALIGN_LONG) ? 8 : 4;
    const unsigned left = X + shift;
    const unsigned right = left + width;
    struct edge_result *const e = &entry->edge;
    struct footprint_result *const r = &e->run;
    *r = (struct footprint_result){
        .sequence = v * EDGE_ALIGN_ARMS + i + 1, .visit = v, .arm = index,
        .color = FOOTPRINT_COLOR + 2 * GUARDS, .depth = FOOTPRINT_DEPTH + 2 * GUARDS,
        .mode = footprint_modes[0] & ~(mode == EDGE_ALIGN_NO_READ ? EDGE_IMAGE_READ :
                                       mode == EDGE_ALIGN_NO_AA ? EDGE_AA_ENABLE : 0),
        .clear = pass ? FAR_Z : FOOTPRINT_DEPTH_CLEAR,
        .width = width, .rows = 1, .groups = EDGE_ALIGN_GROUPS, .h_start = 0,
    };
    entry->stride = WIDTH + lane - shift;
    const unsigned offset = EDGE_ALIGN_Y * entry->stride + left;
    entry->color_first = r->color + 2 * offset;
    entry->depth_first = r->depth + 2 * offset;
    e->left = left << 16;
    e->right = (right << 16) - inset * 0x4000;
    e->words = (offset + width - 1) / 4 - offset / 4 + 1;
}

static EDGE_ALIGN_CODE void edge_align_pairs(void)
{
    struct edge_align_packet *const p = &edge_align_report;
    for (unsigned v = 0; v < VISITS; ++v) {
        struct count_window view = {0, INT32_MAX};
        for (unsigned i = 0; i < EDGE_ALIGN_ARMS; ++i) {
            struct edge_align_trial *const entry = &p->runs[v][i];
            struct footprint_result *const r = &entry->edge.run;
            const unsigned key = i < EDGE_ALIGN_BASE_ARMS ? i :
                                 (i & (EDGE_ALIGN_PASS | EDGE_ALIGN_INSET)) | EDGE_ALIGN_SHIFT | EDGE_ALIGN_LANE;
            const unsigned image_key = key & ~(EDGE_ALIGN_SHIFT | EDGE_ALIGN_READ_OFF | EDGE_ALIGN_INSET);
            const unsigned draw_key = key & ~(EDGE_ALIGN_LANE | EDGE_ALIGN_READ_OFF | EDGE_ALIGN_PASS);
            const struct edge_align_trial *const image = &p->runs[0][image_key];
            const struct footprint_result *const draw = &p->runs[0][draw_key].edge.run;
            const struct footprint_result *const value = &p->runs[0][i & EDGE_ALIGN_PASS].edge.run;
            const struct raster_sample *const s = &r->sample.endpoints;
            const struct count_window launch = {s->offer_lo - s->edge_hi, s->offer_hi - s->edge_lo};
            if (launch.lo > view.lo)
                view.lo = launch.lo;
            if (launch.hi < view.hi)
                view.hi = launch.hi;
            if (entry->color_first != image->color_first || entry->depth_first != image->depth_first ||
                entry->edge.words != image->edge.words)
                r->errors |= EDGE_ALIGN_BAD_ADDRESS;
            if (r->command_hash != draw->command_hash || r->prefix_hash != draw->prefix_hash ||
                r->texture_hash != value->texture_hash || r->color_pixel != value->color_pixel ||
                r->depth_pixel != value->depth_pixel ||
                memcmp(entry->color, image->color, sizeof entry->color) ||
                memcmp(entry->depth, image->depth, sizeof entry->depth))
                r->errors |= BAD_PAIR;
            p->errors |= r->errors;
        }
        if (view.lo > view.hi)
            p->errors |= BAD_PHASE;
    }
}

/* The one-row eight-pixel inset/reject arm has a resolved lane penalty
   with either IM_RD setting. Leave the shorter, passing and AA arms as
   comparisons, and keep the original TEW2 score on its own selector. */
static EDGE_ALIGN_CODE void edge_align_score(void)
{
    struct edge_align_packet *const p = &edge_align_report;
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned x = 0; x <= EDGE_ALIGN_SHIFT; x += EDGE_ALIGN_SHIFT)
            for (unsigned m = 0; m <= EDGE_ALIGN_READ_OFF; m += EDGE_ALIGN_READ_OFF) {
                const unsigned key = EDGE_ALIGN_LONG | EDGE_ALIGN_INSET | x | m;
                const struct footprint_result *const a = &p->runs[v][key].edge.run;
                struct footprint_result *const b = &p->runs[v][key | EDGE_ALIGN_LANE].edge.run;
                const struct raster_sample *const sa = &a->sample.endpoints, *const sb = &b->sample.endpoints;
                const struct footprint_cut *const ca = &a->sample.cuts[1], *const cb = &b->sample.cuts[1];
                const struct count_window window_a = from_offer(sa, ca->lo, ca->hi);
                const struct count_window window_b = from_offer(sb, cb->lo, cb->hi);
                const struct count_window raw_dp = edge_difference(from_offer(sa, sa->irq_lo, sa->irq_hi),
                                                                   from_offer(sb, sb->irq_lo, sb->irq_hi));
                if (!overlaps(window_a, window_b) || cb->current >= ca->current)
                    b->errors |= EDGE_ALIGN_BAD_PROGRESS;
                if (!ACCU_TIMING_WINDOW(raw_dp, (struct count_window){512, 1280}))
                    b->errors |= EDGE_BAD_IRQ_TIME;
                p->errors |= b->errors;
            }
}

static EDGE_ALIGN_CODE void edge_align_legacy(struct edge_coverage_result *entry)
{
    struct edge_result *const e = &entry->edge;
    e->run = (struct footprint_result){
        .sequence = 1, .arm = 5 << NARROW_SHAPE_SHIFT | REJECT,
        .color = FOOTPRINT_COLOR + 2 * GUARDS, .depth = FOOTPRINT_DEPTH + 2 * GUARDS,
        .mode = footprint_modes[0], .clear = FOOTPRINT_DEPTH_CLEAR,
        .width = EDGE_COVERAGE_WIDTH, .rows = EDGE_ROWS, .groups = NARROW_GROUPS, .h_start = 0,
    };
    e->left = (X + 1) << 16;
    e->right = ((X + 1 + EDGE_COVERAGE_WIDTH) << 16) - 0x4000;
    e->words = 2;
    coverage_measure(entry);
}

static EDGE_ALIGN_CODE void raster_edge_alignment(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct edge_align_packet *const p = &edge_align_report;
    memset(p, 0, sizeof *p);
    p->magic = EDGE_ALIGN_MAGIC;
    p->version = 1;
    p->count = EDGE_ALIGN_ARMS * VISITS;
    p->stride = sizeof(struct edge_align_trial);
    p->command = PhysicalAddr(COMMANDS);
    p->scan = PhysicalAddr(SCAN);
    p->texture = FOOTPRINT_TEXELS;
    p->sampler = RASTER_CODE;
    p->phase = RASTER_PHASE;
    p->age = RASTER_AGE;
    p->step = RASTER_STEP;
    p->cut1 = NARROW_FIRST_POLL * RASTER_STEP;
    p->cut2 = NARROW_LAST_POLL * RASTER_STEP;
    narrow_seed();
    if (!narrow_install(RASTER_PHASE)) {
        p->errors |= BAD_SETUP;
        goto finished;
    }
    edge_align_legacy(&p->legacy);
    p->errors |= p->legacy.edge.run.errors;
    if (p->errors)
        goto finished;
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned i = 0; i < EDGE_ALIGN_ARMS; ++i) {
            const unsigned index = v ? EDGE_ALIGN_ARMS - 1 - i : i;
            struct edge_align_trial *const entry = &p->runs[v][index];
            edge_align_trial(entry, v, i, index);
            edge_align_measure(entry);
            p->errors |= entry->edge.run.errors;
            ++p->completed;
            if (entry->edge.run.errors & (BAD_SETUP | BAD_DMA | BAD_IRQ))
                goto finished;
        }
    edge_align_pairs();
    if (!p->errors)
        edge_align_score();
finished:
    data_cache_hit_writeback(p, sizeof *p);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p, sizeof *p);
    accu_exact_scored(result, p->errors, EDGE_BAD_TERMINAL_TIME | EDGE_BAD_IRQ_TIME);
}
