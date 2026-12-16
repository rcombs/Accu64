static volatile uint32_t *const sp = (void *)0xa4040000;
static volatile uint32_t *const dmem = (void *)0xa4000000;
static volatile uint32_t *const imem = (void *)0xa4001000;
static volatile uint32_t *const pc = (void *)0xa4080000;
static volatile uint32_t *const dp = (void *)0xa4100000;
static volatile uint32_t *const vi = (void *)0xa4400000;
static volatile uint32_t *const mi_mask = (void *)0xa430000c;
static volatile const uint32_t *const mi = (void *)0xa4300008;
static volatile const uint32_t *const ri = (void *)0xa4700010;

static inline uint32_t *cached(uint32_t address)
{
    return (void *)(uintptr_t)(0x80000000 | address);
}

static inline volatile uint32_t *ram(uint32_t address)
{
    return UncachedAddr(cached(address));
}

static inline void fence(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static inline bool parked(void)
{
    return dp[0] == PARKED_DPC && dp[1] == PARKED_DPC && dp[2] == PARKED_DPC && !(dp[3] & DPC_BUSY);
}

static inline bool other_devices_quiet(void)
{
    volatile const uint32_t *const ai = (void *)0xa4500000;
    volatile const uint32_t *const pi = (void *)0xa4600010, *const si = (void *)0xa4800018;
    return !ai[1] && !(ai[3] & 0xc0000000u) && !((*pi | *si) & 3);
}

static struct sp_state sp_snapshot(void)
{
    return (struct sp_state){sp[4], *pc & 0xffc, sp[0], sp[1], sp[2], sp[3]};
}

static bool configure(void)
{
    const uint32_t mode[] = {
        PIXEL_CONTROL, CLOSED_ORIGIN, 320, 1023, 0, 0x03e52239,
        525, 3093, 0x0c150c15, 0, WINDOW, 0x000e0204, 512, 1024,
    };
    vi[0] = 0;
    for (unsigned i = 1; i < sizeof mode / sizeof *mode; ++i)
        if (i != 4)
            vi[i] = mode[i];
    if (!accu_vi_start_scanout(mode[0], 0, mode[10]))
        return false;

    *mi_mask = 0x556; /* Enable only SP in the device mask. */
    dp[0] = PARKED_DPC;
    dp[1] = PARKED_DPC;
    fence();
    const uint32_t start = TICKS_READ();
    while (!parked() && TICKS_READ() - start < TICKS_FROM_MS(3)) {}
    return parked() && *mi_mask == MI_SP && other_devices_quiet();
}
