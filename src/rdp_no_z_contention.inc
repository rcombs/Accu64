#include "rdp_no_z_contention_layout.h"

#define NO_Z_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.57.no_z_contention")))
#define NO_Z_DATA __attribute__((section(".rodata.accu64.after_scopes.final.57.no_z_contention")))

enum {
    NO_Z_MAGIC = 0x4e5a4331, /* NZC1 */
    NO_Z_COLOR = 0x3c8000, NO_Z_DEPTH = 0x4c0000,
    NO_Z_DRAW_X = 16, NO_Z_DRAW_Y = 12, NO_Z_DRAW_W = 96, NO_Z_DRAW_H = 24,
    NO_Z_GUARD_X = 224, NO_Z_GUARD = NO_Z_COLOR + 2 * (GUARDS + NO_Z_DRAW_Y * WIDTH + NO_Z_GUARD_X),
    NO_Z_NEAR_DELTA = 0x200000, NO_Z_REMOTE_DELTA = 0x400000,
    NO_Z_MODES = 5, NO_Z_ENDPOINTS = 2, NO_Z_PER_BEAM = 2 * NO_Z_MODES * NO_Z_ENDPOINTS,
    NO_Z_ARMS = 4 * NO_Z_PER_BEAM, NO_Z_DRAWS = 96, NO_Z_DRAW_WORDS = 40,
    NO_Z_WORDS = NO_Z_DRAWS * NO_Z_DRAW_WORDS + 2,
    NO_Z_MODE = 0x00552048, NO_Z_GUARD_WORD = BG * 0x10001u,
};
enum { NO_Z_MI_ONLY, NO_Z_DPC, NO_Z_ON_PAGE, NO_Z_PLUS_2M, NO_Z_PLUS_4M };
enum { NO_Z_CURRENT, NO_Z_IRQ };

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
struct no_z_packet {
    uint32_t magic, version, completed, errors, count, stride, command, end, color, depth;
    uint32_t scan, texture, sampler, draws, mode;
    struct no_z_row rows[VISITS][NO_Z_ARMS];
};
#define no_z_report (*(struct no_z_packet *)ACCU_SCRATCH(probe_packet))
#define no_z_scratch (*(struct no_z_work *)(ACCU_SCRATCH(probe_packet) + NARROW_LIVE_OFFSET))

extern const uint32_t accu_no_z_sham[], accu_no_z_word[], accu_no_z_half[];
static const uint32_t no_z_guards[] NO_Z_DATA = {
    NO_Z_GUARD, NO_Z_GUARD + NO_Z_NEAR_DELTA, NO_Z_GUARD + NO_Z_REMOTE_DELTA,
};

_Static_assert(sizeof(struct no_z_work) == NZ_WORK_BYTES &&
               offsetof(struct no_z_work, previous) == NZ_PREVIOUS &&
               offsetof(struct no_z_work, first_lo) == NZ_FIRST_LO &&
               offsetof(struct no_z_work, event_lo) == NZ_EVENT_LO &&
               offsetof(struct no_z_work, last_value) == NZ_LAST_VALUE &&
               sizeof(struct no_z_row) == 224 && offsetof(struct no_z_packet, rows) == 60 &&
               NZ_CODE_BYTES == ACCU_narrow_offer_code_BYTES &&
               sizeof no_z_report <= NARROW_LIVE_OFFSET &&
               NARROW_LIVE_OFFSET + NZ_WORK_BYTES <= ACCU_probe_packet_BYTES &&
               COMMAND_OFFSET + NO_Z_WORDS * 4 <= ACCU_PROBE_PACKET_OFFSET,
               "NZC1 fixed sampler, live record and command arena");
_Static_assert(NO_Z_COLOR >= ACCU_EXPANSION_FIXTURE_BASE && NO_Z_COLOR + SURFACE_BYTES < 0x400000 &&
               NO_Z_DEPTH + SURFACE_BYTES < FOOTPRINT_TEXELS && NO_Z_DEPTH >= 0x400000 &&
               NO_Z_GUARD + NO_Z_REMOTE_DELTA + 4 < 0x7e0000 &&
               NO_Z_GUARD_X >= NO_Z_DRAW_X + NO_Z_DRAW_W && NO_Z_GUARD % 4 == 0 &&
               NO_Z_GUARD / 2048 == (NO_Z_GUARD - 2 * (NO_Z_GUARD_X - NO_Z_DRAW_X)) / 2048,
               "NZC1 guards are safe, congruent, and outside painted pixels");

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

static NO_Z_CODE void no_z_surface(struct no_z_row *r)
{
    uint16_t *const color = footprint_surface(NO_Z_COLOR + 2 * GUARDS);
    uint16_t *const depth = footprint_surface(NO_Z_DEPTH + 2 * GUARDS);
    data_cache_hit_invalidate(color, SURFACE_BYTES);
    r->color_hash = hash((const uint32_t *)color, SURFACE_BYTES / 4);
    data_cache_hit_invalidate(depth, SURFACE_BYTES);
    r->depth_hash = hash((const uint32_t *)depth, SURFACE_BYTES / 4);
    for (unsigned y = 0; y < HEIGHT; ++y)
        for (unsigned x = 0; x < WIDTH; ++x) {
            const bool wanted = y >= NO_Z_DRAW_Y && y < NO_Z_DRAW_Y + NO_Z_DRAW_H &&
                                x >= NO_Z_DRAW_X && x < NO_Z_DRAW_X + NO_Z_DRAW_W;
            const bool painted = color[GUARDS + y * WIDTH + x] != BG;
            r->touched += painted;
            r->guards += painted != wanted || depth[GUARDS + y * WIDTH + x] != FAR_Z;
        }
    for (unsigned i = 0; i < GUARDS; ++i) {
        const unsigned end = GUARDS + WIDTH * HEIGHT + i;
        r->guards += color[i] != GUARD || color[end] != GUARD || depth[i] != GUARD || depth[end] != GUARD;
    }
    if (r->guards || r->touched != NO_Z_DRAW_W * NO_Z_DRAW_H)
        r->errors |= BAD_RENDER;
}

static NO_Z_CODE void no_z_read_guards(uint32_t values[3])
{
    for (unsigned i = 0; i < 3; ++i)
        values[i] = *(const volatile uint32_t *)(uintptr_t)(0xa0000000u | no_z_guards[i]);
}

static NO_Z_CODE bool no_z_trial(struct no_z_row *r, bool setup_video)
{
    const struct footprint_result primer = {
        .color = NO_Z_COLOR + 2 * GUARDS, .depth = NO_Z_DEPTH + 2 * GUARDS,
        .mode = NO_Z_MODE, .clear = FAR_Z,
    };
    if (!quiet() || (setup_video && !texture_scanout_video(PhysicalAddr(SCAN), r->h_start)) || !footprint_prime(&primer)) {
        r->errors |= BAD_SETUP;
        return false;
    }
    no_z_read_guards(r->before);
    const uint32_t *const code = r->observer == NO_Z_MI_ONLY ? accu_no_z_sham :
                                 r->observer == NO_Z_DPC ? accu_no_z_word : accu_no_z_half;
    accu_install_code(ACCU_SCRATCH(narrow_offer_code), code, NZ_CODE_BYTES);
    const bool irq = r->endpoint == NO_Z_IRQ;
    r->address = r->observer == NO_Z_MI_ONLY ? 0 : r->observer == NO_Z_DPC ? 0x0410000c :
                 no_z_guards[r->observer - NO_Z_ON_PAGE];
    no_z_scratch = (struct no_z_work){
        .from = no_z_report.command, .end = no_z_report.end,
        .phase = r->phase, .period = r->period,
        .argument = r->address ? 0xa0000000u | r->address : BG,
        .endpoint = irq ? 0xa4300008u : 0xa4100008u,
        .match = irq ? MI_DP : no_z_report.end, .mask = irq ? MI_DP : UINT32_MAX,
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
    const bool finished = accu_rdp_wait_dp();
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
    no_z_read_guards(r->after);
    r->command_hash = hash(UncachedAddr(COMMANDS), NO_Z_WORDS);
    if (!finished || !t->event_hi || (t->event_raw & t->mask) != t->match ||
        (t->previous_raw & t->mask) == t->match || !(r->pending & MI_DP) || (r->ack & MI_DP) ||
        r->final_current != t->end || (r->status & (DPC_IDLE_MASK | MTC_TMEM_BUSY)) || !quiet())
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
    if ((r->observer != NO_Z_DPC && (t->data_or != BG || t->data_and != BG || t->last_value != BG)))
        r->errors |= BAD_RENDER;
    for (unsigned i = 0; i < 3; ++i)
        if (r->before[i] != NO_Z_GUARD_WORD || r->after[i] != NO_Z_GUARD_WORD)
            r->errors |= BAD_RENDER;
    no_z_surface(r);
    return !(r->errors & BAD_IRQ);
}

static NO_Z_CODE void no_z_pairs(struct no_z_packet *p)
{
    const struct no_z_row *const first = &p->rows[0][0];
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned i = 0; i < NO_Z_ARMS; ++i) {
            struct no_z_row *const r = &p->rows[v][i];
            const struct no_z_row *const sham = &p->rows[v][i - r->observer * NO_Z_ENDPOINTS];
            const struct no_z_work *const a = &r->clock, *const b = &sham->clock;
            const struct count_window launch = {a->offer_lo - a->edge_hi, a->offer_hi - a->edge_lo};
            const struct count_window control = {b->offer_lo - b->edge_hi, b->offer_hi - b->edge_lo};
            if (!overlaps(launch, control))
                r->errors |= BAD_PHASE;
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

static NO_Z_CODE void no_z_score(const struct no_z_packet *p)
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
        for (unsigned i = 0; i < NO_Z_ARMS; ++i) {
            const struct no_z_row *const r = &p->rows[v][i];
            if (r->observer == NO_Z_MI_ONLY)
                continue;
            const struct count_window current = no_z_duration(r);
            const struct count_window sham = no_z_duration(&p->rows[v][i - r->observer * NO_Z_ENDPOINTS]);
            const struct count_window w = bounds[!!r->h_start][r->period == 768][r->observer - 1];
            accu_timing_overlaps(current.lo - sham.hi, current.hi - sham.lo, w.lo, w.hi);
            if (r->observer >= NO_Z_PLUS_2M) {
                const struct count_window page =
                    no_z_duration(&p->rows[v][i - (r->observer - NO_Z_ON_PAGE) * NO_Z_ENDPOINTS]);
                accu_timing_overlaps(page.lo - current.hi, page.hi - current.lo, 1, 12000);
            }
        }
}

static NO_Z_CODE void raster_no_z_contention(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct no_z_packet *const p = &no_z_report;
    *p = (struct no_z_packet){
        .magic = NO_Z_MAGIC, .version = 1, .count = VISITS * NO_Z_ARMS, .stride = sizeof(struct no_z_row),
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
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned i = 0; i < NO_Z_ARMS; ++i) {
            const unsigned index = v ? NO_Z_ARMS - 1 - i : i;
            struct no_z_row *const r = &p->rows[v][index];
            *r = (struct no_z_row){
                .sequence = v * NO_Z_ARMS + i + 1, .visit = v,
                .phase = index / (2 * NO_Z_PER_BEAM) ? 426 : 194,
                .h_start = index / NO_Z_PER_BEAM & 1 ? H_OPEN : 0,
                .period = index / (NO_Z_ENDPOINTS * NO_Z_MODES) & 1 ? 768 : 384,
                .observer = index / NO_Z_ENDPOINTS % NO_Z_MODES,
                .endpoint = index % NO_Z_ENDPOINTS,
            };
            const bool done = no_z_trial(r, i % NO_Z_PER_BEAM == 0);
            ++p->completed;
            p->errors |= r->errors;
            if (!done)
                goto finish;
        }
    no_z_pairs(p);
finish:
    data_cache_hit_writeback(p, sizeof *p);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p, sizeof *p);
    accu_exact(result, p->errors, 0);
    if (!p->errors)
        no_z_score(p);
}
