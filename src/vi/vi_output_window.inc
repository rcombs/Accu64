/* Horizontal blanking experiment, docs/vi-output-blanking.md. Each
 * setting is a single static hold. Window motion is measured against
 * interior Gray-code transitions, never by aligning to the visible box.
 * The wide chart and the RDP chart are alternatives in the same scratch. */
enum {
    WIN_PITCH = 736, WIN_ROWS = 248, WIN_HEIGHT = 240,
    ACCU_vo_window_OFFSET = 0x8000, ACCU_vo_window_BYTES = WIN_PITCH * WIN_ROWS * 4
};
ACCU_SCRATCH_CHECK(vo_window, WIN_PITCH * WIN_ROWS * 4, 64);
ACCU_SCRATCH_BEFORE(rdpf_live, vo_window);
ACCU_SCRATCH_BEFORE(vo_window, probe_packet);

enum vo_pattern { GRAY_CODE, SHORT_TAG, FLAT, BLACK };
struct vo_window_case {
    unsigned start, end, dx, offset, tag;
    enum vo_pattern pattern;
};

/* The parameter ranges in the test descriptors admit only these cases.
 * Keep the chart fixed across a sweep apart from the identification strip. */
static struct vo_window_case vo_geometry(unsigned arg)
{
    static const uint16_t increments[] = {
        1024,256,300,320,341,342,384,400,448,480,500,511,512,513,514,520,540,
        576,600,640,682,683,700,716,768,796,800,852,896,920,960,1000,1023
    };
    static const uint16_t offsets[] = {0,1,256,511,512,513,768,1023,1024,1536,2048,3072};
    /* Append single-dot steps near the observed cutoffs so the original
     * sweep selectors keep their meanings. */
    static const uint16_t left[] = {160,140,120,116,112,108,104,100,96,92,88,84,80,76,72,68,64,60,56,52,48,
                                    107,106,105};
    static const uint16_t right[] = {670,700,720,732,740,744,748,752,756,760,764,768,772,
                                     776,780,784,788,792,796,800,804,808,812,816,820,757,758,759};
    struct vo_window_case w = {200,600,1024,0,(arg * 37 + 73) & 255,GRAY_CODE};
    if (arg < 0x300) {
        switch (arg) {
        case 0x201: w.start=140; w.end=676; w.tag=84; break;
        case 0x202: w.start=201; w.tag=75; break;
        case 0x203: w.end=601; w.tag=66; break;
        case 0x204: w.start=232; w.end=632; w.tag=105; break;
        case 0x205: w.pattern=BLACK; break;
        case 0x206: w.pattern=FLAT; break;
        case 0x207: w.dx=512; break;
        case 0x208: w.dx=513; break;
        case 0x209: w.offset=2048; break;
        case 0x20a: w.offset=512; break;
        /* Check both margins together after the single-edge sweeps. */
        case 0x20b: w.start=108; w.end=748; break;
        case 0x20c: w.start=105; w.end=759; break;
        case 0x20d: w.start=104; w.end=760; break;
        }
    } else if (arg < 0x400) {
        static const uint16_t starts[] = {320,321,448,449};
        w.start = starts[(arg-0x300)/32];
        w.end = w.start + (arg&31);
        w.pattern = FLAT;
    } else if (arg < 0x430) {
        w.dx = increments[arg-0x400];
        w.pattern = SHORT_TAG;
    } else if (arg < 0x500) {
        w.dx = arg < 0x440 ? 1024 : arg < 0x450 ? 512 : 768;
        w.offset = offsets[arg&15];
        w.pattern = SHORT_TAG;
    } else if (arg < 0x540) {
        w.start = 184 + arg-0x500;
    } else if (arg < 0x580) {
        w.end = 584 + arg-0x540;
    } else if (arg < 0x600) {
        w.start = 168 + arg-0x580;
        w.end = w.start + 400;
    } else if (arg < 0x620) {
        w.start = left[arg-0x600];
    } else if (arg < 0x700) {
        w.end = right[arg-0x620];
    } else {
        w.dx = 511 + (arg-0x700)/32;
        w.start = w.dx == 512 && VO->aa != 1 ? 321 : 320;
        w.end = w.start + (arg&31);
        w.pattern = FLAT;
    }
    return w;
}

static unsigned vo_luma(const struct vo_window_case *w, unsigned x, unsigned y)
{
    if (w->pattern == BLACK) return 0;
    if (y >= 12 && y < 26) {
        unsigned cell = w->pattern == SHORT_TAG ? 5 : 10;
        if (x < 24 || x >= 24 + 12*cell) return 0;
        return ((0xa00 | w->tag) >> ((x-24)/cell)) & 1 ? 208 : 0;
    }
    if (w->pattern == FLAT) return 200;
    if (y < 12) return 0;
    if (y < 44) return 200;
    if (y < 52) return 0;
    if (y < 60) return 104;
    if (y < 68) return (x>=14 && x<26) || (x>=42 && x<48) || (x>=64 && x%64<16) ? 200 : 0;
    if (y < 208) {
        unsigned band = (y-68)/7;
        return (((x ^ (x>>1)) >> (band/2)) ^ band) & 1 ? 200 : 0;
    }
    if (y < 218) return x>=64 && x<128 ? 200 : 0;
    if (y < 228) return x>=64 && x<128 ? 0 : 200;
    return (x ^ (y>=234)) & 1 ? 200 : 0;
}

static uint32_t vo_window_word(const struct vo_window_case *w, unsigned i)
{
    const unsigned pixels = 32/VO->bpp;
    unsigned x = i*pixels % WIN_PITCH, y = i*pixels / WIN_PITCH;
    if (y >= WIN_ROWS) return 0x5a17deadu ^ i;
    /* Four guard rows on both sides of the source, including AA halos. */
    if (y < 4 || y >= WIN_HEIGHT+4) return 0x3d591cabu ^ i;
    unsigned g = vo_luma(w,x,y-4);
    if (pixels == 1) return g*0x01010100u | 0xff;
    unsigned h = vo_luma(w,x+1,y-4);
    return ((g/8*0x842+1)<<16) | (h/8*0x842+1);
}

static void vo_window(unsigned arg)
{
    const struct vo_window_case w = vo_geometry(arg);
    struct vo_banks *banks = vo_banks();
    volatile uint32_t *frame = UncachedAddr(ACCU_SCRATCH(vo_window));
    VO->width = WIN_PITCH;
    VO->height = WIN_HEIGHT;
    VO->words = WIN_PITCH * WIN_ROWS;
    VO->profile = w.tag;
    VO->witness[2] = w.pattern;
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(vo_window), ACCU_vo_window_BYTES);
    for (unsigned i = 0; i < VO->words; i++) frame[i] = vo_window_word(&w,i);
    dma_barrier();

    /* A dark short window is ambiguous without evidence of a fetch.
     * Start with two verified zero banks, independent of previous output. */
    vo_line(banks->prepared,banks->stopped);
    for (unsigned pass = 0; pass < 2; pass++) {
        unsigned bad = 0;
        uint32_t hash = 0;
        for (unsigned i = 0; i < VO->words; i++) {
            uint32_t actual = frame[i];
            bad += actual != vo_window_word(&w,i);
            hash = hash*33 + actual;
        }
        VO->witness[pass] = hash;
        semantic_check(&VO->log,0x430,pass,bad,0);
        if (pass) break;
        struct vo_scan scan = {VO->control, PhysicalAddr(frame)+4*WIN_PITCH*(VO->bpp/8),
                               WIN_PITCH, (w.start<<16)|w.end, (w.offset<<16)|w.dx, 1024,0};
        if (!vo_video(scan)) return;
        accu_vi_stop_scanout();
        vo_line(banks->stopped,NULL);
    }
    /* Replicate RGBA32, W+2 < 32. Only the initial block is eligible
     * (vi-line-buffer.md). Do not infer light output from its presence. */
    if (VO->control == 0x3303 && w.end-w.start < 30) {
        for (unsigned i = 0; i < 64; i++) {
            semantic_check(&VO->log,0x431,i,banks->stopped[i],0);
            if (i%4 < 2) semantic_check(&VO->log,0x432,i,banks->stopped[64+i],0xc8c8c8ff);
        }
    }
}
