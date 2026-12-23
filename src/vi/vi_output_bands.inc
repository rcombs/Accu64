/* On-demand companions to 2708–2710. Hold the final VOS chart fixed
 * while changing the source of the missing 128 bytes. See
 * docs/vi-replicate.md for the quarter maps and the diagnostic port.
 * Each case starts from an explicit history, even after another test. */
enum vo_band {
    BAND_ORIGINAL = VO_VISUAL, BAND_CHANGED, BAND_PRIMED, BAND_DIRECT,
    BAND_TAG, BAND_DIRECT_TAG, BAND_ROW59, BAND_ROW29,
    BAND_MENU_RED, BAND_MENU_GREEN, BAND_ZERO_PAD, BAND_COLOR_PAD,
    BAND_GAMMA, BAND_STRIPES32,
    BAND_H63=0x120, BAND_H64, BAND_DX512, BAND_DX513,
    BAND_MAGENTA, BAND_CYAN, BAND_RED_GREEN,
    BAND_H127=0x130, BAND_H128, BAND_16_DX512, BAND_16_DX513,
    BAND_GUARD_GREEN, BAND_GUARD_MAGENTA,
    BAND_FULL, BAND_ASCENDING, BAND_DESCENDING
};

static bool vo_prime32(unsigned arg)
{
    return arg >= BAND_H63 && arg <= BAND_RED_GREEN;
}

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
    /* Scan these bits as RGBA16. A surviving group is interpreted as
     * two magenta RGBA32 pixels by the final chart. */
    if (arg == BAND_CYAN) return 0x00ffffe0;
    if (arg == BAND_RED_GREEN) return (word / 4) & 1 ? 0x00ff00e0 : 0xff0000e0;
    if (vo_prime32(arg)) return 0xff00ffe0;
    static const uint16_t bars[] = {0xf801,0x07c1,0x003f,0xffc1,0x07ff,0xf83f,0xffff,0x0001};
    if (arg == BAND_PRIMED || arg == BAND_GAMMA) {
        unsigned c = word >= 32 && word < 64 ? bars[(word - 32) / 4] : 1;
        return c * 0x10001u;
    }
    if (arg == BAND_MENU_RED || arg == BAND_MENU_GREEN) return 0x003f003f;
    bool tagged = arg == BAND_TAG || (arg >= BAND_H127 && arg <= BAND_16_DX513);
    unsigned x = word * 2 + (tagged ? 925 : 37);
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
    if (arg == BAND_GUARD_GREEN) return 0x07c107c1;
    if (arg == BAND_GUARD_MAGENTA) return 0xf83ff83f;
    if (arg == BAND_ZERO_PAD) return 0;
    return i < 8 ? 0xf801f801 : 0x07c107c1;
}

static uint32_t vo_menu_word(unsigned arg)
{
    if (arg == BAND_MENU_RED) return 0xf801f801;
    if (arg == BAND_MENU_GREEN) return 0x07c107c1;
    return 0x08890889;
}

static uint32_t vo_lane_word(unsigned variant, unsigned word)
{
    unsigned x = 410 + 111*variant + 2*word;
    return (vo_tag_pixel(x) << 16) | vo_tag_pixel(x + 1);
}

static uint32_t vo_expected_band(unsigned arg, unsigned i)
{
    static const uint16_t direct[] = {0xf801,0x07c1,0x003f,0xffff,0x07ff,0xf83f,0xffc1,0x0001};
    switch (arg) {
    case BAND_GUARD_GREEN: case BAND_GUARD_MAGENTA:
    case BAND_ORIGINAL: case BAND_CHANGED: case BAND_ZERO_PAD: case BAND_COLOR_PAD:
        return i < 16 ? vo_menu_word(arg) : vo_tail(arg, i - 16);
    case BAND_MENU_RED: case BAND_MENU_GREEN:
        return i < 16 ? vo_menu_word(arg) : 0x003f003f;
    case BAND_ROW59: return vo_prime_word(arg, 9504 / 2 + i);
    case BAND_ROW29: return vo_prime_word(arg, 9472 / 2 + i);
    case BAND_DIRECT: return i < 16 ? 0x00010001 : direct[(i - 16) / 2] * 0x10001u;
    case BAND_DIRECT_TAG:
        return vo_lane_word(0,i);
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

static unsigned vo_lane_mask(unsigned variant, unsigned group)
{
    return !variant ? 3 : variant == 1 ? group/4 : 3-group/4;
}

static void vo_prepare_lanes(unsigned variant)
{
    struct vo_banks *banks = vo_banks();
    /* Recreate the lower bank left by the menu and previous pattern.
     * This makes each comparison independent of selection order. */
    uint32_t *seed = banks->stopped;
    for (unsigned g = 0; g < 16; g++) {
        for (unsigned lane = 0; lane < 2; lane++) {
            seed[4*g+lane] = g < 8 ? 0x08890889 :
                variant ? vo_lane_word(variant-1,2*g+lane) :
                g < 12 ? 0xf801f801 : 0x07c107c1;
        }
        seed[4*g+2] = g < 8 || !variant ? 0xff :
                      variant == 2 && g < 12 ? 0x57 : 0x50+g;
    }
    vo_line(banks->prepared,seed);
    vo_vi[0]=0x3880;
    dma_barrier();
    for (unsigned g = 0; g < 16; g++) {
        unsigned mask = vo_lane_mask(variant,g);
        for (unsigned lane = 0; lane < 4; lane++) {
            if (lane >= 2 && !(mask & (1u << (lane-2)))) continue;
            vo_vi[14]=4*g+lane;
            vo_vi[15]=lane < 2 ? vo_lane_word(variant,2*g+lane) : lane == 2 ? 0x50+g : 0;
        }
    }
    vo_line(banks->prepared,NULL);
    /* Only lane 3 commits. When lane 2 is omitted it comes from the
     * last group to stage it, even if that group never committed. */
    unsigned aux = 0;
    for (unsigned g = 0; g < 16; g++) {
        unsigned mask = vo_lane_mask(variant,g);
        if (mask & 1) aux = 0x50+g;
        for (unsigned lane = 0; lane < 4; lane++) {
            unsigned addr = 4*g+lane;
            uint32_t expected = !(mask & 2) ? seed[addr] :
                lane < 2 ? vo_lane_word(variant,2*g+lane) : lane == 2 ? aux : 0;
            semantic_check(&VO->log,0x423,addr,banks->prepared[addr],expected);
        }
    }
}

static bool vo_prepare_band(unsigned arg)
{
    struct vo_banks *banks = vo_banks();
    if (arg >= BAND_FULL && arg <= BAND_DESCENDING) {
        vo_prepare_lanes(arg-BAND_FULL);
        return true;
    }
    if (arg == BAND_DIRECT || arg == BAND_DIRECT_TAG || arg == BAND_STRIPES32) {
        /* Borrow the stopped snapshot until the final scan finishes. */
        for (unsigned i = 0; i < 32; i++) {
            unsigned slot = 4*(i/2) + i%2;
            banks->stopped[slot] = vo_expected_band(arg,i);
        }
        vo_line(banks->prepared, banks->stopped);
    } else {
        const bool chart = arg == BAND_ORIGINAL || arg == BAND_CHANGED ||
                           arg == BAND_GUARD_GREEN || arg == BAND_GUARD_MAGENTA ||
                           arg == BAND_ZERO_PAD || arg == BAND_COLOR_PAD;
        data_cache_hit_writeback_invalidate(ACCU_SCRATCH(vi_output_frame), ACCU_vi_output_frame_BYTES);
        if (!(chart ? vo_chart_prime(arg) : vo_line_prime(arg,false))) return false;
        /* Resampling at the menu pitch replaces only the first quarter. */
        if ((chart || arg == BAND_MENU_RED || arg == BAND_MENU_GREEN) &&
            !vo_line_prime(arg,true)) return false;
        vo_line(banks->prepared,NULL);
    }
    for (unsigned i = 0; i < 32; i++) {
        unsigned slot=4*(i/2)+i%2;
        semantic_check(&VO->log, 0x423, i, banks->prepared[slot], vo_expected_band(arg,i));
        if (vo_prime32(arg))
            semantic_check(&VO->log,0x423,32+i,banks->prepared[64+slot],vo_prime_word(arg,i));
    }
    return true;
}

static struct vo_scan vo_band_scan(unsigned arg)
{
    struct vo_scan scan={VO->control,PhysicalAddr(vo_frame()+VO_PREFIX),VO_WIDTH,
                         0x006c02ec,256,256,0};
    if (arg==BAND_STRIPES32 || arg==BAND_H63) scan.horizontal=0x003f02bf;
    if (arg==BAND_H64) scan.horizontal=0x004002c0;
    if (arg>=BAND_MAGENTA && arg<=BAND_RED_GREEN) scan.horizontal=0x003802b8;
    if (arg==BAND_H127) scan.horizontal=0x007f02ec;
    if (arg==BAND_H128) scan.horizontal=0x008002ec;
    if (arg==BAND_DX512 || arg==BAND_DX513 || arg==BAND_16_DX512 || arg==BAND_16_DX513) {
        /* View the same 160x60 source as 320x30. W=624 keeps the last
         * visible pixel inside this row even at increment 513. */
        scan.pitch=320;
        scan.horizontal=VO->bpp==32 ? 0x003802a8 : 0x006c02dc;
        scan.dx=arg==BAND_DX512 || arg==BAND_16_DX512 ? 512 : 513;
        scan.dy=128;
    }
    /* A complete final fetch can extend 32 words beyond the chart.
     * vo_render already guards the first 16. Own and clear the rest. */
    if (vo_prime32(arg)) {
        for (unsigned i=0;i<16;i++) vo_frame()[VO_WORDS+i]=0;
        dma_barrier();
    }
    return scan;
}

static void vo_check_band(unsigned arg)
{
    struct vo_banks *banks = vo_banks();
    vo_line(banks->stopped,NULL);
    if (vo_prime32(arg))
        for (unsigned i=0;i<16;i++)
            semantic_check(&VO->log,0x426,i,vo_frame()[VO_WORDS+i],0);
    /* Final complete fetches in 32-bit words relative to VI_ORIGIN.
     * See docs/vi-line-buffer.md for the alternating block order. */
    unsigned lower=0, upper=0;
    switch (arg) {
    case BAND_H64:      lower=59*160+160; upper=59*160+128; break;
    case BAND_DX513:    lower=29*320+288; upper=29*320+320; break;
    case BAND_H128:     lower=59*80+32;   upper=59*80+64;   break;
    case BAND_16_DX513: lower=29*160+160; upper=29*160+128; break;
    }
    if (lower) {
        for (unsigned i=0;i<32;i++) {
            unsigned slot=4*(i/2)+i%2;
            semantic_check(&VO->log,0x424,i,banks->stopped[slot],vo_frame()[VO_PREFIX+lower+i]);
            semantic_check(&VO->log,0x425,i,banks->stopped[64+slot],vo_frame()[VO_PREFIX+upper+i]);
        }
        return;
    }
    /* Early H start below the threshold suppresses the second fetch.
     * Check retained data and auxiliary slots, then the live last row. */
    for (unsigned i = 0; i < 64; i++)
        semantic_check(&VO->log, 0x424, i, banks->stopped[i], banks->prepared[i]);
    unsigned pixels = arg==BAND_DX512 || arg==BAND_16_DX512 ? 29*320 : 59*160;
    unsigned base = VO_PREFIX + (VO->bpp==32 ? pixels : pixels/2);
    for (unsigned i = 0; i < 32; i++)
        semantic_check(&VO->log, 0x425, i, banks->stopped[64+4*(i/2)+i%2], vo_frame()[base+i]);
}
