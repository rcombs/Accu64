#define DEPTH_WIDTH_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.93.depth_width")))
#define DEPTH_WIDTH_CONST __attribute__((section(".rodata.accu64.after_scopes.final.93.depth_width")))

enum {
    DEPTH_WIDTH_MAGIC = 0x44535731, /* DSW1 */
    SPAN_ROWS = 9, SPAN_DRAWS = 16, SPAN_COLS = 4, SPAN_X_STEP = 40, SPAN_Y_STEP = 16,
    SPAN_RECT = 0, SPAN_TAPER, SPAN_BLOCKS, SPAN_INTERLEAVE,
    SPAN_BASE = 0, SPAN_BOTH_PAGES, SPAN_DEPTH_PAGE, SPAN_COLOR_PAGE,
    SPAN_MIXED = 3,
};

struct depth_width_profile { uint8_t kind, width, history, placement; };
#define SPAN_PAIR(w, place) {SPAN_RECT, w, SHORT_Z_RAMP, place}, {SPAN_RECT, w, SHORT_Z_REJECT, place}
#define SPAN_WIDTH(w) SPAN_PAIR(w, SPAN_BASE), SPAN_PAIR(w, SPAN_BOTH_PAGES), SPAN_PAIR(w, SPAN_DEPTH_PAGE)
static const struct depth_width_profile depth_width_profiles[] DEPTH_WIDTH_CONST = {
    SPAN_WIDTH(12), SPAN_WIDTH(16), SPAN_WIDTH(20), SPAN_WIDTH(24), SPAN_WIDTH(32),
    SPAN_PAIR(20, SPAN_COLOR_PAGE),
    {SPAN_RECT, 20, SHORT_Z_EQUAL, SPAN_BASE},
    {SPAN_TAPER, 16, SHORT_Z_RAMP, SPAN_BASE},
    {SPAN_TAPER, 16, SPAN_MIXED, SPAN_BASE},
    {SPAN_BLOCKS, 12, SHORT_Z_RAMP, SPAN_BASE},
    {SPAN_INTERLEAVE, 12, SHORT_Z_RAMP, SPAN_BASE},
};
#undef SPAN_WIDTH
#undef SPAN_PAIR

enum { SPAN_PROFILES = sizeof depth_width_profiles / sizeof *depth_width_profiles,
       SPAN_ARMS = SPAN_PROFILES * PIPE_BOTH, SPAN_RUNS = SHORT_Z_VISITS * SPAN_ARMS };

struct depth_width_row {
    struct short_z_row clock;
    uint32_t kind, placement, color, canonical_hash;
    uint32_t other_masks[SPAN_DRAWS - 1][SPAN_ROWS];
};
struct depth_width_packet {
    uint32_t magic, version, completed, flags, count, stride, profiles, command, color, depth;
    uint32_t texture, scan, sampler, live, mode_hi, mode_lo, pitch, phase, age, step, limit, tile_x, tile_y;
    struct depth_width_row rows[SPAN_RUNS];
};
#define depth_width_report (*(struct depth_width_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(offsetof(struct depth_width_packet, rows) == 92 &&
               sizeof(struct depth_width_row) == 1100 && sizeof depth_width_report + 64 <= ACCU_probe_packet_BYTES,
               "DSW1 packet and mailbox layout");
_Static_assert(PRESS_COLOR + 0x800 + PRESS_PIXELS * 2 + 32 < PRESS_TEXTURE &&
               PRESS_DEPTH + 0x800 + PRESS_PIXELS * 2 + 32 < 0x7e0000 &&
               PRESS_COMMAND + SPAN_DRAWS * SHORT_Z_BYTES + 8 < PRESS_PRIMER &&
               SHORT_Z_X + (SPAN_COLS - 1) * SPAN_X_STEP + 32 < PRESS_WIDTH &&
               SHORT_Z_Y + (SPAN_DRAWS / SPAN_COLS - 1) * SPAN_Y_STEP + SPAN_ROWS < PRESS_HEIGHT,
               "DSW1 command, texture, scanout and surface separation");

static inline unsigned depth_width_id(const struct depth_width_row *r, unsigned slot)
{
    return r->kind == SPAN_INTERLEAVE ? slot / 2 + (slot & 1) * (SPAN_DRAWS / 2) : slot;
}

static inline unsigned depth_width_pixels(const struct depth_width_row *r, unsigned id)
{
    return r->clock.tiled && id >= SPAN_DRAWS / 2 ? 16 : r->clock.width;
}

static inline unsigned depth_width_clear(const struct depth_width_row *r, unsigned y)
{
    return r->clock.history == SPAN_MIXED && ((y - r->clock.y) & 1) && y - r->clock.y < SPAN_ROWS ?
           0 : r->clock.clear;
}

static DEPTH_WIDTH_CODE bool depth_width_prime(const struct depth_width_row *row)
{
    const struct short_z_row *const r = &row->clock;
    if (!pressure_prime(true))
        return false;
    pressure_surface_init(row->color, BG);
    pressure_surface_init(r->depth, r->clear);
    if (r->history == SPAN_MIXED) {
        volatile uint32_t *const z = UncachedAddr(pressure_ram(r->depth));
        for (unsigned y = r->y + 1; y < r->y + SPAN_ROWS; y += 2)
            for (unsigned x = 0; x < PRESS_WIDTH / 2; ++x)
                z[y * (PRESS_WIDTH / 2) + x] = 0;
    }
    const uint32_t select_planes[] = {
        0xe7000000, 0, 0xff100000 | (PRESS_WIDTH - 1), row->color,
        0xfe000000, r->depth, 0xe9000000, 0,
    };
    uint32_t *const list = pressure_ram(PRESS_PRIMER);
    memcpy(list, select_planes, sizeof select_planes);
    data_cache_hit_writeback(list, sizeof select_planes);
    fence();
    dp[0] = PRESS_PRIMER;
    dp[1] = PRESS_PRIMER + sizeof select_planes;
    fence();
    if (!accu_rdp_wait_dp())
        return false;
    *mi_mode = 0x800;
    fence();
    return !(*mi & MI_DP) && dp[2] == PRESS_PRIMER + sizeof select_planes && !(dp[3] & DPC_IDLE_MASK);
}

static DEPTH_WIDTH_CODE uint32_t depth_width_canonical(const struct depth_width_row *r,
                                                       const volatile uint32_t *list)
{
    uint32_t draws[SPAN_DRAWS];
    for (unsigned slot = 0; slot < SPAN_DRAWS; ++slot)
        draws[depth_width_id(r, slot)] = hash(list + slot * (SHORT_Z_BYTES / 4), SHORT_Z_BYTES / 4);
    return hash(draws, SPAN_DRAWS);
}

static DEPTH_WIDTH_CODE void depth_width_list(struct depth_width_row *row)
{
    struct short_z_row *const r = &row->clock;
    uint32_t *const list = pressure_ram(PRESS_COMMAND);
    uint32_t *tri = list;
    for (unsigned slot = 0; slot < SPAN_DRAWS; ++slot, tri += SHORT_Z_BYTES / 4) {
        const unsigned id = depth_width_id(row, slot);
        const unsigned x = r->x + (r->tiled ? id % SPAN_COLS * SPAN_X_STEP : 0);
        const unsigned y = r->y + (r->tiled ? id / SPAN_COLS * SPAN_Y_STEP : 0);
        short_z_triangle(tri, x, y, depth_width_pixels(row, id), SPAN_ROWS, false, r->slope,
                         id != 0, PIPE_DEPTH_INITIAL - (r->history == SHORT_Z_EQUAL ? 0 : id * PIPE_DEPTH_STEP));
    }
    tri[0] = 0xe9000000;
    tri[1] = 0;
    r->bytes = SPAN_DRAWS * SHORT_Z_BYTES + 8;
    r->command_hash = hash(list, r->bytes / 4);
    row->canonical_hash = depth_width_canonical(row, list);
    data_cache_hit_writeback(list, r->bytes);
    fence();
}

static DEPTH_WIDTH_CODE void depth_width_surface(struct depth_width_row *row)
{
    struct short_z_row *const r = &row->clock;
    const volatile uint16_t *const color = UncachedAddr(pressure_ram(row->color - 32));
    const volatile uint16_t *const depth = UncachedAddr(pressure_ram(r->depth - 32));
    for (unsigned i = 0; i < 16; ++i) {
        r->guards += color[i] != GUARD || depth[i] != GUARD;
        r->guards += color[PRESS_PIXELS + 16 + i] != GUARD || depth[PRESS_PIXELS + 16 + i] != GUARD;
    }
    for (unsigned y = 0; y < PRESS_HEIGHT; ++y) {
        const unsigned ty = r->tiled ? (y - r->y) / SPAN_Y_STEP : 0;
        const unsigned local_y = y - r->y - ty * SPAN_Y_STEP;
        const unsigned clear = depth_width_clear(row, y);
        unsigned word_pixels = 0;
        for (unsigned x = 0; x < PRESS_WIDTH; ++x) {
            const unsigned tx = r->tiled ? (x - r->x) / SPAN_X_STEP : 0;
            const unsigned local_x = x - r->x - tx * SPAN_X_STEP;
            const unsigned tile = ty * SPAN_COLS + tx;
            const unsigned i = 16 + y * PRESS_WIDTH + x;
            const bool drawn = color[i] != BG;
            const bool written = depth[i] != clear;
            if (drawn || written) {
                const bool inside = tx < SPAN_COLS && tile < SPAN_DRAWS && local_y < SPAN_ROWS &&
                                    local_x < depth_width_pixels(row, tile);
                const unsigned id = r->tiled ? tile : SPAN_DRAWS - 1;
                const unsigned expected = PIPE_Z_FIRST - (r->history == SHORT_Z_EQUAL ? 0 : id * PIPE_Z_STEP);
                if (!inside || !drawn || depth[i] != expected || !clear) {
                    r->errors |= BAD_RENDER;
                } else {
                    uint32_t *const mask = tile ? row->other_masks[tile - 1] : r->mask;
                    mask[local_y] |= 1u << local_x;
                    const unsigned red = color[i] >> 11, green = (color[i] >> 6) & 31;
                    const bool first = r->history == SHORT_Z_EQUAL || (r->tiled && !tile);
                    if (row->kind != SPAN_TAPER && (first ? red <= green : green <= red))
                        r->errors |= BAD_RENDER;
                    r->first_hue += red > green;
                    r->later_hue += green > red;
                    r->mixed_hue += red == green;
                }
            }
            r->pixels += drawn;
            r->depth_pixels += written;
            word_pixels += drawn;
            if ((x & 3) == 3) {
                r->words += word_pixels != 0;
                r->full_words += word_pixels == 4;
                word_pixels = 0;
            }
        }
    }
    for (unsigned tile = 0; tile < (r->tiled ? SPAN_DRAWS : 1); ++tile) {
        const uint32_t *const mask = tile ? row->other_masks[tile - 1] : r->mask;
        const unsigned width = depth_width_pixels(row, tile);
        const uint32_t full = UINT32_MAX >> (32 - width);
        uint32_t previous = full;
        for (unsigned y = 0; y < SPAN_ROWS; ++y) {
            if (!depth_width_clear(row, r->y + y)) {
                if (mask[y])
                    r->errors |= BAD_RENDER;
            } else if (row->kind != SPAN_TAPER) {
                if (mask[y] != full)
                    r->errors |= BAD_RENDER;
            } else {
                if (!mask[y] || (mask[y] & ~previous) || (mask[y] & (mask[y] + 1)))
                    r->errors |= BAD_RENDER;
                previous = mask[y];
            }
        }
    }
    const volatile uint32_t *const commands = UncachedAddr(pressure_ram(PRESS_COMMAND));
    r->color_hash = hash(UncachedAddr(pressure_ram(row->color)), PRESS_PIXELS / 2);
    r->depth_hash = hash(UncachedAddr(pressure_ram(r->depth)), PRESS_PIXELS / 2);
    if (r->guards || r->pixels != r->depth_pixels || hash(commands, r->bytes / 4) != r->command_hash ||
        depth_width_canonical(row, commands) != row->canonical_hash)
        r->errors |= BAD_RENDER;
}

static DEPTH_WIDTH_CODE void depth_width_trial(struct depth_width_row *r)
{
    if (!quiet() || !depth_width_prime(r)) {
        r->clock.errors |= BAD_SETUP;
        return;
    }
    depth_width_list(r);
    short_z_launch(&r->clock);
    if (short_z_finish(&r->clock))
        depth_width_surface(r);
}

static DEPTH_WIDTH_CODE void depth_width_pairs(struct depth_width_packet *p)
{
    for (unsigned i = 0; i < p->completed; ++i) {
        const struct depth_width_row *const a = &p->rows[i];
        const struct short_z_row *const r = &a->clock;
        for (unsigned j = 0; j < i; ++j) {
            const struct depth_width_row *const b = &p->rows[j];
            const struct short_z_row *const q = &b->clock;
            if (r->tiled != q->tiled || r->width != q->width || r->edge != q->edge)
                continue;
            if ((r->history == SHORT_Z_EQUAL) == (q->history == SHORT_Z_EQUAL) &&
                (a->canonical_hash != b->canonical_hash ||
                 ((a->kind == b->kind) != (r->command_hash == q->command_hash))))
                p->flags |= BAD_PAIR;
            if (r->history == q->history && (r->color_hash != q->color_hash || r->depth_hash != q->depth_hash ||
                memcmp(r->mask, q->mask, sizeof r->mask) ||
                memcmp(a->other_masks, b->other_masks, sizeof a->other_masks)))
                p->flags |= BAD_PAIR;
            if (r->history == SPAN_MIXED && q->history == SHORT_Z_RAMP)
                for (unsigned y = 0; y < SPAN_ROWS; y += 2)
                    if (r->mask[y] != q->mask[y])
                        p->flags |= BAD_PAIR;
            if (q->history == SPAN_MIXED && r->history == SHORT_Z_RAMP)
                for (unsigned y = 0; y < SPAN_ROWS; y += 2)
                    if (r->mask[y] != q->mask[y])
                        p->flags |= BAD_PAIR;
        }
    }
}

static DEPTH_WIDTH_CODE void raster_depth_width(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    struct depth_width_packet *const p = &depth_width_report;
    memset(p, 0, sizeof *p);
    p->magic = DEPTH_WIDTH_MAGIC;
    p->version = 1;
    p->count = SPAN_RUNS;
    p->stride = sizeof(struct depth_width_row);
    p->profiles = SPAN_PROFILES;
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
    p->tile_x = SPAN_X_STEP;
    p->tile_y = SPAN_Y_STEP;
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    if (!short_z_video()) {
        p->flags = BAD_SETUP;
        goto done;
    }
    for (unsigned visit = 0; visit < SHORT_Z_VISITS; ++visit) {
        for (unsigned i = 0; i < SPAN_ARMS; ++i) {
            const unsigned arm = visit ? SPAN_ARMS - 1 - i : i;
            const struct depth_width_profile *const profile = &depth_width_profiles[arm / PIPE_BOTH];
            struct depth_width_row *const row = &p->rows[p->completed];
            struct short_z_row *const r = &row->clock;
            row->kind = profile->kind;
            row->placement = profile->placement;
            row->color = PRESS_COLOR + (profile->placement == SPAN_BOTH_PAGES ||
                                      profile->placement == SPAN_COLOR_PAGE ? 0x800 : 0);
            r->profile = arm / PIPE_BOTH;
            r->visit = visit;
            r->observer = arm % PIPE_BOTH;
            r->edge = profile->kind == SPAN_TAPER ? SHORT_Z_LEFT : SHORT_Z_RECT;
            r->width = profile->width;
            r->height = SPAN_ROWS;
            r->draws = SPAN_DRAWS;
            r->x = SHORT_Z_X;
            r->y = SHORT_Z_Y;
            r->history = profile->history;
            r->tiled = profile->kind >= SPAN_BLOCKS;
            r->depth = PRESS_DEPTH + (profile->placement == SPAN_BOTH_PAGES ||
                                    profile->placement == SPAN_DEPTH_PAGE ? 0x800 : 0);
            r->clear = r->history == SHORT_Z_REJECT ? 0 : FAR_Z;
            r->z_first = PIPE_DEPTH_INITIAL;
            r->z_last = PIPE_DEPTH_INITIAL - (r->history == SHORT_Z_EQUAL ? 0 : (SPAN_DRAWS - 1) * PIPE_DEPTH_STEP);
            r->slope = r->edge == SHORT_Z_LEFT ? 0u - ((r->width << 16) / SPAN_ROWS) : 0;
            depth_width_trial(row);
            p->flags |= r->errors;
            ++p->completed;
            if (r->errors & (BAD_SETUP | BAD_IRQ))
                goto done;
        }
    }
    depth_width_pairs(p);
done:
    C0_WRITE_STATUS(status);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p,
                       offsetof(struct depth_width_packet, rows) + p->completed * sizeof(struct depth_width_row));
    accu_exact(result, p->flags, 0);
}

#undef DEPTH_WIDTH_CODE
#undef DEPTH_WIDTH_CONST
