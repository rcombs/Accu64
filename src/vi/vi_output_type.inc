/* Does VI_CTRL[1:0] = 1 display indices? The SDK rcp.h marks it
 * reserved. The ci8fb demo expands indices before display. Compare
 * the same source and seeds with all four types and an empty window.
 * Use CPU Count for static holds so a stopped beam can complete too.
 * Band cases switch types around a live interrupt in every field. */
struct vt_visit {
    uint32_t before,open,end,after,mi,control,checksum,pad,stamp[320];
};
struct vt_band {
    uint32_t enter,inner,early,late,leave,outer;
};
struct vt_trace {
    struct vt_visit visit[64];
    struct vt_band band[VO_LONG_HOLD];
};
enum { VT_OFFSET=VP_OFFSET+4, VT_HOLD=5*46875000,
       VT_BYTES=VT_OFFSET+sizeof(struct vt_trace) };
_Static_assert(sizeof(struct vt_visit)==1312 && sizeof(struct vt_band)==24 &&
               !(VT_OFFSET&15) && (unsigned)VT_BYTES<=ACCU_probe_packet_BYTES &&
               ACCU_SCRATCH_BASE+ACCU_vi_service_code_OFFSET==0x801a2800 &&
               ACCU_vi_service_code_BYTES==2048,"type capture layout");
extern const uint32_t vo_type_image[];

static uint32_t vt_word(unsigned i,unsigned arg)
{
    /* Both halfwords odd. The low alpha bits and red offset label
     * the position within a block and the block number. */
    unsigned g=32+((i/8*13+i/32)%4)*64;
    if (arg==0xc05) g=256-g;
    return ((g+(i/32%16))<<24)|((g+1)<<16)|(g<<8)|0xe1|((i%16)<<1);
}

static void vt_grade(const struct vt_trace *t,unsigned vertical)
{
    const unsigned type=VO->control&3, irq=type ? 8 : 0;
    const struct vo_banks *b=vo_banks();
    semantic_check(&VO->log,0x810,0,VO->programmed[0],VO->control);
    semantic_check(&VO->log,0x810,1,VO->programmed[3],240);
    semantic_check(&VO->log,0x810,2,VO->programmed[10],vertical);
    semantic_check(&VO->log,0x810,3,VO->witness[0]&8,0);
    semantic_check(&VO->log,0x810,4,VO->witness[3]&8,irq);
    semantic_check(&VO->log,0x810,5,VO->witness[4],64);
    semantic_check(&VO->log,0x810,6,VO->witness[6]&8,0);
    for (unsigned i=0;i<VO->fields_seen;i++) {
        const struct vt_band *s=&t->band[i];
        semantic_check(&VO->log,i,0x811,s->inner,VO->witness[5]);
        semantic_check(&VO->log,i,0x812,s->early&8,0);
        semantic_check(&VO->log,i,0x813,s->late&8,8);
        semantic_check(&VO->log,i,0x814,s->outer,VO->control);
    }
    /* A 320-read aperture spans several lines and much less than
     * one field. Check motion and the latched interrupt independently
     * of the number and duration of contention stalls. */
    for (unsigned i=0;i<64;i++) {
        const struct vt_visit *v=&t->visit[i];
        semantic_check(&VO->log,i,0x815,v->checksum,0);
        semantic_check(&VO->log,i,0x816,v->mi&8,irq);
        semantic_check(&VO->log,i,0x817,v->control,VO->control);
        semantic_check(&VO->log,i,0x818,!!((v->before^v->after)&1022),!!type);
        if (!type) semantic_check(&VO->log,i,0x819,v->before,VO->programmed[4]);
    }
    /* At H [160,720) the replicate controls end on blocks 3/4
     * or 7/8. Each has full hidden coverage from the CPU stores. */
    for (unsigned i=0;i<128;i++) {
        uint32_t expected=b->prepared[i];
        if (type>=2 && !(VO->control&0x80) && VO->height && i%4<2) {
            unsigned block=(type==2 ? 3 : 7)+i/64;
            expected=vt_word(VB_PAD+32*block+i%64/4*2+i%4,VO->parameter);
        }
        semantic_check(&VO->log,0x81a,i,b->stopped[i],expected);
    }
}

static void vt_run(unsigned arg)
{
    static const uint16_t controls[]={
        0x3300,0x3301,0x3302,0x3303,0x3301,0x3301,0x3381,0x3383,
        0x3303,0x3303,0x3383,0x3303,0x3302,0x3001,0x3101,0x3201
    };
    struct vo_banks *b=vo_banks();
    struct vt_trace *t=(void *)(ACCU_SCRATCH(probe_packet)+VT_OFFSET);
    volatile uint32_t *frame=vo_frame(), *mi=(void *)0xa4300008;
    typedef unsigned (*worker)(void *,volatile const uint32_t *,unsigned,unsigned);
    worker sample=(worker)ACCU_SCRATCH(vi_service_code);
    const bool band=arg>=0xc09 && arg<=0xc0c, empty=arg==0xc08;
    const unsigned vertical=empty ? 0x00250025 : 0x002501ff;
    VO->control=controls[arg-0xc00];
    VO->aa=VO->control>>8&3;
    VO->width=320; VO->height=empty ? 0 : 237; VO->words=VB_WORDS;
    VO->fields_requested=band ? VO_LONG_HOLD : 0;
    if (band) VO->witness[5]=arg==0xc0b ? VO->control : (VO->control&~3u)|1;
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(vi_output_frame),VB_WORDS*4);
    for (unsigned i=0;i<VB_WORDS;i++) frame[i]=vt_word(i,arg);
    dma_barrier();
    accu_install_code(ACCU_SCRATCH(vi_service_code),vo_type_image,ACCU_vi_service_code_BYTES);
    for (unsigned i=0;i<128;i++) {
        unsigned bank=(i/64)^(arg==0xc04);
        unsigned pattern=bank ? 0x2c : 0xd2;
        b->stopped[i]=i%4<2 ? vb_pixel(pattern>>(i%64/8)&1 ? 224 : 32) : i%4==2 ? 255 : 0;
    }
    vo_line(b->prepared,b->stopped);

    /* The ordinary launcher crosses an empty field in RGBA32.
     * Set the target type before opening V, while CURRENT is near 0. */
    struct vo_scan scan={0x3303,PhysicalAddr(frame+VB_PAD),320,0x00a002d0,512,0,0x00250025};
    if (!vo_start(scan)) return;
    vo_vi[3]=240;
    vo_vi[4]=0;
    vo_vi[0]=VO->control;
    vo_vi[10]=vertical;
    dma_barrier();
    for (unsigned i=0;i<14;i++) VO->programmed[i]=vo_vi[i];
    VO->witness[0]=*mi;
    vo_ready();
    uint32_t start=TICKS_READ();
    if (band) {
        for (unsigned i=0;i<VO_LONG_HOLD;i++) {
            if (!sample(&t->band[i],frame,VO->control,VO->witness[5])) return;
            ++VO->fields_seen;
        }
    } else {
        while (TICKS_READ()-start<VT_HOLD) {}
    }
    VO->witness[1]=TICKS_READ()-start;
    VO->witness[2]=vo_vi[4];
    VO->witness[3]=*mi;

    /* Observe the steady (outer) type after photography. Each burst
     * warms its own record at the fixed scratch address before CURRENT.
     * The visits walk across a field without waiting for the beam. */
    start=TICKS_READ();
    for (unsigned i=0;i<64;i++) {
        while (TICKS_READ()-start<i*12500) {}
        sample(&t->visit[i],frame,0,0);
        VO->witness[4]++;
    }
    VO->last_field=vo_vi[4];
    /* Park compare before clearing. The last burst can end on any line. */
    vo_vi[3]=1023;
    dma_barrier();
    vo_vi[4]=0;
    dma_barrier();
    VO->witness[6]=*mi;
    accu_vi_stop_scanout();
    vo_line(b->stopped,NULL);

    unsigned bad=0;
    for (unsigned i=0;i<VB_WORDS;i++) bad+=frame[i]!=vt_word(i,arg);
    semantic_check(&VO->log,0x81b,0,bad,0);
    vt_grade(t,vertical);
}
