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
