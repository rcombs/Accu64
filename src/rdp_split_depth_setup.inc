/* DSW split-plane video setup and generated texture primer. */

static volatile uint32_t *const vi = (void *)0xa4400000;
static volatile const uint32_t *const ri = (void *)0xa4700010;
static volatile const uint32_t *const ai = (void *)0xa4500000;
static volatile const uint32_t *const pi = (void *)0xa4600010;
static volatile const uint32_t *const si = (void *)0xa4800018;

static inline uint32_t *cached(uint32_t address)
{
    return (void *)(uintptr_t)(address | 0x80000000u);
}

static uint32_t hash(const volatile uint32_t *w, unsigned count)
{
    uint32_t h = 2166136261u;
    for (unsigned i = 0; i < count; ++i)
        h = (h ^ w[i]) * 16777619u;
    return h;
}

static bool quiet(void)
{
    return (*sp_status & 0xd) == 1 && !ai[1] && !(ai[3] & 0xc0000000u) && !((*pi | *si) & 3);
}

static bool setup_video(void)
{
    static const uint32_t mode[] = {
        0x13016, SCAN, PITCH, 1023, 0, 0x03e52239, 525, 3093, 0x0c150c15,
        0x006c02ec, 0x002501ff, 0x000e0204, 512, 1024,
    };
    uint32_t *const tex = cached(TEXTURE), *const scan = cached(SCAN);
    for (unsigned i = 0; i < 16; ++i)
        tex[i] = 0xd687d687;
    for (unsigned i = 0; i < PIXELS / 2; ++i)
        scan[i] = 0x39cf39cf;
    data_cache_hit_writeback(tex, 64);
    data_cache_hit_writeback(scan, PIXELS * 2);
    vi[0] = 0;
    for (unsigned i = 1; i < sizeof mode / sizeof *mode; ++i)
        if (i != 4)
            vi[i] = mode[i];
    dma_barrier();
    return accu_vi_start_scanout(mode[0], mode[9], mode[10]);
}

static bool prime_mode(uint32_t mode)
{
    const uint64_t combiner = RDPQ_COMBINER_TEX_SHADE;
    const uint32_t list[] = {
        0xe7000000, 0, 0xed000000, (PITCH * 4 << 12) | LINES * 4,
        0xff100000 | (PITCH - 1), COLOR, 0xfe000000, ZBUF, MODE_HI, mode,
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
        !(dpc[DPC_STATUS] & DPC_IDLE) && !(*mi_interrupt & MI_DP);
}

static bool prime(void)
{
    return prime_mode(MODE_LO);
}
