#include "rdp_loadblock_live_beam_layout.h"

#define LB_BEAM_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.54.loadblock_live")))
#define LB_BEAM_DATA __attribute__((section(".rodata.accu64.after_scopes.final.54.loadblock_live")))

enum {
    LB_BEAM_MAGIC = 0x4c424c31, /* LBL1 */
    LB_BEAM_TMEM_BYTES = 4096, LB_BEAM_SHAPES = 2,
    LB_BEAM_PER_VIDEO = LB_BEAM_SHAPES * 2 * LB_OBSERVERS,
    LB_BEAM_ARMS = LB_BEAM_PER_VIDEO * 2,
};

struct load_beam_marks {
    uint32_t early_lo, early_hi, early_mi, read_lo, read_hi, read_value, late_mi;
};

struct load_beam_live {
    struct right_live right;
    struct load_beam_marks beam;
};

struct load_beam_row {
    struct load_clock_row load;
    struct load_beam_marks beam;
};

struct load_beam_packet {
    uint32_t magic, version, completed, errors, count, stride, command, scan, primer_texture, sampler;
    uint32_t phase, age, step, cut1, cut2, words, scan_hash, early_line;
    struct load_beam_row runs[VISITS][LB_BEAM_ARMS];
};

#define load_beam_report (*(struct load_beam_packet *)ACCU_SCRATCH(probe_packet))
#define load_beam_scratch (*(struct load_beam_live *)(ACCU_SCRATCH(probe_packet) + NARROW_LIVE_OFFSET))

extern const uint32_t accu_loadblock_live_poll[], accu_loadblock_live_cut_1_read[], accu_loadblock_live_cut_2_read[];

_Static_assert(offsetof(struct load_beam_live, beam.early_lo) == LB_BEAM_EARLY_LO &&
               offsetof(struct load_beam_live, beam.read_value) == LB_BEAM_READ_VALUE &&
               offsetof(struct load_beam_live, beam.late_mi) == LB_BEAM_LATE_MI &&
               offsetof(struct load_beam_packet, runs) == 72 && sizeof(struct load_beam_row) == 336 &&
               sizeof load_beam_report <= NARROW_LIVE_OFFSET &&
               NARROW_LIVE_OFFSET + sizeof load_beam_scratch <= ACCU_probe_packet_BYTES &&
               LB_BEAM_CODE_BYTES == ACCU_narrow_offer_code_BYTES &&
               FOOTPRINT_TEXELS + LB_BEAM_TMEM_BYTES == FOOTPRINT_COLOR,
               "LBL1 shares the qualified LoadBlock scratch layout");

static LB_BEAM_CODE bool load_beam_install(bool status)
{
    uint32_t image[LB_BEAM_CODE_BYTES / 4];
    const uint32_t *const slots[] = {accu_loadblock_live_cut_1_read, accu_loadblock_live_cut_2_read};
    const uint32_t loads[] = {0x8e6a0008, 0x8e6d0008};
    memcpy(image, accu_loadblock_live_poll, sizeof image);
    for (unsigned i = 0; i < 2; ++i) {
        const size_t word = slots[i] - accu_loadblock_live_poll;
        if (word >= sizeof image / sizeof *image || image[word] != loads[i])
            return false;
        if (status)
            image[word] += 4;
    }
    accu_install_code(ACCU_SCRATCH(narrow_offer_code), image, sizeof image);
    return true;
}

static LB_BEAM_CODE void load_beam_check_phase(struct load_beam_row *row)
{
    struct footprint_result *const r = &row->load.sample.run;
    const struct raster_sample *const s = &r->sample.endpoints;
    const struct load_beam_marks *const b = &row->beam;
    if ((b->read_value & 0x3fe) != LB_BEAM_EARLY_LINE ||
        !(b->early_mi & b->late_mi & 8) || ((b->early_mi | b->late_mi) & MI_DP) ||
        b->early_hi - b->early_lo >= 128 || b->read_hi - b->read_lo >= 128 ||
        b->read_lo - b->early_hi >= 128 || s->edge_hi - s->edge_lo >= 128 ||
        s->edge_lo - b->read_hi < 100000 || s->edge_hi - b->read_lo >= 350000 ||
        s->offer_lo - s->edge_hi < RASTER_AGE || s->offer_lo - s->edge_hi >= RASTER_AGE + 64 ||
        s->offer_hi - s->offer_lo >= 64 || !s->polls) {
        r->errors |= BAD_PHASE;
        if (!s->offer_hi)
            r->errors |= BAD_SETUP;
    }

}

static LB_BEAM_CODE void load_beam_observe(struct load_beam_row *row)
{
    struct composition_result *const data = &row->load.sample;
    struct footprint_result *const r = &data->run;
    const unsigned observer = data->observer == LB_EARLY_CURRENT ? RIGHT_EDGE_EARLY : data->observer;
    const uint32_t vi_intr = vi[3];
    r->ri_before = *(const volatile uint32_t *)FOOTPRINT_RI;
    load_beam_scratch = (struct load_beam_live){.right = {r->sample, observer}};
    ((void (*)(struct load_beam_live *))(uintptr_t)RASTER_CODE)(&load_beam_scratch);
    r->sample = load_beam_scratch.right.sample;
    row->beam = load_beam_scratch.beam;
    vi[3] = vi_intr;
    vi[4] = 0;
    fence();

    load_beam_check_phase(row);
    const struct raster_sample *const s = &r->sample.endpoints;

    if (observer == RIGHT_EDGE_EARLY) {
        for (unsigned i = 0; i < 2; ++i) {
            const struct footprint_cut *const cut = &r->sample.cuts[i];
            const unsigned age = i ? RIGHT_EDGE_CUT_2 : RIGHT_EDGE_CUT_1;
            if (cut->lo - s->offer_hi < age || cut->lo - s->offer_hi >= age + 32 ||
                cut->hi - cut->lo >= RIGHT_EDGE_STEP)
                r->errors |= BAD_PHASE;
            if (data->observer == LB_EARLY_CURRENT &&
                (cut->current < s->start || cut->current > s->end || cut->current & 7 ||
                 (i && cut->current < r->sample.cuts[0].current)))
                r->errors |= BAD_DMA;
        }
    } else if (observer == RIGHT_EDGE_CURRENT) {
        if (!s->cursor_hi || s->current != s->end || s->cursor_hi - s->offer_hi >= RIGHT_EDGE_LIMIT ||
            (s->last_active && (s->last_active < s->start || s->last_active >= s->end || s->last_active & 7)))
            r->errors |= BAD_DMA;
    } else if (!s->irq_hi || !(s->mi & MI_DP) || s->irq_hi - s->offer_hi >= RIGHT_EDGE_LIMIT) {
        r->errors |= BAD_IRQ;
    }
}

static LB_BEAM_CODE bool load_beam_seed_tmem(void)
{
    /* One 64 x 32 RGBA16 LoadTile fills all 4 KiB, including the
       part of TMEM that the original narrow primer does not write. */
    static const uint32_t commands[] LB_BEAM_DATA = {
        0xe7000000, 0,
        0xef000000, 0,
        0xfd10003f, FOOTPRINT_TEXELS,
        0xf5102000, 0x07000000,
        0xe6000000, 0,
        0xf4000000, 0x070fc07c,
        0xe9000000, 0,
    };
    memcpy(PRIMER, commands, sizeof commands);
    data_cache_hit_writeback(PRIMER, sizeof commands);
    fence();
    const uint32_t start = PhysicalAddr(PRIMER);
    dp[0] = start;
    dp[1] = start + sizeof commands;
    fence();
    const bool complete = accu_rdp_wait_dp();
    *mi_mode = 0x800;
    fence();
    return complete && !(*mi & MI_DP) && dp[2] == start + sizeof commands &&
           !(dp[3] & (DPC_IDLE_MASK | MTC_TMEM_BUSY));
}

static LB_BEAM_CODE bool load_beam_finish_devices(struct load_beam_row *row)
{
    struct composition_result *const data = &row->load.sample;
    struct footprint_result *const r = &data->run;
    const uint32_t origin = PhysicalAddr(SCAN);
    composition_finish(data, origin, LB_WORDS);
    if (vi[2] != 320 || vi[12] != 512 || vi[13] != 1024)
        r->errors |= BAD_PHASE;
    return !(r->errors & (BAD_DMA | BAD_IRQ | BAD_SETUP));
}

static LB_BEAM_CODE void load_beam_check_source(struct load_beam_row *row)
{
    struct footprint_result *const r = &row->load.sample.run;
    const volatile uint32_t *const source = (void *)(uintptr_t)(0xa0000000u | row->load.shape.source);
    const unsigned words = row->load.shape.bytes / 4;
    row->load.source_guard = (source[-2] ^ LB_SOURCE_GUARD) | (source[-1] ^ LB_SOURCE_GUARD) |
                             (source[words] ^ LB_SOURCE_GUARD) | (source[words + 1] ^ LB_SOURCE_GUARD);
    if (row->load.source_guard || hash(source, words) != row->load.source_hash)
        r->errors |= BAD_RENDER;
}

static LB_BEAM_CODE void load_beam_trial(struct load_beam_row *row)
{
    struct composition_result *const data = &row->load.sample;
    struct footprint_result *const r = &data->run;
    const bool status = data->observer == RIGHT_EDGE_EARLY;
    const uint32_t origin = PhysicalAddr(SCAN);
    load_clock_stage_source(&row->load);
    if (!quiet() || !texture_scanout_video(origin, r->h_start) || !load_beam_seed_tmem() ||
        !footprint_prime(r) ||
        !load_beam_install(status)) {
        r->errors |= BAD_SETUP;
        return;
    }

    r->prefix_hash = hash(UncachedAddr(PRIMER), (dp[1] - dp[0]) / 4);
    load_clock_stage_list(&row->load);
    data->tmem_before = dp[MTC_TMEM_COUNTER];
    load_beam_observe(row);
    if (load_beam_finish_devices(row)) {
        composition_surface(data, false);
        texture_empty_depth(r);
        load_beam_check_source(row);
    }
}

static LB_BEAM_CODE void load_beam_pairs(struct load_beam_packet *p, struct accu_result *result)
{
    /* The original LBC1 per-transfer DPC_TMEM bands, applied at the
       matching offer age. Count and the two retirement edges are retained. */
    static const struct count_window bands[LB_BEAM_SHAPES][2] LB_BEAM_DATA = {
        {{1260, 1330}, {1430, 1540}},
        {{800, 845}, {890, 985}},
    };
    const struct footprint_result *const first = &p->runs[0][0].load.sample.run;
    for (unsigned v = 0; v < VISITS; ++v) {
        struct count_window shared = {0, INT32_MAX};
        for (unsigned i = 0; i < LB_BEAM_ARMS; ++i) {
            const struct load_clock_row *const row = &p->runs[v][i].load;
            const struct footprint_result *const r = &row->sample.run;
            const struct raster_sample *const s = &r->sample.endpoints;
            const struct load_clock_row *const list = &p->runs[0][r->arm * LB_OBSERVERS].load;
            const int32_t lo = s->offer_lo - s->edge_hi;
            const int32_t hi = s->offer_hi - s->edge_lo;
            if (lo > shared.lo)
                shared.lo = lo;
            if (hi < shared.hi)
                shared.hi = hi;
            if (r->command_hash != list->sample.run.command_hash || r->prefix_hash != first->prefix_hash ||
                r->color_hash != first->color_hash || r->depth_hash != first->depth_hash ||
                r->texture_hash != first->texture_hash || row->source_hash != list->source_hash ||
                r->color_touched || r->depth_touched || r->guards)
                p->errors |= BAD_PAIR;
            if (!(r->arm & 1u) && (load_clock_ticks(&row->sample) ||
                (row->sample.observer == RIGHT_EDGE_EARLY &&
                 ((r->sample.cuts[0].current | r->sample.cuts[1].current) & MTC_TMEM_BUSY))))
                p->errors |= BAD_DMA;
        }
        if (shared.lo > shared.hi)
            p->errors |= BAD_PHASE;
    }

    if (p->errors)
        return;
    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned visible = 0; visible < 2; ++visible)
            for (unsigned shape = 0; shape < LB_BEAM_SHAPES; ++shape) {
                const struct count_window band = bands[shape][visible];
                const unsigned base = visible * LB_BEAM_PER_VIDEO + shape * 2 * LB_OBSERVERS;
                for (unsigned i = 0; i < LB_OBSERVERS; ++i) {
                    const uint32_t masked = load_clock_ticks(&p->runs[v][base + i].load.sample);
                    const uint32_t upload = load_clock_ticks(&p->runs[v][base + i + LB_OBSERVERS].load.sample);
                    accu_timing_in_range((int32_t)upload - (int32_t)masked, band.lo, band.hi);
                }
            }
}

static LB_BEAM_CODE void raster_loadblock_live_beam(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct load_beam_packet *const p = &load_beam_report;
    *p = (struct load_beam_packet){
        .magic = LB_BEAM_MAGIC, .version = 1, .count = LB_BEAM_ARMS * VISITS,
        .stride = sizeof(struct load_beam_row), .command = PhysicalAddr(COMMANDS),
        .scan = PhysicalAddr(SCAN), .primer_texture = FOOTPRINT_TEXELS, .sampler = RASTER_CODE,
        .phase = RASTER_PHASE, .age = RASTER_AGE, .step = RIGHT_EDGE_STEP,
        .cut1 = RIGHT_EDGE_CUT_1, .cut2 = RIGHT_EDGE_CUT_2, .words = LB_WORDS,
        .early_line = LB_BEAM_EARLY_LINE,
    };

    narrow_seed();
    uint32_t *const primer_texture = (void *)(0x80000000u | FOOTPRINT_TEXELS);
    for (unsigned i = 4; i < LB_BEAM_TMEM_BYTES / 4; ++i)
        primer_texture[i] = (i + 1) * 0x13579bdfu;
    data_cache_hit_writeback(primer_texture + 4, LB_BEAM_TMEM_BYTES - 16);
    const volatile uint32_t *const scan = UncachedAddr(SCAN);
    p->scan_hash = hash(scan, SCAN_WORDS);

    for (unsigned v = 0; v < VISITS; ++v)
        for (unsigned i = 0; i < LB_BEAM_ARMS; ++i) {
            const unsigned index = v ? LB_BEAM_ARMS - 1 - i : i;
            struct load_beam_row *const row = &p->runs[v][index];
            const unsigned arm = index % LB_BEAM_PER_VIDEO / LB_OBSERVERS;
            row->load.shape = load_clock_shapes[arm / 2 ? LB_SHAPES - 1 : 0];
            row->load.sample.observer = index % LB_OBSERVERS;
            struct footprint_result *const r = &row->load.sample.run;
            *r = (struct footprint_result){
                .sequence = v * LB_BEAM_ARMS + i + 1, .visit = v, .arm = arm,
                .color = FOOTPRINT_COLOR + 2 * GUARDS, .depth = FOOTPRINT_DEPTH + 2 * GUARDS,
                .clear = FAR_Z, .mode = MTE_RENDER_MODE, .width = 1, .groups = 1,
                .h_start = index >= LB_BEAM_PER_VIDEO ? H_OPEN : 0,
            };
            load_beam_trial(row);
            p->errors |= r->errors;
            ++p->completed;
            if (r->errors & (BAD_SETUP | BAD_DMA | BAD_IRQ))
                goto finished;
        }

    const volatile uint32_t *const texture = UncachedAddr(primer_texture);
    for (unsigned i = MTC_TEXTURE_BYTES / 4; i < LB_BEAM_TMEM_BYTES / 4; ++i)
        if (texture[i] != (i + 1) * 0x13579bdfu)
            p->errors |= BAD_RENDER;
    if (hash(scan, SCAN_WORDS) != p->scan_hash)
        p->errors |= BAD_RENDER;
    load_beam_pairs(p, result);
finished:
    data_cache_hit_writeback(p, sizeof *p);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p, sizeof *p);
    accu_exact(result, p->errors, 0);
}
