/* What drives the DAC when line-buffer writes are inhibited? The single
 * line matches 2841, without latency sampling. Widen V independently of
 * the source, seed, scale and control bits. The RGBA16 controls localize
 * the slot addressed by 2720. See docs/vi-output-banks.md. */
enum { VB_PAD=512, VB_WORDS=5120, VB_TARGET=24, VB_LINE=0x00a100a3 };

static uint32_t vb_pixel(unsigned g)
{
    if (VO->bpp==32) return g*0x01010100u | 0xff;
    return ((g/8)*0x842+1)*0x10001u;
}

static uint32_t vb_seed(unsigned slot)
{
    if (slot%4>=2) return slot%4==2 ? 0xff : 0;
    unsigned word=slot/4*2 + slot%4;
    if (VO->bpp==16 && slot/4==VB_TARGET/4)
        return vb_pixel(VO->parameter&4 ? 240 : 8);
    /* Non-palindromic, four-word cells. The second bank is not the
     * complement of the first. Reverse the banks without changing RAM. */
    unsigned bank=word/32;
    if (VO->bpp==32 && (VO->parameter&4)) bank^=1;
    unsigned bits=bank ? 0x2c : 0xd2;
    return vb_pixel(bits >> (word%32/4) & 1 ? 224 : 32);
}

static uint32_t vb_source(unsigned i)
{
    unsigned block=(i-VB_PAD)/4;
    if (i<VB_PAD || i>=VB_PAD+512) return 0x76540001u ^ (i<<1);
    unsigned hash=block*0x9e3779b9u;
    unsigned g=40+56*((hash^(hash>>13))>>30);
    if (VO->bpp==32 && (VO->parameter&2)) g=248-g;
    return vb_pixel(g);
}

static void vb_run(unsigned arg)
{
    const bool target=VO->bpp==16, tall=arg&8;
    struct vo_banks *banks=vo_banks();
    volatile uint32_t *frame=vo_frame();
    VO->width=target ? 160 : 320;
    VO->height=target ? 63 : tall ? 237 : 1;
    VO->words=VB_WORDS;
    VO->control|=(arg&1 ? 0x800 : 0) | (target && (arg&2) ? 0x80 : 0);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(vi_output_frame),ACCU_vi_output_frame_BYTES);
    for (unsigned i=0;i<VB_WORDS;i++) frame[i]=vb_source(i);
    dma_barrier();
    for (unsigned i=0;i<128;i++) banks->stopped[i]=vb_seed(i);
    vo_line(banks->prepared,banks->stopped);
    struct vo_scan scan={VO->control,PhysicalAddr(frame+VB_PAD),VO->width,
        target ? 0x007f02df : 0x006c02ec,target ? 256 : 512,0,
        target ? 0x002500a3 : tall ? 0x002501ff : VB_LINE};
    for (unsigned pass=0;pass<2;pass++) {
        unsigned bad=0;
        uint32_t hash=0;
        for (unsigned i=0;i<VB_WORDS;i++) {
            uint32_t actual=frame[i];
            bad+=actual!=vb_source(i);
            hash=hash*33+actual;
        }
        VO->witness[pass]=hash;
        semantic_check(&VO->log,0x440,pass,bad,0);
        if (pass) break;
        if (!vo_video(scan)) return;
        accu_vi_stop_scanout();
        vo_line(banks->stopped,NULL);
    }
    /* The TEST_MODE variants are exploratory. Record all slots even
     * when the reference map does not establish their values. */
    if (VO->control&0x80) return;
    for (unsigned i=0;i<128;i++) {
        uint32_t expected=vb_seed(i);
        if (!(VO->control&0x800) && (!target || i>=64)) {
            unsigned first=target ? 0 : 288;
            unsigned offset=(i-(target ? 64 : 0))/4*2+i%4;
            if (i%4<2) expected=vb_source(VB_PAD+first+offset);
            /* CPU writes duplicate each halfword LSB into its hidden
             * pair. Even green, odd alpha in each RGBA32 source word. */
            else if (i%4==2 && !target) expected=0x33;
        }
        semantic_check(&VO->log,0x441,i,banks->stopped[i],expected);
    }
}
