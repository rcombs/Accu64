/* Does a lane 3 store have a fixed delay after accounting for pixel
 * scaling? Race 16 extensions of the horizontal end against the same
 * line phase as the commit. All 17 results are visible in one field.
 * See docs/vi-output-banks.md and N64brew VI_H_VIDEO / VI_TEST_ADDR. */
struct vd_stamp { uint32_t offer, fence, current, horizontal; };
struct vd_visit {
    uint32_t lo,hi;
    struct vd_stamp stamp[17];
    uint32_t stop,control,line[128];
};
enum { VD_BYTES=VP_OFFSET+VO_LONG_HOLD*sizeof(struct vd_visit) };
_Static_assert((unsigned)VD_BYTES<=ACCU_probe_packet_BYTES && sizeof(struct vd_visit)==800,
               "deadline packet");
extern const uint32_t vo_deadline_image[];

static void vd_run(unsigned arg)
{
    /* Six NTSC lines take 6*3094*46875000/48681818 = 17875 Count
     * ticks nominally (VR4300 §6.3.3). Vary the gate and reverse the
     * end sweep to distinguish drift from a fixed delay. Keep the
     * split in a bank common to both formats at each scale. */
    static const unsigned increments[]={1024,512,256,64};
    const unsigned dx=increments[(arg>>2)&3];
    const unsigned gate=2390+8*(arg&3);
    const unsigned target=dx==64 ? 88 : 24;
    const unsigned start=dx==64 ? 172 : 140;
    const int step=arg&16 ? -1 : 1;
    const unsigned end=gate*4641/17875+4+(step<0 ? 15 : 0);
    const unsigned initial=(start<<16)|end, wide=(start<<16)|748;
    struct vo_banks *b=vo_banks();
    struct vd_visit *visits=(void *)(ACCU_SCRATCH(probe_packet)+VP_OFFSET);
    volatile uint32_t *p=vo_frame();
    VO->width=dx==1024 ? 640 : dx==512 ? 320 : 160;
    VO->height=99; VO->words=VB_WORDS; VO->control|=0x80;
    VO->witness[0]=gate; VO->witness[1]=target; VO->witness[2]=wide;
    VO->witness[3]=step;

    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(vi_output_frame),4*VB_WORDS);
    for (unsigned i=0;i<VB_WORDS;i++) p[i]=vb_source(i);
    dma_barrier();
    for (unsigned i=0;i<128;i++) b->stopped[i]=vb_seed(i);
    b->stopped[target]=b->stopped[target+1]=vb_pixel(64);
    b->stopped[target^64]=b->stopped[(target^64)+1]=vb_pixel(224);
    vo_line(b->prepared,b->stopped);
    accu_install_code((void *)VLC_CODE,vo_deadline_image,VLC_CODE_BYTES);
    vo_vi[14]=target;
    struct vo_scan scan={VO->control,PhysicalAddr(p+VB_PAD),VO->width,
                         initial,dx,0,0x002500eb};
    if (!vo_start(scan)) return;
    for (unsigned i=0;i<2;i++) if (!vo_field()) return;
    vo_ready();

    for (unsigned f=0;f<VO_LONG_HOLD;f++) {
        struct vd_visit *v=&visits[f];
        typedef unsigned (*worker)(struct vd_visit *,unsigned,int,unsigned);
        /* Four base-32 digits identify this exact hold and visit. */
        unsigned tag=f|((VO->bpp==32)<<9)|((arg&31)<<10);
        tag|=((tag^(tag>>5)^(tag>>10)^31)&31)<<15;
        v->control=((worker)VLC_CODE)(v,gate,step,(tag<<8)|target);
        if (!v->control) return;
        ++VO->fields_seen;
        vo_vi[9]=initial;
        dma_barrier();
        semantic_check(&VO->log,f,0x500,vo_vi[9],initial);
        vo_blank_line(v->line,NULL);
        if (f+1<VO_LONG_HOLD) {
            vo_blank_line(b->stopped,b->prepared);
            vo_vi[14]=target;
            vo_vi[0]=VO->control;
            dma_barrier();
        }
    }
    vo_vi[0]=0;
    dma_barrier();
    vo_line(b->stopped,NULL);

    /* Score the store schedule, window and full retained map. Whether
     * the extension won the race can only be seen in the capture. */
    for (unsigned f=0;f<VO_LONG_HOLD;f++) {
        const struct vd_visit *v=&visits[f];
        semantic_check(&VO->log,f,0x501,v->control,VO->control);
        semantic_check(&VO->log,f,0x502,v->stop,256);
        semantic_check(&VO->log,f,0x503,v->hi-v->lo<=128,1);
        for (unsigned i=0;i<17;i++) {
            const struct vd_stamp *s=&v->stamp[i];
            unsigned due=v->hi+gate+17875*i;
            semantic_check(&VO->log,f,0x510+i,s->current&1022,42+12*i);
            semantic_check(&VO->log,f,0x530+i,s->horizontal,wide);
            /* Count increments every two clocks. Bound the five-slot
             * poll and require the ordered read before the next line.
             * Its exact MMIO service time remains observational. */
            unsigned lag=s->offer-due;
            semantic_check(&VO->log,f,0x550+i,lag>=2 && lag<=4,1);
            semantic_check(&VO->log,f,0x570+i,
                s->fence-due>=lag && s->fence-due<2979-gate,1);
        }
        for (unsigned i=0;i<128;i++) {
            unsigned expected=i==target || i==target+1 ? 0xf7bdf7bd : b->prepared[i];
            semantic_check(&VO->log,f,0x590+i,v->line[i],expected);
        }
    }
    for (unsigned i=0;i<128;i++)
        semantic_check(&VO->log,0x610,i,b->stopped[i],visits[VO_LONG_HOLD-1].line[i]);
    unsigned bad=0;
    for (unsigned i=0;i<VB_WORDS;i++) bad+=p[i]!=vb_source(i);
    semantic_check(&VO->log,0x611,0,bad,0);
    for (unsigned i=1;i<14;i++) if (i!=4) semantic_check(&VO->log,0x611,i,vo_vi[i],VO->programmed[i]);
}
