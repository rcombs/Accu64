/* Pixel-level companion to the R0E8 image-read toggle. */
#define LATCH_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.3.rdp_0e_latch")))

enum {
    LATCH_MAGIC = 0x52304539, LATCH_VISITS = 2, LATCH_MODES = 32,
    LATCH_READ = 1, LATCH_ORIGIN = 2, LATCH_BLUE = 4, LATCH_SYNC = 8, LATCH_HALO = 16, LATCH_HALO_COLOR = 0x5749,
    LATCH_X = 16, LATCH_W = 16, LATCH_H = 3, LATCH_DONOR_Y = 8,
    LATCH_FIRST_Y = 12, LATCH_NEXT_Y = 16, LATCH_GRIDS = 3,
    LATCH_WORD_PIXELS = 4, LATCH_DONOR = 0, LATCH_FIRST = 1, LATCH_NEXT = 2,
    LATCH_BAD_SETUP = 1, LATCH_BAD_DP = 2, LATCH_BAD_GUARD = 4, LATCH_BAD_READ = 8, LATCH_BAD_RGB = 16,
};

struct latch_trial {
    uint32_t sequence, mode, flags, end, current, status, mi, ack, guards, texture_hash, command_hash;
    uint32_t offer_count, done_count, alternating;
    uint16_t grid[LATCH_GRIDS][LATCH_H][LATCH_W];
};
struct latch_header {
    uint32_t magic, version, ready, flags, complete, stride, list, color, donor, texture;
    uint32_t pitch, vi_control, h_start, v_start, read_mode, force_mode;
};
struct latch_report {
    struct latch_header header;
    struct latch_trial rows[LATCH_VISITS][LATCH_MODES];
};
enum {
    LATCH_DIRECTION_MAGIC = 0x52304541,
    LATCH_REVERSE = 4, LATCH_RECOLOR_TRAILING = 8, LATCH_RECOLOR_LEADING = 16,
    LATCH_TAG_SIDE_PIXELS = 8, LATCH_NEIGHBOR_PIXELS = 2 * LATCH_TAG_SIDE_PIXELS,
};
typedef uint16_t latch_neighbors[LATCH_H][LATCH_NEIGHBOR_PIXELS];
struct latch_direction_trial {
    struct latch_trial sample;
    latch_neighbors neighbors;
};
struct latch_direction_report {
    struct latch_header header;
    struct latch_direction_trial rows[LATCH_VISITS][LATCH_MODES];
};
#define latch (*(struct latch_header *)r0e_report)
#define legacy_latch (*(struct latch_report *)r0e_report)
#define direction_latch (*(struct latch_direction_report *)r0e_report)
_Static_assert(sizeof(struct latch_trial) == 344 && offsetof(struct latch_report, rows) == 64 &&
               R0E_PACKET_OFFSET + sizeof legacy_latch <= ACCU_probe_packet_BYTES, "R0E9 packet layout");
_Static_assert(sizeof(struct latch_direction_trial) == 440 &&
               offsetof(struct latch_direction_report, rows) == 64 &&
               R0E_PACKET_OFFSET + sizeof direction_latch <= ACCU_probe_packet_BYTES, "R0EA packet layout");
_Static_assert(GUARDS * sizeof(uint16_t) % 16 == 0 && WIDTH % LATCH_WORD_PIXELS == 0 &&
               LATCH_X % LATCH_WORD_PIXELS == 0 && LATCH_W % LATCH_WORD_PIXELS == 0,
               "R0E9 word-aligned pixels");

/* Low bit clear in the CPU-seeded draw rectangles. Row, word and lane tags occupy
   the green channel. The donor uses the same lane ramp in red or blue. */
static unsigned latch_green(unsigned x, unsigned y)
{
    return 16 + ((3 * y + 5 * (x / LATCH_WORD_PIXELS) + x % LATCH_WORD_PIXELS) & 15);
}

/* The two untouched words on either side retain separate row, word,
   lane and palette tags. All RGB components are even before blending. */
static unsigned latch_neighbor_column(unsigned x)
{
    if (x >= LATCH_X - LATCH_TAG_SIDE_PIXELS && x < LATCH_X)
        return x - (LATCH_X - LATCH_TAG_SIDE_PIXELS);
    if (x >= LATCH_X + LATCH_W && x < LATCH_X + LATCH_W + LATCH_TAG_SIDE_PIXELS)
        return LATCH_TAG_SIDE_PIXELS + x - (LATCH_X + LATCH_W);
    return LATCH_NEIGHBOR_PIXELS;
}

static uint16_t latch_neighbor_tag(unsigned mode, unsigned column, unsigned row)
{
    const bool trailing = column >= LATCH_TAG_SIDE_PIXELS;
    const bool recolored = mode & (trailing ? LATCH_RECOLOR_TRAILING : LATCH_RECOLOR_LEADING);
    const unsigned red = 4 + 16 * trailing + 8 * recolored;
    const unsigned green = 4 + 12 * ((column / LATCH_WORD_PIXELS) & 1) + 2 * row;
    const unsigned blue = 6 + 4 * (column % LATCH_WORD_PIXELS);
    return (red << 11) | (green << 6) | (blue << 1);
}

static uint16_t latch_seed(bool donor, bool tagged, unsigned mode, unsigned x, unsigned y)
{
    const unsigned lane = x % LATCH_WORD_PIXELS;
    if (donor && y >= LATCH_DONOR_Y && y < LATCH_DONOR_Y + LATCH_H) {
        if (x >= LATCH_X && x < LATCH_X + LATCH_W)
            return (18 + lane * 4) << (!tagged && (mode & LATCH_BLUE) ? 1 : 11);
        if (tagged) {
            const unsigned column = latch_neighbor_column(x);
            if (column < LATCH_NEIGHBOR_PIXELS)
                return latch_neighbor_tag(mode, column, y - LATCH_DONOR_Y);
            return GUARD;
        }
        if ((mode & LATCH_HALO) && x >= LATCH_X - 8 && x < LATCH_X + LATCH_W + 8)
            return LATCH_HALO_COLOR;
    }
    if (!donor && ((y >= LATCH_FIRST_Y && y < LATCH_FIRST_Y + LATCH_H) ||
                   (y >= LATCH_NEXT_Y && y < LATCH_NEXT_Y + LATCH_H)) &&
        x >= LATCH_X - LATCH_WORD_PIXELS && x < LATCH_X + LATCH_W + 2 * LATCH_WORD_PIXELS)
        return latch_green(x, y) << 6;
    return GUARD;
}

static unsigned latch_shift(unsigned mode)
{
    return mode & LATCH_ORIGIN ? LATCH_WORD_PIXELS : 0;
}

LATCH_CODE static void latch_draw(uint32_t **out, unsigned y, bool reverse)
{
    const unsigned bottom = (y + LATCH_H) * 4;
    const unsigned major = reverse ? LATCH_X + LATCH_W : LATCH_X;
    const unsigned minor = reverse ? LATCH_X : LATCH_X + LATCH_W;
    const uint32_t words[DRAW_WORDS] = {
        [0] = (reverse ? 0x0e000000 : 0x0e800000) | bottom, [1] = (bottom << 16) | (y * 4),
        [2] = minor << 16, [4] = major << 16, [6] = minor << 16,
        /* White texels multiplied by black shade with alpha 128. */
        [9] = 0x00000080, [25] = 0x40000000,
    };
    memcpy(*out, words, sizeof words);
    *out += DRAW_WORDS;
}

LATCH_CODE static void latch_build(struct latch_trial *r, bool tagged)
{
    const uint64_t combiner = RDPQ_COMBINER_TEX_SHADE;
    uint32_t *out = arena.upper;
    command(&out, 0xe7000000, 0);
    command(&out, 0xed000000, (WIDTH * 4 << 12) | HEIGHT * 4);
    command(&out, R0E_COLOR_RGBA16, latch.donor);
    command(&out, 0xfc000000 | ((combiner >> 32) & 0xffffff), (uint32_t)combiner);
    command(&out, 0xf5100400, 0x00080200);
    command(&out, 0xf2000000, (28 << 12) | 28);
    r0e_upload(&out);
    command(&out, R0E_MODE_HIGH, R0E_MODE);
    latch_draw(&out, LATCH_DONOR_Y, tagged && (r->mode & LATCH_REVERSE));

    /* Changing ColorImage and OtherModes is always protected. The
       optional PipeSync is between the two same-state target draws. */
    command(&out, 0xe7000000, 0);
    command(&out, R0E_COLOR_RGBA16, latch.color + latch_shift(r->mode) * sizeof(uint16_t));
    command(&out, R0E_MODE_HIGH, r->mode & LATCH_READ ? R0E_MODE : R0E_MODE & ~R0E_IMAGE_READ_EN);
    latch_draw(&out, LATCH_FIRST_Y, false);
    command(&out, !tagged && (r->mode & LATCH_SYNC) ? 0xe7000000 : 0, 0);
    latch_draw(&out, LATCH_NEXT_Y, false);
    command(&out, 0xe9000000, 0);
    r->end = PhysicalAddr(out);
    data_cache_hit_writeback(arena.upper, (out - arena.upper) * sizeof *out);
    r->command_hash = hash(UncachedAddr(arena.upper), (out - arena.upper) * 2);
}

LATCH_CODE static void latch_surfaces(struct latch_trial *r, bool verify, latch_neighbors *neighbors)
{
    const unsigned shift = latch_shift(r->mode);
    for (unsigned donor = 0; donor < 2; ++donor) {
        volatile uint16_t *const base = UncachedAddr(donor ? arena.depth : arena.color);
        volatile uint16_t *const pixels = base + GUARDS;
        for (unsigned i = 0; i < GUARDS; ++i) {
            if (verify) {
                r->guards += base[i] != GUARD;
                r->guards += pixels[WIDTH * HEIGHT + i] != GUARD;
            } else {
                base[i] = pixels[WIDTH * HEIGHT + i] = GUARD;
            }
        }
        for (unsigned y = 0; y < HEIGHT; ++y) {
            const bool first = y >= LATCH_FIRST_Y && y < LATCH_FIRST_Y + LATCH_H;
            const bool next = y >= LATCH_NEXT_Y && y < LATCH_NEXT_Y + LATCH_H;
            const unsigned draw_x = LATCH_X + (donor ? 0 : shift);
            for (unsigned x = 0; x < WIDTH; ++x) {
                const uint16_t seed = latch_seed(donor, neighbors != NULL, r->mode, x, y);
                if (!verify) {
                    pixels[y * WIDTH + x] = seed;
                } else {
                    const uint16_t value = pixels[y * WIDTH + x];
                    const bool draw = x >= draw_x && x < draw_x + LATCH_W &&
                        (donor ? y >= LATCH_DONOR_Y && y < LATCH_DONOR_Y + LATCH_H : first || next);
                    if (draw) {
                        const unsigned grid = donor ? LATCH_DONOR : first ? LATCH_FIRST : LATCH_NEXT;
                        const unsigned top = donor ? LATCH_DONOR_Y : first ? LATCH_FIRST_Y : LATCH_NEXT_Y;
                        r->grid[grid][y - top][x - draw_x] = value;
                    } else {
                        r->guards += value != seed;
                        if (neighbors && donor && y >= LATCH_DONOR_Y && y < LATCH_DONOR_Y + LATCH_H) {
                            const unsigned column = latch_neighbor_column(x);
                            if (column < LATCH_NEIGHBOR_PIXELS)
                                (*neighbors)[y - LATCH_DONOR_Y][column] = value;
                        }
                    }
                }
            }
        }
    }
}

LATCH_CODE static unsigned latch_check_read(const struct latch_trial *r, bool tagged)
{
    for (unsigned y = 0; y < LATCH_H; ++y) {
        for (unsigned x = 0; x < LATCH_W; ++x) {
            const unsigned seed = latch_seed(true, tagged, r->mode, LATCH_X + x, LATCH_DONOR_Y + y);
            if (r->grid[LATCH_DONOR][y][x] != seed / 2)
                return LATCH_BAD_READ;
            if (!(r->mode & LATCH_READ))
                continue;
            const unsigned phys_x = LATCH_X + latch_shift(r->mode) + x;
            const unsigned first = latch_green(phys_x, LATCH_FIRST_Y + y);
            const unsigned next = latch_green(phys_x, LATCH_NEXT_Y + y);
            const uint16_t a = r->grid[LATCH_FIRST][y][x], b = r->grid[LATCH_NEXT][y][x];
            /* The enabled path exposes green from the addressed pixel.
               Keep the single RGB555 rounding step in its band. */
            if (((a | b) & ~0x07c0u) ||
                a / 64 < first / 2 || a / 64 > (first + 1) / 2 ||
                b / 64 < next / 2 || b / 64 > (next + 1) / 2)
                return LATCH_BAD_READ;
        }
    }
    return 0;
}

static bool latch_half_rgb(uint16_t output, uint16_t input, bool coverage)
{
    if ((output & 1) != coverage)
        return false;
    for (unsigned shift = 1; shift <= 11; shift += 5) {
        const unsigned from = (input >> shift) & 31;
        const unsigned to = (output >> shift) & 31;
        if (to < from / 2 || to > (from + 1) / 2)
            return false;
    }
    return true;
}

LATCH_CODE static unsigned latch_check_force(struct latch_trial *r)
{
    const uint16_t halo = r->mode & LATCH_HALO ? LATCH_HALO_COLOR : GUARD;
    for (unsigned draw = LATCH_FIRST; draw <= LATCH_NEXT; ++draw) {
        bool alternating = true, halo_only = true;
        for (unsigned y = 0; y < LATCH_H; ++y) {
            for (unsigned x = 0; x < LATCH_W; ++x) {
                const unsigned phys_x = LATCH_X + latch_shift(r->mode) + x;
                const uint16_t color = r->grid[draw][y][x];
                const bool neighbor = latch_half_rgb(color, halo, true);
                const bool donor_word = (phys_x / LATCH_WORD_PIXELS) & 1;
                halo_only &= neighbor;
                alternating &= donor_word ? latch_half_rgb(color, r->grid[LATCH_DONOR][y][x], true) : neighbor;
            }
        }
        if (!alternating && !halo_only)
            return LATCH_BAD_RGB;
        if (alternating)
            r->alternating |= 1u << (draw - LATCH_FIRST);
    }
    return 0;
}

LATCH_CODE static unsigned latch_check_pairs(void)
{
    for (unsigned mode = 0; mode < LATCH_MODES; mode += 2) {
        if (mode & LATCH_SYNC)
            continue;
        unsigned alternates = 0;
        for (unsigned visit = 0; visit < LATCH_VISITS; ++visit)
            alternates |= legacy_latch.rows[visit][mode].alternating |
                          legacy_latch.rows[visit][mode | LATCH_SYNC].alternating;
        /* Isolated force-only draws can retain the halo in both word
           classes. Require the donor lane signature in both draws
           across reciprocal continuity controls for each seed/origin. */
        if (alternates != 3)
            return LATCH_BAD_RGB;
    }
    return 0;
}

LATCH_CODE static unsigned latch_check_direction(struct latch_trial *r, const latch_neighbors *neighbors)
{
    for (unsigned draw = LATCH_FIRST; draw <= LATCH_NEXT; ++draw) {
        bool alternating = true, neighbor_only = true;
        for (unsigned y = 0; y < LATCH_H; ++y)
            for (unsigned x = 0; x < LATCH_W; ++x) {
                const uint16_t pixel = r->grid[draw][y][x];
                const uint16_t donor = r->grid[LATCH_DONOR][y][x];
                if (r->mode & LATCH_REVERSE) {
                    if (pixel != (donor | 1))
                        return LATCH_BAD_RGB;
                    continue;
                }
                const unsigned lane = x % LATCH_WORD_PIXELS;
                /* The final donor row supplies all three target rows. */
                const uint16_t neighbor = (*neighbors)[LATCH_H - 1][LATCH_TAG_SIDE_PIXELS + lane];
                const bool tag = latch_half_rgb(pixel, neighbor, true);
                const bool odd_word = ((LATCH_X + latch_shift(r->mode) + x) / LATCH_WORD_PIXELS) & 1;
                neighbor_only &= tag;
                alternating &= odd_word ? latch_half_rgb(pixel, donor, true) : tag;
            }
        if (r->mode & LATCH_REVERSE)
            continue;
        if (alternating)
            r->alternating |= 1u << (draw - LATCH_FIRST);
        if (!alternating && !neighbor_only)
            return LATCH_BAD_RGB;
    }
    return 0;
}

LATCH_CODE static unsigned latch_check_direction_pairs(void)
{
    unsigned flags = 0;
    for (unsigned mode = 0; mode < LATCH_MODES; ++mode) {
        unsigned alternates = 0;
        const unsigned base_mode = mode & ~(LATCH_RECOLOR_TRAILING | LATCH_RECOLOR_LEADING);
        for (unsigned visit = 0; visit < LATCH_VISITS; ++visit) {
            const struct latch_trial *const sample = &direction_latch.rows[visit][mode].sample;
            if (sample->command_hash != direction_latch.rows[0][base_mode].sample.command_hash)
                flags |= LATCH_BAD_GUARD;
            alternates |= sample->alternating;
        }
        /* Allow the observed all-neighbor state per draw while retaining
           a positive alternating witness in the reciprocal visits. */
        if (!(mode & (LATCH_READ | LATCH_REVERSE)) && alternates != 3)
            flags |= LATCH_BAD_RGB;
    }
    return flags;
}

LATCH_CODE static bool latch_run(struct latch_trial *r, uint32_t expected_texture, latch_neighbors *neighbors)
{
    latch_surfaces(r, false, neighbors);
    latch_build(r, neighbors != NULL);
    sync_bus();
    dp[START] = latch.list;
    r->offer_count = TICKS_READ();
    dp[END] = r->end;
    sync_bus();
    const uint32_t begin = TICKS_READ();
    do {
        r->mi = *mi;
        if (r->mi & MI_DP)
            break;
    } while (TICKS_READ() - begin < LIMIT);
    r->done_count = TICKS_READ();
    r->current = dp[CURRENT];
    r->status = dp[STATUS];
    ack_dp();
    r->ack = *mi;
    if (!(r->mi & MI_DP) || r->current != r->end || !quiet()) {
        r->flags |= LATCH_BAD_DP;
        return false;
    }
    latch_surfaces(r, true, neighbors);
    r->texture_hash = hash(UncachedAddr(arena.texture[0]), TILE_TEXELS);
    r->flags |= latch_check_read(r, neighbors != NULL);
    if (!(r->mode & LATCH_READ))
        r->flags |= neighbors ? latch_check_direction(r, neighbors) : latch_check_force(r);
    if (r->guards || r->texture_hash != expected_texture)
        r->flags |= LATCH_BAD_GUARD;
    return true;
}

LATCH_CODE static bool latch_stop_video(void)
{
    report.scan = PhysicalAddr(arena.scan);
    if (!configure_video() || !wait_line(522))
        return false;
    vi[10] = R0E_EMPTY_V;
    sync_bus();
    if (!wait_line(0) || !wait_line(522))
        return false;
    vi[0] = 0;
    sync_bus();
    return !vi[0] && !vi[9] && vi[10] == R0E_EMPTY_V;
}

LATCH_CODE static void r0e_latch_scope(struct accu_result *result, bool tagged)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_rdp_claim(result) || !accu_probe_claim_ai_video(result))
        return;
    accu_on_cleanup(r0e_restore);
    FIXTURE_CLEAR(PROBE_WORKSPACE);
    const size_t bytes = tagged ? sizeof direction_latch : sizeof legacy_latch;
    memset(r0e_report, 0, bytes);
    latch.magic = tagged ? LATCH_DIRECTION_MAGIC : LATCH_MAGIC;
    latch.version = 1;
    latch.stride = tagged ? sizeof(struct latch_direction_trial) : sizeof(struct latch_trial);
    latch.list = PhysicalAddr(arena.upper);
    latch.color = PhysicalAddr(arena.color + GUARDS);
    latch.donor = PhysicalAddr(arena.depth + GUARDS);
    latch.texture = PhysicalAddr(arena.texture);
    latch.pitch = WIDTH;
    latch.read_mode = R0E_MODE;
    latch.force_mode = R0E_MODE & ~R0E_IMAGE_READ_EN;
    for (unsigned n = 0; n < TILE_TEXELS; ++n)
        arena.texture[0][n] = 0xffff;
    data_cache_hit_writeback(arena.texture, sizeof arena.texture);
    const uint32_t expected_texture = hash(UncachedAddr(arena.texture[0]), TILE_TEXELS);
    disable_interrupts();
    if (!prepare_ai() || !quiet() || !latch_stop_video()) {
        latch.flags = LATCH_BAD_SETUP;
    } else {
        latch.vi_control = vi[0];
        latch.h_start = vi[9];
        latch.v_start = vi[10];
        for (unsigned visit = 0; visit < LATCH_VISITS; ++visit) {
            for (unsigned i = 0; i < LATCH_MODES; ++i) {
                /* Confirm all read-enabled maps before disabling image reads. */
                const unsigned key = visit ? LATCH_MODES - 1 - i : i;
                const unsigned mode = ((key & (LATCH_MODES / 2 - 1)) << 1) | (i < LATCH_MODES / 2);
                struct latch_direction_trial *const direction = &direction_latch.rows[visit][mode];
                struct latch_trial *const r = tagged ? &direction->sample : &legacy_latch.rows[visit][mode];
                r->mode = mode;
                const bool complete = latch_run(r, expected_texture, tagged ? &direction->neighbors : NULL);
                latch.flags |= r->flags;
                if (!complete)
                    goto export;
                r->sequence = ++latch.complete;
            }
        }
        latch.flags |= tagged ? latch_check_direction_pairs() : latch_check_pairs();
    }
export:
    enable_interrupts();
    latch.ready = 1;
    data_cache_hit_writeback(r0e_report, bytes);
    accu_probe_capture(PROBE_ID, r0e_report, bytes);
    accu_exact(result, latch.flags, 0);
}
