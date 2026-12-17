enum {
    PRESS_WIDTH = 320, PRESS_HEIGHT = 240, PRESS_PIXELS = PRESS_WIDTH * PRESS_HEIGHT,
    PRESS_COMMAND = 0x500000, PRESS_PRIMER = 0x506000, PRESS_COLOR = 0x508000,
    PRESS_TEXTURE = 0x555000, PRESS_SCAN = 0x560000, PRESS_DEPTH = 0x730000,
    PRESS_CPU = 0x420000, PRESS_REGION = 0x200000,
    PRESS_I_ALIAS = 0x4000, PRESS_D_LINE = 0x2800, PRESS_D_ALIAS = 0x2000,
    PRESS_BACKING = 0x31415926, PRESS_D_GUARD_0 = 0x529c8319, PRESS_D_GUARD_1 = 0x8468bace,
};

static inline uint32_t *pressure_ram(uint32_t address)
{
    return (uint32_t *)(uintptr_t)(0x80000000u | address);
}

static inline __attribute__((always_inline)) void pressure_guards(uint32_t *base)
{
    volatile uint32_t *const words = UncachedAddr(base);
    for (unsigned i = 0; i < 8; ++i) {
        words[i] = GUARD * 0x10001u;
        words[8 + PRESS_PIXELS / 2 + i] = GUARD * 0x10001u;
    }
}

static inline __attribute__((always_inline)) void pressure_surface_init(uint32_t address, unsigned value)
{
    uint32_t *const base = pressure_ram(address - 32);
    data_cache_hit_writeback_invalidate(base, PRESS_PIXELS * 2 + 64);
    pressure_guards(base);
    volatile uint32_t *const words = UncachedAddr(base);
    for (unsigned i = 0; i < PRESS_PIXELS / 2; ++i)
        words[8 + i] = value * 0x10001u;
}

static inline __attribute__((always_inline)) bool pressure_submit_primer(const uint32_t *commands, unsigned bytes)
{
    uint32_t *const primer = pressure_ram(PRESS_PRIMER);
    memcpy(primer, commands, bytes);
    data_cache_hit_writeback(primer, bytes);
    fence();
    dp[0] = PRESS_PRIMER;
    dp[1] = PRESS_PRIMER + bytes;
    fence();
    if (!accu_rdp_wait_dp())
        return false;
    *mi_mode = 0x800;
    fence();
    return !(*mi & MI_DP) && dp[2] == PRESS_PRIMER + bytes && !(dp[3] & DPC_IDLE_MASK);
}

/* The compact arms only read the planes through uncached addresses. Drain
 * any cache lines inherited from earlier tests before the first RDP clear. */
static inline void pressure_prepare_surfaces(uint32_t color, uint32_t depth)
{
    data_cache_hit_writeback_invalidate(pressure_ram(color - 32), PRESS_PIXELS * 2 + 64);
    data_cache_hit_writeback_invalidate(pressure_ram(depth - 32), PRESS_PIXELS * 2 + 64);
}

/* The compact check still clears both full planes. Use untimed RDP fills
 * to avoid writing every pixel through the CPU before every opening. */
static inline __attribute__((always_inline)) bool pressure_clear_surfaces(uint32_t color, uint32_t depth)
{
    const uint32_t extent = ((PRESS_WIDTH - 1) * 4 << 12) | (PRESS_HEIGHT - 1) * 4;
    const uint32_t image = 0xff100000 | (PRESS_WIDTH - 1);
    const uint32_t commands[] = {
        0xe7000000, 0, 0xed000000, (PRESS_WIDTH * 4 << 12) | PRESS_HEIGHT * 4,
        0xef300000, 0, image, depth, 0xf7000000, FAR_Z * 0x10001u, 0xf6000000 | extent, 0,
        0xe7000000, 0, image, color, 0xf7000000, BG * 0x10001u, 0xf6000000 | extent, 0,
        0xe9000000, 0,
    };
    _Static_assert(sizeof commands <= 128, "Clear uses the existing RDP primer space");
    pressure_guards(pressure_ram(color - 32));
    pressure_guards(pressure_ram(depth - 32));
    return pressure_submit_primer(commands, sizeof commands);
}

static inline __attribute__((always_inline)) bool pressure_prime_surfaces(uint32_t mode, uint32_t color, uint32_t depth, bool compact)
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
    if (compact) {
        if (!pressure_clear_surfaces(color, depth))
            return false;
    } else {
        pressure_surface_init(color, BG);
        pressure_surface_init(depth, FAR_Z);
    }
    return pressure_submit_primer(commands, sizeof commands);
}

/* The compact observer keeps inside/outside pixels around each boundary of
 * the 96-by-224 draw at (16, 8), plus first/last rows and RDRAM guards. */
enum { PRESS_SAMPLED_DRAW = 12 };

static inline uint32_t pressure_sample_surface(uint32_t address, uint16_t background,
                                               bool drawn, uint32_t *touched, uint32_t *errors)
{
    static const uint16_t xs[] = {0, 15, 16, 24, 111, 112, 319};
    static const uint8_t ys[] = {0, 7, 8, 16, 119, 231, 232, 239};
    const volatile uint16_t *const pixels = UncachedAddr(pressure_ram(address - 32));
    uint32_t hash = 2166136261u;
    for (unsigned i = 0; i < sizeof ys / sizeof *ys; ++i)
        for (unsigned j = 0; j < sizeof xs / sizeof *xs; ++j) {
            const unsigned x = xs[j], y = ys[i];
            const uint16_t value = pixels[16 + y * PRESS_WIDTH + x];
            const bool covered = drawn && x >= 16 && x < 112 && y >= 8 && y < 232;
            const bool changed = value != background;
            *touched += changed;
            *errors += changed != covered;
            hash = (hash ^ value) * 16777619u;
        }
    for (unsigned i = 0; i < 16; ++i) {
        *errors += pixels[i] != GUARD;
        *errors += pixels[16 + PRESS_PIXELS + i] != GUARD;
    }
    return hash;
}
