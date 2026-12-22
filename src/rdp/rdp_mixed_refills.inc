#include "rdp_mixed_refills_layout.h"

#define MIX_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.144.rdp_mixed_refills")))

enum {
    MIX_MAGIC = 0x4d435231, /* MCR1 */
    MIX_ID = 1534, MIX_SHORT_ID = 1573,
    MIX_RESIDENT = 0, MIX_I_ONLY, MIX_CLEAN_ONLY, MIX_DIRTY_ONLY, MIX_I_CLEAN, MIX_I_DIRTY, MIX_MODES,
    MIX_ARMS = 2 * 2 * 2 * MIX_MODES,
    MIX_MODE_LO = 0x005041c8 | SOM_Z_COMPARE | SOM_Z_WRITE | SOM_ZSOURCE_PRIM,
    MIX_BYTES = PRESS_DRAWS * 42 * 4 + 8,
    MIX_DEPTH = 0x3c8000,
};

struct mix_tag { uint32_t i_before, d_before, i_after, d_after; };

struct mix_sample {
    uint32_t start, end, i, d, i_seed, d_seed, dirty, spacing;
    uint32_t previous, beam, edge_lo, edge_hi, offer_lo, offer_hi;
    uint32_t ack_before, open, close, steps, sum;
    struct fill_cut before, after;
    uint32_t saved_lo, saved_hi, ack_mask, age, padding;
    struct mix_tag tags[MIX_ITERATIONS];
};

struct mix_row {
    uint32_t visit, mode, spacing, draw, visible, errors, command_hash, bytes;
    uint32_t color_hash, depth_hash, pixels, depth_pixels, guards, data_hash;
    uint32_t ri_before, ri_after, sp_before, sp_after;
    uint32_t final_count, dpc_start, dpc_end, dpc_current, dpc_status, pending, ack;
    uint32_t vi_control, vi_origin, vi_width, h_start, v_start, x_scale, y_scale;
    struct mix_sample sample;
};

struct mix_header {
    uint32_t magic, version, completed, errors, count, stride, iterations, phase, launch, age;
    uint32_t list, color, depth, texture, scan, cpu_i, cpu_d, i_alias, d_alias;
    uint32_t sampler, live, load_pc, call_pc, short_gap, long_gap, scan_hash, mode;
};

struct mix_packet {
    struct mix_header header;
    struct mix_row rows[VISITS * MIX_ARMS];
};

extern const uint32_t accu_rdp_mixed_refills_image[], accu_rdp_mixed_refills_image_end[];
extern const uint32_t accu_rdp_mixed_refills_target[];
extern const uint32_t accu_rdp_mixed_refills_lw[], accu_rdp_mixed_refills_call[];

#define mix_live (*(struct mix_sample *)ACCU_SCRATCH(isolated_fill_live))
#define mix_report (*(struct mix_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof(struct mix_tag) == MIX_TAG_BYTES && sizeof(struct mix_sample) == MIX_LIVE_BYTES &&
    offsetof(struct mix_sample, previous) == MIX_EDGE && offsetof(struct mix_sample, offer_lo) == MIX_OFFER &&
    offsetof(struct mix_sample, before) == MIX_BEFORE && offsetof(struct mix_sample, after) == MIX_AFTER &&
    offsetof(struct mix_sample, saved_lo) == MIX_SAVED_LO && offsetof(struct mix_sample, ack_mask) == MIX_ACK_MASK &&
    offsetof(struct mix_sample, age) == MIX_AGE &&
    offsetof(struct mix_sample, tags) == MIX_TAGS &&
    sizeof(struct mix_row) == 1328 && offsetof(struct mix_packet, rows) == 108 &&
    MIX_LIVE_BYTES <= IF_LIVE_BYTES && sizeof mix_report + 64 <= ACCU_probe_packet_BYTES,
    "MCR1 fixed sampler and packet layout");
_Static_assert(PRESS_CPU + PRESS_I_ALIAS + MIX_ITERATIONS * 32 <= PRESS_CPU + PRESS_D_LINE + PRESS_D_ALIAS &&
    PRESS_CPU + PRESS_D_LINE + MIX_ITERATIONS * 16 < PRESS_CPU + PRESS_I_ALIAS &&
    ((ACCU_SCRATCH_BASE + PRESS_CODE_OFFSET) & 0x3fff) >= MIX_ITERATIONS * 32 &&
    ((ACCU_SCRATCH_BASE + IF_LIVE_OFFSET) & 0x1fff) + MIX_LIVE_BYTES <= (PRESS_D_LINE & 0x1fff) &&
    MIX_DEPTH - 32 >= ACCU_EXPANSION_FIXTURE_BASE && MIX_DEPTH + PRESS_PIXELS * 2 + 32 < 0x400000 &&
    PRESS_COLOR >= 0x400000 && PRESS_COMMAND + MIX_BYTES < PRESS_PRIMER, "MCR1 disjoint instructions, data, live records and list");

static MIX_CODE void mix_check_cpu(struct mix_row *r)
{
    const struct mix_sample *const s = &r->sample;
    const uint32_t sum = PRESS_DATA * (uint32_t)MIX_ITERATIONS + MIX_ITERATIONS * (MIX_ITERATIONS - 1) / 2;
    if (s->steps != MIX_ITERATIONS || s->sum != sum)
        r->errors |= BAD_DMA;

    uint32_t data_hash = 2166136261u;
    const uint32_t d = PRESS_CPU + PRESS_D_LINE;
    for (unsigned i = 0; i < MIX_ITERATIONS; ++i) {
        const struct mix_tag *const tag = &s->tags[i];
        const uint32_t i_pre = ((s->i_seed + i * 32) & 0x1fffffffu) >> 4;
        const uint32_t d_pre = ((s->d_seed + i * 16) & 0x1fffffffu) >> 4;
        const uint32_t i_post = (PRESS_CPU + i * 32) >> 4;
        const uint32_t d_post = (d + i * 16) >> 4;
        if ((tag->i_before & 0xffffffc0u) != ((i_pre & 0xffffff00u) | 0x80) ||
            (tag->d_before & 0xffffffc0u) != ((d_pre & 0xffffff00u) | 0xc0) ||
            (tag->i_after & 0xffffffc0u) != ((i_post & 0xffffff00u) | 0x80) ||
            (tag->d_after & 0xffffffc0u) != ((d_post & 0xffffff00u) | 0xc0))
            r->errors |= FILL_BAD_TAG;

        const volatile uint32_t *const demand = UncachedAddr(pressure_ram(d + i * 16));
        const volatile uint32_t *const victim = UncachedAddr(pressure_ram(d + PRESS_D_ALIAS + i * 16));
        if (demand[0] != PRESS_DATA + i || demand[1] != PRESS_BACKING ||
            victim[0] != ~PRESS_DATA - i || victim[1] != (s->dirty ? IF_MARK : PRESS_BACKING) ||
            demand[2] != PRESS_D_GUARD_0 || demand[3] != PRESS_D_GUARD_1 ||
            victim[2] != PRESS_D_GUARD_0 || victim[3] != PRESS_D_GUARD_1)
            r->errors |= FILL_BAD_BACKING;
        data_hash = (data_hash ^ demand[0]) * 16777619u;
        data_hash = (data_hash ^ victim[1]) * 16777619u;
    }
    r->data_hash = data_hash;
}

static MIX_CODE void mix_check_window(struct mix_row *r)
{
    const struct mix_sample *const s = &r->sample;
    const struct fill_cut *const before = &s->before, *const after = &s->after;
    const uint32_t gate = s->offer_hi + s->age, duration = s->close - s->open;
    if ((s->previous & 0x3fe) != PRESS_BEAM - 2 || (s->beam & 0x3fe) != PRESS_BEAM ||
        s->edge_hi - s->edge_lo >= 128 || s->offer_lo - s->edge_hi < PRESS_LAUNCH ||
        s->offer_lo - s->edge_hi >= PRESS_LAUNCH + 32 || s->offer_hi - s->offer_lo >= 64 ||
        before->gate != gate - 384 || before->current_lo - before->gate >= 32 ||
        s->open - gate >= 32 || !duration || duration >= 8192 ||
        after->gate != s->close || after->current_lo - s->close >= 128)
        r->errors |= BAD_PHASE;

    if (before->mi & MI_DP || after->mi & MI_DP || !!(s->ack_before & MI_DP) == r->draw)
        r->errors |= BAD_IRQ;
    if (r->draw) {
        if (before->current <= s->start || before->current > after->current ||
            after->current >= s->end || !(before->status & DPC_IDLE_MASK) || !(after->status & DPC_IDLE_MASK))
            r->errors |= BAD_ACCEPTANCE;
    } else if (before->current != s->end || after->current != s->end ||
               (before->status | after->status) & DPC_IDLE_MASK) {
        r->errors |= BAD_ACCEPTANCE;
    }

    if ((before->current | after->current) & 7 ||
        before->current_hi - before->current_lo >= 128 || after->current_hi - after->current_lo >= 128 ||
        before->mi_hi - before->mi_lo >= 128 || after->mi_hi - after->mi_lo >= 128)
        r->errors |= BAD_DMA;
}

static MIX_CODE bool mix_wait_dp(void)
{
    const uint32_t start = TICKS_READ();
    uint32_t elapsed;
    do {
        if (*mi & MI_DP)
            return true;
        const uint32_t next = TICKS_READ() + IF_POLL_STEP;
        do {
            elapsed = TICKS_READ() - next;
        } while ((int32_t)elapsed < 0);
    } while (TICKS_READ() - start < PRESS_LIMIT);
    return false;
}

static inline __attribute__((always_inline)) void mix_trial_at(struct mix_row *r, uint32_t color, bool z, bool short_run)
{
    const unsigned horizontal = r->visible ? H_OPEN : 0;
    const uint32_t mode = z ? MIX_MODE_LO : MIX_MODE_LO & ~(SOM_Z_COMPARE | SOM_Z_WRITE);
    if (!raster_devices_idle() || (!short_run && !texture_scanout_config(PRESS_SCAN, horizontal)) ||
        !pressure_prime_surfaces(mode, color, MIX_DEPTH, short_run)) {
        r->errors |= BAD_SETUP;
        return;
    }

    struct pressure_row surface = {.shape = r->draw ? PRESS_WIDE : PRESS_NOP};
    pressure_list_depth(&surface, true);
    r->command_hash = surface.command_hash;
    r->bytes = surface.command_bytes;
    if (r->bytes != MIX_BYTES) {
        r->errors |= BAD_SETUP;
        return;
    }
    const uint32_t i = (uintptr_t)pressure_ram(PRESS_CPU);

    const uint32_t d = i + PRESS_D_LINE;
    const bool i_miss = r->mode == MIX_I_ONLY || r->mode >= MIX_I_CLEAN;
    const bool d_miss = r->mode >= MIX_CLEAN_ONLY;
    const bool dirty = r->mode == MIX_DIRTY_ONLY || r->mode == MIX_I_DIRTY;
    fill_seed_targets(PRESS_CPU, MIX_ITERATIONS, accu_rdp_mixed_refills_target);
    mix_live = (struct mix_sample){
        .start = PRESS_COMMAND, .end = PRESS_COMMAND + r->bytes,
        .i = i, .d = d, .i_seed = i + (i_miss ? PRESS_I_ALIAS : 0),
        .d_seed = d + (d_miss ? PRESS_D_ALIAS : 0), .dirty = dirty, .spacing = r->spacing,
        .ack_mask = r->draw ? 0 : 0x800,
        .age = short_run ? MIX_COMPACT_WORK_AGE : MIX_WORK_AGE,
    };
    r->ri_before = *(const volatile uint32_t *)FOOTPRINT_RI;
    r->sp_before = *sp;
    ((void (*)(struct mix_sample *))(uintptr_t)ACCU_SCRATCH(cache_pressure_code))(&mix_live);
    r->sample = mix_live;
    mix_check_window(r);

    if (r->draw && !mix_wait_dp())
        r->errors |= BAD_IRQ;
    r->final_count = TICKS_READ();
    r->dpc_start = dp[0];
    r->dpc_end = dp[1];
    r->dpc_current = dp[2];
    r->dpc_status = dp[3];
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
    r->x_scale = vi[12];
    r->y_scale = vi[13];

    if (r->dpc_start != PRESS_COMMAND || r->dpc_end != PRESS_COMMAND + r->bytes ||
        r->dpc_current != r->dpc_end || r->dpc_status & DPC_IDLE_MASK ||
        !!(r->pending & MI_DP) != r->draw || (r->pending | r->ack) & 1 || r->ack & MI_DP ||
        !(r->sp_before & r->sp_after & 1) || !(r->ri_before & r->ri_after & 0x20000) || !raster_devices_idle() ||
        r->vi_control != VI_CONTROL || r->vi_origin != PRESS_SCAN || r->vi_width != PRESS_WIDTH ||
        r->h_start != horizontal || r->v_start != V_WINDOW || r->x_scale != 512 || r->y_scale != 1024)
        r->errors |= BAD_ORDER;
    mix_check_cpu(r);
    if (short_run) {
        surface.color_hash = pressure_sample_surface(color, BG, r->draw, &surface.color_touched, &surface.guards);
        surface.depth_hash = pressure_sample_surface(MIX_DEPTH, FAR_Z, r->draw && z,
                                                     &surface.depth_touched, &surface.guards);
    } else {
        pressure_measure_surfaces(&surface, color, MIX_DEPTH);
    }
    r->color_hash = surface.color_hash;
    r->depth_hash = surface.depth_hash;
    r->pixels = surface.color_touched;
    r->depth_pixels = surface.depth_touched;
    r->guards = surface.guards;

    const unsigned pixels = r->draw ? (short_run ? PRESS_SAMPLED_DRAW : 96 * 224) : 0;
    if (r->guards || r->pixels != pixels || r->depth_pixels != (z ? pixels : 0))
        r->errors |= BAD_RENDER;
}

static MIX_CODE void mix_trial(struct mix_row *r)
{
    mix_trial_at(r, PRESS_COLOR, true, false);
}

static inline __attribute__((always_inline)) struct mix_header mix_header(unsigned magic, unsigned count, unsigned stride)
{
    const uintptr_t code = (uintptr_t)ACCU_SCRATCH(cache_pressure_code);
    return (struct mix_header){
        .magic = magic, .version = 1, .count = count, .stride = stride,
        .iterations = MIX_ITERATIONS, .phase = PRESS_BEAM, .launch = PRESS_LAUNCH, .age = MIX_WORK_AGE,
        .list = PRESS_COMMAND, .color = PRESS_COLOR, .depth = MIX_DEPTH, .texture = PRESS_TEXTURE, .scan = PRESS_SCAN,
        .cpu_i = PRESS_CPU, .cpu_d = PRESS_CPU + PRESS_D_LINE, .i_alias = PRESS_I_ALIAS, .d_alias = PRESS_D_ALIAS,
        .sampler = code, .live = (uintptr_t)&mix_live,
        .load_pc = code + 4 * (accu_rdp_mixed_refills_lw - accu_rdp_mixed_refills_image),
        .call_pc = code + 4 * (accu_rdp_mixed_refills_call - accu_rdp_mixed_refills_image),
        .short_gap = MIX_SPACING_SHORT, .long_gap = MIX_SPACING_LONG, .mode = MIX_MODE_LO,
    };
}

static MIX_CODE uint32_t mix_scan_hash(bool compact)
{
    uint32_t *const scan = pressure_ram(PRESS_SCAN);
    if (compact) {
        /* VI only reads the scan plane. Refill clean lines from RDRAM to
         * check the same full plane without one uncached read per word. */
        data_cache_hit_invalidate(scan, PRESS_PIXELS * 2);
        return raster_hash(scan, PRESS_PIXELS / 2);
    }
    return raster_hash(UncachedAddr(scan), PRESS_PIXELS / 2);
}

static inline __attribute__((always_inline)) bool mix_prepare(struct mix_header *p, bool compact)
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
    p->scan_hash = mix_scan_hash(compact);
    const unsigned image_bytes = 4 * (accu_rdp_mixed_refills_image_end - accu_rdp_mixed_refills_image);
    if (!image_bytes || image_bytes > MIX_CODE_BYTES)
        return false;
    accu_install_code(ACCU_SCRATCH(cache_pressure_code), accu_rdp_mixed_refills_image, image_bytes);
    return true;
}

static const uint8_t mix_short_modes[] = {MIX_RESIDENT, MIX_I_DIRTY};
enum { MIX_SHORT_MODES = sizeof mix_short_modes / sizeof *mix_short_modes };

/* Mix the CPU misses into a running graphics workload. An isolated refill would
 * omit contention with command and pixel traffic. */
static MIX_CODE void mix_trial_short(struct mix_row *r)
{
    /* All selected arms use the same settled scanout geometry. */
    mix_trial_at(r, PRESS_COLOR, true, true);
}

static MIX_CODE void mix_score_short(struct accu_result *result)
{
    static const int8_t signs[MIX_SHORT_MODES] = {-1, 1};
    int32_t interaction[2] = {0};
    int32_t offer_lo = 0, offer_hi = INT32_MAX, open_lo = 0, open_hi = INT32_MAX;
    uint32_t beam = mix_report.rows[0].sample.before.beam & 0x3fe;
    for (unsigned i = 0; i < 2 * MIX_SHORT_MODES; ++i) {
        const struct mix_sample *const s = &mix_report.rows[i].sample;
        if ((s->before.beam & 0x3fe) != beam)
            mix_report.header.errors |= BAD_PHASE;

        const int32_t end_lo = s->offer_lo - s->edge_hi, end_hi = s->offer_hi - s->edge_lo;
        const int32_t body_lo = s->open - s->edge_hi, body_hi = s->open - s->edge_lo;
        if (end_lo > offer_lo)
            offer_lo = end_lo;
        if (end_hi < offer_hi)
            offer_hi = end_hi;
        if (body_lo > open_lo)
            open_lo = body_lo;
        if (body_hi < open_hi)
            open_hi = body_hi;
        interaction[i / MIX_SHORT_MODES] += (int32_t)(s->close - s->open) * signs[i % MIX_SHORT_MODES];
    }

    if (offer_lo > offer_hi || open_lo > open_hi)
        mix_report.header.errors |= BAD_PHASE;
    accu_exact(result, mix_report.header.errors, 0);
    /* The compact opening uses the earlier raster service window found
     * by sweeping the work age with the same four guarded arms. */
    if (!mix_report.header.errors)
        accu_timing_check(result, interaction[1] - interaction[0], 790, 1050);
}

static MIX_CODE void raster_mixed_refills_run(struct accu_result *result, bool short_run)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, short_run ? ACCU_SKIP_TV_REGION : ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    const uint32_t status = C0_STATUS();

    C0_WRITE_STATUS(status & ~1u);

    struct mix_header *const p = &mix_report.header;
    const unsigned arms = short_run ? 2 * MIX_SHORT_MODES : MIX_ARMS;
    const unsigned visits = short_run ? 1 : VISITS;
    if (!short_run)
        memset(&mix_report, 0, sizeof mix_report);
    *p = mix_header(MIX_MAGIC, visits * arms, sizeof(struct mix_row));
    if (short_run) {
        p->version = 4;
        p->age = MIX_COMPACT_WORK_AGE;
    }

    if (!mix_prepare(p, short_run) || (short_run && !texture_scanout_config(PRESS_SCAN, H_OPEN))) {
        p->errors = BAD_SETUP;
        goto done;
    }
    if (short_run)
        pressure_prepare_surfaces(PRESS_COLOR, MIX_DEPTH);
    uint32_t witness[2][3] = {{0}};
    for (unsigned visit = 0; visit < visits; ++visit)
        for (unsigned ordinal = 0; ordinal < arms; ++ordinal) {
            const unsigned arm = visit ? arms - 1 - ordinal : ordinal;
            struct mix_row *const r = &mix_report.rows[p->completed++];
            if (short_run) {
                *r = (struct mix_row){.mode = mix_short_modes[arm % MIX_SHORT_MODES],
                                      .draw = arm / MIX_SHORT_MODES, .visible = 1};
                mix_trial_short(r);
            } else {
                *r = (struct mix_row){
                    .visit = visit, .mode = arm % MIX_MODES, .spacing = arm / MIX_MODES % 2,
                    .draw = arm / (2 * MIX_MODES) % 2, .visible = arm / (4 * MIX_MODES),
                };
                mix_trial(r);
            }
            if (!r->errors) {
                uint32_t *const first = witness[r->draw];
                if (!first[0]) {
                    first[0] = r->command_hash;
                    first[1] = r->color_hash;
                    first[2] = r->depth_hash;
                } else if (first[0] != r->command_hash || first[1] != r->color_hash || first[2] != r->depth_hash) {
                    r->errors |= BAD_PAIR;
                }
            }
            p->errors |= r->errors;
            if (r->errors & (BAD_SETUP | BAD_ORDER))
                goto done;
        }
done:
    if (mix_scan_hash(short_run) != p->scan_hash)
        p->errors |= BAD_RENDER;

    C0_WRITE_STATUS(status);
    accu_exact(result, p->errors, 0);
    if (!p->errors) {
        accu_exact(result, p->completed, p->count);
        if (short_run && p->completed == p->count)
            mix_score_short(result);
    }
    accu_probe_capture(short_run ? MIX_SHORT_ID : MIX_ID, &mix_report,
                       offsetof(struct mix_packet, rows) + p->completed * sizeof(struct mix_row));
}

static MIX_CODE void raster_mixed_refills(struct accu_result *result) { raster_mixed_refills_run(result, false); }
static MIX_CODE void raster_mixed_refills_short(struct accu_result *result) { raster_mixed_refills_run(result, true); }

#include "rdp_mixed_refill_depth.inc"

ACCU_TEST_TABLE(accu_rdp_mixed_refill_tests) = {
    ACCU_EXPANSION_TEST(MIX_SHORT_ID, "rdp.mixed-dirty-refill (Count)", raster_mixed_refills_short,
                        .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    ACCU_ON_DEMAND(MIX_ID, "rdp.mixed-cpu-refills", raster_mixed_refills,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    ACCU_ON_DEMAND(MIX_DEPTH_ID, "rdp.mixed-refill-depth-placement", raster_mixed_refill_depth,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI),
    {0},
};

#undef MIX_CODE
