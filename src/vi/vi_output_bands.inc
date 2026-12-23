/* On-demand companions to 2708–2710. Hold the final VOS chart fixed
 * while changing the source of the missing 128 bytes. See
 * docs/vi-replicate.md for the quarter maps and the diagnostic port.
 * Each case starts from an explicit history, even after another test. */
enum vo_band {
    BAND_ORIGINAL = VO_VISUAL, BAND_CHANGED, BAND_PRIMED, BAND_DIRECT,
    BAND_TAG, BAND_DIRECT_TAG, BAND_ROW59, BAND_ROW29,
    BAND_MENU_RED, BAND_MENU_GREEN, BAND_ZERO_PAD, BAND_COLOR_PAD,
    BAND_GAMMA, BAND_STRIPES32
};

static bool vo_band_gamma(unsigned arg)
{
    return arg == BAND_ZERO_PAD || arg == BAND_COLOR_PAD || arg == BAND_GAMMA;
}

static uint32_t vo_tag_pixel(unsigned x)
{
    static const uint16_t colors[] = {0xf801,0x07c1,0x003f,0xffc1,0x07ff,0xf83f,0xffff,0x0001};
    uint32_t hash = x * 0x9e3779b9u;
    hash = (hash ^ (hash >> 16)) * 0x85ebca6bu;
    return colors[hash >> 29];
}

static uint32_t vo_prime_word(unsigned arg, unsigned word)
{
    static const uint16_t bars[] = {0xf801,0x07c1,0x003f,0xffc1,0x07ff,0xf83f,0xffff,0x0001};
    if (arg == BAND_PRIMED || arg == BAND_GAMMA) {
        unsigned c = word >= 32 && word < 64 ? bars[(word - 32) / 4] : 1;
        return c * 0x10001u;
    }
    if (arg == BAND_MENU_RED || arg == BAND_MENU_GREEN) return 0x003f003f;
    unsigned x = word * 2 + (arg == BAND_TAG ? 925 : 37);
    return (vo_tag_pixel(x) << 16) | vo_tag_pixel(x + 1);
}

/* Scan 2702 or 2707 first, including owned space for the entire final
 * fetch. The right half that survives the menu comes from this padding. */
static uint32_t vo_tail(unsigned arg, unsigned i)
{
    static const uint32_t changed[] = {
        0xf801003f,0x07c1ffff,0x00010001,0x07ff07ff,
        0xffc1ffc1,0xf83ff83f,0xffff0001,0xffff0001,
        0x003f003f,0x003f003f,0x07c107c1,0x07c107c1,
        0xf801f801,0xf801f801,0xffff07ff,0xffc1f83f
    };
    if (arg == BAND_ORIGINAL) return rdpf_guard(VO_PREFIX + 4800 + i, 7);
    if (arg == BAND_CHANGED) return changed[i];
    if (arg == BAND_ZERO_PAD) return 0;
    return i < 8 ? 0xf801f801 : 0x07c107c1;
}

static uint32_t vo_menu_word(unsigned arg)
{
    if (arg == BAND_MENU_RED) return 0xf801f801;
    if (arg == BAND_MENU_GREEN) return 0x07c107c1;
    return 0x08890889;
}

static uint32_t vo_expected_band(unsigned arg, unsigned i)
{
    static const uint16_t direct[] = {0xf801,0x07c1,0x003f,0xffff,0x07ff,0xf83f,0xffc1,0x0001};
    switch (arg) {
    case BAND_ORIGINAL: case BAND_CHANGED: case BAND_ZERO_PAD: case BAND_COLOR_PAD:
        return i < 16 ? vo_menu_word(arg) : vo_tail(arg, i - 16);
    case BAND_MENU_RED: case BAND_MENU_GREEN:
        return i < 16 ? vo_menu_word(arg) : 0x003f003f;
    case BAND_ROW59: return vo_prime_word(arg, 9504 / 2 + i);
    case BAND_ROW29: return vo_prime_word(arg, 9472 / 2 + i);
    case BAND_DIRECT: return i < 16 ? 0x00010001 : direct[(i - 16) / 2] * 0x10001u;
    case BAND_DIRECT_TAG:
        return (vo_tag_pixel(410 + 2*i) << 16) | vo_tag_pixel(411 + 2*i);
    case BAND_STRIPES32: return (i / 8) & 1 ? 0x00ffffe0 : 0xff00ffe0;
    default: return vo_prime_word(arg, 32 + i);
    }
}

static bool vo_prime_scan(struct vo_scan scan)
{
    if (!vo_start(scan)) return false;
    for (unsigned i = 0; i < 3; i++) {
        bool crossed = vo_field();
        semantic_check(&VO->log, 0x420, i, crossed, 1);
        if (!crossed) return false;
    }
    accu_vi_stop_scanout();
    return true;
}

static bool vo_chart_prime(unsigned arg)
{
    const bool wide = arg == BAND_ZERO_PAD || arg == BAND_COLOR_PAD;
    const unsigned tail = wide ? VO_WORDS : VO_PREFIX + 4800;
    /* Use the ordinary coverage renderer. Keep the two exported source
     * snapshots and command lists for the final chart alone. */
    VO->id = wide ? 2707 : 2702;
    VO->bpp = wide ? 32 : 16;
    VO->profile = 0;
    bool ok = vo_render();
    if (ok) vo_source(2, false);
    VO->id = 2703;
    VO->bpp = 16;
    VO->profile = vo_band_gamma(arg);
    VO->lists = 0;
    if (!ok) return false;
    for (unsigned i = 0; i < 16; i++) vo_frame()[tail+i] = vo_tail(arg,i);
    dma_barrier();
    struct vo_scan scan = {wide ? 0x3303 : 0x3202, PhysicalAddr(vo_frame()+VO_PREFIX),
                           160, 0x006c02ec, 256, 256,0};
    if (!vo_prime_scan(scan)) return false;
    for (unsigned i = 0; i < 16; i++)
        semantic_check(&VO->log, 0x421, i, vo_frame()[tail+i], vo_tail(arg,i));
    return true;
}

static bool vo_line_prime(unsigned arg, bool menu)
{
    volatile uint32_t *p = vo_frame() + VO_PREFIX;
    const bool large = arg == BAND_ROW29;
    struct vo_scan scan = {menu ? 0x3202 : 0x3302, PhysicalAddr(p),
        menu || large ? 320 : 160, menu ? 0x006c02ec : 0x008002e0,
        menu || large ? 512 : 256, large ? 128 : arg == BAND_ROW59 ? 256 : 0,0};
    /* Provide the full height, pitch and padding even for a repeated line. */
    for (unsigned i = 0; i < VO_WORDS - VO_PREFIX; i++)
        p[i] = menu ? vo_menu_word(arg) : vo_prime_word(arg,i);
    dma_barrier();
    if (!vo_prime_scan(scan)) return false;
    unsigned bad = 0;
    for (unsigned i = 0; i < VO_WORDS - VO_PREFIX; i++)
        bad += p[i] != (menu ? vo_menu_word(arg) : vo_prime_word(arg,i));
    semantic_check(&VO->log, 0x422, menu, bad, 0);
    return true;
}

static bool vo_prepare_band(unsigned arg)
{
    struct vo_banks *banks = vo_banks();
    if (arg == BAND_DIRECT || arg == BAND_DIRECT_TAG || arg == BAND_STRIPES32) {
        /* Borrow the stopped snapshot until the final scan finishes. */
        for (unsigned i = 0; i < 32; i++) {
            unsigned slot = 4*(i/2) + i%2;
            banks->stopped[slot] = vo_expected_band(arg,i);
        }
        vo_line(banks->prepared, banks->stopped);
    } else {
        const bool chart = arg == BAND_ORIGINAL || arg == BAND_CHANGED ||
                           arg == BAND_ZERO_PAD || arg == BAND_COLOR_PAD;
        data_cache_hit_writeback_invalidate(ACCU_SCRATCH(vi_output_frame), ACCU_vi_output_frame_BYTES);
        if (!(chart ? vo_chart_prime(arg) : vo_line_prime(arg,false))) return false;
        /* Resampling at the menu pitch replaces only the first quarter. */
        if ((chart || arg == BAND_MENU_RED || arg == BAND_MENU_GREEN) &&
            !vo_line_prime(arg,true)) return false;
        vo_line(banks->prepared,NULL);
    }
    for (unsigned i = 0; i < 32; i++)
        semantic_check(&VO->log, 0x423, i, banks->prepared[4*(i/2)+i%2], vo_expected_band(arg,i));
    return true;
}

static void vo_check_band(unsigned arg)
{
    struct vo_banks *banks = vo_banks();
    vo_line(banks->stopped,NULL);
    /* H start 108 (16-bit) or 63 (32-bit) suppresses the second fetch.
     * Check retained data and auxiliary slots, then the live last row. */
    for (unsigned i = 0; i < 64; i++)
        semantic_check(&VO->log, 0x424, i, banks->stopped[i], banks->prepared[i]);
    unsigned base = VO_PREFIX + 59 * (arg == BAND_STRIPES32 ? 160 : 80);
    for (unsigned i = 0; i < 32; i++)
        semantic_check(&VO->log, 0x425, i, banks->stopped[64+4*(i/2)+i%2], vo_frame()[base+i]);
}
