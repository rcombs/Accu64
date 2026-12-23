static PTP_CODE uint32_t ptp_source(void)
{
    uint32_t *const source = (void *)(uintptr_t)(0x80000000u | PTP_SOURCE);
    const unsigned words = LB_LONG_BYTES / 4;
    source[-2] = source[-1] = source[words] = source[words + 1] = LB_SOURCE_GUARD;
    for (unsigned i = 0; i < words; ++i)
        source[i] = i < 2 ? 0xffffffffu : (i + 1) * 0x13579bdfu;
    data_cache_hit_writeback_invalidate(source - 2, LB_LONG_BYTES + 16);
    return hash(UncachedAddr(source), words);
}

static PTP_CODE bool ptp_prime_height(uint32_t *primer_hash, unsigned height)
{
    const uint32_t extent = (((PTP_PITCH - 1) * 4) << 12) | ((height - 1) * 4);
    const uint64_t combiner = RDPQ_COMBINER_TEX_SHADE;
    const uint32_t commands[] = {
        0xe7000000, 0, 0xed000000, (PTP_PITCH * 4 << 12) | height * 4,
        0xef300000, 0, PTP_RGBA16, PTP_COLOR,
        0xf7000000, BG * 0x10001u, 0xf6000000 | extent, 0,
        0xe7000000, 0, 0xef882c3f, MTE_RENDER_MODE,
        0xfd100000, PTP_SOURCE, 0xf5100000, 0x07000000,
        0xe6000000, 0, 0xf3000000, 0x07000000 | ((LB_LONG_BYTES / 2 - 1) << 12) | LB_LONG_DXT,
        0xe7000000, 0, 0xf5100400, 0x00080200, 0xf2000000, 0x0001c01c,
        0xfc000000 | ((combiner >> 32) & 0xffffff), (uint32_t)combiner, 0xe9000000, 0,
    };
    _Static_assert(sizeof commands <= FOOTPRINT_FILL_COMMANDS * 8, "PTP1 primer capacity");
    uint16_t *const color = footprint_surface(PTP_COLOR);
    data_cache_hit_writeback_invalidate(color, (PTP_PITCH * height + 2 * GUARDS) * 2);
    volatile uint16_t *const c = UncachedAddr(color);
    for (unsigned i = 0; i < GUARDS; ++i)
        c[i] = c[GUARDS + PTP_PITCH * height + i] = GUARD;
    memcpy(PRIMER, commands, sizeof commands);
    data_cache_hit_writeback(PRIMER, sizeof commands);
    *primer_hash = hash(UncachedAddr(PRIMER), sizeof commands / 4);
    fence();
    dp[0] = PhysicalAddr(PRIMER);
    dp[1] = PhysicalAddr(PRIMER) + sizeof commands;
    fence();
    if (!accu_rdp_wait_dp())
        return false;
    *mi_mode = 0x800;
    fence();
    return !(*mi & MI_DP) && dp[2] == PhysicalAddr(PRIMER) + sizeof commands &&
           !(dp[3] & (DPC_IDLE_MASK | MTC_TMEM_BUSY)) && c[GUARDS] == BG;
}
