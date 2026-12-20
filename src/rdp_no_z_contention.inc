#include "rdp_no_z_contention_layout.h"

#define NO_Z_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.57.no_z_contention")))
#define NO_Z_DATA __attribute__((section(".rodata.accu64.after_scopes.final.57.no_z_contention")))

enum {
    NO_Z_MAGIC = 0x4e5a4331, NO_Z_PAGES_MAGIC = 0x4e5a4332, NO_Z_WIDTH_MAGIC = 0x4e5a4333,
    NO_Z_COLOR = 0x3c8000, NO_Z_DEPTH = 0x4c0000,
    NO_Z_DRAW_X = 16, NO_Z_DRAW_Y = 12, NO_Z_DRAW_W = 96, NO_Z_DRAW_H = 24,
    NO_Z_GUARD_X = 224, NO_Z_GUARD = NO_Z_COLOR + 2 * (GUARDS + NO_Z_DRAW_Y * WIDTH + NO_Z_GUARD_X),
    NO_Z_PAGE_BYTES = 2048,
    NO_Z_NEIGHBOR = NO_Z_GUARD - NO_Z_PAGE_BYTES,
    NO_Z_FAR_PAGE = NO_Z_GUARD + 21 * NO_Z_PAGE_BYTES,
    NO_Z_NEAR_DELTA = 0x200000, NO_Z_REMOTE_DELTA = 0x400000,
    NO_Z_MODES = 5, NO_Z_ENDPOINTS = 2, NO_Z_PER_BEAM = 2 * NO_Z_MODES * NO_Z_ENDPOINTS,
    NO_Z_ARMS = 4 * NO_Z_PER_BEAM,
    NO_Z_PAGE_MODES = 7, NO_Z_PAGE_PER_BEAM = NO_Z_PAGE_MODES * NO_Z_ENDPOINTS,
    NO_Z_PAGE_ARMS = 2 * NO_Z_PAGE_PER_BEAM, NO_Z_DRAWS = 96, NO_Z_DRAW_WORDS = 40,
    NO_Z_WORDS = NO_Z_DRAWS * NO_Z_DRAW_WORDS + 2,
    NO_Z_MODE = 0x00552048, NO_Z_GUARD_WORD = BG * 0x10001u,
};
enum { NO_Z_MI_ONLY, NO_Z_DPC, NO_Z_ON_PAGE, NO_Z_PLUS_2M, NO_Z_PLUS_4M, NO_Z_OTHER_NEIGHBOR, NO_Z_OTHER_FAR };
enum { NO_Z_CURRENT, NO_Z_IRQ, NO_Z_EMPTY };
enum {
    NZW_STIMULI = 7, NZW_ACTIVE_ARMS = NZW_STIMULI * NO_Z_ENDPOINTS,
    NZW_PER_BEAM = NZW_ACTIVE_ARMS + NZW_STIMULI, NZW_ARMS = 2 * NZW_PER_BEAM,
    NZW_EMPTY_POLLS = 64,
};

struct no_z_work {
    uint32_t from, end, phase, period, argument, endpoint, match, mask;
    uint32_t previous, beam, edge_lo, edge_hi, offer_lo, offer_hi, polls;
    uint32_t first_lo, first_hi, last_lo, last_hi, data_or, data_and;
    uint32_t event_lo, event_hi, event_raw, previous_raw, end_beam, late, last_value;
};
struct no_z_row {
    uint32_t sequence, visit, phase, h_start, period, observer, endpoint, errors;
    uint32_t address, vi_control, vi_origin, vi_h_start, vi_v_start;
    uint32_t before[3], after[3];
    uint32_t final_current, status, pending, ack, color_hash, depth_hash, command_hash, touched, guards;
    struct no_z_work clock;
};
struct no_z_page_row {
    struct no_z_row base;
    uint32_t before[2], after[2];
};
struct no_z_width_row {
    struct no_z_row base;
    uint32_t width, neighbor_before, neighbor_after;
};
struct no_z_packet {
    uint32_t magic, version, completed, errors, count, stride, command, end, color, depth;
    uint32_t scan, texture, sampler, draws, mode;
    unsigned char rows[];
};
#define no_z_report (*(struct no_z_packet *)ACCU_SCRATCH(probe_packet))
#define no_z_scratch (*(struct no_z_work *)(ACCU_SCRATCH(probe_packet) + NARROW_LIVE_OFFSET))

extern const uint32_t accu_no_z_sham[], accu_no_z_word[], accu_no_z_half[];
extern const uint32_t accu_no_z_empty_sham[], accu_no_z_empty_word[], accu_no_z_empty_half[];
static const uint32_t no_z_guards[] NO_Z_DATA = {
    NO_Z_GUARD, NO_Z_GUARD + NO_Z_NEAR_DELTA, NO_Z_GUARD + NO_Z_REMOTE_DELTA,
    NO_Z_NEIGHBOR, NO_Z_FAR_PAGE,
};

_Static_assert(sizeof(struct no_z_work) == NZ_WORK_BYTES &&
               offsetof(struct no_z_work, previous) == NZ_PREVIOUS &&
               offsetof(struct no_z_work, first_lo) == NZ_FIRST_LO &&
               offsetof(struct no_z_work, event_lo) == NZ_EVENT_LO &&
               offsetof(struct no_z_work, last_value) == NZ_LAST_VALUE &&
               sizeof(struct no_z_row) == 224 && sizeof(struct no_z_page_row) == 240 &&
               sizeof(struct no_z_width_row) == 236 && offsetof(struct no_z_packet, rows) == 60 &&
               NZ_CODE_BYTES == ACCU_narrow_offer_code_BYTES &&
               sizeof no_z_report + VISITS * NO_Z_ARMS * sizeof(struct no_z_row) <= NARROW_LIVE_OFFSET &&
               sizeof no_z_report + VISITS * NO_Z_PAGE_ARMS * sizeof(struct no_z_page_row) <= NARROW_LIVE_OFFSET &&
               sizeof no_z_report + VISITS * NZW_ARMS * sizeof(struct no_z_width_row) <= NARROW_LIVE_OFFSET &&
               NARROW_LIVE_OFFSET + NZ_WORK_BYTES <= ACCU_probe_packet_BYTES &&
               COMMAND_OFFSET + NO_Z_WORDS * 4 <= ACCU_PROBE_PACKET_OFFSET,
               "NZC1 fixed sampler, live record and command arena");
_Static_assert(NO_Z_COLOR >= ACCU_EXPANSION_FIXTURE_BASE && NO_Z_COLOR + SURFACE_BYTES < 0x400000 &&
               NO_Z_DEPTH + SURFACE_BYTES < FOOTPRINT_TEXELS && NO_Z_DEPTH >= 0x400000 &&
               NO_Z_GUARD + NO_Z_REMOTE_DELTA + 4 < 0x7e0000 &&
               NO_Z_GUARD_X >= NO_Z_DRAW_X + NO_Z_DRAW_W && NO_Z_GUARD % 4 == 0 &&
               NO_Z_GUARD / 2048 == (NO_Z_GUARD - 2 * (NO_Z_GUARD_X - NO_Z_DRAW_X)) / 2048,
               "NZC1 guards are safe, congruent, and outside painted pixels");

_Static_assert(NO_Z_NEIGHBOR >= NO_Z_COLOR && NO_Z_FAR_PAGE + 4 <= NO_Z_COLOR + SURFACE_BYTES &&
               NO_Z_NEIGHBOR / NO_Z_NEAR_DELTA == NO_Z_FAR_PAGE / NO_Z_NEAR_DELTA &&
               NO_Z_NEIGHBOR / NO_Z_PAGE_BYTES < NO_Z_GUARD / NO_Z_PAGE_BYTES &&
               NO_Z_FAR_PAGE / NO_Z_PAGE_BYTES >
                   (NO_Z_COLOR + 2 * (GUARDS + (NO_Z_DRAW_Y + NO_Z_DRAW_H) * WIDTH) - 1) / NO_Z_PAGE_BYTES,
               "NZC2 guard pages lie outside all drawn pages, within the color region");

static struct no_z_row *no_z_row(struct no_z_packet *p, unsigned visit, unsigned index)
{
    return (void *)(p->rows + (visit * (p->count / VISITS) + index) * p->stride);
}

static NO_Z_CODE void no_z_commands(void)
{
    const uint32_t bottom = (NO_Z_DRAW_Y + NO_Z_DRAW_H) * 4;
    const uint32_t right = (NO_Z_DRAW_X + NO_Z_DRAW_W) << 16;
    const uint32_t triangle[NO_Z_DRAW_WORDS] = {
        [0] = 0x0e800000 | bottom, [1] = (bottom << 16) | (NO_Z_DRAW_Y * 4),
        [2] = right, [4] = NO_Z_DRAW_X << 16, [6] = right,
        [8] = 0x00ff00ff, [9] = 0x00ff00ff, [25] = 0x40000000,
    };
    for (unsigned i = 0; i < NO_Z_DRAWS; ++i)
        memcpy(COMMANDS + i * NO_Z_DRAW_WORDS, triangle, sizeof triangle);
    COMMANDS[NO_Z_WORDS - 2] = 0xe9000000;
    COMMANDS[NO_Z_WORDS - 1] = 0;
    data_cache_hit_writeback(COMMANDS, NO_Z_WORDS * 4);
    fence();
}

static NO_Z_CODE void no_z_surface(struct no_z_row *r, bool draws)
{
    uint16_t *const color = footprint_surface(NO_Z_COLOR + 2 * GUARDS);
    uint16_t *const depth = footprint_surface(NO_Z_DEPTH + 2 * GUARDS);
    data_cache_hit_invalidate(color, SURFACE_BYTES);
    r->color_hash = hash((const uint32_t *)color, SURFACE_BYTES / 4);
    data_cache_hit_invalidate(depth, SURFACE_BYTES);
    r->depth_hash = hash((const uint32_t *)depth, SURFACE_BYTES / 4);
    for (unsigned y = 0; y < HEIGHT; ++y)
        for (unsigned x = 0; x < WIDTH; ++x) {
            const bool wanted = draws && y >= NO_Z_DRAW_Y && y < NO_Z_DRAW_Y + NO_Z_DRAW_H &&
                                x >= NO_Z_DRAW_X && x < NO_Z_DRAW_X + NO_Z_DRAW_W;
            const bool painted = color[GUARDS + y * WIDTH + x] != BG;
            r->touched += painted;
            r->guards += painted != wanted || depth[GUARDS + y * WIDTH + x] != FAR_Z;
        }
    for (unsigned i = 0; i < GUARDS; ++i) {
        const unsigned end = GUARDS + WIDTH * HEIGHT + i;
        r->guards += color[i] != GUARD || color[end] != GUARD || depth[i] != GUARD || depth[end] != GUARD;
    }
    if (r->guards || r->touched != (draws ? NO_Z_DRAW_W * NO_Z_DRAW_H : 0))
        r->errors |= BAD_RENDER;
}

static NO_Z_CODE void no_z_read_guards(uint32_t *values, unsigned offset, unsigned count)
{
    for (unsigned i = 0; i < count; ++i)
        values[i] = *(const volatile uint32_t *)(uintptr_t)(0xa0000000u | no_z_guards[offset + i]);
}

static NO_Z_CODE const uint32_t *no_z_width_image(struct no_z_width_row *row, bool empty)
{
    static const uint32_t addresses[] NO_Z_DATA = {NO_Z_GUARD, NO_Z_NEIGHBOR, NO_Z_GUARD + NO_Z_NEAR_DELTA};
    struct no_z_row *const r = &row->base;
    if (!r->observer)
        return empty ? accu_no_z_empty_sham : accu_no_z_sham;
    const unsigned stimulus = r->observer - 1;
    r->address = addresses[stimulus / 2];
    row->width = stimulus & 1 ? 4 : 2;
    if (empty)
        return row->width == 4 ? accu_no_z_empty_word : accu_no_z_empty_half;
    return row->width == 4 ? accu_no_z_word : accu_no_z_half;
}

static NO_Z_CODE bool no_z_trial(struct no_z_packet *p, struct no_z_row *r, bool setup_video)
{
    const struct footprint_result primer = {
        .color = NO_Z_COLOR + 2 * GUARDS, .depth = NO_Z_DEPTH + 2 * GUARDS,
        .mode = NO_Z_MODE, .clear = FAR_Z,
    };
    if (!quiet() || (setup_video && !texture_scanout_video(PhysicalAddr(SCAN), r->h_start)) || !footprint_prime(&primer)) {
        r->errors |= BAD_SETUP;
        return false;
    }
    struct no_z_page_row *const pages = p->magic == NO_Z_PAGES_MAGIC ? (void *)r : NULL;
    struct no_z_width_row *const widths = p->magic == NO_Z_WIDTH_MAGIC ? (void *)r : NULL;
    const bool empty = r->endpoint == NO_Z_EMPTY;
    no_z_read_guards(r->before, 0, 3);
    if (pages)
        no_z_read_guards(pages->before, 3, 2);
    const uint32_t *code;
    if (widths) {
        no_z_read_guards(&widths->neighbor_before, 3, 1);
        code = no_z_width_image(widths, empty);
    } else {
        code = r->observer == NO_Z_MI_ONLY ? accu_no_z_sham :
               r->observer == NO_Z_DPC ? accu_no_z_word : accu_no_z_half;
        r->address = r->observer == NO_Z_MI_ONLY ? 0 : r->observer == NO_Z_DPC ? 0x0410000c :
                     no_z_guards[r->observer - NO_Z_ON_PAGE];
    }
    accu_install_code(ACCU_SCRATCH(narrow_offer_code), code, NZ_CODE_BYTES);
    const bool irq = r->endpoint == NO_Z_IRQ;
    const uint32_t end = empty ? p->command : p->end;
    no_z_scratch = (struct no_z_work){
        .from = p->command, .end = end,
        .phase = r->phase, .period = r->period,
        .argument = r->address ? 0xa0000000u | r->address : BG,
        .endpoint = empty ? 0 : irq ? 0xa4300008u : 0xa4100008u,
        .match = empty ? NZW_EMPTY_POLLS : irq ? MI_DP : end, .mask = irq ? MI_DP : UINT32_MAX,
    };
    ((void (*)(struct no_z_work *))(uintptr_t)RASTER_CODE)(&no_z_scratch);
    r->clock = no_z_scratch;
    const struct no_z_work *const t = &r->clock;
    if (!t->polls) {
        r->errors |= BAD_SETUP;
        return false;
    }
    /* Completion of the other device edge is checked outside the timing
       aperture. The raw endpoint witnesses above never share a poll. */
    const bool finished = empty || accu_rdp_wait_dp();
    r->pending = *mi;
    r->status = dp[3];
    r->final_current = dp[2];
    *mi_mode = 0x800;
    fence();
    r->ack = *mi;
    r->vi_control = vi[0];
    r->vi_origin = vi[1];
    r->vi_h_start = vi[9];
    r->vi_v_start = vi[10];
    no_z_read_guards(r->after, 0, 3);
    if (pages) {
        no_z_read_guards(pages->after, 3, 2);
        for (unsigned i = 0; i < 2; ++i)
            if (pages->before[i] != NO_Z_GUARD_WORD || pages->after[i] != NO_Z_GUARD_WORD)
                r->errors |= BAD_RENDER;
    }
    if (widths) {
        no_z_read_guards(&widths->neighbor_after, 3, 1);
        if (widths->neighbor_before != NO_Z_GUARD_WORD || widths->neighbor_after != NO_Z_GUARD_WORD)
            r->errors |= BAD_RENDER;
    }
    r->command_hash = hash(UncachedAddr(COMMANDS), NO_Z_WORDS);
    /* An empty END can leave PIPE_BUSY set with no fetch, command or
       TMEM busy bit and no DP interrupt. Preserve the status separately. */
    const uint32_t busy_mask = (DPC_IDLE_MASK | MTC_TMEM_BUSY) & ~(empty ? 0x20u : 0);
    if (!finished || !t->event_hi || (t->event_raw & t->mask) != t->match ||
        (t->previous_raw & t->mask) == t->match || (!!(r->pending & MI_DP) == empty) ||
        (r->ack & MI_DP) || (empty && t->polls != NZW_EMPTY_POLLS) ||
        r->final_current != t->end || (r->status & busy_mask) || !quiet())
        r->errors |= BAD_IRQ;
    if ((t->beam & 0x3fe) != r->phase || (t->previous & 0x3fe) != r->phase - 2 ||
        t->edge_hi - t->edge_lo >= 96 || t->offer_lo - t->edge_hi < NZ_OFFER_AGE ||
        t->offer_hi - t->offer_lo >= 64 || t->late >= 48 ||
        t->first_lo - t->offer_hi < NZ_FIRST_AGE || t->first_lo - t->offer_hi >= NZ_FIRST_AGE + 48 ||
        t->last_lo - t->offer_hi < NZ_FIRST_AGE + (t->polls - 1) * t->period ||
        t->last_lo - t->offer_hi >= NZ_FIRST_AGE + (t->polls - 1) * t->period + 48 ||
        t->first_hi - t->first_lo >= t->period || t->last_hi - t->last_lo >= t->period ||
        t->event_hi - t->event_lo >= t->period + 128 ||
        r->vi_control != VI_CONTROL || r->vi_origin != PhysicalAddr(SCAN) ||
        r->vi_h_start != r->h_start || r->vi_v_start != V_WINDOW)
        r->errors |= BAD_PHASE;
    const uint32_t expected = widths && widths->width == 4 ? NO_Z_GUARD_WORD : BG;
    if ((widths || r->observer != NO_Z_DPC) &&
        (t->data_or != expected || t->data_and != expected || t->last_value != expected))
        r->errors |= BAD_RENDER;
    for (unsigned i = 0; i < 3; ++i)
        if (r->before[i] != NO_Z_GUARD_WORD || r->after[i] != NO_Z_GUARD_WORD)
            r->errors |= BAD_RENDER;
    no_z_surface(r, !empty);
    return !(r->errors & BAD_IRQ);
}

static struct count_window no_z_launch(const struct no_z_row *r)
{
    const struct no_z_work *const t = &r->clock;
    return (struct count_window){t->offer_lo - t->edge_hi, t->offer_hi - t->edge_lo};
}

static NO_Z_CODE void no_z_pairs(struct no_z_packet *p)
{
    const struct no_z_row *const first = no_z_row(p, 0, 0);
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned i = 0; i < p->count / VISITS; ++i) {
            struct no_z_row *const r = no_z_row(p, v, i);
            const struct no_z_row *const sham = no_z_row(p, v, i - r->observer * NO_Z_ENDPOINTS);
            if (!overlaps(no_z_launch(r), no_z_launch(sham)))
                r->errors |= BAD_PHASE;
            if (r->observer == NO_Z_MI_ONLY) {
                const unsigned modes = p->magic == NO_Z_PAGES_MAGIC ? NO_Z_PAGE_MODES : NO_Z_MODES;
                struct count_window common = no_z_launch(r);
                for (unsigned o = 1; o < modes; ++o) {
                    const struct count_window w = no_z_launch(no_z_row(p, v, i + o * NO_Z_ENDPOINTS));
                    if (w.lo > common.lo)
                        common.lo = w.lo;
                    if (w.hi < common.hi)
                        common.hi = w.hi;
                }
                if (common.lo > common.hi)
                    r->errors |= BAD_PHASE;
            }
            if (r->color_hash != first->color_hash || r->depth_hash != first->depth_hash ||
                r->command_hash != first->command_hash)
                r->errors |= BAD_PAIR;
            p->errors |= r->errors;
        }
}

static NO_Z_CODE struct count_window no_z_duration(const struct no_z_row *r)
{
    const struct no_z_work *const t = &r->clock;
    return (struct count_window){t->event_lo - t->offer_hi, t->event_hi - t->offer_lo};
}

static NO_Z_CODE void no_z_score(struct no_z_packet *p)
{
    /* Contention bands from both reciprocal scout visits. Combine the
       two beam lines and both endpoints within a gate/cadence stratum,
       allowing one cadence of variation at each measured band edge. */
    static const struct count_window bounds[2][2][NO_Z_MODES - 1] NO_Z_DATA = {
        {{{-388, 1184}, {7695, 10020}, {2690, 4640}, {2690, 4640}},
         {{-1545, 2330}, {3080, 6950}, {0, 3870}, {0, 3870}}},
        {{{-775, 1565}, {9990, 12320}, {4240, 6590}, {4230, 6580}},
         {{-1545, 1565}, {4615, 8500}, {790, 5410}, {770, 4650}}},
    };
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned i = 0; i < p->count / VISITS; ++i) {
            const struct no_z_row *const r = no_z_row(p, v, i);
            if (r->observer == NO_Z_MI_ONLY)
                continue;
            const struct count_window current = no_z_duration(r);
            if (r->observer >= NO_Z_OTHER_NEIGHBOR) {
                /* NZC2 pilot, both gates and endpoints, with one sample
                   period of allowance around the signed envelopes. */
                for (unsigned o = NO_Z_ON_PAGE; o <= NO_Z_PLUS_4M; ++o) {
                    const struct count_window control =
                        no_z_duration(no_z_row(p, v, i - (r->observer - o) * NO_Z_ENDPOINTS));
                    const struct count_window w = o == NO_Z_ON_PAGE ?
                        (struct count_window){375, 3100} : (struct count_window){5350, 8100};
                    accu_timing_overlaps(current.lo - control.hi, current.hi - control.lo, w.lo, w.hi);
                }
                continue;
            }
            const struct count_window sham = no_z_duration(no_z_row(p, v, i - r->observer * NO_Z_ENDPOINTS));
            const struct count_window *const bands = bounds[!!r->h_start][r->period == 768];
            const struct count_window w = bands[r->observer - 1];
            accu_timing_overlaps(current.lo - sham.hi, current.hi - sham.lo, w.lo, w.hi);
            if (r->observer == NO_Z_ON_PAGE) {
                /* A single measured register sham serves all three reads.
                 * For duration D and delay B, the feasible sham lies in
                 * D - B. Intersect those windows within this endpoint,
                 * beam, gate, cadence and visit. Independent pairwise
                 * overlap can otherwise use opposite ends of the sham. */
                struct count_window common = sham;
                for (unsigned o = NO_Z_ON_PAGE; o <= NO_Z_PLUS_4M; ++o) {
                    const unsigned slot = i + (o - NO_Z_ON_PAGE) * NO_Z_ENDPOINTS;
                    const struct count_window d = no_z_duration(no_z_row(p, v, slot));
                    const struct count_window band = bands[o - 1];
                    if (d.lo - band.hi > common.lo)
                        common.lo = d.lo - band.hi;
                    if (d.hi - band.lo < common.hi)
                        common.hi = d.hi - band.lo;
                    if (o == NO_Z_ON_PAGE)
                        continue;
                    /* The common sham cancels. Preserve strict ordering
                     * even at the slower cadence where the bands overlap. */
                    const int32_t min = w.lo - band.hi;
                    accu_timing_overlaps(current.lo - d.hi, current.hi - d.lo,
                                         min > 1 ? min : 1, w.hi - band.lo);
                }
                accu_timing_at_least(common.hi - common.lo, 0);
            }
        }
}

static NO_Z_CODE bool no_z_claim(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return false;
    }
    if (!accu_probe_claim_rdp_video(result))
        return false;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    return true;
}

static NO_Z_CODE void no_z_begin(struct no_z_packet *p, unsigned magic, unsigned arms, unsigned stride)
{
    memset(p, 0, sizeof *p + VISITS * arms * stride);
    *p = (struct no_z_packet){
        .magic = magic, .version = 1, .count = VISITS * arms, .stride = stride,
        .command = PhysicalAddr(COMMANDS), .end = PhysicalAddr(COMMANDS) + NO_Z_WORDS * 4,
        .color = NO_Z_COLOR + 2 * GUARDS, .depth = NO_Z_DEPTH + 2 * GUARDS,
        .scan = PhysicalAddr(SCAN), .texture = FOOTPRINT_TEXELS,
        .sampler = RASTER_CODE, .draws = NO_Z_DRAWS, .mode = NO_Z_MODE,
    };
    narrow_seed();
    for (unsigned i = 1; i < 3; ++i) {
        uint32_t *const guard = (void *)(uintptr_t)(0x80000000u | no_z_guards[i]);
        *guard = NO_Z_GUARD_WORD;
        data_cache_hit_writeback_invalidate(guard, sizeof *guard);
    }
    no_z_commands();
}

static NO_Z_CODE void no_z_capture(struct accu_result *result, struct no_z_packet *p)
{
    const unsigned bytes = sizeof *p + p->count * p->stride;
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p, bytes);
    accu_exact(result, p->errors, 0);
}

static NO_Z_CODE void raster_no_z_contention(struct accu_result *result, bool pages)
{
    if (!no_z_claim(result))
        return;
    struct no_z_packet *const p = &no_z_report;
    const unsigned arms = pages ? NO_Z_PAGE_ARMS : NO_Z_ARMS;
    const unsigned per_beam = pages ? NO_Z_PAGE_PER_BEAM : NO_Z_PER_BEAM;
    const unsigned modes = pages ? NO_Z_PAGE_MODES : NO_Z_MODES;
    const unsigned stride = pages ? sizeof(struct no_z_page_row) : sizeof(struct no_z_row);
    no_z_begin(p, pages ? NO_Z_PAGES_MAGIC : NO_Z_MAGIC, arms, stride);
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned i = 0; i < arms; ++i) {
            const unsigned index = v ? arms - 1 - i : i;
            struct no_z_row *const r = no_z_row(p, v, index);
            *r = (struct no_z_row){
                .sequence = v * arms + i + 1, .visit = v,
                .phase = !pages && index / (2 * per_beam) ? 426 : 194,
                .h_start = index / per_beam & 1 ? H_OPEN : 0,
                .period = !pages && (index / (NO_Z_ENDPOINTS * modes) & 1) ? 768 : 384,
                .observer = index / NO_Z_ENDPOINTS % modes,
                .endpoint = index % NO_Z_ENDPOINTS,
            };
            const bool done = no_z_trial(p, r, i % per_beam == 0);
            ++p->completed;
            p->errors |= r->errors;
            if (!done)
                goto finish;
        }
    no_z_pairs(p);
finish:
    no_z_capture(result, p);
    if (!p->errors)
        no_z_score(p);
}

static NO_Z_CODE void no_z_width_pairs(struct no_z_packet *p)
{
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned i = 0; i < NZW_ARMS; ++i) {
            struct no_z_row *const sham = no_z_row(p, v, i);
            if (sham->observer)
                continue;
            const unsigned step = sham->endpoint == NO_Z_EMPTY ? 1 : NO_Z_ENDPOINTS;
            struct count_window common = no_z_launch(sham);
            for (unsigned stimulus = 1; stimulus < NZW_STIMULI; ++stimulus) {
                struct no_z_row *const r = no_z_row(p, v, i + stimulus * step);
                const struct count_window launch = no_z_launch(r);
                if (launch.lo > common.lo)
                    common.lo = launch.lo;
                if (launch.hi < common.hi)
                    common.hi = launch.hi;
                if (r->color_hash != sham->color_hash || r->depth_hash != sham->depth_hash ||
                    r->command_hash != sham->command_hash)
                    r->errors |= BAD_PAIR;
                p->errors |= r->errors;
            }
            if (common.lo > common.hi) {
                sham->errors |= BAD_PHASE;
                p->errors |= sham->errors;
            }
        }
}

static NO_Z_CODE void no_z_width_score(struct no_z_packet *p)
{
    /* Reciprocal NTSC scout envelopes, expanded by one 384-Count
       sampling period. Keep the beam gates and placements separate. */
    static const struct count_window load_minus_sham[2][3] NO_Z_DATA = {
        {{8073, 10400}, {9991, 11940}, {3073, 4642}},
        {{9995, 12323}, {11144, 13090}, {4238, 6586}},
    };
    static const struct count_window word_minus_half[2][3] NO_Z_DATA = {
        {{-1163, 1162}, {-1167, 1161}, {-784, 779}},
        {{-1541, 1160}, {-1162, 1164}, {-1195, 1179}},
    };
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned i = 0; i < NZW_ARMS; ++i) {
            const struct no_z_row *const r = no_z_row(p, v, i);
            if (!r->observer || r->endpoint == NO_Z_EMPTY)
                continue;
            const unsigned gate = !!r->h_start;
            const unsigned region = (r->observer - 1) / 2;
            const struct count_window duration = no_z_duration(r);
            const struct count_window sham = no_z_duration(no_z_row(p, v, i - r->observer * NO_Z_ENDPOINTS));
            const struct count_window load = load_minus_sham[gate][region];
            accu_timing_overlaps(duration.lo - sham.hi, duration.hi - sham.lo, load.lo, load.hi);
            if (!(r->observer & 1)) {
                const struct count_window half = no_z_duration(no_z_row(p, v, i - NO_Z_ENDPOINTS));
                const struct count_window width = word_minus_half[gate][region];
                accu_timing_overlaps(duration.lo - half.hi, duration.hi - half.lo, width.lo, width.hi);
            }
        }
}

static NO_Z_CODE void raster_no_z_width(struct accu_result *result)
{
    if (!no_z_claim(result))
        return;
    struct no_z_packet *const p = &no_z_report;
    no_z_begin(p, NO_Z_WIDTH_MAGIC, NZW_ARMS, sizeof(struct no_z_width_row));
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned i = 0; i < NZW_ARMS; ++i) {
            const unsigned index = v ? NZW_ARMS - 1 - i : i;
            const unsigned slot = index % NZW_PER_BEAM;
            const bool empty = slot >= NZW_ACTIVE_ARMS;
            struct no_z_row *const r = no_z_row(p, v, index);
            *r = (struct no_z_row){
                .sequence = v * NZW_ARMS + i + 1, .visit = v, .phase = 194, .period = 384,
                .h_start = index >= NZW_PER_BEAM ? H_OPEN : 0,
                .observer = empty ? slot - NZW_ACTIVE_ARMS : slot / NO_Z_ENDPOINTS,
                .endpoint = empty ? NO_Z_EMPTY : slot % NO_Z_ENDPOINTS,
            };
            const bool done = no_z_trial(p, r, i % NZW_PER_BEAM == 0);
            ++p->completed;
            p->errors |= r->errors;
            if (!done)
                goto finish_width;
        }
    no_z_width_pairs(p);
finish_width:
    no_z_capture(result, p);
    if (!p->errors)
        no_z_width_score(p);
}
