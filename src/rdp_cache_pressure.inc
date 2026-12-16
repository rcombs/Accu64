#define PRESSURE_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.83.rdp_cache_pressure")))

enum {
    PRESS_MAGIC = 0x43525031, /* CRP1 */
    PRESS_WIDTH = 320, PRESS_HEIGHT = 240, PRESS_PIXELS = PRESS_WIDTH * PRESS_HEIGHT,
    PRESS_COMMAND = 0x500000, PRESS_PRIMER = 0x506000, PRESS_COLOR = 0x508000,
    PRESS_TEXTURE = 0x555000, PRESS_SCAN = 0x560000, PRESS_DEPTH = 0x730000,
    PRESS_CPU = 0x420000, PRESS_REGION = 0x200000,
    PRESS_I_ALIAS = 0x4000, PRESS_D_LINE = 0x2800, PRESS_D_ALIAS = 0x2000,
    PRESS_BACKING = 0x31415926, PRESS_D_GUARD_0 = 0x529c8319, PRESS_D_GUARD_1 = 0x8468bace,
};

enum {
    PRESS_RESIDENT = 0, PRESS_I, PRESS_D_CLEAN, PRESS_D_DIRTY, PRESS_MIXED, PRESS_MODES,
};

enum {
    PRESS_NOP, PRESS_WIDE, PRESS_TAPER, PRESS_Z, PRESS_SHAPES,
    PRESS_DRAWS = 16, PRESS_Z_DRAWS = 64, PRESS_VISITS = 2,
    PRESS_ARMS = PRESS_SHAPES * 2 * 2 * PRESS_MODES,
    PRESS_BAD_TAG = 0x1000, PRESS_BAD_BACKING = 0x2000,
};

struct pressure_row {
    uint32_t shape, region, cadence, mode, visit, errors, command_hash, command_bytes;
    uint32_t color_hash, depth_hash, color_touched, depth_touched, guards;
    uint32_t ri_before, ri_after, sp_before, sp_after, idle_start, idle_current, idle_status, mi_ack;
    uint32_t vi_control, vi_origin, vi_width, h_start, v_start;
    uint32_t live[PRESS_LIVE_BYTES / 4];
};

struct pressure_packet {
    uint32_t magic, version, completed, errors, count, stride;
    uint32_t command, color, depth, texture, scan, sampler, live, sink, block, pad, launch, beam;
    struct pressure_row rows[PRESS_VISITS * PRESS_ARMS];
};

#define pressure_report (*(struct pressure_packet *)ACCU_SCRATCH(probe_packet))
#define pressure_live ACCU_SCRATCH_ARRAY(cache_pressure_live, uint32_t)

ACCU_SCRATCH_CHECK(cache_pressure_code, PRESS_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(cache_pressure_live, PRESS_LIVE_BYTES, 16);
ACCU_SCRATCH_CHECK(cache_pressure_sink, 16, 16);
ACCU_SCRATCH_BEFORE(cache_pressure_code, cache_pressure_live);
ACCU_SCRATCH_BEFORE(cache_pressure_live, cache_pressure_sink);
_Static_assert(sizeof pressure_report + 64 <= ACCU_probe_packet_BYTES &&
               offsetof(struct pressure_packet, rows) == 72 && sizeof(struct pressure_row) == 960,
               "CRP1 mailbox and rows");
_Static_assert(P_CUTS + PRESS_CAPTURES * PRESS_SNAPSHOT_BYTES == P_CP0_TAGLO &&
               P_RESERVED1 + 4 == PRESS_LIVE_BYTES, "CRP1 sample layout");
_Static_assert(PRESS_CPU >= ACCU_EXPANSION_FIXTURE_BASE &&
               PRESS_CPU + PRESS_D_LINE + PRESS_D_ALIAS + 16 < PRESS_COMMAND &&
               PRESS_COMMAND + (PRESS_Z_DRAWS * 44 + 2) * 4 < PRESS_PRIMER &&
               PRESS_PRIMER + 512 < PRESS_COLOR - 32 &&
               PRESS_COLOR + PRESS_PIXELS * 2 + 32 < PRESS_TEXTURE &&
               PRESS_TEXTURE + 64 < PRESS_SCAN &&
               PRESS_SCAN + PRESS_PIXELS * 2 < PRESS_CPU + PRESS_REGION &&
               PRESS_CPU + PRESS_REGION + PRESS_D_LINE + PRESS_D_ALIAS + 16 < PRESS_DEPTH - 32 &&
               PRESS_DEPTH + PRESS_PIXELS * 2 + 32 < 0x7e0000,
               "CRP1 surfaces, lists and cache targets are disjoint");
_Static_assert(((ACCU_SCRATCH_BASE + PRESS_CODE_OFFSET) & 0x3fff) + PRESS_CODE_BYTES <= 0x4000 &&
               ((ACCU_SCRATCH_BASE + PRESS_CODE_OFFSET) & 0x3fff) != (PRESS_CPU & 0x3fff) &&
               ((ACCU_SCRATCH_BASE + PRESS_LIVE_OFFSET) & 0x1fff) + PRESS_LIVE_BYTES <= 0x1800 &&
               ((ACCU_SCRATCH_BASE + PRESS_SINK_OFFSET) & 0x1fff) < 0x1800 &&
               ((PRESS_CPU + PRESS_D_LINE) & 0x1fff) == 0x800,
               "CRP1 loader, sample and sink do not share demand indices");

extern const uint32_t accu_cache_pressure_image[], accu_cache_pressure_target[];
extern const uint32_t accu_cache_pressure_store[], accu_cache_pressure_dirty_store[];

static inline uint32_t *pressure_ram(uint32_t address)
{
    return (uint32_t *)(uintptr_t)(0x80000000u | address);
}

static PRESSURE_CODE void pressure_install(bool dirty)
{
    void *const entry = ACCU_SCRATCH(cache_pressure_code);
    const size_t slot = ((uintptr_t)accu_cache_pressure_store - (uintptr_t)accu_cache_pressure_image) / 4;
    accu_install_code(entry, accu_cache_pressure_image, PRESS_CODE_BYTES);
    if (dirty) {
        volatile uint32_t *const dst = UncachedAddr(entry);
        dst[slot] = accu_cache_pressure_dirty_store[0];
        fence();
        inst_cache_hit_invalidate(entry, PRESS_CODE_BYTES);
    }
}

static inline __attribute__((always_inline)) void pressure_surface_init(uint32_t address, unsigned value)
{
    uint32_t *const base = pressure_ram(address - 32);
    data_cache_hit_writeback_invalidate(base, PRESS_PIXELS * 2 + 64);
    volatile uint32_t *const uncached = UncachedAddr(base);
    for (unsigned i = 0; i < 8; ++i) {
        uncached[i] = GUARD * 0x10001u;
        uncached[8 + PRESS_PIXELS / 2 + i] = GUARD * 0x10001u;
    }
    for (unsigned i = 0; i < PRESS_PIXELS / 2; ++i)
        uncached[8 + i] = value * 0x10001u;
}

static inline __attribute__((always_inline)) bool pressure_prime_surfaces(uint32_t mode, uint32_t color, uint32_t depth)
{
    const uint64_t combiner = RDPQ_COMBINER_TEX_SHADE;
    const uint32_t commands[] = {
        0xe7000000, 0, 0xed000000, (PRESS_WIDTH * 4 << 12) | PRESS_HEIGHT * 4,
        0xff100000 | (PRESS_WIDTH - 1), color, 0xfe000000, depth,
        0xef882c3f, mode,
        0xfd100007, PRESS_TEXTURE, 0xf5100000, 0x07000000,
        0xe6000000, 0, 0xf3000000, 0x07007000, 0xe7000000, 0,
        0xf5100400, 0x00080200, 0xf2000000, 0x0001c000,
        0xfc000000 | ((combiner >> 32) & 0xffffff), (uint32_t)combiner, 0xe9000000, 0,
    };
    pressure_surface_init(color, BG);
    pressure_surface_init(depth, FAR_Z);
    uint32_t *const primer = pressure_ram(PRESS_PRIMER);
    memcpy(primer, commands, sizeof commands);
    data_cache_hit_writeback(primer, sizeof commands);
    fence();
    dp[0] = PRESS_PRIMER;
    dp[1] = PRESS_PRIMER + sizeof commands;
    fence();
    if (!accu_rdp_wait_dp())
        return false;
    *mi_mode = 0x800;
    fence();
    return !(*mi & MI_DP) && dp[2] == PRESS_PRIMER + sizeof commands &&
           !(dp[3] & DPC_IDLE_MASK);
}

static inline __attribute__((always_inline)) bool pressure_prime_mode(uint32_t mode, uint32_t depth)
{
    return pressure_prime_surfaces(mode, PRESS_COLOR, depth);
}

static PRESSURE_CODE bool pressure_prime(bool z)
{
    return pressure_prime_mode(z ? 0x00442478 : 0x005041c8, PRESS_DEPTH);
}

static inline __attribute__((always_inline)) void pressure_list_depth(struct pressure_row *r, bool prim_depth)
{
    const bool z = r->shape == PRESS_Z, taper = r->shape == PRESS_TAPER;
    const unsigned words = z ? 44 : 40, draws = z ? PRESS_Z_DRAWS : PRESS_DRAWS;
    const unsigned x = taper ? 14 : 16, y = 8;
    const unsigned width = z ? 20 : taper ? 108 : 96, rows = z ? 20 : 224;
    const unsigned bottom = (y + rows) * 4, right = (x + width) << 16;
    uint32_t triangle[44] = {
        [0] = (z ? 0x0f800000 : 0x0e800000) | bottom, [1] = (bottom << 16) | (y << 2),
        [2] = taper ? x << 16 : right, [4] = x << 16, [6] = right,
        [7] = taper ? 0u - (width << 16) / rows : 0,
        [8] = 0x00f00000, [9] = 0x000000ff, [25] = 0x00010000,
        [40] = 0x59000000,
    };
    if (r->shape == PRESS_NOP)
        memset(triangle, 0, sizeof triangle);
    uint32_t *const list = pressure_ram(PRESS_COMMAND);
    uint32_t *write = list;
    for (unsigned i = 0; i < draws; ++i) {
        if (prim_depth) {
            *write++ = r->shape == PRESS_NOP ? 0 : 0xee000000;
            *write++ = r->shape == PRESS_NOP ? 0 : ((0x6000u - i * 0x100u) << 16) | 1;
        }
        memcpy(write, triangle, words * 4);
        write += words;
    }
    write[0] = 0xe9000000;
    write[1] = 0;
    r->command_bytes = (write - list + 2) * 4;
    r->command_hash = raster_hash(list, r->command_bytes / 4);
    data_cache_hit_writeback(list, r->command_bytes);
    fence();
}

static PRESSURE_CODE void pressure_list(struct pressure_row *r)
{
    pressure_list_depth(r, false);
}

static PRESSURE_CODE void pressure_seed_line(uint32_t address)
{
    uint32_t *const line = pressure_ram(address);
    data_cache_hit_writeback_invalidate(line, 16);
    volatile uint32_t *const ram = UncachedAddr(line);
    ram[0] = PRESS_DATA;
    ram[1] = PRESS_BACKING;
    ram[2] = PRESS_D_GUARD_0;
    ram[3] = PRESS_D_GUARD_1;
}

static PRESSURE_CODE void pressure_check_cache(struct pressure_row *r)
{
    const uint32_t *const w = r->live;
    const bool dirty = w[P_DIRTY / 4];
    const uint32_t n = w[P_WORK / 4];
    const uint32_t base = PRESS_CPU + r->region * PRESS_REGION;
    const unsigned i_index = (r->mode == PRESS_I || r->mode == PRESS_MIXED) && !(n & 1);
    const unsigned d_index = (r->mode >= PRESS_D_CLEAN) && !(n & 1);
    const unsigned i_expected = base + i_index * PRESS_I_ALIAS;
    const unsigned d_expected = base + PRESS_D_LINE + d_index * PRESS_D_ALIAS;
    const uint32_t i_pre = PhysicalAddr((void *)(uintptr_t)w[P_I1 / 4]);
    const uint32_t d_pre = PhysicalAddr((void *)(uintptr_t)w[P_D1 / 4]);
    if (PhysicalAddr((void *)(uintptr_t)w[P_LAST_I_ADDR / 4]) != i_expected ||
        PhysicalAddr((void *)(uintptr_t)w[P_LAST_D_ADDR / 4]) != d_expected ||
        (w[P_PRE_I_TAG / 4] & 0xffffffc0) != ((i_pre >> 4 & 0xffffff00) | 0x80) ||
        (w[P_POST_I_TAG / 4] & 0xffffffc0) != ((i_expected >> 4 & 0xffffff00) | 0x80) ||
        (w[P_PRE_D_TAG / 4] & 0xffffffc0) != ((d_pre >> 4 & 0xffffff00) | 0xc0) ||
        (w[P_POST_D_TAG / 4] & 0xffffffc0) != ((d_expected >> 4 & 0xffffff00) | 0xc0))
        r->errors |= PRESS_BAD_TAG;

    /* LOAD TAG reports the same resident D state for these seeds.
       The last two ordinals show which dirty copies reached backing. */
    for (unsigned d = 0; d < 2; ++d) {
        volatile const uint32_t *const ram = UncachedAddr(pressure_ram(base + PRESS_D_LINE + PRESS_D_ALIAS * d));
        const uint32_t expected = dirty ? n - (d != d_index) : PRESS_BACKING;
        const uint32_t before = dirty ? expected - (d == d_index ? 2 : 0) : PRESS_BACKING;
        if (ram[0] != PRESS_DATA || ram[2] != PRESS_D_GUARD_0 || ram[3] != PRESS_D_GUARD_1 ||
            ram[1] != expected || w[P_BACKING_AFTER / 4 + d] != expected ||
            w[P_BACKING_BEFORE / 4 + d] != before)
            r->errors |= PRESS_BAD_BACKING;
    }
}

static inline __attribute__((always_inline)) void pressure_measure_surfaces(struct pressure_row *r,
    uint32_t color, uint32_t depth)
{
    volatile const uint16_t *const c = UncachedAddr(pressure_ram(color - 32));
    volatile const uint16_t *const z = UncachedAddr(pressure_ram(depth - 32));
    for (unsigned i = 0; i < PRESS_PIXELS; ++i) {
        r->color_touched += c[16 + i] != BG;
        r->depth_touched += z[16 + i] != FAR_Z;
    }
    for (unsigned i = 0; i < 16; ++i) {
        r->guards += c[i] != GUARD || z[i] != GUARD;
        r->guards += c[PRESS_PIXELS + 16 + i] != GUARD || z[PRESS_PIXELS + 16 + i] != GUARD;
    }
    r->color_hash = raster_hash(UncachedAddr(pressure_ram(color)), PRESS_PIXELS / 2);
    r->depth_hash = raster_hash(UncachedAddr(pressure_ram(depth)), PRESS_PIXELS / 2);
}

static inline __attribute__((always_inline)) void pressure_measure_surface(struct pressure_row *r, uint32_t depth)
{
    pressure_measure_surfaces(r, PRESS_COLOR, depth);
}

static PRESSURE_CODE void pressure_check_surface(struct pressure_row *r)
{
    pressure_measure_surface(r, PRESS_DEPTH);
    if (r->guards || (r->shape == PRESS_NOP) != !r->color_touched ||
        (r->shape == PRESS_WIDE && r->color_touched != 96 * 224) ||
        (r->shape == PRESS_Z && (r->color_touched != 20 * 20 || r->depth_touched != 20 * 20)) ||
        (r->shape != PRESS_Z && r->depth_touched))
        r->errors |= BAD_RENDER;
}

static PRESSURE_CODE void pressure_trial(struct pressure_row *r)
{
    const bool dirty = r->mode >= PRESS_D_DIRTY;
    if (!quiet() || !pressure_prime(r->shape == PRESS_Z)) {
        r->errors |= BAD_SETUP;
        return;
    }
    pressure_list(r);
    pressure_install(dirty);
    const uint32_t base = PRESS_CPU + r->region * PRESS_REGION;
    const uint32_t i0 = base, i1 = base + PRESS_I_ALIAS;
    const uint32_t d0 = base + PRESS_D_LINE, d1 = d0 + PRESS_D_ALIAS;
    accu_install_code(pressure_ram(i0), accu_cache_pressure_target, 32);
    accu_install_code(pressure_ram(i1), accu_cache_pressure_target, 32);
    pressure_seed_line(d0);
    pressure_seed_line(d1);
    memset(pressure_live, 0, sizeof pressure_live);
    pressure_live[P_FROM / 4] = PRESS_COMMAND;
    pressure_live[P_END / 4] = PRESS_COMMAND + r->command_bytes;
    pressure_live[P_I0 / 4] = (uintptr_t)pressure_ram(i0);
    pressure_live[P_I1 / 4] = (uintptr_t)pressure_ram(r->mode == PRESS_I || r->mode == PRESS_MIXED ? i1 : i0);
    pressure_live[P_D0 / 4] = (uintptr_t)pressure_ram(d0);
    pressure_live[P_D1 / 4] = (uintptr_t)pressure_ram(r->mode >= PRESS_D_CLEAN ? d1 : d0);
    pressure_live[P_SINK / 4] = (uintptr_t)ACCU_SCRATCH(cache_pressure_sink);
    pressure_live[P_DIRTY / 4] = dirty;
    pressure_live[P_STEP / 4] = r->cadence ? 64 : 48;
    pressure_live[P_SLOTS / 4] = r->cadence ? 20 : 26;
    pressure_live[P_EARLY_TARGET / 4] = PRESS_COMMAND + (r->shape == PRESS_Z ? 176 : 160);
    pressure_live[P_MID_TARGET / 4] = PRESS_COMMAND + ((r->command_bytes / 2) & ~7u);
    fence();
    r->sp_before = *sp;
    r->ri_before = *(volatile const uint32_t *)0xa4700010;
    ((void (*)(uint32_t *))(uintptr_t)ACCU_SCRATCH(cache_pressure_code))(pressure_live);
    r->ri_after = *(volatile const uint32_t *)0xa4700010;
    r->sp_after = *sp;
    memcpy(r->live, pressure_live, sizeof pressure_live);
    const uint32_t *const w = r->live;
    if (!w[P_OFFER_HI / 4] || (w[P_BEAM / 4] & 0x3fe) != PRESS_BEAM ||
        w[P_OFFER_LO / 4] - w[P_EDGE_HI / 4] < PRESS_LAUNCH ||
        w[P_OFFER_LO / 4] - w[P_EDGE_HI / 4] >= PRESS_LAUNCH + 32)
        r->errors |= BAD_PHASE;
    if (w[P_BLOCKS / 4] < PRESS_MIN_BLOCKS || w[P_WORK / 4] < w[P_BLOCKS / 4] ||
        w[P_WORK / 4] + w[P_SKIPPED / 4] != w[P_BLOCKS / 4] * w[P_SLOTS / 4] ||
        w[P_DATA_OR / 4] || (!r->mode && w[P_SKIPPED / 4]))
        r->errors |= BAD_DMA;
    if (w[(P_TERMINAL + PS_CURRENT) / 4] != PRESS_COMMAND + r->command_bytes ||
        !(w[(P_IRQ + PS_MI) / 4] & MI_DP))
        r->errors |= BAD_IRQ;

    r->idle_start = dp[0];
    r->idle_current = dp[2];
    r->idle_status = dp[3];
    *mi_mode = 0x800;
    fence();
    r->mi_ack = *mi;
    r->vi_control = vi[0];
    r->vi_origin = vi[1];
    r->vi_width = vi[2];
    r->h_start = vi[9];
    r->v_start = vi[10];
    if (r->idle_start != PRESS_COMMAND || r->idle_current != PRESS_COMMAND + r->command_bytes ||
        (r->idle_status & DPC_IDLE_MASK) || r->mi_ack & MI_DP || !quiet() ||
        r->vi_control != VI_CONTROL || r->vi_origin != PRESS_SCAN || r->vi_width != PRESS_WIDTH ||
        r->h_start != H_OPEN || r->v_start != V_WINDOW)
        r->errors |= BAD_ORDER;
    if (!(r->errors & BAD_DMA))
        pressure_check_cache(r);
    if (!(r->errors & BAD_IRQ))
        pressure_check_surface(r);
}

static PRESSURE_CODE void raster_cache_pressure(struct accu_result *result)
{
    if (!accu_probe_claim_rdp_video(result))
        return;
    struct pressure_packet *const p = &pressure_report;
    memset(p, 0, sizeof *p);
    p->magic = PRESS_MAGIC;
    p->version = 1;
    p->count = PRESS_VISITS * PRESS_ARMS;
    p->stride = sizeof(struct pressure_row);
    p->command = PRESS_COMMAND;
    p->color = PRESS_COLOR;
    p->depth = PRESS_DEPTH;
    p->texture = PRESS_TEXTURE;
    p->scan = PRESS_SCAN;
    p->sampler = PhysicalAddr(ACCU_SCRATCH(cache_pressure_code));
    p->live = PhysicalAddr(ACCU_SCRATCH(cache_pressure_live));
    p->sink = PhysicalAddr(ACCU_SCRATCH(cache_pressure_sink));
    p->block = PRESS_BLOCK;
    p->pad = PRESS_PAD;
    p->launch = PRESS_LAUNCH;
    p->beam = PRESS_BEAM;
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    uint32_t *const tex = pressure_ram(PRESS_TEXTURE);
    uint32_t *const scan = pressure_ram(PRESS_SCAN);
    for (unsigned i = 0; i < 16; ++i)
        tex[i] = 0xd687d687;
    for (unsigned i = 0; i < PRESS_PIXELS / 2; ++i)
        scan[i] = 0x39cf39cf;
    data_cache_hit_writeback(tex, 64);
    data_cache_hit_writeback(scan, PRESS_PIXELS * 2);
    fence();
    if (!texture_scanout_video(PRESS_SCAN, H_OPEN)) {
        p->errors = BAD_SETUP;
        goto done;
    }
    for (unsigned visit = 0; visit < PRESS_VISITS; ++visit) {
        for (unsigned i = 0; i < PRESS_ARMS; ++i) {
            const unsigned index = visit ? PRESS_ARMS - 1 - i : i;
            struct pressure_row *const r = &p->rows[p->completed];
            r->mode = PRESS_RESIDENT + index % PRESS_MODES;
            r->cadence = index / PRESS_MODES % 2;
            r->region = index / (2 * PRESS_MODES) % 2;
            r->shape = index / (4 * PRESS_MODES);
            r->visit = visit;
            pressure_trial(r);
            p->errors |= r->errors;
            ++p->completed;
            if (r->errors & (BAD_SETUP | BAD_IRQ))
                goto done;
        }
    }
    for (unsigned i = 0; i < p->completed; ++i) {
        const struct pressure_row *const r = &p->rows[i];
        const struct pressure_row *const control = &p->rows[r->shape * 4 * PRESS_MODES];
        if (r->color_hash != control->color_hash || r->depth_hash != control->depth_hash ||
            r->command_hash != control->command_hash || r->color_touched != control->color_touched ||
            r->depth_touched != control->depth_touched)
            p->errors |= BAD_PAIR;
    }
done:
    C0_WRITE_STATUS(status);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p,
                       offsetof(struct pressure_packet, rows) + p->completed * sizeof(struct pressure_row));
    accu_exact(result, p->errors, 0);
}

#undef PRESSURE_CODE
