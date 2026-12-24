/* Can the VI compare interrupt give a finer reference for the live
 * commit? Compare a settled ACK, an ACK straddling compare, and lane
 * 3. See #1584, VR4300 §§6.3.3, 6.3.6, 6.4.18 and VI_CURRENT. */
struct viq_event {
    uint32_t open, close, rise[8];
    uint32_t prior, offer, end, post[8];
    uint32_t current, mi, cause, compare, gate;
};
struct viq_visit {
    struct viq_event event[3];
    uint32_t stop, control, line[128];
};
enum { VIQ_BYTES=VP_OFFSET+VO_LONG_HOLD*sizeof(struct viq_visit) };
_Static_assert(sizeof(struct viq_event)==104 && sizeof(struct viq_visit)==832 &&
               (unsigned)VIQ_BYTES<=ACCU_probe_packet_BYTES &&
               ACCU_SCRATCH_BASE+ACCU_vi_service_code_OFFSET==0x801a2800 &&
               ACCU_vi_service_code_BYTES==2048,"VI interrupt capture layout");
ACCU_SCRATCH_BEFORE(rdpf_source,vi_service_code);
ACCU_SCRATCH_BEFORE(vi_service_code,rdpf_palette);
extern const uint32_t vo_irq_image[];

static unsigned viq_race(unsigned phase)
{
    /* Two controls 128 Count either side of compare. Even 500 ppm
     * over six lines moves the target by less than nine Count. */
    unsigned slot=phase%64;
    return 17875+(slot==0 ? -128 : slot==63 ? 128 : (int)slot-40);
}

static void viq_grade(const struct viq_visit *visits,unsigned arg,unsigned target)
{
    const struct vo_banks *b=vo_banks();
    for (unsigned f=0;f<VO_LONG_HOLD;f++) {
        const struct viq_visit *v=&visits[f];
        const unsigned phase=arg&16 ? 299-f : f;
        semantic_check(&VO->log,f,0x700,v->control,VO->control);
        semantic_check(&VO->log,f,0x701,v->stop,256);
        for (unsigned j=0;j<3;j++) {
            const struct viq_event *e=&v->event[j];
            unsigned code=0x710+16*j;
            unsigned beam=j==0 ? 42 : j==1 ? 54 : 234;
            semantic_check(&VO->log,f,code,e->compare,beam);
            semantic_check(&VO->log,f,code+1,e->current&1022,beam);
            semantic_check(&VO->log,f,code+2,(e->cause>>10)&1,(e->mi>>3)&1);
            if (j!=1) {
                semantic_check(&VO->log,f,code+3,e->mi&8,j==2 ? 8 : 0);
                semantic_check(&VO->log,f,code+4,e->rise[7]&1024,1024);
                /* Nine issue slots between Count reads, one tick every
                 * two clocks. A latched IRQ stays high until ACK. */
                unsigned span=e->close-e->open;
                semantic_check(&VO->log,f,code+5,span==4 || span==5,1);
                unsigned dropped=0;
                for (unsigned k=1;k<8;k++) dropped|=e->rise[k-1]&~e->rise[k];
                semantic_check(&VO->log,f,code+6,dropped&1024,0);
            }
            if (j==1 && (phase%64==0 || phase%64==63))
                semantic_check(&VO->log,f,code+10,e->mi&8,phase%64==0 ? 8 : 0);
            if (!j) {
                unsigned rose=0;
                for (unsigned k=1;k<8;k++) rose|=~e->post[k-1]&e->post[k];
                semantic_check(&VO->log,f,code+11,rose&1024,0);
            }
            /* Count samples 26 instructions apart enclose the isolated
             * store and post burst. No dependent use or ordered read. */
            semantic_check(&VO->log,f,code+12,e->end-e->offer,13);
            unsigned due=j==1 ? v->event[0].open+viq_race(phase) :
                                e->open+VO->witness[0]+(13*phase)%32;
            semantic_check(&VO->log,f,code+7,e->gate,due);
            unsigned lag=e->prior-due;
            semantic_check(&VO->log,f,code+8,lag>=2 && lag<=4,1);
            semantic_check(&VO->log,f,code+9,e->offer-e->prior<=1,1);
            /* The precise ACK crossover and propagation are observations.
             * An unrelated lane commit cannot acknowledge the IRQ. */
            if (j==2) for (unsigned k=0;k<8;k++)
                semantic_check(&VO->log,f,0x740+k,e->post[k]&1024,1024);
        }
        for (unsigned i=0;i<128;i++) {
            unsigned expected=i==target || i==target+1 ? 0xf7bdf7bd : b->prepared[i];
            semantic_check(&VO->log,f,0x750+i,v->line[i],expected);
        }
    }
    for (unsigned i=0;i<128;i++)
        semantic_check(&VO->log,0x800,i,b->stopped[i],visits[VO_LONG_HOLD-1].line[i]);
    unsigned bad=0;
    volatile uint32_t *p=vo_frame();
    for (unsigned i=0;i<VB_WORDS;i++) bad+=p[i]!=vb_source(i);
    semantic_check(&VO->log,0x801,0,bad,0);
    for (unsigned i=1;i<14;i++) if (i!=4) semantic_check(&VO->log,0x801,i,vo_vi[i],VO->programmed[i]);
}

static void viq_run(unsigned arg)
{
    static const unsigned increments[]={1024,512,256,64};
    const unsigned dx=increments[(arg>>2)&3], target=dx==64 ? 88 : 24;
    const unsigned start=dx==64 ? 172 : 140, gate=2384+8*(arg&3);
    struct vo_banks *b=vo_banks();
    struct viq_visit *visits=(void *)(ACCU_SCRATCH(probe_packet)+VP_OFFSET);
    volatile uint32_t *p=vo_frame(), *mask=(void *)0xa430000c;
    VO->width=dx==1024 ? 640 : dx==512 ? 320 : 160;
    VO->height=99; VO->words=VB_WORDS; VO->control|=0x80;
    VO->witness[0]=gate; VO->witness[1]=target;
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(vi_output_frame),4*VB_WORDS);
    for (unsigned i=0;i<VB_WORDS;i++) p[i]=vb_source(i);
    dma_barrier();
    for (unsigned i=0;i<128;i++) b->stopped[i]=vb_seed(i);
    b->stopped[target]=b->stopped[target+1]=vb_pixel(64);
    b->stopped[target^64]=b->stopped[(target^64)+1]=vb_pixel(224);
    vo_line(b->prepared,b->stopped);
    accu_install_code(ACCU_SCRATCH(vi_service_code),vo_irq_image,ACCU_vi_service_code_BYTES);
    struct vo_scan scan={VO->control,PhysicalAddr(p+VB_PAD),VO->width,
                         (start<<16)|748,dx,0,0x002500eb};
    if (!vo_start(scan)) return;
    for (unsigned i=0;i<2;i++) if (!vo_field()) return;
    vo_ready();
    /* rdpf_begin already disabled CPU delivery. Keep the other
     * pending sources intact but invisible on IP2. */
    VO->witness[2]=*mask;
    VO->witness[3]=1;
    *mask=0x555;
    *mask=0x80;
    dma_barrier();
    VO->witness[4]=*mask;
    semantic_check(&VO->log,0x802,0,VO->witness[4],8);
    semantic_check(&VO->log,0x802,1,C0_STATUS()&1,0);
    for (unsigned f=0;f<VO_LONG_HOLD;f++) {
        struct viq_visit *v=&visits[f];
        typedef unsigned (*worker)(struct viq_visit *,unsigned,unsigned,unsigned);
        const unsigned phase=arg&16 ? 299-f : f;
        /* The four tag digits XOR to zero, distinct from VOD1. */
        unsigned tag=f|((VO->bpp==32)<<9)|((arg&31)<<10);
        tag|=((tag^(tag>>5)^(tag>>10))&31)<<15;
        tag|=((phase*7)%15)<<20;
        vo_vi[3]=42; vo_vi[4]=0;
        for (unsigned k=0;k<3;k++) {
            vo_vi[14]=target+k;
            vo_vi[15]=k==2 ? 255 : 0xf7bdf7bd;
        }
        vo_vi[14]=target+3;
        dma_barrier();
        v->control=((worker)ACCU_SCRATCH(vi_service_code))(v,gate+(phase*13)%32,
                                                         viq_race(phase),tag);
        if (!v->control) return;
        ++VO->fields_seen;
        vo_blank_line(v->line,NULL);
        if (f+1<VO_LONG_HOLD) {
            vo_blank_line(b->stopped,b->prepared);
            vo_vi[0]=VO->control;
            dma_barrier();
        }
    }
    vo_vi[3]=1023;
    vo_vi[0]=0;
    dma_barrier();
    vo_line(b->stopped,NULL);
    viq_grade(visits,arg,target);
}
