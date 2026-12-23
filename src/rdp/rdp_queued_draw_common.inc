/* Fixed generated two-draw geometry, texture primer and scanout. */

static inline void *cached(uint32_t addr)
{
    return (void *)(uintptr_t)(addr | 0x80000000);
}

static inline void *uncached(uint32_t addr)
{
    return UncachedAddr(cached(addr));
}

static uint32_t hash(const volatile uint32_t *data, unsigned words)
{
    uint32_t h = 2166136261u;
    for (unsigned i = 0; i < words; ++i)
        h = (h ^ data[i]) * 16777619u;
    return h;
}

static bool configure_video(void)
{
    static const uint32_t mode[] = {
        0x13016, SCAN, WIDTH, 1023, 0, 0x03e52239, 525, 3093, 0x0c150c15,
#ifdef QDR_CONTROLLED_GEOMETRY
        0, 0x002501ff, 0x000e0204, 512, 1024,
#else
        0x006c02ec, 0x002501ff, 0x000e0204, 512, 1024,
#endif
    };
    uint32_t *const scan = cached(SCAN);
    for (unsigned i = 0; i < WIDTH * 240 / 2; ++i)
        scan[i] = 0x39cf39cf ^ ((i & 15) << 17);
    data_cache_hit_writeback(scan, WIDTH * 240 * 2);
    vi[0] = 0;
    for (unsigned i = 1; i < sizeof mode / sizeof *mode; ++i)
        if (i != 4)
            vi[i] = mode[i];
    dma_barrier();
    return accu_vi_start_scanout(mode[0], mode[9], mode[10]);
}

static void fill_surface(uint32_t address, unsigned value)
{
    uint32_t *const base = cached(address - 32);
    for (unsigned i = 0; i < 8; ++i) {
        base[i] = GUARD * 0x10001u;
        base[8 + PIXELS / 2 + i] = GUARD * 0x10001u;
    }
    for (unsigned i = 0; i < PIXELS / 2; ++i)
        base[8 + i] = value * 0x10001u;
    data_cache_hit_writeback_invalidate(base, PIXELS * 2 + 64);
}

static bool prime_color(uint32_t draw_mode, uint32_t color)
{
    const uint64_t combiner = RDPQ_COMBINER_TEX_SHADE;
    const uint32_t list[] = {
        0xe7000000, 0, 0xed000000, (WIDTH * 4 << 12) | HEIGHT * 4,
        0xff100000 | (WIDTH - 1), color, 0xfe000000, DEPTH, 0xef882c3f, draw_mode,
        0xfd100007, TEXTURE, 0xf5100000, 0x07000000,
        0xe6000000, 0, 0xf3000000, 0x07007000, 0xe7000000, 0,
        0xf5100400, 0x00080200, 0xf2000000, 0x0001c000,
        0xfc000000 | ((combiner >> 32) & 0xffffff), (uint32_t)combiner, 0xe9000000, 0,
    };
    memcpy(cached(PRIMER), list, sizeof list);
    data_cache_hit_writeback(cached(PRIMER), sizeof list);
    dma_barrier();
    dpc[DPC_START] = PRIMER;
    dpc[DPC_END] = PRIMER + sizeof list;
    dma_barrier();
    const bool done = accu_rdp_wait_dp();
    *mi_mode = 0x800;
    dma_barrier();
    return done && dpc[DPC_CURRENT] == PRIMER + sizeof list &&
        !(dpc[DPC_STATUS] & IDLE_DPC) && !(*mi_interrupt & MI_DP);
}

#ifdef QDR_VARIABLE_DRAW_MODE
static inline bool prime(uint32_t draw_mode)
{
    return prime_color(draw_mode, COLOR);
}
#else
static inline bool prime(void)
{
    return prime_color(0x005041c8, COLOR);
}
#endif

#ifdef QDR_CONTROLLED_GEOMETRY
static void triangle(uint32_t *dest, unsigned left, unsigned width, unsigned shade, unsigned alpha)
#else
static void triangle(uint32_t *dest, unsigned left, unsigned shade)
#endif
{
#ifndef QDR_CONTROLLED_GEOMETRY
    const unsigned width = TRI_WIDTH, alpha = 0xff;
#endif
    const unsigned bottom = (Y + TRI_ROWS) * 4, right = (left + width) << 16;
    const uint32_t words[40] = {
        [0] = 0x0e800000 | bottom, [1] = bottom << 16 | Y * 4,
        [2] = right, [4] = left << 16, [6] = right,
        [8] = shade, [9] = alpha, [25] = 0x00010000,
    };
    memcpy(dest, words, sizeof words);
}
