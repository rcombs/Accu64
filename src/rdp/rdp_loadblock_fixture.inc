#include "rdp_raster_right_edge_layout.h"

enum { RIGHT_OBSERVERS = 3, MTE_RENDER_MODE = 0x00552048, LOAD_INTAKE_LIVE_OFFSET = 0x3c000 };

struct right_live {
    struct footprint_sample sample;
    uint32_t observer;
};

#define COMPOSITION_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.9.raster_z_texture_composition")))

enum {
    MTC_MAGIC = 0x4d544331, /* MTC1 */
    MTC_GROUPS = 16, MTC_TRIANGLES = 4, MTC_TEXTURE_BYTES = 2048,
    MTC_LOAD_ONLY = 0, MTC_ZERO_AREA = 1, MTC_FLAT = 2,
    MTC_DRAW_MODES = 3, MTC_ARMS = MTC_DRAW_MODES * 2 * RIGHT_OBSERVERS,
    MTC_GROUP_WORDS = 4 + MTC_TRIANGLES * 8,
    MTC_WORDS = MTC_GROUPS * MTC_GROUP_WORDS + 2,
    MTC_TMEM_BUSY = 0x10, MTC_TMEM_COUNTER = 7, MTC_RED = 0xf801,
    MTC_BAD_TERMINAL_TIME = 0x1000, MTC_BAD_IRQ_TIME = 0x2000,
    MTC_WIDTH = 16, MTC_ROWS = 4, MTC_X_STRIDE = 32, MTC_Y_STRIDE = 8,
};

struct composition_result {
    struct footprint_result run;
    uint32_t observer, settled_mi, settled_count, tmem_before, tmem_after, second_pixel;
};

static inline __attribute__((always_inline)) void composition_finish_at(struct composition_result *entry,
                                                                          uint32_t origin, unsigned words,
                                                                          unsigned settle)
{
    struct footprint_result *const r = &entry->run;
    const struct raster_sample *const s = &r->sample.endpoints;
    const uint32_t begin = s->offer_hi ? s->offer_hi : TICKS_READ();
    while (TICKS_READ() - begin < settle) {}
    entry->settled_count = TICKS_READ();
    entry->settled_mi = *mi;
    entry->tmem_after = dp[MTC_TMEM_COUNTER];
    r->final_start = dp[0];
    r->final_end = dp[1];
    r->final_current = dp[2];
    r->status = dp[3];
    *mi_mode = 0x800;
    fence();
    r->mi_after_ack = *mi;
    r->ri_after = *(const volatile uint32_t *)FOOTPRINT_RI;
    r->sp = *sp;
    r->ai_len = ai[1];
    r->ai_status = ai[3];
    r->pi = *pi;
    r->si = *si;
    r->final_beam = vi[4];
    r->vi_control = vi[0];
    r->vi_origin = vi[1];
    r->final_h_start = vi[9];
    r->final_v_start = vi[10];
    r->texture_hash = hash((const uint32_t *)(0xa0000000u | FOOTPRINT_TEXELS), MTC_TEXTURE_BYTES / 4);
    if (hash(UncachedAddr(COMMANDS), words) != r->command_hash)
        r->errors |= BAD_RENDER;
    if (r->final_start != s->start || r->final_end != s->end || r->final_current != s->end ||
        (r->status & (DPC_IDLE_MASK | MTC_TMEM_BUSY)) || !quiet())
        r->errors |= BAD_DMA;
    if (!(entry->settled_mi & MI_DP) || r->mi_after_ack & MI_DP)
        r->errors |= BAD_IRQ;
    if (r->vi_control != VI_CONTROL || r->vi_origin != origin ||
        r->final_h_start != r->h_start || r->final_v_start != V_WINDOW || !(r->ri_before & r->ri_after & 0x20000))
        r->errors |= BAD_PHASE;
}

#define LOAD_CLOCK_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.53.loadblock_clock")))
#define LOAD_CLOCK_DATA __attribute__((section(".rodata.accu64.after_scopes.final.53.loadblock_clock")))

enum {
    LB_MAGIC = 0x4c424331, /* LBC1 */
    LB_PAGE = 0x57d000, LB_SHIFT_1 = 0x1c0, LB_SHIFT_2 = 0x740,
    LB_LONG_BYTES = 3200, LB_SHORT_BYTES = 2048,
    LB_LONG_DXT = 103, LB_SHORT_DXT = 256, LB_WORDS = 128 * 2,
    LB_SOURCE_GUARD = 0x74b61d93, LB_TMEM_MASK = 0xffffff,
    LB_EARLY_CURRENT = RIGHT_OBSERVERS, LB_OBSERVERS = RIGHT_OBSERVERS + 1,
    LB_SHAPES = 3, LB_MODES = LB_SHAPES * 2 * LB_OBSERVERS, LB_ARMS = 2 * LB_MODES,
};

static const struct load_clock_shape {
    uint32_t source, bytes, dxt;
} load_clock_shapes[LB_SHAPES] LOAD_CLOCK_DATA = {
    {LB_PAGE + LB_SHIFT_1, LB_LONG_BYTES, LB_LONG_DXT},
    {LB_PAGE + LB_SHIFT_2, LB_LONG_BYTES, LB_LONG_DXT},
    {LB_PAGE + LB_SHIFT_1, LB_SHORT_BYTES, LB_SHORT_DXT},
};

struct load_clock_row {
    struct composition_result sample;
    struct load_clock_shape shape;
    uint32_t source_hash, source_guard;
};
static LOAD_CLOCK_CODE void load_clock_stage_source(struct load_clock_row *row)
{
    uint32_t *const source = (void *)(uintptr_t)(0x80000000u | row->shape.source);
    const unsigned words = row->shape.bytes / 4;
    source[-2] = source[-1] = source[words] = source[words + 1] = LB_SOURCE_GUARD;
    for (unsigned i = 0; i < words; ++i)
        source[i] = (i + 1) * 0x13579bdfu;
    row->source_hash = hash(source, words);
    data_cache_hit_writeback_invalidate(source - 2, row->shape.bytes + 16);
}

static LOAD_CLOCK_CODE void load_clock_stage_list(struct load_clock_row *row)
{
    struct footprint_result *const r = &row->sample.run;
    memset(COMMANDS, 0, LB_WORDS * 4);
    COMMANDS[0] = 0xfd100000; /* Width-one RGBA16. */
    COMMANDS[1] = row->shape.source;
    if (r->arm & 1u) {
        COMMANDS[2] = 0xe6000000; /* LoadSync. */
        COMMANDS[4] = 0xf3000000; /* LoadBlock, origin S=T=0. */
        COMMANDS[5] = 0x07000000 | ((row->shape.bytes / 2 - 1) << 12) | row->shape.dxt;
    }
    COMMANDS[LB_WORDS - 2] = 0xe9000000; /* Fresh FullSync after the fixed NoOp tail. */
    r->command_hash = hash(COMMANDS, LB_WORDS);
    data_cache_hit_writeback(COMMANDS, LB_WORDS * 4);
    r->sample.endpoints.start = PhysicalAddr(COMMANDS);
    r->sample.endpoints.end = PhysicalAddr(COMMANDS) + LB_WORDS * 4;
}

static LOAD_CLOCK_CODE uint32_t load_clock_ticks(const struct composition_result *r)
{
    return (r->tmem_after - r->tmem_before) & LB_TMEM_MASK;
}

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

#define LOAD_INTAKE_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.55.loadblock_intake")))
#define LOAD_INTAKE_DATA __attribute__((section(".rodata.accu64.after_scopes.final.55.loadblock_intake")))

static LOAD_INTAKE_CODE uint32_t load_intake_check_plane(struct footprint_result *r, unsigned address,
                                                        unsigned fill, uint32_t *touched)
{
    uint32_t *const plane = (uint32_t *)footprint_surface(address);
    /* DMA has retired. Discard cached copies before reading the complete
       plane in one pass, including both guard rails. */
    data_cache_hit_invalidate(plane, SURFACE_BYTES);
    const uint32_t guard_word = GUARD * 0x10001u;
    const uint32_t fill_word = fill * 0x10001u;
    uint32_t h = 2166136261u;
    for (unsigned i = 0; i < SURFACE_BYTES / 4; ++i) {
        const uint32_t word = plane[i];
        h = (h ^ word) * 16777619u;
        if (i < GUARDS / 2 || i >= (GUARDS + WIDTH * HEIGHT) / 2)
            r->guards += word != guard_word;
        else if (word != fill_word)
            *touched += (word >> 16 != fill) + ((word & 0xffff) != fill);
    }
    return h;
}

static LOAD_INTAKE_CODE void load_intake_check_surfaces(struct composition_result *data)
{
    struct footprint_result *const r = &data->run;
    const uint16_t *const color = footprint_surface(r->color);
    const uint16_t *const depth = footprint_surface(r->depth);
    r->color_hash = load_intake_check_plane(r, r->color, BG, &r->color_touched);
    r->depth_hash = load_intake_check_plane(r, r->depth, FAR_Z, &r->depth_touched);
    r->color_pixel = color[GUARDS + Y * WIDTH + X];
    r->depth_pixel = depth[GUARDS + Y * WIDTH + X];
    data->second_pixel = color[GUARDS + (Y + MTC_Y_STRIDE) * WIDTH + X + MTC_X_STRIDE];
    if (r->color_touched || r->depth_touched || r->guards)
        r->errors |= BAD_RENDER;
}
