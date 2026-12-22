#include "contention/device_overlap.h"
#include "fault.h"
#include "memory/memory_map.h"
#include "rdp_0e_retirement_layout.h"
#include "scratch_code.h"

#define R0E_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.3.rdp_0e_retirement")))
#define R0E_LENGTH_DATA __attribute__((section(".rodata.accu64.after_scopes.final.3.rdp_0e_length")))

enum {
    R0E_MAGIC = 0x52304531, /* R0E1 */
    R0E_GEOMETRY_MAGIC = 0x52304532, /* R0E2 */
    R0E_MODE_MAGIC = 0x52304533, /* R0E3 */
    R0E_LENGTH_MAGIC = 0x52304534, /* R0E4 */
    R0E_ALIGNMENT_MAGIC = 0x52304535, /* R0E5 */
    R0E_ORIGIN_MAGIC = 0x52304536, /* R0E6 */
    R0E_CADENCE_MAGIC = 0x52304537, /* R0E7 */
    R0E_DIRECTION_MAGIC = 0x52304538, /* R0E8 */
    R0E_COLOR_RGBA16 = 0xff100000 | (WIDTH - 1),
    R0E_MODE = 0x005041c8, R0E_MODE_IMAGE_READ = 0x00552048,
    R0E_MODE_HIGH = 0xef882c3f, R0E_MODES = 2, R0E_IMAGE_READ_EN = 1 << 6,
    R0E_VISIBLE_V = 0x002501ff, R0E_EMPTY_V = 0x03ff0000,
    R0E_LAUNCH = 1632, R0E_UPLOAD_WORDS = 10, R0E_GROUP_WORDS = DRAWS * DRAW_WORDS + R0E_UPLOAD_WORDS,
    R0E_LONG_GROUPS = 2 * GROUPS, R0E_SHORT_GROUPS = 2, R0E_TRIANGLE_BYTES = 160,
};
enum {
    R0E_EARLY_DRAW, R0E_FIRST_UPLOAD, R0E_LATE_DRAW, R0E_LAST_UPLOAD, R0E_SUFFIX,
    R0E_END, R0E_RAW_IRQ, R0E_OBSERVERS,
};
enum {
    R0E_ARMS = 2 * 2 * 2 * 2 * R0E_OBSERVERS, R0E_ROWS = 2 * R0E_ARMS,
    R0E_BAD_SETUP = 1, R0E_BAD_APERTURE = 2, R0E_BAD_EVENT = 4, R0E_BAD_IRQ = 8,
    R0E_BAD_RENDER = 16, R0E_BAD_INPUT = 32, R0E_BAD_PAIR = 64, R0E_BAD_MODE_COLOR = 128,
    R0E_BAD_ALIGNMENT_TIMING = 256,
    R0E_PACKET_OFFSET = 0x20000,
    R0E_SHAPES = 3, R0E_SHAPE_OBSERVERS = 3, R0E_SHAPE_ROWS = 2 * R0E_SHAPES * 2 * R0E_SHAPE_OBSERVERS,
    R0E_X = 16, R0E_Y = 12, R0E_PIXELS_PER_WORD = 4,
    R0E_WIDE = 96, R0E_NARROW = 48, R0E_SHORT_ROWS = 24, R0E_TALL_ROWS = 48,
    R0E_GEOMETRY_EARLY = 4 * DRAW_WORDS * 4 + 16,
    R0E_SECOND_GROUP_CUT = R0E_GROUP_WORDS * 4 + R0E_GEOMETRY_EARLY,
    R0E_LENGTH_SHAPES = 2, R0E_LENGTHS = 3, R0E_LENGTH_OBSERVERS = 4,
    R0E_LENGTH_ROWS = 2 * R0E_LENGTH_SHAPES * R0E_LENGTHS * 2 * R0E_LENGTH_OBSERVERS,
    R0E_SHIFTS = 4, R0E_ALIGNMENT_ROWS = 2 * R0E_LENGTH_SHAPES * R0E_SHIFTS * R0E_LENGTH_OBSERVERS,
    R0E_ORIGIN_BYTES = R0E_PIXELS_PER_WORD * sizeof(uint16_t),
    R0E_ORIGIN_ROWS = 2 * R0E_LENGTH_SHAPES * 2 * 2 * R0E_LENGTH_OBSERVERS,
    R0E_CADENCE_OFFSETS = 9,
    R0E_CADENCE_ROWS = 2 * R0E_LENGTH_SHAPES * R0E_CADENCE_OFFSETS * R0E_LENGTH_OBSERVERS,
    R0E_CADENCE_PIXELS = (R0E_CADENCE_OFFSETS - 1) * R0E_PIXELS_PER_WORD,
    R0E_TAPER_X = 14, R0E_TAPER_Y = 13, R0E_TAPER_WIDE = 108, R0E_TAPER_ROWS = 27,
};

struct r0e_word { uint32_t lo, value, hi; };
struct r0e_active {
    uint32_t lo, current, start, end, status, raw_mi, beam, hi;
};
struct r0e_sample {
    uint32_t gate, end, threshold, kind;
    struct bracket offer;
    struct r0e_active active;
    struct r0e_word below, enter, equal, exit;
};
struct r0e_trial {
    uint32_t visit, long_list, narrow, upload, visible, observer, flags, words;
    uint32_t epoch, edge_lo, previous_line, next_line;
    uint32_t vi_control, h_start, v_start, origin, sp_before, sp_after, ai_len, pi_si;
    uint32_t commands, texture, color, depth, pixel, background, guards, ack;
    struct r0e_sample timed;
    struct state after, final;
};
struct r0e_header {
    uint32_t magic, stride, total, complete, flags, list, color, depth, texture, scan, code, launch, step;
};
struct r0e_geometry {
    struct r0e_trial trial;
    uint32_t shape, width, height, covered_rows, covered_words, partial_words;
    uint32_t color_min, color_max;
};
struct r0e_mode_trial {
    struct r0e_geometry geometry;
    uint32_t other_modes;
};
struct r0e_length_trial {
    struct r0e_trial trial;
    uint32_t shape, draws, prefix;
};
struct r0e_alignment_trial {
    struct r0e_trial trial;
    uint32_t shape, shift, draws, pixels, rows, full_words, partial_words;
    uint32_t unshifted_color, unshifted_commands;
};
struct r0e_color_bounds { uint32_t first, end; };
struct r0e_origin_trial {
    struct r0e_alignment_trial alignment;
    uint32_t image_format, image_origin;
    struct r0e_color_bounds painted;
};
struct r0e_palette {
    uint32_t count;
    uint16_t colors[16];
};
struct r0e_direction_trial {
    struct r0e_origin_trial origin;
    uint32_t other_modes;
    struct r0e_palette palette;
};
enum { R0E_RECT_ORIGINS = 5 };
static const uint8_t r0e_direction_offsets[] R0E_LENGTH_DATA = {0, 8, 40, 56, 64, 0, 8, 64};
/* The read-disabled blend produces these RGB values. The taper's partial
   pixels also use the cleared low bit. Exact hashes vary across visits. */
static const uint16_t r0e_read_off_rgb[] R0E_LENGTH_DATA =
    {0xec40, 0xec80, 0xf480, 0xf482, 0xfc80, 0xfcc0};
enum {
    R0E_DIRECTION_ARMS = sizeof r0e_direction_offsets * R0E_MODES * R0E_LENGTH_OBSERVERS,
    R0E_DIRECTION_ROWS = 2 * R0E_DIRECTION_ARMS,
};
static const uint32_t r0e_modes[R0E_MODES] = {R0E_MODE, R0E_MODE_IMAGE_READ};
/* The two modes paint the same full words but select different colors
 * within that footprint. Calibrated against original-console readback. */
static const uint32_t r0e_mode_color[R0E_MODES][R0E_SHAPES] = {
    {0xd4ba9dc5, 0x9dbb85c5, 0xffaba9c5},
    {0x1d5b41c5, 0xa73b89c5, 0x15f9abc5},
};
static const struct r0e_shape { uint8_t width, height; } r0e_shapes[R0E_SHAPES] = {
    {R0E_WIDE, R0E_SHORT_ROWS}, {R0E_NARROW, R0E_TALL_ROWS}, {R0E_NARROW, R0E_SHORT_ROWS},
};
static const uint8_t r0e_shape_observers[R0E_SHAPE_OBSERVERS] = {R0E_EARLY_DRAW, R0E_END, R0E_RAW_IRQ};
static const uint8_t r0e_length_groups[R0E_LENGTHS] R0E_LENGTH_DATA = {R0E_SHORT_GROUPS, GROUPS, R0E_LONG_GROUPS};
static const uint8_t r0e_length_observers[R0E_LENGTH_OBSERVERS] R0E_LENGTH_DATA = {
    R0E_EARLY_DRAW, R0E_LATE_DRAW, R0E_END, R0E_RAW_IRQ,
};
/* The aligned and tapered hashes come from the R0E2 and R0E1 resident arms. */
static const uint32_t r0e_length_color[R0E_LENGTH_SHAPES] R0E_LENGTH_DATA = {0xd4ba9dc5, 0xdd91bd25};
static const uint32_t r0e_alignment_commands[R0E_LENGTH_SHAPES] R0E_LENGTH_DATA = {0xad2b25b5, 0x900a59b5};
/* Recentered color keeps the original mode's screen-position dither.
 * A four-pixel shift repeats the baseline dither phase. */
static const uint32_t r0e_alignment_colors[R0E_LENGTH_SHAPES][3] R0E_LENGTH_DATA = {
    {0xd4ba9dc5, 0xdc239dc5, 0x8e2e8dc5},
    {0xdd91bd25, 0x33d1a825, 0x8be0dd25},
};
#define r0e_live (*(struct r0e_sample *)ACCU_SCRATCH(rdp_0e_plan))
#define r0e_report (ACCU_SCRATCH(probe_packet) + R0E_PACKET_OFFSET)

ACCU_SCRATCH_CHECK(rdp_0e_code, 0x400, 32);
ACCU_SCRATCH_CHECK(rdp_0e_plan, 0x80, 16);
ACCU_SCRATCH_BEFORE(rdp_0e_code, rdp_0e_plan);
_Static_assert(ACCU_rdp_0e_plan_OFFSET + ACCU_rdp_0e_plan_BYTES <= offsetof(__typeof__(arena), lower) &&
               sizeof(struct r0e_sample) <= ACCU_rdp_0e_plan_BYTES &&
               sizeof report <= R0E_PACKET_OFFSET &&
               R0E_PACKET_OFFSET + sizeof(struct r0e_header) + R0E_ROWS * sizeof(struct r0e_trial) <=
                   ACCU_probe_packet_BYTES &&
               R0E_CADENCE_ROWS * sizeof(struct r0e_origin_trial) <= R0E_ROWS * sizeof(struct r0e_trial) &&
               R0E_DIRECTION_ROWS * sizeof(struct r0e_direction_trial) <= R0E_ROWS * sizeof(struct r0e_trial) &&
               R0E_ORIGIN_ROWS * sizeof(struct r0e_origin_trial) <= R0E_ROWS * sizeof(struct r0e_trial) &&
               R0E_SHAPE_ROWS * R0E_MODES * sizeof(struct r0e_mode_trial) <= R0E_ROWS * sizeof(struct r0e_trial) &&
               R0E_LENGTH_ROWS * sizeof(struct r0e_length_trial) <= R0E_ROWS * sizeof(struct r0e_trial) &&
               R0E_ALIGNMENT_ROWS * sizeof(struct r0e_alignment_trial) <= R0E_ROWS * sizeof(struct r0e_trial) &&
               R0E_SECOND_GROUP_CUT < R0E_SHORT_GROUPS * R0E_GROUP_WORDS * 4 &&
               R0E_WIDE * R0E_SHORT_ROWS == R0E_NARROW * R0E_TALL_ROWS &&
               WIDTH % R0E_PIXELS_PER_WORD == 0 && R0E_X % R0E_PIXELS_PER_WORD == 0 &&
               R0E_WIDE % R0E_PIXELS_PER_WORD == 0 && R0E_NARROW % R0E_PIXELS_PER_WORD == 0 &&
               R0E_X + R0E_WIDE <= WIDTH && R0E_Y + R0E_TALL_ROWS <= HEIGHT &&
               (GUARDS * sizeof(uint16_t)) % 8 == 0 && R0E_ORIGIN_BYTES == 8 &&
               R0E_X + R0E_WIDE + 2 * R0E_PIXELS_PER_WORD < WIDTH &&
               R0E_TAPER_X + R0E_TAPER_WIDE + R0E_CADENCE_PIXELS < WIDTH &&
               R0E_X + R0E_WIDE + R0E_CADENCE_PIXELS < WIDTH &&
               R0E_LONG_GROUPS * R0E_GROUP_WORDS + 2 <= UPPER_WORDS + LOWER_WORDS,
               "Retirement plan, code, work areas and RAW buffers are disjoint");
_Static_assert(sizeof(struct r0e_sample) == R0E_SAMPLE_BYTES &&
               offsetof(struct r0e_sample, offer) == R0E_OFFER &&
               offsetof(struct r0e_sample, active) == R0E_ACTIVE &&
               offsetof(struct r0e_sample, below) == R0E_BELOW &&
               offsetof(struct r0e_sample, enter) == R0E_ENTER &&
               offsetof(struct r0e_sample, equal) == R0E_EQUAL &&
               offsetof(struct r0e_sample, exit) == R0E_EXIT &&
               sizeof(struct r0e_trial) == 280 && sizeof(struct r0e_geometry) == 312 &&
               sizeof(struct r0e_mode_trial) == 316 && sizeof(struct r0e_length_trial) == 292 &&
               sizeof(struct r0e_alignment_trial) == 316 && sizeof(struct r0e_origin_trial) == 332 &&
               sizeof(struct r0e_direction_trial) == 372 && sizeof(struct r0e_header) == 52,
               "Retirement assembly and RAW layouts");

extern const uint32_t accu_rdp_0e_observer[], accu_rdp_0e_observer_end[];
extern bool accu_rdp_claim(struct accu_result *);
extern void accu_rdp_restore(void);

static void r0e_upload(uint32_t **out)
{
    command(out, 0xfd100007, PhysicalAddr(arena.texture[0]));
    command(out, 0xf5100000, 7u << 24);
    command(out, 0xe6000000, 0);
    command(out, 0xf3000000, (7u << 24) | (63u << 12) | 1024);
    command(out, 0xe7000000, 0);
}

R0E_CODE static bool r0e_prime(uint32_t other_modes, uint32_t color_image)
{
    if (!prime())
        return false;
    const uint64_t combiner = RDPQ_COMBINER_TEX_SHADE;
    uint32_t *out = arena.prime;
    command(&out, R0E_MODE_HIGH, other_modes);
    /* Keep the clear and its guards at the backing base. Bind the
       measured color image in the same primer slot on both origin arms. */
    if (color_image)
        command(&out, R0E_COLOR_RGBA16, color_image);
    command(&out, 0xfc000000 | ((combiner >> 32) & 0xffffff), (uint32_t)combiner);
    command(&out, 0xf5100400, 0x00080200);
    command(&out, 0xf2000000, (28 << 12) | 28);
    r0e_upload(&out);
    command(&out, 0xe9000000, 0);
    data_cache_hit_writeback(arena.prime, (out - arena.prime) * sizeof *out);
    const uint32_t begin = TICKS_READ();
    dp[START] = PhysicalAddr(arena.prime);
    dp[END] = PhysicalAddr(out);
    sync_bus();
    do {
        if (*mi & MI_DP) {
            ack_dp();
            return quiet() && dp[CURRENT] == PhysicalAddr(out);
        }
    } while (TICKS_READ() - begin < LIMIT);
    return false;
}

static void r0e_shape_draw(uint32_t **out, const struct r0e_geometry *g)
{
    /* Ymid equals Ylow. The major and upper minor edges are vertical, so
       all populated rows cover the same aligned RGBA16 words. */
    const unsigned bottom = (R0E_Y + g->height) << 2;
    const uint32_t words[DRAW_WORDS] = {
        [0] = 0x0e800000 | bottom, [1] = (bottom << 16) | (R0E_Y << 2),
        [2] = (R0E_X + g->width) << 16, [4] = R0E_X << 16, [6] = (R0E_X + g->width) << 16,
        [8] = 0x00ff00ff, [9] = 0x00ff00ff,
        [25] = 0x40000000,
    };
    memcpy(*out, words, sizeof words);
    *out += DRAW_WORDS;
}

R0E_CODE static unsigned r0e_build(const struct r0e_trial *r, const struct r0e_geometry *g, unsigned groups,
                                  unsigned shift)
{
    uint32_t *out = arena.upper;
    memset(arena.upper, 0, sizeof arena.upper);
    for (unsigned group = 0; group < groups; ++group) {
        for (unsigned draw = 0; draw < DRAWS; ++draw) {
            uint32_t *const triangle = out;
            if (g)
                r0e_shape_draw(&out, g);
            else
                primitive(&out, TEX_WIDE + r->narrow, 0, 0);
            /* Translate XL, XH and XM. Keep all edge derivatives, Y,
               interpolation data and padding at their original slots. */
            triangle[2] += shift << 16;
            triangle[4] += shift << 16;
            triangle[6] += shift << 16;
        }
        if (r->upload)
            r0e_upload(&out);
        else
            out += R0E_UPLOAD_WORDS; /* Same addresses and byte count, resident tile. */
    }
    command(&out, 0xe9000000, 0);
    data_cache_hit_writeback(arena.upper, (out - arena.upper) * sizeof *out);
    return out - arena.upper;
}

R0E_CODE static bool r0e_prepare_vi(bool visible)
{
    if (vi[0] && !wait_line(522))
        return false;
    vi[0] = 0;
    vi[9] = H_VISIBLE;
    vi[10] = visible ? R0E_VISIBLE_V : R0E_EMPTY_V;
    vi[0] = VI_CONTROL;
    sync_bus();
    return wait_line(2) && wait_line(0) && wait_line(522);
}

static unsigned r0e_threshold(const struct r0e_trial *r)
{
    const unsigned last = r->words - 2 - R0E_GROUP_WORDS;
    const unsigned middle_of_draw = DRAW_WORDS * 3 * 4 + R0E_TRIANGLE_BYTES / 2;
    const unsigned start_of_upload = DRAWS * DRAW_WORDS * 4;
    switch (r->observer) {
    case R0E_EARLY_DRAW: return middle_of_draw;
    case R0E_FIRST_UPLOAD: return start_of_upload;
    case R0E_LATE_DRAW: return last * 4 + middle_of_draw;
    case R0E_LAST_UPLOAD: return last * 4 + start_of_upload;
    case R0E_SUFFIX: return (r->words - 2) * 4;
    default: return r->words * 4;
    }
}

R0E_CODE static bool r0e_run(struct r0e_trial *r, uint32_t expected_depth, const struct r0e_geometry *g,
                            uint32_t other_modes, unsigned groups, unsigned cut, unsigned shift,
                            uint32_t color_image)
{
    struct trial help = {0};
    r->words = r0e_build(r, g, groups, shift);
    const uint32_t end = report.upper + r->words * 4;
    const uint32_t words_hash = hash(UncachedAddr(arena.upper), r->words * 2);
    const uint32_t texture_hash = hash(UncachedAddr(arena.texture), 2 * TILE_TEXELS);
    if (!r0e_prepare_vi(r->visible) || !r0e_prime(other_modes, color_image) || !align(&help)) {
        r->flags |= R0E_BAD_SETUP;
        return false;
    }
    if (!r->visible) {
        vi[0] = 0;
        sync_bus();
    }
    r->epoch = help.epoch;
    r->edge_lo = help.align_lo;
    r->previous_line = help.line_before;
    r->next_line = help.line_after;
    r->vi_control = vi[0];
    r->h_start = vi[9];
    r->v_start = vi[10];
    r->origin = vi[1];
    r->sp_before = *sp;
    const unsigned threshold = cut ? cut : r0e_threshold(r);
    r0e_live = (struct r0e_sample){
        .gate = r->epoch + R0E_LAUNCH, .end = end,
        .threshold = r->observer == R0E_RAW_IRQ ? MI_DP : report.upper + threshold,
        .kind = r->observer < R0E_END ? R0E_PARTIAL : r->observer == R0E_END ? R0E_TERMINAL : R0E_IRQ,
    };
    dp[START] = report.upper;
    sync_bus();
    ((void (*)(struct r0e_sample *))ACCU_SCRATCH(rdp_0e_code))(&r0e_live);
    r->timed = r0e_live;
    r->after = sample(r->epoch);
    const struct r0e_sample *const s = &r->timed;
    if (r->vi_control != (r->visible ? VI_CONTROL : 0) ||
        r->v_start != (r->visible ? R0E_VISIBLE_V : R0E_EMPTY_V) ||
        r->h_start != H_VISIBLE || r->origin != report.scan ||
        (r->previous_line & 0x3fe) != LINE - 2 || (r->next_line & 0x3fe) != LINE ||
        r->epoch - r->edge_lo > 128 || s->offer.lo - s->gate > 32 ||
        s->offer.hi - s->offer.lo > 128 || s->active.hi - s->active.lo > 384 ||
        (r->visible && (s->active.beam & 0x3fe) != LINE))
        r->flags |= R0E_BAD_APERTURE;
    if (s->active.start != report.upper || s->active.end != end ||
        s->active.current - report.upper > end - report.upper ||
        s->active.status & (FREEZE | PENDING) || !s->enter.hi ||
        (s->kind == R0E_IRQ ? !(s->enter.value & MI_DP) :
         s->enter.value < s->threshold || s->enter.value > end) ||
        (s->kind == R0E_PARTIAL && s->enter.value < end &&
         (!s->exit.hi || s->exit.value <= s->enter.value || s->exit.value > end)))
        r->flags |= R0E_BAD_EVENT;

    const uint32_t draining = TICKS_READ();
    while (!(*mi & MI_DP) && TICKS_READ() - draining < LIMIT) {}
    r->final = sample(r->epoch);
    if (!(r->final.raw_mi & MI_DP) || r->final.start != report.upper ||
        r->final.end != end || r->final.current != end || (r->final.status & (BUSY | FREEZE))) {
        r->flags |= R0E_BAD_IRQ;
        return false;
    }
    ack_dp();
    r->ack = *mi;
    r->sp_after = *sp;
    r->ai_len = ai[1];
    r->pi_si = (*pi & 3) | ((*si & 3) << 16);
    if (!quiet() || (r->sp_before & 0xd) != 1 || (r->sp_after & 0xd) != 1)
        r->flags |= R0E_BAD_SETUP;
    surfaces(&help);
    r->color = help.color_hash;
    r->depth = help.depth_hash;
    r->pixel = help.old_color;
    const unsigned profile = accu_test_argument();
    if (color_image && (profile == ACCU_RDP_0E_ORIGIN_CADENCE || profile == ACCU_RDP_0E_SERVICE_DIRECTION)) {
        const volatile uint16_t *const image = UncachedAddr(arena.color + GUARDS +
                                                (color_image - report.framebuffer) / sizeof(uint16_t));
        r->pixel = image[20 * WIDTH + 24];
    }
    r->background = help.background;
    r->guards = help.guards;
    if (r->guards || r->pixel == BG || r->background != BG || help.next_color != BG ||
        r->depth != expected_depth)
        r->flags |= R0E_BAD_RENDER;
    r->commands = hash(UncachedAddr(arena.upper), r->words * 2);
    r->texture = hash(UncachedAddr(arena.texture), 2 * TILE_TEXELS);
    const volatile uint32_t *const prime_commands = UncachedAddr(arena.prime);
    if (r->commands != words_hash || r->texture != texture_hash ||
        prime_commands[0] != R0E_MODE_HIGH || prime_commands[1] != other_modes)
        r->flags |= R0E_BAD_INPUT;
    return true;
}

R0E_CODE static void r0e_check_geometry(struct r0e_geometry *g)
{
    const volatile uint16_t *const color = UncachedAddr(arena.color + GUARDS);
    g->color_min = UINT16_MAX;
    bool wrong = false;
    for (unsigned y = 0; y < HEIGHT; ++y) {
        bool nonempty = false;
        for (unsigned x = 0; x < WIDTH; x += R0E_PIXELS_PER_WORD) {
            const bool inside = y >= R0E_Y && y < R0E_Y + g->height &&
                                x >= R0E_X && x < R0E_X + g->width;
            unsigned changed = 0;
            for (unsigned pixel = 0; pixel < R0E_PIXELS_PER_WORD; ++pixel) {
                const uint16_t value = color[y * WIDTH + x + pixel];
                const bool painted = value != BG;
                changed += painted;
                wrong |= painted != inside;
                if (painted) {
                    if (value < g->color_min)
                        g->color_min = value;
                    if (value > g->color_max)
                        g->color_max = value;
                }
            }
            nonempty |= changed != 0;
            g->covered_words += changed != 0;
            g->partial_words += changed > 0 && changed < R0E_PIXELS_PER_WORD;
        }
        g->covered_rows += nonempty;
    }
    if (wrong || g->covered_rows != g->height || g->partial_words ||
        g->covered_words != g->width * g->height / R0E_PIXELS_PER_WORD)
        g->trial.flags |= R0E_BAD_RENDER;
}

static bool r0e_palette_add(struct r0e_palette *palette, uint16_t color)
{
    unsigned i = 0;
    while (i < palette->count && palette->colors[i] != color)
        ++i;
    if (i < palette->count)
        return true;
    if (i == sizeof palette->colors / sizeof *palette->colors)
        return false;
    palette->colors[palette->count++] = color;
    return true;
}

R0E_CODE static void r0e_check_alignment(struct r0e_alignment_trial *a, unsigned origin_pixels,
                                          struct r0e_color_bounds *bounds, uint32_t expected_color,
                                          struct r0e_palette *palette)
{
    const volatile uint16_t *const color = UncachedAddr(arena.color + GUARDS);
    const unsigned top = a->shape ? R0E_TAPER_Y : R0E_Y;
    const unsigned height = a->shape ? R0E_TAPER_ROWS : R0E_SHORT_ROWS;
    const unsigned physical_shift = a->shift + origin_pixels;
    const unsigned left = (a->shape ? R0E_TAPER_X : R0E_X) + physical_shift;
    uint32_t first = UINT32_MAX, end = 0;
    uint32_t image = 2166136261u;
    bool wrong = false;
    for (unsigned y = 0; y < HEIGHT; ++y) {
        const unsigned row = y - top;
        const unsigned width = row >= height ? 0 : a->shape ? R0E_TAPER_WIDE - 4 * row : R0E_WIDE;
        unsigned row_pixels = 0;
        for (unsigned x = 0; x < WIDTH; x += R0E_PIXELS_PER_WORD) {
            unsigned word_pixels = 0;
            for (unsigned lane = 0; lane < R0E_PIXELS_PER_WORD; ++lane) {
                const unsigned pixel = x + lane;
                const uint16_t value = color[y * WIDTH + pixel];
                const bool painted = value != BG;
                word_pixels += painted;
                if (palette && painted && !r0e_palette_add(palette, value))
                    a->trial.flags |= R0E_BAD_MODE_COLOR;
                if (bounds && painted) {
                    const uint32_t address = report.framebuffer + (y * WIDTH + pixel) * sizeof(uint16_t);
                    if (first == UINT32_MAX)
                        first = address;
                    end = address + sizeof(uint16_t);
                }
                if (pixel < physical_shift)
                    wrong |= painted;
                else
                    image = (image ^ value) * 16777619u;
                wrong |= painted != (pixel >= left && pixel < left + width);
            }
            row_pixels += word_pixels;
            a->full_words += word_pixels == R0E_PIXELS_PER_WORD;
            a->partial_words += word_pixels != 0 && word_pixels < R0E_PIXELS_PER_WORD;
        }
        for (unsigned x = 0; x < physical_shift; ++x)
            image = (image ^ BG) * 16777619u;
        a->pixels += row_pixels;
        a->rows += row_pixels != 0;
    }
    if (bounds)
        *bounds = (struct r0e_color_bounds){first, end};
    a->unshifted_color = image;
    if (wrong)
        a->trial.flags |= R0E_BAD_RENDER;
    if (expected_color && image != expected_color)
        a->trial.flags |= R0E_BAD_MODE_COLOR;

    const volatile uint32_t *const list = UncachedAddr(arena.upper);
    uint32_t commands = 2166136261u;
    for (unsigned i = 0; i < a->trial.words; ++i) {
        uint32_t value = list[i];
        const unsigned slot = i % R0E_GROUP_WORDS;
        const unsigned word = slot % DRAW_WORDS;
        if (slot < DRAWS * DRAW_WORDS && (word == 2 || word == 4 || word == 6))
            value -= a->shift << 16;
        commands = (commands ^ (value >> 16)) * 16777619u;
        commands = (commands ^ (value & 0xffff)) * 16777619u;
    }
    a->unshifted_commands = commands;
    if (commands != r0e_alignment_commands[a->shape])
        a->trial.flags |= R0E_BAD_INPUT;
}

R0E_CODE static bool r0e_alignment_run(struct r0e_alignment_trial *a, unsigned key,
                                       uint32_t expected_depth, const struct r0e_geometry *aligned,
                                       struct r0e_origin_trial *origin, bool cadence)
{
    struct r0e_trial *const r = &a->trial;
    r->observer = r0e_length_observers[key % R0E_LENGTH_OBSERVERS];
    key /= R0E_LENGTH_OBSERVERS;
    const unsigned offsets = cadence ? R0E_CADENCE_OFFSETS : R0E_SHIFTS;
    a->shape = key / offsets;
    a->shift = key % offsets;
    unsigned origin_bytes = 0;
    if (cadence) {
        origin_bytes = a->shift * R0E_ORIGIN_BYTES;
        a->shift = 0;
    } else if (origin) {
        origin_bytes = (a->shift & 1) * R0E_ORIGIN_BYTES;
        a->shift = (a->shift >> 1) * R0E_PIXELS_PER_WORD;
    } else if (a->shift == 3) {
        a->shift = 4;
    }
    a->draws = GROUPS * DRAWS;
    const unsigned cut = r->observer == R0E_EARLY_DRAW ? R0E_GEOMETRY_EARLY :
                         r->observer == R0E_LATE_DRAW ? R0E_SECOND_GROUP_CUT : 0;
    const uint32_t color_image = origin ? report.framebuffer + origin_bytes : 0;
    if (!r0e_run(r, expected_depth, a->shape ? NULL : aligned, R0E_MODE, GROUPS, cut, a->shift, color_image))
        return false;
    r0e_check_alignment(a, origin_bytes / sizeof(uint16_t), origin ? &origin->painted : NULL,
                        r0e_alignment_colors[a->shape][a->shift % R0E_PIXELS_PER_WORD], NULL);
    if (r->flags & R0E_BAD_MODE_COLOR)
        r->flags = (r->flags & ~R0E_BAD_MODE_COLOR) | R0E_BAD_RENDER;
    if (origin) {
        const volatile uint32_t *const primer = UncachedAddr(arena.prime);
        origin->image_format = primer[2];
        origin->image_origin = primer[3];
        if (origin->image_format != R0E_COLOR_RGBA16 || origin->image_origin != color_image)
            r->flags |= R0E_BAD_INPUT;
    }
    return true;
}

static bool r0e_direction_palette(const struct r0e_palette *palette, unsigned shape,
                                  uint32_t pixel, bool read_enabled)
{
    bool tapped = false;
    for (unsigned i = 0; i < palette->count; ++i) {
        const uint16_t color = palette->colors[i];
        tapped |= color == pixel;
        if (read_enabled)
            continue;
        bool known = false;
        for (unsigned j = 0; j < sizeof r0e_read_off_rgb / sizeof *r0e_read_off_rgb; ++j)
            known |= (color & ~1u) == r0e_read_off_rgb[j];
        if (!known || (shape == 0 && !(color & 1)))
            return false;
    }
    return tapped;
}

R0E_CODE static bool r0e_direction_run(struct r0e_direction_trial *row, unsigned key,
                                       uint32_t expected_depth, const struct r0e_geometry *aligned)
{
    struct r0e_origin_trial *const origin = &row->origin;
    struct r0e_alignment_trial *const a = &origin->alignment;
    struct r0e_trial *const r = &a->trial;
    r->observer = r0e_length_observers[key % R0E_LENGTH_OBSERVERS];
    key /= R0E_LENGTH_OBSERVERS;
    const bool read_enabled = key % R0E_MODES == 0;
    const unsigned placement = key / R0E_MODES;
    const unsigned offset = r0e_direction_offsets[placement];
    a->shape = placement >= R0E_RECT_ORIGINS;
    a->draws = GROUPS * DRAWS;
    const unsigned cut = r->observer == R0E_EARLY_DRAW ? R0E_GEOMETRY_EARLY :
                         r->observer == R0E_LATE_DRAW ? R0E_SECOND_GROUP_CUT : 0;
    const uint32_t modes = read_enabled ? R0E_MODE : R0E_MODE & ~R0E_IMAGE_READ_EN;
    const uint32_t color_image = report.framebuffer + offset;
    if (!r0e_run(r, expected_depth, a->shape ? NULL : aligned, modes, GROUPS, cut, 0, color_image))
        return false;
    r0e_check_alignment(a, offset / sizeof(uint16_t), &origin->painted,
                        read_enabled ? r0e_alignment_colors[a->shape][0] : 0, &row->palette);
    if (!r0e_direction_palette(&row->palette, a->shape, r->pixel, read_enabled))
        r->flags |= R0E_BAD_MODE_COLOR;
    const volatile uint32_t *const primer = UncachedAddr(arena.prime);
    row->other_modes = primer[1];
    origin->image_format = primer[2];
    origin->image_origin = primer[3];
    if (row->other_modes != modes || origin->image_format != R0E_COLOR_RGBA16 ||
        origin->image_origin != color_image)
        r->flags |= R0E_BAD_INPUT;
    return true;
}

static const struct r0e_origin_trial *r0e_direction_arm(const struct r0e_direction_trial *rows,
                                                       unsigned visit, unsigned placement,
                                                       unsigned mode, unsigned observer)
{
    const unsigned key = (placement * R0E_MODES + mode) * R0E_LENGTH_OBSERVERS + observer;
    return &rows[visit ? R0E_DIRECTION_ROWS - key - 1 : key].origin;
}

static struct bracket r0e_direction_elapsed(const struct r0e_origin_trial *arm)
{
    const struct r0e_sample *const t = &arm->alignment.trial.timed;
    return (struct bracket){t->below.lo - t->offer.hi, t->enter.hi - t->offer.lo};
}

static bool r0e_direction_contrast(const struct r0e_direction_trial *rows, unsigned visit,
                                   unsigned base, unsigned observer, bool positive)
{
    const struct bracket read_base = r0e_direction_elapsed(r0e_direction_arm(rows, visit, base, 0, observer));
    const struct bracket read_shift = r0e_direction_elapsed(r0e_direction_arm(rows, visit, base + 1, 0, observer));
    const struct bracket off_base = r0e_direction_elapsed(r0e_direction_arm(rows, visit, base, 1, observer));
    const struct bracket off_shift = r0e_direction_elapsed(r0e_direction_arm(rows, visit, base + 1, 1, observer));
    if (positive)
        return accu_timing_at_least((int32_t)(off_shift.lo - off_base.hi),
                                    ((int32_t)(read_shift.hi - read_base.lo)) + 1);
    return accu_timing_at_most((int32_t)(off_shift.hi - off_base.lo), ((int32_t)(read_shift.lo - read_base.hi)) - 1);
}

R0E_CODE static void r0e_check_direction(struct r0e_header *h, const struct r0e_direction_trial *rows)
{
    for (unsigned visit = 0; visit < 2; ++visit) {
        for (unsigned observer = 0; observer < R0E_LENGTH_OBSERVERS; ++observer) {
            uint32_t launch_lo = 0, launch_hi = UINT32_MAX;
            for (unsigned p = 0; p < sizeof r0e_direction_offsets; ++p) {
                const unsigned placement_base = p < R0E_RECT_ORIGINS ? 0 : R0E_RECT_ORIGINS;
                if (p == placement_base) {
                    launch_lo = 0;
                    launch_hi = UINT32_MAX;
                }
                for (unsigned mode = 0; mode < R0E_MODES; ++mode) {
                    const struct r0e_origin_trial *const arm = r0e_direction_arm(rows, visit, p, mode, observer);
                    const struct r0e_origin_trial *const base =
                        r0e_direction_arm(rows, visit, placement_base, mode, observer);
                    const struct r0e_trial *const r = &arm->alignment.trial;
                    const struct r0e_trial *const b = &base->alignment.trial;
                    const unsigned offset = r0e_direction_offsets[p];
                    const struct r0e_sample *const t = &r->timed;
                    const uint32_t lo = t->offer.lo - r->epoch, hi = t->offer.hi - r->edge_lo;
                    if (lo > launch_lo)
                        launch_lo = lo;
                    if (hi < launch_hi)
                        launch_hi = hi;
                    if ((!t->below.lo && !t->below.hi) || (int32_t)(t->below.lo - t->offer.hi) <= 0)
                        h->flags |= R0E_BAD_APERTURE;
                    if (r->texture != b->texture || r->commands != b->commands || r->depth != b->depth ||
                        (mode == 0 && (r->pixel != b->pixel ||
                                       arm->alignment.unshifted_color != base->alignment.unshifted_color)) ||
                        arm->painted.first != base->painted.first + offset ||
                        arm->painted.end != base->painted.end + offset)
                        h->flags |= R0E_BAD_PAIR;
                }
                if (launch_lo > launch_hi)
                    h->flags |= R0E_BAD_APERTURE;
            }
            /* Both terminal observers resolve the sign of the interaction for
               +0/+8 on each shape and +40/+56 on the rectangle. */
            if ((observer >= 2 && !(h->flags & R0E_BAD_APERTURE) &&
                 (!r0e_direction_contrast(rows, visit, 0, observer, false) ||
                  !r0e_direction_contrast(rows, visit, 2, observer, false) ||
                  !r0e_direction_contrast(rows, visit, R0E_RECT_ORIGINS, observer, true))))
                h->flags |= R0E_BAD_ALIGNMENT_TIMING;
        }
    }
}

R0E_CODE static bool r0e_alignment_timing(const struct r0e_alignment_trial *trials)
{
    for (unsigned visit = 0; visit < 2; ++visit) {
        for (unsigned shape = 0; shape < R0E_LENGTH_SHAPES; ++shape) {
            /* Terminal CURRENT and raw MI.DP use separate visits. */
            for (unsigned observer = 2; observer < R0E_LENGTH_OBSERVERS; ++observer) {
                uint32_t launch_lo = 0, launch_hi = UINT32_MAX;
                struct bracket elapsed[R0E_SHIFTS];
                for (unsigned s = 0; s < R0E_SHIFTS; ++s) {
                    const unsigned key = (shape * R0E_SHIFTS + s) * R0E_LENGTH_OBSERVERS + observer;
                    const unsigned index = visit ? R0E_ALIGNMENT_ROWS - key - 1 : key;
                    const struct r0e_trial *const r = &trials[index].trial;
                    const struct r0e_sample *const t = &r->timed;
                    const uint32_t lo = t->offer.lo - r->epoch, hi = t->offer.hi - r->edge_lo;
                    if (lo > launch_lo)
                        launch_lo = lo;
                    if (hi < launch_hi)
                        launch_hi = hi;
                    if ((r->flags || !accu_timing_at_least((int32_t)(t->below.lo - t->offer.hi), (0) + 1)))
                        return false;
                    elapsed[s] = (struct bracket){t->below.lo - t->offer.hi, t->enter.hi - t->offer.lo};
                }
                if (!accu_timing_at_most(launch_lo, launch_hi))
                    return false;
                /* Shift four keeps word alignment but has its own timing
                 * on hardware. The tapered +2 ends on full words. */
                if (shape == 0) {
                    if ((!accu_timing_at_most(elapsed[0].hi, (elapsed[3].lo) - 1) ||
                         !accu_timing_at_most(elapsed[3].hi, (elapsed[1].lo) - 1) ||
                         !accu_timing_at_most(elapsed[3].hi, (elapsed[2].lo) - 1)))
                        return false;
                } else if ((!accu_timing_at_most(elapsed[2].hi, (elapsed[3].lo) - 1) ||
                            !accu_timing_at_most(elapsed[3].hi, (elapsed[0].lo) - 1) ||
                            !accu_timing_at_most(elapsed[3].hi, (elapsed[1].lo) - 1))) {
                    return false;
                }
            }
        }
    }
    return true;
}

R0E_CODE static void r0e_check_origin(struct r0e_header *h, const struct r0e_origin_trial *rows)
{
    for (unsigned visit = 0; visit < 2; ++visit) {
        for (unsigned shape = 0; shape < R0E_LENGTH_SHAPES; ++shape) {
            for (unsigned observer = 0; observer < R0E_LENGTH_OBSERVERS; ++observer) {
                const struct r0e_origin_trial *arms[4];
                struct bracket elapsed[4];
                uint32_t launch_lo = 0, launch_hi = UINT32_MAX;
                for (unsigned arm = 0; arm < 4; ++arm) {
                    const unsigned key = (shape * 4 + arm) * R0E_LENGTH_OBSERVERS + observer;
                    arms[arm] = &rows[visit ? R0E_ORIGIN_ROWS - key - 1 : key];
                    const struct r0e_trial *const r = &arms[arm]->alignment.trial;
                    const struct r0e_sample *const timed = &r->timed;
                    const struct bracket offer = timed->offer;
                    const uint32_t lo = offer.lo - r->epoch, hi = offer.hi - r->edge_lo;
                    if (lo > launch_lo)
                        launch_lo = lo;
                    if (hi < launch_hi)
                        launch_hi = hi;
                    if ((int32_t)(timed->below.lo - offer.hi) <= 0)
                        h->flags |= R0E_BAD_APERTURE;
                    elapsed[arm] = (struct bracket){timed->below.lo - offer.hi, timed->enter.hi - offer.lo};
                }
                if (launch_lo > launch_hi)
                    h->flags |= R0E_BAD_APERTURE;
                /* X+4 with the original origin and X+0 with origin+8
                   must paint the same physical bytes. */
                if (arms[1]->painted.first != arms[2]->painted.first ||
                    arms[1]->painted.end != arms[2]->painted.end ||
                    arms[1]->alignment.trial.color != arms[2]->alignment.trial.color ||
                    arms[0]->painted.first + R0E_ORIGIN_BYTES != arms[1]->painted.first ||
                    arms[1]->painted.first + R0E_ORIGIN_BYTES != arms[3]->painted.first ||
                    arms[0]->alignment.trial.commands != arms[1]->alignment.trial.commands ||
                    arms[2]->alignment.trial.commands != arms[3]->alignment.trial.commands)
                    h->flags |= R0E_BAD_PAIR;
                if (observer < 2 || h->flags & R0E_BAD_APERTURE)
                    continue;
                /* Both encodings of the middle destination overlap. The
                   double shift is later than the middle for both shapes. */
                const struct bracket middle = {
                    elapsed[1].lo < elapsed[2].lo ? elapsed[1].lo : elapsed[2].lo,
                    elapsed[1].hi > elapsed[2].hi ? elapsed[1].hi : elapsed[2].hi,
                };
                if ((!accu_timing_at_least(elapsed[1].hi, elapsed[2].lo) ||
                     !accu_timing_at_least(elapsed[2].hi, elapsed[1].lo) ||
                     !accu_timing_at_most(middle.hi, (elapsed[3].lo) - 1) ||
                     (shape ? !accu_timing_at_most(elapsed[3].hi, (elapsed[0].lo) - 1)
                            : !accu_timing_at_most(elapsed[0].hi, (middle.lo) - 1))))
                    h->flags |= R0E_BAD_ALIGNMENT_TIMING;
            }
        }
    }
}

R0E_CODE static void r0e_check_cadence(struct r0e_header *h, const struct r0e_origin_trial *rows)
{
    for (unsigned visit = 0; visit < 2; ++visit) {
        for (unsigned shape = 0; shape < R0E_LENGTH_SHAPES; ++shape) {
            for (unsigned observer = 0; observer < R0E_LENGTH_OBSERVERS; ++observer) {
                const unsigned key = shape * R0E_CADENCE_OFFSETS * R0E_LENGTH_OBSERVERS + observer;
                const struct r0e_origin_trial *const base = &rows[visit ? R0E_CADENCE_ROWS - key - 1 : key];
                uint32_t launch_lo = 0, launch_hi = UINT32_MAX;
                struct bracket elapsed[3];
                for (unsigned offset = 0; offset < R0E_CADENCE_OFFSETS; ++offset) {
                    const unsigned index = offset * R0E_LENGTH_OBSERVERS;
                    const struct r0e_origin_trial *const arm = visit ? base - index : base + index;
                    const struct r0e_trial *const r = &arm->alignment.trial;
                    const struct r0e_sample *const t = &r->timed;
                    const uint32_t lo = t->offer.lo - r->epoch, hi = t->offer.hi - r->edge_lo;
                    if (lo > launch_lo)
                        launch_lo = lo;
                    if (hi < launch_hi)
                        launch_hi = hi;
                    if ((!t->below.lo && !t->below.hi) || (int32_t)(t->below.lo - t->offer.hi) <= 0)
                        h->flags |= R0E_BAD_APERTURE;
                    if (r->pixel != base->alignment.trial.pixel || r->texture != base->alignment.trial.texture ||
                        r->commands != base->alignment.trial.commands || r->depth != base->alignment.trial.depth ||
                        arm->painted.first != base->painted.first + offset * R0E_ORIGIN_BYTES ||
                        arm->painted.end != base->painted.end + offset * R0E_ORIGIN_BYTES)
                        h->flags |= R0E_BAD_PAIR;
                    if (offset < sizeof elapsed / sizeof elapsed[0])
                        elapsed[offset] = (struct bracket){t->below.lo - t->offer.hi, t->enter.hi - t->offer.lo};
                }
                if (launch_lo > launch_hi)
                    h->flags |= R0E_BAD_APERTURE;
                if (observer < 2 || h->flags & R0E_BAD_APERTURE)
                    continue;
                /* R0E6 supplies the terminal order for the first three
                   placements. Later offsets are independent timing observations. */
                if ((!accu_timing_at_most(elapsed[1].hi, (elapsed[2].lo) - 1) ||
                     (shape ? !accu_timing_at_most(elapsed[2].hi, (elapsed[0].lo) - 1)
                            : !accu_timing_at_most(elapsed[0].hi, (elapsed[1].lo) - 1))))
                    h->flags |= R0E_BAD_ALIGNMENT_TIMING;
            }
        }
    }
}

/* Keep the load-pipe overlay's combined claim and restore helpers
 * local to that overlay. This scope uses the resident component claims. */
R0E_CODE static void r0e_restore(void)
{
    accu_rdp_restore();
    accu_overlap_ai_restore();
    accu_probe_restore_video();
}

R0E_CODE static void r0e_scope(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_rdp_claim(result) || !accu_probe_claim_ai_video(result))
        return;
    accu_on_cleanup(r0e_restore);
    FIXTURE_CLEAR(PROBE_WORKSPACE);
    const uint32_t scope = accu_test_argument();
    const bool direction = scope == ACCU_RDP_0E_SERVICE_DIRECTION;
    const bool cadence = scope == ACCU_RDP_0E_ORIGIN_CADENCE;
    const bool origin = cadence || scope == ACCU_RDP_0E_COLOR_ORIGIN;
    const bool alignment = origin || scope == ACCU_RDP_0E_COLOR_ALIGNMENT;
    const bool length_sweep = scope == ACCU_RDP_0E_OFFERED_LENGTH;
    const bool crossover = scope == ACCU_RDP_0E_IMAGE_READ;
    const bool geometry = crossover || scope == ACCU_RDP_0E_WORD_SPAN;
    const unsigned total = direction ? R0E_DIRECTION_ROWS : cadence ? R0E_CADENCE_ROWS : origin ? R0E_ORIGIN_ROWS : alignment ? R0E_ALIGNMENT_ROWS :
                           length_sweep ? R0E_LENGTH_ROWS : crossover ? R0E_SHAPE_ROWS * R0E_MODES :
                           geometry ? R0E_SHAPE_ROWS : R0E_ROWS;
    const size_t stride = direction ? sizeof(struct r0e_direction_trial) : origin ? sizeof(struct r0e_origin_trial) :
                          alignment ? sizeof(struct r0e_alignment_trial) :
                          length_sweep ? sizeof(struct r0e_length_trial) :
                          crossover ? sizeof(struct r0e_mode_trial) :
                          geometry ? sizeof(struct r0e_geometry) : sizeof(struct r0e_trial);
    const size_t packet_bytes = sizeof(struct r0e_header) + total * stride;
    memset(r0e_report, 0, packet_bytes);
    struct r0e_header *const h = (void *)r0e_report;
    uint8_t *const rows = r0e_report + sizeof *h;
    h->magic = direction ? R0E_DIRECTION_MAGIC : cadence ? R0E_CADENCE_MAGIC : origin ? R0E_ORIGIN_MAGIC : alignment ? R0E_ALIGNMENT_MAGIC :
               length_sweep ? R0E_LENGTH_MAGIC : crossover ? R0E_MODE_MAGIC :
               geometry ? R0E_GEOMETRY_MAGIC : R0E_MAGIC;
    h->stride = stride;
    h->total = total;
    h->list = report.upper = PhysicalAddr(arena.upper);
    h->color = report.framebuffer = PhysicalAddr(arena.color + GUARDS);
    h->depth = report.depth = PhysicalAddr(arena.depth + GUARDS);
    h->scan = report.scan = PhysicalAddr(arena.scan);
    h->texture = PhysicalAddr(arena.texture);
    h->code = (uintptr_t)ACCU_SCRATCH(rdp_0e_code);
    h->launch = R0E_LAUNCH;
    h->step = R0E_STEP;
    const size_t bytes = (accu_rdp_0e_observer_end - accu_rdp_0e_observer) * sizeof(uint32_t);
    if (bytes > ACCU_rdp_0e_code_BYTES) {
        h->flags = R0E_BAD_SETUP;
        goto export;
    }
    accu_install_code(ACCU_SCRATCH(rdp_0e_code), accu_rdp_0e_observer, bytes);
    for (unsigned n = 0; n < SCAN_WIDTH * SCAN_HEIGHT; ++n)
        arena.scan[n] = (n / SCAN_WIDTH & 8) ? 0x2109 : 0x8421;
    for (unsigned n = 0; n < TILE_TEXELS; ++n)
        arena.texture[0][n] = n & 1 ? texel[0] ^ 0x0840 : texel[0];
    data_cache_hit_writeback(arena.texture, sizeof arena.texture);
    data_cache_hit_writeback(arena.scan, sizeof arena.scan);
    uint32_t expected_depth = 2166136261u;
    for (unsigned n = 0; n < WIDTH * HEIGHT; ++n)
        expected_depth = (expected_depth ^ FAR_Z) * 16777619u;
    disable_interrupts();
    if (!prepare_ai() || !quiet() || !configure_video()) {
        h->flags = R0E_BAD_SETUP;
    } else {
        uint32_t color[R0E_MODES][4] = {{0}};
        uint32_t commands[4][2] = {{0}};
        uint32_t prefixes[R0E_LENGTH_SHAPES] = {0};
        uint32_t length_commands[R0E_LENGTH_SHAPES][R0E_LENGTHS] = {{0}};
        const struct r0e_geometry aligned = {.width = R0E_WIDE, .height = R0E_SHORT_ROWS};
        for (unsigned i = 0; i < total; ++i) {
            struct r0e_trial *const r = (void *)(rows + i * stride);
            struct r0e_geometry *const g = geometry ? (void *)r : NULL;
            r->visit = i / (total / 2);
            unsigned key = r->visit ? total - 1 - i : i;
            unsigned mode = 0, shape, groups, cut = 0;
            if (direction || alignment) {
                const bool complete = direction ? r0e_direction_run((void *)r, key, expected_depth, &aligned) :
                    r0e_alignment_run((void *)r, key, expected_depth, &aligned, origin ? (void *)r : NULL, cadence);
                h->flags |= r->flags;
                ++h->complete;
                if (!complete)
                    break;
                continue;
            }
            if (length_sweep) {
                struct r0e_length_trial *const row = (void *)r;
                r->observer = r0e_length_observers[key % R0E_LENGTH_OBSERVERS];
                key /= R0E_LENGTH_OBSERVERS;
                r->visible = key & 1;
                key >>= 1;
                const unsigned length = key % R0E_LENGTHS;
                row->shape = key / R0E_LENGTHS;
                groups = r0e_length_groups[length];
                row->draws = groups * DRAWS;
                r->long_list = groups == R0E_LONG_GROUPS;
                if (r->observer == R0E_EARLY_DRAW)
                    cut = R0E_GEOMETRY_EARLY;
                else if (r->observer == R0E_LATE_DRAW)
                    cut = R0E_SECOND_GROUP_CUT;
                const bool complete = r0e_run(r, expected_depth, row->shape ? NULL : &aligned, R0E_MODE, groups, cut, 0, 0);
                if (complete) {
                    const unsigned prefix_words = R0E_SHORT_GROUPS * R0E_GROUP_WORDS;
                    row->prefix = hash(UncachedAddr(arena.upper), prefix_words * 2);
                    uint32_t *const prefix = &prefixes[row->shape];
                    uint32_t *const list = &length_commands[row->shape][length];
                    if (r->color != r0e_length_color[row->shape] ||
                        (*prefix && *prefix != row->prefix) || (*list && *list != r->commands))
                        r->flags |= R0E_BAD_PAIR;
                    *prefix = row->prefix;
                    *list = r->commands;
                }
                h->flags |= r->flags;
                ++h->complete;
                if (!complete)
                    break;
                continue;
            }
            if (crossover) {
                mode = key % R0E_MODES;
                key /= R0E_MODES;
                ((struct r0e_mode_trial *)r)->other_modes = r0e_modes[mode];
            }
            if (g) {
                r->observer = r0e_shape_observers[key % R0E_SHAPE_OBSERVERS];
                key /= R0E_SHAPE_OBSERVERS;
                r->visible = key & 1;
                r->long_list = 1;
                shape = g->shape = key >> 1;
                g->width = r0e_shapes[shape].width;
                g->height = r0e_shapes[shape].height;
                r->narrow = g->width == R0E_NARROW;
            } else {
                r->observer = key % R0E_OBSERVERS;
                key /= R0E_OBSERVERS;
                r->visible = key & 1;
                r->upload = (key >> 1) & 1;
                r->narrow = (key >> 2) & 1;
                r->long_list = key >> 3;
                shape = r->long_list * 2 + r->narrow;
            }
            groups = r->long_list ? R0E_LONG_GROUPS : R0E_SHORT_GROUPS;
            cut = g && r->observer == R0E_EARLY_DRAW ? R0E_GEOMETRY_EARLY : 0;
            const bool complete = r0e_run(r, expected_depth, g, r0e_modes[mode], groups, cut, 0, 0);
            if (complete && g)
                r0e_check_geometry(g);
            if (complete && crossover && r->color != r0e_mode_color[mode][shape])
                r->flags |= R0E_BAD_MODE_COLOR;
            uint32_t *const c = &color[mode][shape];
            uint32_t *const d = &commands[shape][r->upload];
            if (complete && !r->flags) {
                if ((*c && *c != r->color) || (*d && *d != r->commands))
                    r->flags |= R0E_BAD_PAIR;
                *c = r->color;
                *d = r->commands;
            }
            h->flags |= r->flags;
            ++h->complete;
            if (!complete)
                break;
        }
        if (direction && h->complete == total && !(h->flags & ~R0E_BAD_MODE_COLOR))
            r0e_check_direction(h, (const void *)rows);
        else if (!h->flags && cadence)
            r0e_check_cadence(h, (const void *)rows);
        else if (!h->flags && origin)
            r0e_check_origin(h, (const void *)rows);
        else if ((!h->flags && alignment && !r0e_alignment_timing((const void *)rows)))
            h->flags |= R0E_BAD_ALIGNMENT_TIMING;
    }
    enable_interrupts();
export:
    data_cache_hit_writeback(h, packet_bytes);
    accu_probe_capture(PROBE_ID, h, packet_bytes);
    accu_exact_scored(result, h->flags, R0E_BAD_ALIGNMENT_TIMING);
}
