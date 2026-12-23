#include "rdp_raster_footprint_base.inc"

static inline __attribute__((always_inline)) bool raster_video(unsigned horizontal)
{
    const uint32_t mode[] = {
        VI_CONTROL, PhysicalAddr(SCAN), 320, 1023, 0, 0x03e52239,
        525, 3093, 0x0c150c15, horizontal, V_WINDOW, 0x000e0204, 512, 1024,
    };
    vi[0] = 0;
    for (unsigned i = 1; i < sizeof mode / sizeof *mode; ++i)
        if (i != 4)
            vi[i] = mode[i];
    return accu_vi_start_scanout(mode[0], horizontal, V_WINDOW);
}

struct count_window { int32_t lo, hi; };

enum {
    FOOTPRINT_MAGIC = 0x545a4631, /* TZF1 */
    FOOTPRINT_ARMS = 128, FOOTPRINT_DEPTH_CLEAR = 0,
    FOOTPRINT_DEPTH = 0x590800, FOOTPRINT_REGION = 0x200000,
    FOOTPRINT_TEXELS = 0x57f000, FOOTPRINT_LIVE_OFFSET = 0x12000,
};
static const uint32_t footprint_modes[] FOOTPRINT_CONST = {0x00552078, 0x00442478};

struct footprint_result {
    uint32_t sequence, visit, arm, errors, color, depth, mode, clear;
    uint32_t width, rows, groups, h_start, command_hash, prefix_hash, texture_hash;
    uint32_t ri_before, ri_after;
    struct footprint_sample sample;
    uint32_t final_start, final_end, final_current, status, mi_after_ack, sp, ai_len, ai_status, pi, si;
    uint32_t final_beam, vi_control, vi_origin, final_h_start, final_v_start;
    uint32_t color_hash, depth_hash, color_touched, depth_touched, color_pixel, depth_pixel, guards;
};

struct footprint_packet {
    uint32_t magic, version, completed, errors, count, stride, command, scan, texture, sampler;
    uint32_t phase, age, step, cut1, cut2;
    struct footprint_result runs[VISITS][FOOTPRINT_ARMS];
};

#define footprint_report (*(struct footprint_packet *)ACCU_SCRATCH(probe_packet))
#define footprint_live (*(struct footprint_sample *)(ACCU_SCRATCH(probe_packet) + FOOTPRINT_LIVE_OFFSET))

_Static_assert(sizeof(struct footprint_result) == 264 && offsetof(struct footprint_packet, runs) == 60 &&
               sizeof(struct footprint_sample) == FOOTPRINT_SAMPLE_BYTES &&
               offsetof(struct footprint_sample, cuts[1]) == FOOTPRINT_CUT2 &&
               sizeof footprint_report <= FOOTPRINT_LIVE_OFFSET &&
               FOOTPRINT_LIVE_OFFSET + sizeof footprint_live <= ACCU_probe_packet_BYTES,
               "TZF1 packet and assembly sample layout");
_Static_assert(ACCU_raster_footprint_code_OFFSET + ACCU_raster_footprint_code_BYTES <= PRIMER_OFFSET &&
               PRIMER_OFFSET + FOOTPRINT_FILL_COMMANDS * 8 <= SCAN_OFFSET &&
               SCAN_OFFSET + SCAN_WORDS * 4 <= COMMAND_OFFSET &&
               COMMAND_OFFSET + (LONG * GROUP_WORDS + 2) * 4 <= ACCU_PROBE_PACKET_OFFSET,
               "TZF1 uses disjoint sampler, primer and scan buffers");
_Static_assert(ACCU_EXPANSION_FIXTURE_BASE <= FOOTPRINT_TEXELS &&
               FOOTPRINT_TEXELS + 16 <= FOOTPRINT_COLOR && FOOTPRINT_COLOR + SURFACE_BYTES <= FOOTPRINT_DEPTH &&
               FOOTPRINT_DEPTH + SURFACE_BYTES < FOOTPRINT_COLOR + FOOTPRINT_REGION &&
               FOOTPRINT_DEPTH + FOOTPRINT_REGION + SURFACE_BYTES <= 0x7e0000,
               "Both reciprocal color and depth planes lie inside reserved Expansion Pak RAM");

static FOOTPRINT_CODE bool footprint_prime(const struct footprint_result *r)
{
    const uint32_t extent = (((WIDTH - 1) * 4) << 12) | (HEIGHT - 1) * 4;
    const uint64_t combiner = RDPQ_COMBINER_TEX_SHADE;
    const uint32_t fill = r->clear * 0x10001u;
    const uint32_t commands[] = {
        0xe7000000, 0, 0xed000000, (WIDTH * 4 << 12) | HEIGHT * 4,
        0xef300000, 0, 0xff100000 | (WIDTH - 1), r->depth,
        0xf7000000, fill, 0xf6000000 | extent, 0,
        0xe7000000, 0, 0xff100000 | (WIDTH - 1), r->color,
        0xf7000000, (BG << 16) | BG, 0xf6000000 | extent, 0,
        0xe7000000, 0, 0xfe000000, r->depth, 0xef882c3f, r->mode,
        0xfd100007, FOOTPRINT_TEXELS, 0xf5100000, 0x07000000,
        0xe6000000, 0, 0xf3000000, 0x07007000, 0xe7000000, 0,
        0xf5100400, 0x00080200, 0xf2000000, 0x0001c000,
        0xfc000000 | ((combiner >> 32) & 0xffffff), (uint32_t)combiner, 0xe9000000, 0,
    };
    _Static_assert(sizeof commands <= FOOTPRINT_FILL_COMMANDS * 8, "TZF1 primer size");
    uint16_t *const color = footprint_surface(r->color), *const depth = footprint_surface(r->depth);
    data_cache_hit_writeback_invalidate(color, SURFACE_BYTES);
    data_cache_hit_writeback_invalidate(depth, SURFACE_BYTES);
    volatile uint16_t *const c = UncachedAddr(color), *const z = UncachedAddr(depth);
    for (unsigned i = 0; i < GUARDS; ++i) {
        const unsigned tail = GUARDS + WIDTH * HEIGHT + i;
        c[i] = c[tail] = z[i] = z[tail] = GUARD;
    }
    memcpy(PRIMER, commands, sizeof commands);
    data_cache_hit_writeback(PRIMER, sizeof commands);
    fence();
    dp[0] = PhysicalAddr(PRIMER);
    dp[1] = PhysicalAddr(PRIMER) + sizeof commands;
    fence();
    if (!accu_rdp_wait_dp())
        return false;
    *mi_mode = 0x800;
    fence();
    return !(*mi & MI_DP) && dp[2] == PhysicalAddr(PRIMER) + sizeof commands &&
           !(dp[3] & DPC_IDLE_MASK) && c[GUARDS] == BG && z[GUARDS] == r->clear;
}

#define NARROW_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.4.raster_narrow")))
enum { NARROW_LIVE_OFFSET = 0x22000 };

static inline __attribute__((always_inline)) void narrow_seed_texture(void)
{
    const uint32_t tile[] = {0xc63f2953, 0xf0595617, 0x0c7f7ba9, 0xe1b1855d};
    uint32_t *const texture = (void *)(0x80000000u | FOOTPRINT_TEXELS);
    memcpy(texture, tile, sizeof tile);
    data_cache_hit_writeback(texture, sizeof tile);
}

static inline __attribute__((always_inline)) void narrow_seed_scan(volatile uint32_t *scan)
{
    for (unsigned i = 0; i < SCAN_WORDS; ++i)
        scan[i] = (i / 160 & 16) ? 0x6329294bu : 0x20d93defu;
}
