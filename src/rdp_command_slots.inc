/* A mapped draw followed by two long inert ranges. No RSP producer or
   texture upload competes with the measured fetch and raster work. */
#include "rdp_command_slots_layout.h"

#define SLOT_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.3.zz_rdp_command_slots")))
#define SLOT_DATA __attribute__((section(".rodata.accu64.after_scopes.final.3.zz_rdp_command_slots")))

enum {
    SLOT_MAGIC = 0x52445331, SLOT_VISITS = 2, SLOT_TRIANGLE_QWORDS = 22,
    SLOT_NOP_QWORDS = 256, SLOT_X = 16, SLOT_Y = 12, SLOT_SMALL_W = 16, SLOT_SMALL_H = 4,
    SLOT_LARGE_W = 192, SLOT_LARGE_H = 88, SLOT_EARLY_AGE = 768, SLOT_LATE_AGE = 28672,
    SLOT_BUF_FIRST = (SLOT_TRIANGLE_QWORDS + SLOT_NOP_QWORDS) * 8,
    SLOT_BUF_BYTES = SLOT_BUF_FIRST + SLOT_NOP_QWORDS * 8 + 8,
    SLOT_BAD_SETUP = 1, SLOT_BAD_TIMING = 2, SLOT_BAD_DP = 4, SLOT_BAD_PIXELS = 8, SLOT_BAD_INPUT = 16,
    SLOT_BAD_FRONTIER = 32, SLOT_HELD_CURSOR = 400, SLOT_PIPE_BUSY = 0x20,
};
enum { SLOT_NOP, SLOT_SMALL, SLOT_LARGE, SLOT_SMALL_Z, SLOT_LARGE_Z, SLOT_SHAPES };
enum { SLOT_UNSPLIT, SLOT_EARLY, SLOT_LATE };
static const uint16_t slot_cuts[] SLOT_DATA = {
    128, 256, 384, 512, 640, 896, 1152, 1536, 2048, 2560, 3072, 4096,
    5120, 6144, 8192, 10240, 12288, 16384, 20480, 24576, 28160, 28800, 32768, 40960, 49152, 65535,
};
static const uint16_t slot_fine_cuts[2][11] SLOT_DATA = {
    {25600, 26112, 26368, 26624, 26880, 27136, 27392, 27648, 27904, 28032, 28416},
    {58368, 58880, 59392, 59904, 60160, 60416, 60672, 60928, 61184, 61440, 61696},
};
static const uint16_t slot_pixel_cuts[2][18] SLOT_DATA = {
    {128, 256, 640, 1152, 4096, 12288, 24576, 25600, 26112, 26624, 26880, 27136, 27392,
     27648, 27904, 28160, 28416, 49152},
    {128, 256, 640, 1152, 4096, 12288, 49152, 58368, 58880, 59392, 59904, 60160, 60416,
     60672, 60928, 61184, 61440, 65535},
};
enum {
    SLOT_CUTS = sizeof slot_cuts / sizeof *slot_cuts,
    SLOT_PIXEL_CUTS = sizeof slot_pixel_cuts[0] / sizeof slot_pixel_cuts[0][0],
    SLOT_FINE_CUTS = sizeof slot_fine_cuts[0] / sizeof slot_fine_cuts[0][0],
    SLOT_PLANS = SLOT_SHAPES + 4,
    SLOT_BASE_ROWS = SLOT_PLANS * (SLOT_CUTS + 2),
    SLOT_FINE_ROWS = SLOT_BASE_ROWS + 2 * SLOT_FINE_CUTS,
    SLOT_PIXEL_ROWS = SLOT_FINE_ROWS + 2 * 2 * SLOT_PIXEL_CUTS,
    SLOT_VISIT_ROWS = SLOT_PIXEL_ROWS + 1,
};
struct slot_clock {
    uint32_t start, initial, extension, extension_age, age, observer, pixel, final;
    uint32_t gate;
    struct bracket offer, extend;
    struct r0e_word reads[4];
};
struct slot_row {
    struct slot_clock clock;
    uint32_t sequence, flags, shape, plan, tap, command_hash, color_hash, depth_hash;
    uint32_t current, end, status, raw_mi, ack, first_color, last_color, first_z, last_z;
};
struct rdp_slot_report {
    uint32_t magic, version, ready, flags, complete, stride, list, color, depth, texture;
    uint32_t vi_control, h_start, v_start, sp, ai_len, pi_si, code, early, late, texture_hash;
    struct slot_row rows[SLOT_VISITS][SLOT_VISIT_ROWS];
};
#define slot_report (*(struct rdp_slot_report *)r0e_report)
#define slot_live (*(struct slot_clock *)ACCU_SCRATCH(rdp_0e_plan))

_Static_assert(sizeof(struct slot_clock) == SLOT_CLOCK_BYTES &&
               offsetof(struct slot_clock, reads) == SLOT_READS &&
               offsetof(struct slot_clock, offer) == SLOT_OFFER &&
               sizeof(struct slot_clock) <= ACCU_rdp_0e_plan_BYTES &&
               sizeof(struct slot_row) == 168 &&
               SLOT_BUF_BYTES <= sizeof arena.upper &&
               offsetof(struct rdp_slot_report, rows) == 80 &&
               R0E_PACKET_OFFSET + sizeof slot_report <= ACCU_probe_packet_BYTES,
               "Command slot scratch and packet placement");

extern const uint32_t accu_rdp_slot_observer[], accu_rdp_slot_observer_end[];

static unsigned slot_depth(unsigned shape) { return shape >= SLOT_SMALL_Z; }
static bool slot_large(unsigned shape) { return shape == SLOT_LARGE || shape == SLOT_LARGE_Z; }
static unsigned slot_width(unsigned shape) { return slot_large(shape) ? SLOT_LARGE_W : SLOT_SMALL_W; }
static unsigned slot_height(unsigned shape) { return slot_large(shape) ? SLOT_LARGE_H : SLOT_SMALL_H; }

static inline __attribute__((always_inline)) void slot_draw(uint32_t *out, unsigned shape)
{
    if (shape != SLOT_NOP) {
        const unsigned bottom = (SLOT_Y + slot_height(shape)) << 2;
        const unsigned right = (SLOT_X + slot_width(shape)) << 16;
        const uint32_t words[DRAW_WORDS] = {
            [0] = (slot_depth(shape) ? 0x0f800000 : 0x0e800000) | bottom,
            [1] = (bottom << 16) | (SLOT_Y << 2),
            [2] = right, [4] = SLOT_X << 16, [6] = right,
            [8] = 0x00ff00ff, [9] = 0x00ff00ff, [25] = 0x40000000,
            [40] = slot_depth(shape) ? 0x27000u << 13 : 0,
        };
        memcpy(out, words, sizeof words);
    }
}

SLOT_CODE static uint32_t slot_build(unsigned shape)
{
    memset(arena.upper, 0, SLOT_BUF_BYTES);
    slot_draw(arena.upper, shape);
    arena.upper[SLOT_BUF_BYTES / 4 - 2] = 0xe9000000;
    data_cache_hit_writeback(arena.upper, SLOT_BUF_BYTES);
    return hash(UncachedAddr(arena.upper), SLOT_BUF_BYTES / 2);
}

SLOT_CODE static unsigned slot_surfaces(struct slot_row *r)
{
    const volatile uint16_t *const c = UncachedAddr(arena.color + GUARDS);
    const volatile uint16_t *const z = UncachedAddr(arena.depth + GUARDS);
    const unsigned width = slot_width(r->shape), height = slot_height(r->shape);
    uint32_t color = 2166136261u, depth = 2166136261u;
    unsigned wrong = 0;
    for (unsigned y = 0; y < HEIGHT; ++y)
        for (unsigned x = 0; x < WIDTH; ++x) {
            const unsigned i = y * WIDTH + x;
            const bool covered = r->shape != SLOT_NOP && y >= SLOT_Y && y < SLOT_Y + height &&
                                 x >= SLOT_X && x < SLOT_X + width;
            const uint16_t cv = c[i], zv = z[i];
            wrong |= ((cv != BG) != covered) || ((zv != FAR_Z) != (covered && slot_depth(r->shape)));
            color = (color ^ cv) * 16777619u;
            depth = (depth ^ zv) * 16777619u;
        }
    for (int i = 1; i <= GUARDS; ++i)
        wrong |= c[-i] != GUARD || z[-i] != GUARD ||
                 c[WIDTH * HEIGHT + i - 1] != GUARD || z[WIDTH * HEIGHT + i - 1] != GUARD;
    r->color_hash = color;
    r->depth_hash = depth;
    const unsigned first = SLOT_Y * WIDTH + SLOT_X + 2;
    const unsigned last = first + (height - 1) * WIDTH;
    r->first_color = c[first];
    r->last_color = c[last];
    r->first_z = z[first];
    r->last_z = z[last];
    return wrong ? SLOT_BAD_PIXELS : 0;
}

SLOT_CODE static void slot_plan(struct slot_row *r, unsigned key)
{
    if (key < SLOT_BASE_ROWS) {
        const unsigned row = key % (SLOT_CUTS + 2);
        const unsigned scenario = key / (SLOT_CUTS + 2);
        r->shape = scenario < SLOT_SHAPES ? scenario :
                   ((scenario - SLOT_SHAPES) & 1) ? SLOT_LARGE : SLOT_NOP;
        r->plan = scenario < SLOT_SHAPES ? SLOT_UNSPLIT : (scenario - SLOT_SHAPES) / 2 + 1;
        r->clock.observer = row < SLOT_CUTS ? SLOT_TUPLE : row == SLOT_CUTS ? SLOT_TERMINAL : SLOT_IRQ;
        r->clock.age = row < SLOT_CUTS ? slot_cuts[row] : 128;
    } else if (key < SLOT_FINE_ROWS) {
        const unsigned i = key - SLOT_BASE_ROWS, depth = i / SLOT_FINE_CUTS;
        r->shape = depth ? SLOT_LARGE_Z : SLOT_LARGE;
        r->clock.age = slot_fine_cuts[depth][i % SLOT_FINE_CUTS];
    } else if (key < SLOT_PIXEL_ROWS) {
        const unsigned i = key - SLOT_FINE_ROWS, depth = i / (2 * SLOT_PIXEL_CUTS);
        r->shape = depth ? SLOT_LARGE_Z : SLOT_LARGE;
        r->tap = (i / SLOT_PIXEL_CUTS) & 1;
        r->clock.observer = SLOT_PIXEL;
        r->clock.age = slot_pixel_cuts[depth][i % SLOT_PIXEL_CUTS];
    } else {
        r->shape = SLOT_LARGE;
        r->plan = SLOT_LATE;
        r->tap = 1;
        r->clock.observer = SLOT_PIXEL;
        r->clock.age = 28160;
    }
    if (r->clock.observer == SLOT_PIXEL) {
        const unsigned y = SLOT_Y + (r->tap ? SLOT_LARGE_H - 1 : 0);
        r->clock.pixel = (uintptr_t)UncachedAddr(arena.color + GUARDS + y * WIDTH + SLOT_X + 2);
    }
    r->clock.start = slot_report.list;
    r->clock.final = slot_report.list + SLOT_BUF_BYTES;
    r->clock.initial = r->plan ? slot_report.list + SLOT_BUF_FIRST : r->clock.final;
    if (r->plan) {
        r->clock.extension = r->clock.final;
        r->clock.extension_age = r->plan == SLOT_EARLY ? SLOT_EARLY_AGE : SLOT_LATE_AGE;
        if (r->clock.observer >= SLOT_TERMINAL)
            r->clock.age += r->clock.extension_age;
    }
}

SLOT_CODE static unsigned slot_check(const struct slot_row *r)
{
    const struct slot_clock *const s = &r->clock;
    const struct r0e_word *const first = &s->reads[0];
    if (!first->hi)
        return SLOT_BAD_SETUP | SLOT_BAD_TIMING;
    if ((!accu_timing_at_most(s->offer.lo - s->gate, 16) || !accu_timing_at_most(s->offer.hi - s->offer.lo, 128) ||
         (s->extension && (!accu_timing_at_most(s->extend.lo - s->gate - s->extension_age, 64) ||
                           !accu_timing_at_most(s->extend.hi - s->extend.lo, 128))) ||
         !first->hi))
        return SLOT_BAD_TIMING;
    if ((s->observer <= SLOT_PIXEL &&
         (!accu_timing_at_most(first->lo - s->gate - s->age, 32) || !accu_timing_at_most(first->hi - first->lo, 128))))
        return SLOT_BAD_TIMING;
    if (s->observer == SLOT_TUPLE) {
        const uint32_t accepted = s->reads[2].value;
        if ((accepted != s->initial && accepted != s->final) ||
            first->value - s->start > s->final - s->start || (first->value & 7))
            return SLOT_BAD_DP;
    } else if (s->observer == SLOT_PIXEL) {
        if (first->value != BG && first->value != (r->tap ? r->last_color : r->first_color))
            return SLOT_BAD_PIXELS;
    } else if ((s->observer == SLOT_TERMINAL && first->value != s->final) ||
               (s->observer == SLOT_IRQ && !(first->value & MI_DP))) {
        return SLOT_BAD_DP;
    }
    return 0;
}

SLOT_CODE static bool slot_run(struct slot_row *r)
{
    const uint32_t expected_cmds = slot_build(r->shape);
    if (!r0e_prime(slot_depth(r->shape) ? 0x00552078 : R0E_MODE_IMAGE_READ, slot_report.color)) {
        r->flags = SLOT_BAD_SETUP;
        return false;
    }
    slot_live = r->clock;
    ((void (*)(struct slot_clock *))ACCU_SCRATCH(rdp_0e_code))(&slot_live);
    r->clock = slot_live;
    const uint32_t begin = TICKS_READ();
    while (!(*mi & MI_DP) && TICKS_READ() - begin < LIMIT) {}
    r->current = dp[CURRENT];
    r->end = dp[END];
    r->status = dp[STATUS];
    r->raw_mi = *mi;
    if (!(r->raw_mi & MI_DP) || r->current != r->clock.final || r->end != r->clock.final ||
        (r->status & (BUSY | FREEZE))) {
        r->flags = SLOT_BAD_DP;
        return false;
    }
    ack_dp();
    r->ack = *mi;
    if (!quiet())
        r->flags |= SLOT_BAD_SETUP;
    r->flags |= slot_surfaces(r);
    r->command_hash = hash(UncachedAddr(arena.upper), SLOT_BUF_BYTES / 2);
    if (r->command_hash != expected_cmds ||
        hash(UncachedAddr(arena.texture[0]), TILE_TEXELS) != slot_report.texture_hash)
        r->flags |= SLOT_BAD_INPUT;
    r->flags |= slot_check(r);
    return true;
}

static SLOT_CODE const struct slot_row *slot_tuple(unsigned visit, unsigned shape, unsigned plan, unsigned age)
{
    for (unsigned i = 0; i < SLOT_FINE_ROWS; ++i) {
        const struct slot_row *const row = &slot_report.rows[visit][i];
        if (row->clock.observer == SLOT_TUPLE && row->shape == shape && row->plan == plan && row->clock.age == age)
            return row;
    }
    return NULL;
}

static SLOT_CODE bool slot_held(const struct slot_row *row, uint32_t accepted)
{
    return row && row->clock.reads[0].value == row->clock.start + SLOT_HELD_CURSOR &&
           (row->clock.reads[1].value & SLOT_PIPE_BUSY) && row->clock.reads[2].value == accepted &&
           !(row->clock.reads[3].value & MI_DP);
}

static SLOT_CODE unsigned slot_score(void)
{
    unsigned flags = 0;
    for (unsigned visit = 0; visit < SLOT_VISITS; ++visit) {
        const uint32_t end = slot_report.list + SLOT_BUF_BYTES, partial = slot_report.list + SLOT_BUF_FIRST;
        for (unsigned shape = 0; shape < SLOT_SHAPES; ++shape) {
            const struct slot_row *const row = slot_tuple(visit, shape, SLOT_UNSPLIT, 4096);
            if (!row)
                return SLOT_BAD_FRONTIER;
            if (slot_large(shape)) {
                if (!slot_held(row, end) || !slot_held(slot_tuple(visit, shape, SLOT_UNSPLIT, 24576), end))
                    flags |= SLOT_BAD_FRONTIER;
            } else if (row->clock.reads[0].value != end || !(row->clock.reads[3].value & MI_DP)) {
                flags |= SLOT_BAD_FRONTIER;
            }
        }
        const struct slot_row *const early = slot_tuple(visit, SLOT_LARGE, SLOT_EARLY, 896);
        const struct slot_row *const late = slot_tuple(visit, SLOT_LARGE, SLOT_LATE, 28160);
        const struct slot_row *const after = slot_tuple(visit, SLOT_LARGE, SLOT_LATE, 28800);
        const struct slot_row *const pixel = &slot_report.rows[visit][SLOT_PIXEL_ROWS];
        if (!slot_held(early, end) || !late || late->clock.reads[0].value != partial ||
            late->clock.reads[2].value != partial || (late->clock.reads[3].value & MI_DP) ||
            !after || after->clock.reads[2].value != end ||
            pixel->clock.reads[0].value != pixel->last_color)
            flags |= SLOT_BAD_FRONTIER;
        for (unsigned i = 0; i < SLOT_VISIT_ROWS; ++i) {
            const struct slot_row *const row = &slot_report.rows[visit][i];
            const struct slot_row *const ref = &slot_report.rows[0][row->shape * (SLOT_CUTS + 2)];
            if (row->command_hash != ref->command_hash || row->color_hash != ref->color_hash ||
                row->depth_hash != ref->depth_hash)
                flags |= SLOT_BAD_INPUT;
        }
    }
    return flags;
}

SLOT_CODE static void rdp_command_slot_scope(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_rdp_claim(result) || !accu_probe_claim_ai_video(result))
        return;
    accu_on_cleanup(r0e_restore);
    FIXTURE_CLEAR(PROBE_WORKSPACE);
    memset(&slot_report, 0, sizeof slot_report);
    slot_report.magic = SLOT_MAGIC;
    slot_report.version = 1;
    slot_report.stride = sizeof(struct slot_row);
    slot_report.list = PhysicalAddr(arena.upper);
    report.framebuffer = slot_report.color = PhysicalAddr(arena.color + GUARDS);
    report.depth = slot_report.depth = PhysicalAddr(arena.depth + GUARDS);
    slot_report.texture = PhysicalAddr(arena.texture);
    slot_report.code = (uintptr_t)ACCU_SCRATCH(rdp_0e_code);
    slot_report.early = SLOT_EARLY_AGE;
    slot_report.late = SLOT_LATE_AGE;
    const size_t bytes = (accu_rdp_slot_observer_end - accu_rdp_slot_observer) * sizeof(uint32_t);
    disable_interrupts();
    if (bytes > ACCU_rdp_0e_code_BYTES || !prepare_ai() || !quiet() || !latch_stop_video()) {
        slot_report.flags = SLOT_BAD_SETUP;
        goto export;
    }
    slot_report.vi_control = vi[0];
    slot_report.h_start = vi[9];
    slot_report.v_start = vi[10];
    slot_report.sp = *sp;
    slot_report.ai_len = ai[1];
    slot_report.pi_si = (*pi & 3) | ((*si & 3) << 16);
    if (slot_report.vi_control || slot_report.h_start || slot_report.v_start != R0E_EMPTY_V) {
        slot_report.flags = SLOT_BAD_SETUP;
        goto export;
    }
    for (unsigned i = 0; i < TILE_TEXELS; ++i)
        arena.texture[0][i] = texel[0];
    data_cache_hit_writeback(arena.texture, sizeof arena.texture);
    slot_report.texture_hash = hash(UncachedAddr(arena.texture[0]), TILE_TEXELS);
    accu_install_code(ACCU_SCRATCH(rdp_0e_code), accu_rdp_slot_observer, bytes);
    for (unsigned visit = 0; visit < SLOT_VISITS; ++visit)
        for (unsigned i = 0; i < SLOT_VISIT_ROWS; ++i) {
            const unsigned key = visit ? SLOT_VISIT_ROWS - i - 1 : i;
            struct slot_row *const r = &slot_report.rows[visit][key];
            slot_plan(r, key);
            const bool complete = slot_run(r);
            slot_report.flags |= r->flags;
            if (!complete)
                goto export;
            r->sequence = ++slot_report.complete;
        }
    slot_report.flags |= slot_score();
export:
    enable_interrupts();
    slot_report.ready = 1;
    data_cache_hit_writeback(&slot_report, sizeof slot_report);
    accu_probe_capture(PROBE_ID, &slot_report, sizeof slot_report);
    accu_exact(result, slot_report.flags, 0);
}
