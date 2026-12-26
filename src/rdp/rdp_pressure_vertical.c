#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp_pressure_vertical_layout.h"
#include "rdp_pressure_vertical_score.h"
#include "rdp_test.h"
#include "rdp_vi.h"
#include "scratch_code.h"

#include <rdk.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define PRESSURE_CODE __attribute__((noipa))

enum {
    TEST_ID = 1555, SHORT_ID = 1575, MAGIC = 0x56505231, /* VPR1 */
    BG = 0x296b, FAR_Z = 0xfffc, GUARD = 0x38e7, DPC_IDLE_MASK = 0x772,
    H_OPEN = 0x006c02ec, V_WINDOW = 0x002501ff, VI_CONTROL = 0x13016, VI_REGS = 14,
};
enum { RESIDENT, MIXED_CLEAN, MIXED_DIRTY, MODES };
enum { EARLY, LATE, PHASES, VISITS = 2, ARMS = PHASES * MODES, ROWS = VISITS * ARMS, SHORT_ARMS = 2 * PHASES };
enum { DRAWS = 4, DRAW_WORDS = 40, DRAW_WIDTH = 96, DRAW_HEIGHT = 224, COMMAND_GUARD = 0x5fb43218 };
enum {
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_WORK = 4, BAD_IRQ = 8, BAD_RENDER = 16, BAD_PAIR = 32,
    BAD_TAG = 64, BAD_BACKING = 128, BAD_VIDEO = 256, BAD_BRACKET = 512,
};
enum { LIST_WORDS = DRAWS * DRAW_WORDS + (DRAWS - 1) * 2 + 2 };

static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const ai = (void *)0xa4500000u, *const ri = (void *)0xa4700010u;
static volatile const uint32_t *const pi = (void *)0xa4600010u, *const si = (void *)0xa4800018u;

#define dp dpc
#define mi mi_interrupt
static inline void fence(void) { dma_barrier(); }

#include "rdp_cache_pressure_common.inc"
#include "rdp_cache_pressure_seed.inc"

struct stamp {
    uint32_t current_lo, current, current_hi, mi_lo, mi, mi_hi;
    uint32_t beam, status, end, close, gate;
};

struct edge {
    uint32_t last_clear, first_open, first_close, beam;
};

struct sample {
    uint32_t start, end, line, i0, i1, d0, d1, sink, dirty, saved_lo, saved_hi;
    uint32_t pre_tags[4], post_tags[4], backing[2], last_i, last_d;
    uint32_t previous, beam, beam_lo, beam_hi, offer_lo, offer_hi;
    uint32_t first_open, first_close, last_open, last_close, completed, data_errors, late_groups;
    struct edge cursor_edge, mi_edge;
    struct stamp cuts[VP_CUTS];
};

struct row {
    uint32_t visit, phase, mode, errors, command_hash, color_hash, depth_hash, touched, guards, pixel;
    uint32_t sp_before, sp_after, ri_before, ri_after, final_start, final_end, final_current;
    uint32_t final_status, final_mi, after_ack;
    struct sample time;
};

struct packet {
    uint32_t magic, version, count, completed, errors, stride, arms, phases, modes;
    uint32_t sampler, offer, group, live, sink, command, color, depth, texture, scan, cpu, d_line, d_alias, i_alias;
    uint32_t command_bytes, draws, draw_width, draw_height, groups, period, first_age, wait_step, early, late, v_end;
    uint32_t fine_groups, fine_lead;
    uint32_t initial_sp, initial_dp, initial_mi, initial_ai_len, initial_ai_status, initial_pi, initial_si;
    uint32_t vi[VI_REGS];
    struct row rows[ROWS];
};

#define LIVE (*(struct sample *)ACCU_SCRATCH(cache_pressure_live))
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))

extern const uint32_t accu_vp_image[], accu_vp_image_end[], accu_vp_offer[], accu_vp_group[], accu_vp_target[];

_Static_assert(sizeof(struct edge) == 16 && sizeof(struct stamp) == PRESS_SNAPSHOT_BYTES &&
               offsetof(struct sample, pre_tags) == VP_PRE_TAGS && offsetof(struct sample, offer_hi) == VP_OFFER_HI &&
               offsetof(struct sample, cursor_edge) == VP_CURSOR_EDGE && offsetof(struct sample, cuts) == VP_TAPS &&
               sizeof(struct sample) == VP_LIVE_BYTES && sizeof(struct row) == 696 &&
               offsetof(struct packet, rows) == 228 && sizeof PACKET + 64 <= ACCU_probe_packet_BYTES,
               "VPR assembly and packet layout");
ACCU_SCRATCH_CHECK(cache_pressure_code, VP_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(cache_pressure_live, PRESS_LIVE_BYTES, 16);
_Static_assert(VP_LIVE_BYTES <= PRESS_LIVE_BYTES, "VPR fits the cache pressure sample slot");
ACCU_SCRATCH_BEFORE(cache_pressure_code, cache_pressure_live);
ACCU_SCRATCH_BEFORE(cache_pressure_live, cache_pressure_sink);
_Static_assert((PRESS_CPU & 0x3fff) == 0 && ((ACCU_SCRATCH_BASE + PRESS_CODE_OFFSET) & 0x3fff) >= 32 &&
               ((ACCU_SCRATCH_BASE + PRESS_CODE_OFFSET) & 0x3fff) + VP_CODE_BYTES <= 0x4000 &&
               ((PRESS_CPU + PRESS_D_LINE) & 0x1fff) == 0x800 &&
               ((ACCU_SCRATCH_BASE + PRESS_LIVE_OFFSET) & 0x1fff) >= 0x830 &&
               PRESS_CPU + PRESS_D_LINE + PRESS_D_ALIAS + 48 < PRESS_COMMAND - 16 &&
               PRESS_COMMAND + LIST_WORDS * 4 + 16 < PRESS_PRIMER && PRESS_PRIMER + 128 < PRESS_COLOR - 32 &&
               PRESS_COLOR + 2 * PRESS_PIXELS + 32 <= PRESS_TEXTURE && PRESS_TEXTURE + 64 <= PRESS_SCAN &&
               PRESS_SCAN + 2 * PRESS_PIXELS <= PRESS_DEPTH - 32 &&
               PRESS_DEPTH + 2 * PRESS_PIXELS + 32 < 0x7e0000 && VP_GROUPS % 64 == 0 &&
               VP_CUTS == VP_GROUPS / 64 + 2 && (V_WINDOW & 0xffff) == VP_V_END,
               "VPR caches, raster surfaces and fixed observation geometry");

static bool quiet(void)
{
    return (*sp_status & 0xd) == 1 && !ai[1] && !(ai[3] & 0xc0000000u) && !((*pi | *si) & 3);
}

static bool configure_video(struct packet *p)
{
    static const uint32_t setup[VI_REGS] = {
        VI_CONTROL, PRESS_SCAN, PRESS_WIDTH, 1023, 0, 0x03e52239, 525, 3093,
        0x0c150c15, H_OPEN, V_WINDOW, 0x000e0204, 512, 1024,
    };
    /* Drain any inherited scanout before installing the one common mode. */
    accu_vi_stop_scanout();
    for (unsigned i = 1; i < VI_REGS; ++i)
        if (i != 4)
            vi[i] = setup[i];
    if (!accu_vi_start_scanout(setup[0], H_OPEN, V_WINDOW))
        return false;
    for (unsigned i = 0; i < VI_REGS; ++i)
        p->vi[i] = vi[i];
    return true;
}

static uint32_t hash_words(const volatile uint32_t *data, unsigned words)
{
    uint32_t h = 2166136261u;
    for (unsigned i = 0; i < words; ++i)
        h = (h ^ data[i]) * 16777619u;
    return h;
}

static uint32_t build_list(void)
{
    enum { X = 16, Y = 8, BOTTOM = (Y + DRAW_HEIGHT) * 4, RIGHT = (X + DRAW_WIDTH) << 16 };
    /* The CRP1 rectangular opcode 0E, with a PipeSync before each successor. */
    static const uint32_t triangle[DRAW_WORDS] = {
        [0] = 0x0e800000 | BOTTOM, [1] = (BOTTOM << 16) | (Y * 4),
        [2] = RIGHT, [4] = X << 16, [6] = RIGHT,
        [8] = 0x00f00000, [9] = 0x000000ff, [25] = 0x00010000,
    };
    uint32_t *const buffer = pressure_ram(PRESS_COMMAND - 16);
    uint32_t *const list = buffer + 4;
    uint32_t *next = list;
    for (unsigned draw = 0; draw < DRAWS; ++draw) {
        if (draw) {
            *next++ = 0xe7000000;
            *next++ = 0;
        }

        memcpy(next, triangle, sizeof triangle);
        next += DRAW_WORDS;
    }
    *next++ = 0xe9000000;
    *next = 0;
    for (unsigned i = 0; i < 4; ++i) {
        buffer[i] = COMMAND_GUARD;
        list[LIST_WORDS + i] = ~COMMAND_GUARD;
    }

    data_cache_hit_writeback(buffer, LIST_WORDS * 4 + 32);
    fence();
    return hash_words(list, LIST_WORDS);
}

static unsigned inspect_cache(const struct row *r)
{
    const struct sample *const t = &r->time;
    const uint32_t i_last = PhysicalAddr((const void *)(uintptr_t)t->i1);
    const uint32_t d_last = PhysicalAddr((const void *)(uintptr_t)t->d1);
    const bool dirty = r->mode == MIXED_DIRTY;
    const uint32_t tag_mask = 0xffffffc0;
    unsigned errors = 0;
    if (t->last_i != t->i1 || t->last_d != t->d1 ||
        (t->pre_tags[0] & tag_mask) != (((i_last >> 4) & 0xffffff00) | 0x80) ||
        (t->post_tags[0] & tag_mask) != (((i_last >> 4) & 0xffffff00) | 0x80))
        errors |= BAD_TAG;

    for (unsigned line = 0; line < 3; ++line) {
        const uint32_t dtag = (((d_last + 16 * line) >> 4) & 0xffffff00) | 0xc0;
        if ((t->pre_tags[line + 1] & tag_mask) != dtag || (t->post_tags[line + 1] & tag_mask) != dtag)
            errors |= BAD_TAG;
        for (unsigned alias = 0; alias < 2; ++alias) {
            const volatile uint32_t *const words =
                UncachedAddr(pressure_ram(PRESS_CPU + PRESS_D_LINE + alias * PRESS_D_ALIAS + 16 * line));
            const uint32_t before = dirty && !line ? VP_GROUPS - 1 - alias : PRESS_BACKING;
            const uint32_t after = dirty && !line ? VP_GROUPS - 1 + alias : PRESS_BACKING;
            if (words[0] != PRESS_DATA || words[1] != after || words[2] != PRESS_D_GUARD_0 ||
                words[3] != PRESS_D_GUARD_1 || (!line && t->backing[alias] != before))
                errors |= BAD_BACKING;
        }
    }
    return errors;
}

static unsigned inspect_timing(const struct row *r, const struct packet *p)
{
    const struct sample *const t = &r->time;
    unsigned errors = 0;
    const uint32_t line = r->phase == LATE ? VP_LATE_BEAM : VP_EARLY_BEAM;
    const uint32_t end = PRESS_COMMAND + p->command_bytes;
    if ((t->previous & 0x3fe) != line - 2 || (t->beam & 0x3fe) != line ||
        t->beam_hi - t->beam_lo > 128 || t->offer_lo - t->beam_hi - PRESS_LAUNCH >= 32 ||
        t->offer_hi - t->offer_lo > 128 || t->first_open - t->offer_hi - VP_FIRST_AGE >= 32)
        errors |= BAD_PHASE;

    if (t->completed != VP_GROUPS || t->data_errors || !t->first_close || !t->last_close ||
        t->last_close - t->first_open >= VP_TIMEOUT || t->late_groups > VP_GROUPS)
        errors |= BAD_WORK;
    if (!t->cursor_edge.first_close || !t->mi_edge.first_close ||
        t->cursor_edge.first_close - t->offer_lo > VP_TIMEOUT ||
        t->mi_edge.first_close - t->offer_lo > VP_TIMEOUT)
        errors |= BAD_IRQ;
    for (unsigned i = 0; i < VP_CUTS; ++i) {
        const struct stamp *const s = &t->cuts[i];

        const uint32_t age = !i ? VP_FIRST_AGE - VP_GROUP_PERIOD :
            i < VP_GROUPS / 64 ? VP_FIRST_AGE + i * 64 * VP_GROUP_PERIOD - VP_GROUP_PERIOD / 2 :
            VP_FIRST_AGE + VP_GROUPS * VP_GROUP_PERIOD + (i - VP_GROUPS / 64) * VP_ENDPOINT_STEP;
        if (s->gate - t->offer_hi != age || s->current_lo - s->gate >= VP_TIMEOUT ||
            s->current_hi - s->current_lo > 128 || s->mi_hi - s->mi_lo > 128 ||
            s->current < PRESS_COMMAND || s->current > end || (s->current & 7) || s->end != end)
            errors |= BAD_PHASE;
    }
    return errors;
}

static void inspect_render(struct row *r)
{
    const volatile uint16_t *const color = UncachedAddr(pressure_ram(PRESS_COLOR - 32));
    const volatile uint16_t *const depth = UncachedAddr(pressure_ram(PRESS_DEPTH - 32));
    for (unsigned i = 0; i < 16; ++i) {
        r->guards += color[i] != GUARD || depth[i] != GUARD;
        r->guards += color[16 + PRESS_PIXELS + i] != GUARD || depth[16 + PRESS_PIXELS + i] != GUARD;
    }
    for (unsigned y = 0; y < PRESS_HEIGHT; ++y)
        for (unsigned x = 0; x < PRESS_WIDTH; ++x) {
            const unsigned i = 16 + y * PRESS_WIDTH + x;
            const bool covered = x >= 16 && x < 16 + DRAW_WIDTH && y >= 8 && y < 8 + DRAW_HEIGHT;
            const bool changed = color[i] != BG;
            r->touched += changed;
            r->guards += changed != covered || depth[i] != FAR_Z;
        }

    const volatile uint32_t *const buffer = UncachedAddr(pressure_ram(PRESS_COMMAND - 16));
    for (unsigned i = 0; i < 4; ++i)
        r->guards += buffer[i] != COMMAND_GUARD || buffer[4 + LIST_WORDS + i] != ~COMMAND_GUARD;
    r->color_hash = hash_words(UncachedAddr(pressure_ram(PRESS_COLOR)), PRESS_PIXELS / 2);
    r->depth_hash = hash_words(UncachedAddr(pressure_ram(PRESS_DEPTH)), PRESS_PIXELS / 2);
    r->pixel = color[16 + 16 * PRESS_WIDTH + 24];
    if (r->guards || r->touched != DRAW_WIDTH * DRAW_HEIGHT || r->pixel == BG ||
        hash_words(buffer + 4, LIST_WORDS) != r->command_hash)
        r->errors |= BAD_RENDER;
}

static void inspect_render_short(struct row *r)
{
    uint32_t depth_touched = 0;
    r->color_hash = pressure_sample_surface(PRESS_COLOR, BG, true, &r->touched, &r->guards);
    r->depth_hash = pressure_sample_surface(PRESS_DEPTH, FAR_Z, false, &depth_touched, &r->guards);
    r->pixel = ((const volatile uint16_t *)UncachedAddr(pressure_ram(PRESS_COLOR)))[16 * PRESS_WIDTH + 24];
    const volatile uint32_t *const buffer = UncachedAddr(pressure_ram(PRESS_COMMAND - 16));
    for (unsigned i = 0; i < 4; ++i)
        r->guards += buffer[i] != COMMAND_GUARD || buffer[4 + LIST_WORDS + i] != ~COMMAND_GUARD;

    if (r->guards || r->touched != PRESS_SAMPLED_DRAW || r->pixel == BG ||
        hash_words(buffer + 4, LIST_WORDS) != r->command_hash)
        r->errors |= BAD_RENDER;
}

static void measure(struct row *r, const struct packet *p, bool short_run)
{
    if (!quiet() || !pressure_prime_surfaces(0x005041c8, PRESS_COLOR, PRESS_DEPTH, short_run)) {
        r->errors = BAD_SETUP;
        return;
    }
    const uintptr_t i0 = (uintptr_t)pressure_ram(PRESS_CPU);
    const uintptr_t d0 = i0 + PRESS_D_LINE;
    const bool conflict = r->mode != RESIDENT;
    r->command_hash = build_list();

    for (unsigned i = 0; i < 3; ++i) {
        pressure_seed_line(PRESS_CPU + PRESS_D_LINE + 16 * i);
        pressure_seed_line(PRESS_CPU + PRESS_D_LINE + PRESS_D_ALIAS + 16 * i);
    }
    LIVE = (struct sample){
        .start = PRESS_COMMAND, .end = PRESS_COMMAND + p->command_bytes,
        .line = r->phase == LATE ? VP_LATE_BEAM : VP_EARLY_BEAM,
        .i0 = i0, .i1 = i0 + (conflict ? PRESS_I_ALIAS : 0),
        .d0 = d0, .d1 = d0 + (conflict ? PRESS_D_ALIAS : 0),
        .sink = (uintptr_t)ACCU_SCRATCH(cache_pressure_sink),
        .dirty = r->mode == MIXED_DIRTY ? UINT32_MAX : 0,
    };

    memset(ACCU_SCRATCH(cache_pressure_sink), 0, 16);
    fence();
    r->sp_before = *sp_status;
    r->ri_before = *ri;
    ((void (*)(struct sample *))(uintptr_t)ACCU_SCRATCH(cache_pressure_code))(&LIVE);
    r->ri_after = *ri;
    r->sp_after = *sp_status;
    r->time = LIVE;
    r->final_start = dpc[DPC_START];
    r->final_end = dpc[DPC_END];
    r->final_current = dpc[DPC_CURRENT];
    r->final_status = dpc[DPC_STATUS];
    r->final_mi = *mi_interrupt;
    *mi_mode = 0x800;
    fence();
    r->after_ack = *mi_interrupt;

    r->errors = inspect_timing(r, p);
    if (r->final_start != PRESS_COMMAND || r->final_end != PRESS_COMMAND + p->command_bytes ||
        r->final_current != r->final_end || r->final_status & DPC_IDLE_MASK ||
        !(r->final_mi & MI_DP) || r->after_ack & MI_DP || !quiet() ||
        (r->sp_before & 0xd) != 1 || (r->sp_after & 0xd) != 1 ||
        vi[0] != VI_CONTROL || vi[1] != PRESS_SCAN || vi[2] != PRESS_WIDTH ||
        vi[9] != H_OPEN || vi[10] != V_WINDOW || vi[12] != 512 || vi[13] != 1024)
        r->errors |= BAD_IRQ;
    if (!(r->errors & BAD_WORK))
        r->errors |= inspect_cache(r);

    if (!(r->errors & BAD_IRQ)) {
        if (short_run)
            inspect_render_short(r);
        else
            inspect_render(r);
    }
}

/* Compare pressure on either side of the vertical display edge. The draw
 * continues across the boundary while the traffic from scanout changes. */
static PRESSURE_CODE void score_vertical(struct accu_result *result, struct packet *p)
{
    static const struct count_band late_minus_early[MODES] = {
        {-7950, -6900}, {-10510, -9450}, {-10770, -9710},
    };
    static const struct count_band pressure_interaction[MODES] = {
        [MIXED_CLEAN] = {-3350, -1510}, [MIXED_DIRTY] = {-3350, -2030},
    };
    const bool short_run = p->arms == SHORT_ARMS;
    /* The beam gates do not align the two dirty launches to each other
       in the refresh cycle. The compact bound covers their independent
       early and late endpoints plus one poll for each arm. */
    const int32_t compact_dirty_min = -12050;
    for (unsigned v = 0; v < p->count / p->arms; ++v) {
        struct count_band irq[PHASES][MODES] = {0}, delta[MODES] = {0}, feasible[MODES] = {0};
        int32_t launch_lo = INT32_MIN, launch_hi = INT32_MAX;

        for (unsigned i = 0; i < p->arms; ++i) {
            const unsigned j = v ? p->arms - 1 - i : i;
            struct row *const r = &p->rows[v * p->arms + j];
            const struct sample *const t = &r->time;
            const int32_t lo = t->offer_lo - t->beam_hi, hi = t->offer_hi - t->beam_lo;
            if (lo > launch_lo)
                launch_lo = lo;
            if (hi < launch_hi)
                launch_hi = hi;
            const struct count_band observed = {
                t->mi_edge.last_clear - t->offer_hi, t->mi_edge.first_close - t->offer_lo,
            };
            irq[r->phase][r->mode] = observed;
            /* Charge one 256-Count poll, including gate, MI read and
               END-offer uncertainty. The original-console brackets for
               this fixed wait path were at most 266 Count. */
            if (!t->mi_edge.last_clear || t->mi_edge.first_open - t->mi_edge.last_clear > VP_IRQ_MAX_WIDTH ||
                t->mi_edge.first_close - t->mi_edge.first_open > VP_IRQ_MAX_WIDTH ||
                !vpr_irq_width_valid(observed, VP_IRQ_MAX_WIDTH)) {
                r->errors |= BAD_BRACKET;
                p->errors |= BAD_BRACKET;
            }
        }

        if (launch_lo > launch_hi)
            p->errors |= BAD_PHASE;
        if (p->errors) {
            accu_exact(result, p->errors, 0);
            return;
        }
        bool independent = true;
        for (unsigned m = 0; m < MODES; ++m) {
            if (short_run && m == MIXED_CLEAN)
                continue;
            delta[m] = difference(irq[LATE][m], irq[EARLY][m]);
            struct count_band reference = late_minus_early[m];
            if (short_run && m == MIXED_DIRTY)
                reference.lo = compact_dirty_min;
            feasible[m] = intersect(delta[m], reference);
            independent &= accu_timing_overlaps(delta[m].lo, delta[m].hi, reference.lo, reference.hi);
        }

        struct count_band resident = feasible[RESIDENT];
        for (unsigned m = short_run ? MIXED_DIRTY : MIXED_CLEAN; m <= MIXED_DIRTY; ++m) {
            const struct count_band interaction = difference(delta[m], delta[RESIDENT]);
            const struct count_band reference = pressure_interaction[m];
            independent &= accu_timing_overlaps(interaction.lo, interaction.hi, reference.lo, reference.hi);
            resident = constrain_resident(resident, feasible[m], reference);
        }
        /* Preserve the signed miss for a disjoint named constraint. For a
           jointly impossible set of overlaps, report its resident gap. */
        if (independent && resident.lo > resident.hi)
            (void)accu_timing_in_range(resident.lo - resident.hi, 0, 0);
    }
}

static void rdp_pressure_vertical_run(struct accu_result *result, bool short_run)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, short_run ? ACCU_SKIP_TV_REGION : ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    struct packet *const p = &PACKET;
    *p = (struct packet){
        .magic = MAGIC, .version = short_run ? 7 : 6, .count = short_run ? SHORT_ARMS : ROWS, .stride = sizeof(struct row),
        .arms = short_run ? SHORT_ARMS : ARMS, .phases = PHASES, .modes = MODES,
        .sampler = (uintptr_t)ACCU_SCRATCH(cache_pressure_code),
        .offer = (uintptr_t)ACCU_SCRATCH(cache_pressure_code) + 4 * (accu_vp_offer - accu_vp_image),
        .group = (uintptr_t)ACCU_SCRATCH(cache_pressure_code) + 4 * (accu_vp_group - accu_vp_image),
        .live = (uintptr_t)&LIVE, .sink = (uintptr_t)ACCU_SCRATCH(cache_pressure_sink),
        .command = PRESS_COMMAND, .color = PRESS_COLOR, .depth = PRESS_DEPTH,
        .texture = PRESS_TEXTURE, .scan = PRESS_SCAN, .cpu = PRESS_CPU,
        .d_line = PRESS_D_LINE, .d_alias = PRESS_D_ALIAS, .i_alias = PRESS_I_ALIAS,
        .command_bytes = LIST_WORDS * 4, .draws = DRAWS, .draw_width = DRAW_WIDTH, .draw_height = DRAW_HEIGHT,
        .groups = VP_GROUPS, .period = VP_GROUP_PERIOD, .first_age = VP_FIRST_AGE, .wait_step = VP_ENDPOINT_STEP,
        .early = VP_EARLY_BEAM, .late = VP_LATE_BEAM, .v_end = VP_V_END,
        .fine_groups = VP_FINE_GROUPS, .fine_lead = VP_FINE_LEAD,
    };

    const unsigned code_bytes = 4 * (accu_vp_image_end - accu_vp_image);
    const uint32_t sr = C0_STATUS();
    C0_WRITE_STATUS(sr & ~1u);
    p->initial_sp = *sp_status;
    p->initial_dp = dpc[DPC_STATUS];
    p->initial_mi = *mi_interrupt;
    p->initial_ai_len = ai[1];
    p->initial_ai_status = ai[3];
    p->initial_pi = *pi;
    p->initial_si = *si;

    if (code_bytes > VP_CODE_BYTES || !quiet()) {
        p->errors = BAD_SETUP;
        goto done;
    }
    if (!configure_video(p)) {
        p->errors = BAD_VIDEO;
        goto done;
    }
    uint32_t *const texture = pressure_ram(PRESS_TEXTURE), *const scan = pressure_ram(PRESS_SCAN);

    for (unsigned i = 0; i < 16; ++i)
        texture[i] = 0xd687d687;
    for (unsigned i = 0; i < PRESS_PIXELS / 2; ++i)
        scan[i] = 0x39cf39cf;
    data_cache_hit_writeback(texture, 64);
    data_cache_hit_writeback(scan, PRESS_PIXELS * 2);
    accu_install_code(ACCU_SCRATCH(cache_pressure_code), accu_vp_image, code_bytes);
    accu_install_code(pressure_ram(PRESS_CPU), accu_vp_target, 32);
    accu_install_code(pressure_ram(PRESS_CPU + PRESS_I_ALIAS), accu_vp_target, 32);

    if (short_run)
        pressure_prepare_surfaces(PRESS_COLOR, PRESS_DEPTH);
    for (unsigned visit = 0; visit < p->count / p->arms && !(p->errors & (BAD_SETUP | BAD_IRQ)); ++visit) {
        for (unsigned i = 0; i < p->arms && !(p->errors & (BAD_SETUP | BAD_IRQ)); ++i) {
            const unsigned index = visit ? p->arms - 1 - i : i;
            struct row *const r = &p->rows[p->completed++];
            r->visit = visit;
            r->phase = short_run ? index / 2 : index / MODES;
            r->mode = short_run ? (index & 1 ? MIXED_DIRTY : RESIDENT) : index % MODES;
            measure(r, p, short_run);
            if (p->completed > 1 && !r->errors &&
                (r->command_hash != p->rows[0].command_hash || r->color_hash != p->rows[0].color_hash ||
                 r->depth_hash != p->rows[0].depth_hash || r->pixel != p->rows[0].pixel))
                r->errors |= BAD_PAIR;
            p->errors |= r->errors;
        }
    }
done:
    C0_WRITE_STATUS(sr);

    accu_exact(result, p->errors, 0);
    if (!p->errors) {
        accu_exact(result, p->completed, p->count);
        if (p->completed == p->count)
            score_vertical(result, p);
        for (unsigned i = 0; i < p->completed; ++i) {
            const struct sample *const t = &p->rows[i].time;
            (void)accu_timing_in_range(t->mi_edge.last_clear ?
                (int32_t)(t->mi_edge.last_clear - t->last_close) :
                (int32_t)(t->mi_edge.first_close - t->last_close), 1, VP_TIMEOUT);
        }
    }

    accu_probe_capture(short_run ? SHORT_ID : TEST_ID, p, offsetof(struct packet, rows) + p->completed * sizeof(struct row));
}

static void rdp_pressure_vertical(struct accu_result *r) { rdp_pressure_vertical_run(r, false); }
static void rdp_pressure_vertical_short(struct accu_result *r) { rdp_pressure_vertical_run(r, true); }

ACCU_TEST_TABLE(accu_rdp_pressure_vertical_tests) = {
    ACCU_ON_DEMAND(TEST_ID, "rdp.cache-pressure-vertical-edge", rdp_pressure_vertical,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    ACCU_EXPANSION_TEST(SHORT_ID, "rdp.cache-pressure-vertical-irq (Count)", rdp_pressure_vertical_short,
                        .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};
