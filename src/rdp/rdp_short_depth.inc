#define SHORT_Z_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.87.short_depth")))
#define SHORT_Z_CONST __attribute__((section(".rodata.accu64.after_scopes.final.87.short_depth")))

enum {
    SHORT_Z_MAGIC = 0x535a5331, /* SZS1 */
    SHORT_Z_RECT = 0, SHORT_Z_LEFT, SHORT_Z_RIGHT,
    SHORT_Z_RAMP = 0, SHORT_Z_EQUAL, SHORT_Z_REJECT,
    SHORT_Z_X = 16, SHORT_Z_Y = 8, SHORT_Z_ROWS = 16, SHORT_Z_TILES = 32,
    SHORT_Z_COLS = 8, SHORT_Z_X_STEP = 32, SHORT_Z_Y_STEP = 24,
    SHORT_Z_BYTES = 44 * 4, SHORT_Z_VISITS = 2,
};

struct short_z_profile {
    uint8_t edge, width, height, draws, x_shift, history, tiled;
    uint16_t z_shift;
};
#define SHORT_Z_LENGTHS(edge, w, h) {edge, w, h, 1, 0, 0, 0, 0}, \
    {edge, w, h, 8, 0, 0, 0, 0}, {edge, w, h, 32, 0, 0, 0, 0}
static const struct short_z_profile short_z_profiles[] SHORT_Z_CONST = {
    SHORT_Z_LENGTHS(SHORT_Z_LEFT, 4, 6),
    SHORT_Z_LENGTHS(SHORT_Z_RECT, 4, 6),
    {SHORT_Z_RECT, 1, 6, 32, 0, 0, 0, 0},
    {SHORT_Z_RIGHT, 4, 6, 32, 0, 0, 0, 0},
    {SHORT_Z_LEFT, 4, 9, 32, 0, 0, 0, 0},
    SHORT_Z_LENGTHS(SHORT_Z_LEFT, 8, 9),
    {SHORT_Z_LEFT, 12, 9, 32, 0, 0, 0, 0},
    {SHORT_Z_LEFT, 12, 16, 32, 0, 0, 0, 0},
    {SHORT_Z_LEFT, 8, 9, 32, 1, 0, 0, 0},
    {SHORT_Z_LEFT, 8, 9, 32, 4, 0, 0, 0},
    {SHORT_Z_LEFT, 8, 9, 32, 0, SHORT_Z_EQUAL, 0, 0},
    {SHORT_Z_LEFT, 8, 9, 32, 0, SHORT_Z_REJECT, 0, 0},
    {SHORT_Z_LEFT, 8, 9, 32, 0, 0, 1, 0},
    {SHORT_Z_LEFT, 8, 9, 32, 0, 0, 0, 0x800},
    {SHORT_Z_RECT, 4, 6, 32, 0, SHORT_Z_EQUAL, 0, 0},
};
#undef SHORT_Z_LENGTHS
enum { SHORT_Z_PROFILES = sizeof short_z_profiles / sizeof *short_z_profiles,
       SHORT_Z_ARMS = SHORT_Z_PROFILES * PIPE_BOTH,
       SHORT_Z_RUNS = SHORT_Z_VISITS * SHORT_Z_ARMS };

struct short_z_row {
    uint32_t profile, visit, observer, errors, bytes, command_hash;
    uint32_t edge, width, height, draws, x, y, slope, history, tiled, depth, clear, z_first, z_last;
    uint32_t color_hash, depth_hash, pixels, depth_pixels, words, full_words, first_hue, later_hue, mixed_hue;
    uint32_t guards, sp_before, sp_after, ri_before, ri_after;
    uint32_t start, end, current, status, pending, ack, vi_control, vi_origin, vi_width, h_start, v_start;
    uint32_t mask[SHORT_Z_ROWS];
    struct pipe_sample sample;
};
struct short_z_packet {
    uint32_t magic, version, completed, flags, count, stride, profiles, command, color, depth;
    uint32_t texture, scan, sampler, live, mode_hi, mode_lo, pitch, phase, age, step, limit, tile_x, tile_y;
    struct short_z_row rows[SHORT_Z_RUNS];
};

#define short_z_report (*(struct short_z_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof short_z_report + 64 <= ACCU_probe_packet_BYTES &&
               offsetof(struct short_z_packet, rows) == 92 &&
               offsetof(struct short_z_row, sample) == 240 &&
               sizeof(struct short_z_row) == 544,
               "SZS1 mailbox and row layout");
_Static_assert(PRESS_COMMAND + SHORT_Z_TILES * SHORT_Z_BYTES + 8 + 16 < PRESS_PRIMER &&
               PRESS_DEPTH + 0x800 + PRESS_PIXELS * 2 + 32 < 0x7e0000 &&
               SHORT_Z_X + (SHORT_Z_COLS - 1) * SHORT_Z_X_STEP + 12 < PRESS_WIDTH &&
               SHORT_Z_Y + (SHORT_Z_TILES / SHORT_Z_COLS - 1) * SHORT_Z_Y_STEP + SHORT_Z_ROWS < PRESS_HEIGHT,
               "SZS1 command and surface placements");

static SHORT_Z_CODE bool short_z_prime(const struct short_z_row *r)
{
    if (!pressure_prime(true))
        return false;
    pressure_surface_init(r->depth, r->clear);
    const uint32_t select_depth[] = {0xe7000000, 0, 0xfe000000, r->depth, 0xe9000000, 0};
    uint32_t *const list = pressure_ram(PRESS_PRIMER);
    memcpy(list, select_depth, sizeof select_depth);
    data_cache_hit_writeback(list, sizeof select_depth);
    fence();
    dp[0] = PRESS_PRIMER;
    dp[1] = PRESS_PRIMER + sizeof select_depth;
    fence();
    if (!accu_rdp_wait_dp())
        return false;
    *mi_mode = 0x800;
    fence();
    return !(*mi & MI_DP) && dp[2] == PRESS_PRIMER + sizeof select_depth && !(dp[3] & DPC_IDLE_MASK);
}

static inline void short_z_triangle(uint32_t *tri, unsigned x, unsigned y, unsigned width,
                                    unsigned height, bool right, uint32_t slope, bool green,
                                    uint32_t depth)
{
    const unsigned bottom = (y + height) * 4;
    memset(tri, 0, SHORT_Z_BYTES);
    tri[0] = 0x0f000000 | (right ? 0 : 0x00800000) | bottom;
    tri[1] = (bottom << 16) | y * 4;
    tri[2] = tri[6] = (x + (right ? 0 : width)) << 16;
    tri[4] = (x + (right ? width : 0)) << 16;
    tri[3] = tri[7] = slope;
    tri[8] = green ? 0x000000f0 : 0x00f00000;
    tri[9] = 0x000000ff;
    tri[25] = 0x00010000;
    tri[40] = depth;
}

static SHORT_Z_CODE void short_z_list(struct short_z_row *r)
{
    uint32_t *const list = pressure_ram(PRESS_COMMAND);
    const bool right = r->edge == SHORT_Z_RIGHT;
    const bool taper = r->edge != SHORT_Z_RECT;
    const uint32_t step = taper ? (r->width << 16) / r->height : 0;
    r->slope = right ? step : 0u - step;
    uint32_t *tri = list;
    for (unsigned i = 0; i < r->draws; ++i, tri += SHORT_Z_BYTES / 4) {
        const unsigned x = r->x + (r->tiled ? i % SHORT_Z_COLS * SHORT_Z_X_STEP : 0);
        const unsigned y = r->y + (r->tiled ? i / SHORT_Z_COLS * SHORT_Z_Y_STEP : 0);
        short_z_triangle(tri, x, y, r->width, r->height, right, r->slope, i != 0,
                         PIPE_DEPTH_INITIAL - (r->history == SHORT_Z_EQUAL ? 0 : i * PIPE_DEPTH_STEP));
    }
    tri[0] = 0xe9000000;
    tri[1] = 0;
    r->bytes = r->draws * SHORT_Z_BYTES + 8;
    r->command_hash = hash(list, r->bytes / 4);
    data_cache_hit_writeback(list, r->bytes);
    fence();
}

static SHORT_Z_CODE void short_z_surface(struct short_z_row *r)
{
    const volatile uint16_t *const c = UncachedAddr(pressure_ram(PRESS_COLOR - 32));
    const volatile uint16_t *const z = UncachedAddr(pressure_ram(r->depth - 32));
    uint32_t tile_masks[SHORT_Z_TILES][SHORT_Z_ROWS] = {{0}};
    for (unsigned i = 0; i < 16; ++i) {
        r->guards += c[i] != GUARD || z[i] != GUARD;
        r->guards += c[PRESS_PIXELS + 16 + i] != GUARD || z[PRESS_PIXELS + 16 + i] != GUARD;
    }
    for (unsigned y = 0; y < PRESS_HEIGHT; ++y) {
        const unsigned tile_y = r->tiled ? (y - r->y) / SHORT_Z_Y_STEP : 0;
        const unsigned row = y - r->y - tile_y * SHORT_Z_Y_STEP;
        unsigned word_pixels = 0;
        for (unsigned x = 0; x < PRESS_WIDTH; ++x) {
            const unsigned i = 16 + y * PRESS_WIDTH + x;
            const unsigned tile_x = r->tiled ? (x - r->x) / SHORT_Z_X_STEP : 0;
            const unsigned tile = tile_y * SHORT_Z_COLS + tile_x;
            const unsigned col = x - r->x - tile_x * SHORT_Z_X_STEP;
            const bool inside = tile_x < SHORT_Z_COLS && tile < (r->tiled ? r->draws : 1) &&
                                row < r->height && col < r->width;
            const uint16_t color_word = c[i], depth_word = z[i];
            const bool painted = color_word != BG, written = depth_word != r->clear;
            if (painted || written) {
                const unsigned depth_index = r->tiled ? tile : r->draws - 1;
                const unsigned expected = PIPE_Z_FIRST -
                    (r->history == SHORT_Z_EQUAL ? 0 : depth_index * PIPE_Z_STEP);
                if (!inside || r->history == SHORT_Z_REJECT || !painted || depth_word != expected) {
                    r->errors |= BAD_RENDER;
                } else {
                    tile_masks[tile][row] |= 1u << col;
                }
            }
            if (painted) {
                const unsigned red = color_word >> 11, green = (color_word >> 6) & 31;
                r->first_hue += red > green;
                r->later_hue += green > red;
                r->mixed_hue += red == green;
            }
            r->pixels += painted;
            r->depth_pixels += written;
            word_pixels += painted;
            if ((x & 3) == 3) {
                r->words += word_pixels != 0;
                r->full_words += word_pixels == 4;
                word_pixels = 0;
            }
        }
    }
    memcpy(r->mask, tile_masks[0], sizeof r->mask);
    if (r->history != SHORT_Z_REJECT) {
        for (unsigned y = 0; y < r->height; ++y) {
            if (!r->mask[y] || (y && (r->mask[y] & ~r->mask[y - 1])) ||
                (r->edge == SHORT_Z_RECT && r->mask[y] != (1u << r->width) - 1))
                r->errors |= BAD_RENDER;
        }
    }
    for (unsigned i = 1; r->tiled && i < r->draws; ++i)
        if (memcmp(r->mask, tile_masks[i], sizeof r->mask))
            r->errors |= BAD_RENDER;
    r->color_hash = hash(UncachedAddr(pressure_ram(PRESS_COLOR)), PRESS_PIXELS / 2);
    r->depth_hash = hash(UncachedAddr(pressure_ram(r->depth)), PRESS_PIXELS / 2);
    if (r->history == SHORT_Z_RAMP && !r->tiled && r->draws > 1 && r->later_hue != r->pixels)
        r->errors |= BAD_RENDER;
    if (r->history == SHORT_Z_EQUAL && (!r->first_hue ||
        (r->edge == SHORT_Z_RECT && r->first_hue != r->pixels)))
        r->errors |= BAD_RENDER;
    if (r->guards || r->pixels != r->depth_pixels ||
        hash(UncachedAddr(pressure_ram(PRESS_COMMAND)), r->bytes / 4) != r->command_hash)
        r->errors |= BAD_RENDER;
}

static SHORT_Z_CODE void short_z_launch(struct short_z_row *r)
{
    const bool irq = r->observer == PIPE_IRQ;
    const uint32_t end = PRESS_COMMAND + r->bytes;
    pipe_live = (struct pipe_sample){
        .start = PRESS_COMMAND, .end = end,
        .port = irq ? 0xa4300008 : 0xa4100008, .mask = irq ? MI_DP : 0xffffff,
        .targets = irq ? 1 : TP_CUTS,
        .target = {irq ? MI_DP : PRESS_COMMAND + 8,
                   PRESS_COMMAND + SHORT_Z_BYTES / 2, PRESS_COMMAND + SHORT_Z_BYTES,
                   PRESS_COMMAND + (r->draws + 1) / 2 * SHORT_Z_BYTES, end - 8, end},
    };
    r->ri_before = *(const volatile uint32_t *)FOOTPRINT_RI;
    r->sp_before = *sp;
    ((void (*)(struct pipe_sample *))(uintptr_t)ACCU_SCRATCH(cache_pressure_code))(&pipe_live);
    r->sample = pipe_live;
    const struct pipe_sample *const s = &r->sample;
    if (!s->offer_hi || (s->previous & 0x3fe) != PRESS_BEAM - 2 || (s->beam & 0x3fe) != PRESS_BEAM ||
        s->edge_hi - s->edge_lo >= 128 || s->offer_lo - s->edge_hi < PRESS_LAUNCH ||
        s->offer_lo - s->edge_hi >= PRESS_LAUNCH + 32 || s->offer_hi - s->offer_lo >= 64)
        r->errors |= BAD_PHASE;
    if (s->seen != s->targets || !s->polls || s->endpoint_end != s->end) {
        r->errors |= irq ? BAD_IRQ : BAD_DMA;
        return;
    }
    for (unsigned i = 0; i < s->seen; ++i) {
        const struct pipe_cut *const cut = &s->cuts[i];
        if ((cut->first.value & s->mask) < cut->target ||
            (cut->last.hi && (cut->last.value & s->mask) >= cut->target) ||
            cut->target != s->target[i] || cut->first.hi - s->offer_hi >= TP_LIMIT ||
            (!irq && (cut->first.value < s->start || cut->first.value > s->end || (cut->first.value & 7))))
            r->errors |= BAD_DMA;
    }
}

static SHORT_Z_CODE bool short_z_finish(struct short_z_row *r)
{
    if (!accu_rdp_wait_dp()) {
        r->errors |= BAD_IRQ;
        return false;
    }
    r->start = dp[0];
    r->end = dp[1];
    r->current = dp[2];
    r->status = dp[3];
    r->pending = *mi;
    *mi_mode = 0x800;
    fence();
    r->ack = *mi;
    r->ri_after = *(const volatile uint32_t *)FOOTPRINT_RI;
    r->sp_after = *sp;
    r->vi_control = vi[0];
    r->vi_origin = vi[1];
    r->vi_width = vi[2];
    r->h_start = vi[9];
    r->v_start = vi[10];
    if (r->start != PRESS_COMMAND || r->end != PRESS_COMMAND + r->bytes || r->current != r->end ||
        r->status & DPC_IDLE_MASK || !(r->pending & MI_DP) || r->ack & MI_DP || !quiet() ||
        r->vi_control != VI_CONTROL || r->vi_origin != PRESS_SCAN ||
        r->vi_width != PRESS_WIDTH || r->h_start != H_OPEN || r->v_start != V_WINDOW)
        r->errors |= BAD_ORDER;
    return true;
}

static SHORT_Z_CODE void short_z_trial(struct short_z_row *r)
{
    if (!quiet() || !short_z_prime(r)) {
        r->errors |= BAD_SETUP;
        return;
    }
    short_z_list(r);
    short_z_launch(r);
    if (short_z_finish(r))
        short_z_surface(r);
}

static SHORT_Z_CODE void short_z_pairs(struct short_z_packet *p)
{
    for (unsigned i = 0; i < p->completed; ++i) {
        const struct short_z_row *const r = &p->rows[i];
        for (unsigned j = 0; j < i; ++j) {
            const struct short_z_row *const q = &p->rows[j];
            if (r->profile == q->profile &&
                (r->color_hash != q->color_hash || r->depth_hash != q->depth_hash ||
                 r->command_hash != q->command_hash))
                p->flags |= BAD_PAIR;
            if (r->edge != q->edge || r->height != q->height || r->width != q->width || r->x != q->x)
                continue;
            if (r->draws == q->draws && r->tiled == q->tiled &&
                (r->history == SHORT_Z_EQUAL) == (q->history == SHORT_Z_EQUAL) &&
                r->command_hash != q->command_hash)
                p->flags |= BAD_PAIR;
            if (r->history != SHORT_Z_REJECT && q->history != SHORT_Z_REJECT &&
                memcmp(r->mask, q->mask, sizeof r->mask))
                p->flags |= BAD_PAIR;
        }
    }
}

static SHORT_Z_CODE bool short_z_video(void)
{
    uint32_t *const tex = pressure_ram(PRESS_TEXTURE);
    uint32_t *const scan = pressure_ram(PRESS_SCAN);
    for (unsigned i = 0; i < 16; ++i)
        tex[i] = 0xd687d687;
    for (unsigned i = 0; i < PRESS_PIXELS / 2; ++i)
        scan[i] = 0x39cf39cf;
    data_cache_hit_writeback(tex, 64);
    data_cache_hit_writeback(scan, PRESS_PIXELS * 2);
    fence();
    if (!texture_scanout_video(PRESS_SCAN, H_OPEN))
        return false;
    accu_install_code(ACCU_SCRATCH(cache_pressure_code), accu_triangle_pipeline_image, TP_CODE_BYTES);
    return true;
}

static SHORT_Z_CODE void raster_short_depth(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    struct short_z_packet *const p = &short_z_report;
    memset(p, 0, sizeof *p);
    p->magic = SHORT_Z_MAGIC;
    p->version = 1;
    p->count = SHORT_Z_RUNS;
    p->stride = sizeof(struct short_z_row);
    p->profiles = SHORT_Z_PROFILES;
    p->command = PRESS_COMMAND;
    p->color = PRESS_COLOR;
    p->depth = PRESS_DEPTH;
    p->texture = PRESS_TEXTURE;
    p->scan = PRESS_SCAN;
    p->sampler = PhysicalAddr(ACCU_SCRATCH(cache_pressure_code));
    p->live = PhysicalAddr(ACCU_SCRATCH(cache_pressure_live));
    p->mode_hi = 0xef882c3f;
    p->mode_lo = 0x00442478;
    p->pitch = PRESS_WIDTH;
    p->phase = PRESS_BEAM;
    p->age = PRESS_LAUNCH;
    p->step = TP_STEP;
    p->limit = TP_LIMIT;
    p->tile_x = SHORT_Z_X_STEP;
    p->tile_y = SHORT_Z_Y_STEP;
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    if (!short_z_video()) {
        p->flags = BAD_SETUP;
        goto done;
    }
    for (unsigned visit = 0; visit < SHORT_Z_VISITS; ++visit) {
        for (unsigned i = 0; i < SHORT_Z_ARMS; ++i) {
            const unsigned arm = visit ? SHORT_Z_ARMS - 1 - i : i;
            const struct short_z_profile *const a = &short_z_profiles[arm / PIPE_BOTH];
            struct short_z_row *const r = &p->rows[p->completed];
            r->profile = arm / PIPE_BOTH;
            r->visit = visit;
            r->observer = arm % PIPE_BOTH;
            r->edge = a->edge;
            r->width = a->width;
            r->height = a->height;
            r->draws = a->draws;
            r->x = SHORT_Z_X + a->x_shift;
            r->y = SHORT_Z_Y;
            r->history = a->history;
            r->tiled = a->tiled;
            r->depth = PRESS_DEPTH + a->z_shift;
            r->clear = a->history == SHORT_Z_REJECT ? 0 : FAR_Z;
            r->z_first = PIPE_DEPTH_INITIAL;
            r->z_last = PIPE_DEPTH_INITIAL - (a->history == SHORT_Z_EQUAL ? 0 : (a->draws - 1) * PIPE_DEPTH_STEP);
            short_z_trial(r);
            p->flags |= r->errors;
            ++p->completed;
            if (r->errors & (BAD_SETUP | BAD_IRQ))
                goto done;
        }
    }
    short_z_pairs(p);
done:
    C0_WRITE_STATUS(status);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p,
                       offsetof(struct short_z_packet, rows) + p->completed * sizeof(struct short_z_row));
    accu_exact(result, p->flags, 0);
}

#undef SHORT_Z_CODE
#undef SHORT_Z_CONST
