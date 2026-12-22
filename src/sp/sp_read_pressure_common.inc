/* Fixed scene, RWS source page and cached CPU sampler for the read-pressure scopes. */

static inline uint32_t *cached(unsigned address)
{
    return (void *)(uintptr_t)(0x80000000 | address);
}

static inline volatile uint32_t *ram(unsigned address)
{
    return UncachedAddr(cached(address));
}

static uint32_t hash(const volatile uint32_t *words, unsigned count)
{
    uint32_t h = 2166136261u;
    for (unsigned i = 0; i < count; ++i)
        h = (h ^ words[i]) * 16777619u;
    return h;
}

static bool quiet(void)
{
    volatile const uint32_t *const ai = (void *)0xa4500000;
    volatile const uint32_t *const pi = (void *)0xa4600010;
    volatile const uint32_t *const si = (void *)0xa4800018;
    return (sp[4] & 0xd) == 1 && !(sp[5] | sp[6]) && !ai[1] &&
        !(ai[3] & 0xc0000000u) && !((*pi | *si) & 3);
}

static bool video(unsigned horizontal)
{
    const uint32_t mode[] = {
        VI_CONTROL, SCAN, WIDTH, 1023, 0, 0x03e52239, 525, 3093, 0x0c150c15,
        horizontal, V_WINDOW, 0x000e0204, 512, 1024,
    };
    vi[0] = 0;
    for (unsigned i = 1; i < sizeof mode / sizeof *mode; ++i)
        if (i != 4)
            vi[i] = mode[i];
    dma_barrier();
    return accu_vi_start_scanout(mode[0], mode[9], mode[10]);
}

static void surface(unsigned address, unsigned value)
{
    data_cache_hit_writeback_invalidate(cached(address) - 8, (PIXELS / 2 + 16) * 4);
    volatile uint32_t *const base = ram(address - 32);
    for (unsigned i = 0; i < GUARD_PIXELS / 2; ++i)
        base[i] = base[(PIXELS + GUARD_PIXELS) / 2 + i] = PIXEL_GUARD * 0x10001u;
    for (unsigned i = 0; i < PIXELS / 2; ++i)
        base[GUARD_PIXELS / 2 + i] = value * 0x10001u;
}

static bool prime_draw(void)
{
    /* The resident texture and generated 20 by 20 shaded Z draw use the
     * CRP1/SCA1 list shape and physical addresses. */
    const uint64_t combiner = RDPQ_COMBINER_TEX_SHADE;
    const uint32_t words[] = {
        0xe7000000, 0, 0xed000000, (WIDTH * 4 << 12) | HEIGHT * 4,
        0xff100000 | (WIDTH - 1), COLOR, 0xfe000000, DEPTH,
        0xef882c3f, 0x00442478, 0xfd100007, TEXTURE, 0xf5100000, 0x07000000,
        0xe6000000, 0, 0xf3000000, 0x07007000, 0xe7000000, 0,
        0xf5100400, 0x00080200, 0xf2000000, 0x0001c000,
        0xfc000000 | ((combiner >> 32) & 0xffffff), (uint32_t)combiner, 0xe9000000, 0,
    };
    memcpy(cached(PRIMER), words, sizeof words);
    data_cache_hit_writeback(cached(PRIMER), sizeof words);
    dma_barrier();
    dpc[DPC_START] = PRIMER;
    dpc[DPC_END] = PRIMER + sizeof words;
    dma_barrier();
    const bool complete = accu_rdp_wait_dp();
    *mi_mode = 0x800;
    dma_barrier();
    return complete && !(*mi_interrupt & MI_DP) && dpc[DPC_CURRENT] == PRIMER + sizeof words &&
        !(dpc[DPC_STATUS] & DPC_IDLE);
}

static void plan_draw(void)
{
    enum { TOP = 8 * 4, BOTTOM = 28 * 4, LEFT = 16 << 16, RIGHT = 36 << 16 };
    static const uint32_t triangle[DRAW_WORDS] = {
        [0] = 0x0f800000 | BOTTOM, [1] = (BOTTOM << 16) | TOP,
        [2] = RIGHT, [4] = LEFT, [6] = RIGHT,
        [8] = 0x00f00000, [9] = 0x000000ff, [25] = 0x00010000, [40] = 0x59000000,
    };
    uint32_t *const list = cached(COMMAND);
    for (unsigned i = 0; i < DRAWS; ++i)
        memcpy(list + i * DRAW_WORDS, triangle, sizeof triangle);
    list[COMMAND_WORDS - 2] = 0xe9000000;
    list[COMMAND_WORDS - 1] = 0;
    data_cache_hit_writeback(list, COMMAND_WORDS * 4);
}

static unsigned source_for(unsigned i)
{
    return SOURCE ^ ((i & 1) * SOURCE_TOGGLE);
}

static uint32_t source_word(unsigned address)
{
    const unsigned offset = address - SOURCE_PAGE;
    return 0x367e194du ^ ((offset / RWS_STRIDE) * 0x13579bdfu) ^ ((offset % RWS_STRIDE / 4) * 0x01000101u);
}

static void seed_line(unsigned address, unsigned link)
{
    data_cache_hit_writeback_invalidate(cached(address), 16);
    volatile uint32_t *const word = ram(address);
    word[0] = 0x80000000 | link;
    word[1] = 0;
    word[2] = GUARD;
    word[3] = GUARD ^ address;
}

static void stage_cpu(const struct row *r, unsigned end)
{
    const unsigned second = r->clean ? CPU_ALIAS : CPU_HOT;
    seed_line(CPU_FIRST, second);
    seed_line(second, CPU_FIRST);
    seed_line(CPU_SINK, 0);
    CLOCK = (struct sca_clock){
        .end = end, .first = 0x80000000 | CPU_FIRST, .second = 0x80000000 | second,
        .store = 0x80000000 | CPU_SINK, .observer = r->treatment == DRAW_IRQ,
        .reserved = {r->treatment == CLOSED, 0},
    };
    dma_barrier();
}

static bool check_cpu(struct row *r)
{
    const struct sca_clock *const c = &r->clock;
    const unsigned second = r->clean ? CPU_ALIAS : CPU_HOT;
    const uint32_t second_tag = ((second >> 4) & 0xffffff00) | 0xc0;
    const uint32_t first_tag = r->clean ? second_tag : ((CPU_FIRST >> 4) & 0xffffff00) | 0xc0;
    bool good = c->iterations && c->next == c->first &&
        (c->pre_tags[0] & 0xffffffc0) == first_tag && (c->post_tags[0] & 0xffffffc0) == first_tag &&
        (c->pre_tags[1] & 0xffffffc0) == second_tag && (c->post_tags[1] & 0xffffffc0) == second_tag;
    data_cache_hit_writeback(cached(CPU_SINK), 16);
    dma_barrier();
    r->cpu_backing = ram(CPU_SINK)[1];
    const unsigned address[] = {CPU_FIRST, second, CPU_SINK};
    const uint32_t next[] = {c->second, c->first, 0x80000000};
    for (unsigned i = 0; i < 3; ++i) {
        const volatile uint32_t *const words = ram(address[i]);
        good &= words[0] == next[i] && words[1] == (i == 2 ? c->iterations : 0) &&
            words[2] == GUARD && words[3] == (GUARD ^ address[i]);
    }
    return good;
}

static bool check_surfaces(struct row *r, bool draw)
{
    const volatile uint16_t *const c = (const volatile uint16_t *)ram(COLOR - 32);
    const volatile uint16_t *const z = (const volatile uint16_t *)ram(DEPTH - 32);
    for (unsigned i = 0; i < PIXELS; ++i) {
        r->color_touched += c[GUARD_PIXELS + i] != BG;
        r->depth_touched += z[GUARD_PIXELS + i] != FAR_Z;
    }
    for (unsigned i = 0; i < GUARD_PIXELS; ++i) {
        r->guards += c[i] != PIXEL_GUARD || z[i] != PIXEL_GUARD;
        r->guards += c[PIXELS + GUARD_PIXELS + i] != PIXEL_GUARD || z[PIXELS + GUARD_PIXELS + i] != PIXEL_GUARD;
    }
    r->color_hash = hash(ram(COLOR), PIXELS / 2);
    r->depth_hash = hash(ram(DEPTH), PIXELS / 2);
    const unsigned touched = draw ? 20 * 20 : 0;
    return !r->guards && r->color_touched == touched && r->depth_touched == touched;
}

static struct sp_state state(void)
{
    return (struct sp_state){sp[4], *pc & 0xffc, sp[0], sp[1], sp[2], sp[3]};
}

static bool park_dpc(void)
{
    dpc[DPC_START] = COMMAND;
    dpc[DPC_END] = COMMAND;
    *mi_mask = 0x556; /* Observe only MI.SP through Cause.IP2. */
    dma_barrier();
    const uint32_t start = TICKS_READ();
    while (TICKS_READ() - start < TICKS_FROM_MS(3))
        if (dpc[DPC_CURRENT] == COMMAND && !(dpc[DPC_STATUS] & (DPC_IDLE & ~0x20)))
            return *mi_mask == MI_SP && !(*mi_interrupt & (MI_SP | MI_DP));
    return false;
}

static bool phase_ok(const struct sca_clock *c, bool draw, bool closed)
{
    if (closed && (c->reserved[1] == c->reserved[0] || c->reserved[1] - c->reserved[0] > 64 ||
                   c->release_lo - c->reserved[1] < 10020 || c->release_hi - c->reserved[0] > 10140))
        return false;
    return c->stage == (draw ? 7 : 3) && c->previous == SCA_LINE - 2 && c->beam == SCA_LINE &&
        c->edge_hi - c->edge_lo < 128 && c->offer_lo - c->edge_hi >= SCA_END_AGE &&
        c->offer_lo - c->edge_hi < SCA_END_AGE + 32 && c->offer_hi - c->offer_lo < 64 &&
        c->release_lo - c->edge_hi >= SCA_SP_AGE && c->release_lo - c->edge_hi < SCA_SP_AGE + 32 &&
        c->release_hi - c->release_lo < 64 && c->sp_first_hi - c->release_hi < SCA_LIMIT &&
        c->sp_first_hi - c->sp_last_lo < 1024 && c->current.lo - c->sp_first_hi < 128;
}

