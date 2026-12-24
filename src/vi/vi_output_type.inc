/* Does VI_CTRL[1:0] = 1 display indices? The SDK rcp.h marks it
 * reserved. The ci8fb demo expands indices before display. Compare
 * the same source and seeds with all four types and an empty window.
 * Use CPU Count for static holds so a stopped beam can complete too.
 * Band cases switch types around a live interrupt in every field. */
struct vt_visit {
    uint32_t before,open,end,after,mi,control,checksum,anchor,stamp[320];
};
struct vt_band {
    uint32_t enter,inner,early,late,leave,outer;
};
struct vt_trace {
    struct vt_visit visit[64];
    struct vt_band band[VO_LONG_HOLD];
};
enum { VT_FIELD=9, VT_QUICK=16, VT_OFFSET=VP_OFFSET+4, VT_HOLD=5*46875000,
       VT_BYTES=VT_OFFSET+sizeof(struct vt_trace), VT_SHORT=VT_OFFSET+VT_QUICK*sizeof(struct vt_visit) };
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

/* In field 1, select type 1 before V opens. Leave RGBA32 TEST_MODE
 * selected across the field boundary. In field 2 toggle only the type,
 * then drop TEST_MODE while still in type 1. Change the first two source
 * blocks after a full type 1 burst to distinguish new reads from residue. */
static const uint16_t vt_short_ctrl[VT_QUICK]={
    0x3301,0x3001,0x3101,0x3301,0x3301,0x3201,0x3381,0x3383,0x3383,
    0x3383,0x3383,0x3381,0x3383,0x3381,0x3301,0x3301
};

static unsigned vt_target(bool quick,unsigned i)
{
    return quick ? 64+52*(i%VT_FIELD) : 64+6*i;
}

static uint32_t vt_final_word(unsigned i,unsigned arg,bool quick)
{
    return vt_word(i,quick && i>=VB_PAD && i<VB_PAD+64 ? 0xc05 : arg);
}

/* Use the second line of each anchored burst. As in #2717 VFT1,
 * omit the line head (shared with refresh) and count intervals >=25
 * Count. Split the active train at the midpoints between the eight
 * possible RGBA32 triggers. RGBA16 has only the even triggers.
 * H=160, dx=512. The cell centers are 246.5 Count apart, with
 * much more margin than the poll lag or ±500 ppm clock error.
 * Grade every cell and reject any early stall ahead of the train. */
static void vt_train(const struct vt_visit *v,unsigned i,unsigned target,unsigned expected)
{
    semantic_check(&VO->log,i,0x820,v->before&1022,target);
    semantic_check(&VO->log,i,0x821,v->after&1022,target+4);
    uint32_t last=v->open-v->anchor;
    unsigned invalid=last>=3150, slow=0;
    for (unsigned j=0;j<320;j++) {
        const uint32_t age=v->stamp[j]-v->anchor;
        const uint32_t gap=age-last;
        invalid+=age<=last;
        last=age;
        if (age<=3150 || age>=5900 || gap<25) continue;
        /* For event n, bracket the endpoint by the two neighboring
         * midpoints. At nominal NTSC, 3094 clocks = 23833 eighths
         * of Count and 64 dots = 1972 eighths. The first boundary
         * is at dot 128. Keep the timing miss in Count, separate
         * from missing or extra reads. */
        if (slow<expected) {
            unsigned cell=slow*(expected==4 ? 2 : 1);
            unsigned lower=23833+1972*(2+cell);
            if (!accu_timing_in_range(age,(lower+7)/8,(lower+1972-1)/8))
                VO->witness[7]++;
        }
        ++slow;
    }
    semantic_check(&VO->log,i,0x822,invalid,0);
    semantic_check(&VO->log,i,0x823,last>=5900 && last<=v->end-v->anchor,1);
    semantic_check(&VO->log,i,0x824,slow,expected);
}

static void vt_grade(const struct vt_trace *t,unsigned vertical,bool quick)
{
    const unsigned type=VO->control&3, irq=type ? 8 : 0;
    const struct vo_banks *b=vo_banks();
    semantic_check(&VO->log,0x810,0,VO->programmed[0],VO->control);
    semantic_check(&VO->log,0x810,1,VO->programmed[3],240);
    semantic_check(&VO->log,0x810,2,VO->programmed[10],vertical);
    semantic_check(&VO->log,0x810,3,VO->witness[0]&8,0);
    semantic_check(&VO->log,0x810,4,VO->witness[3]&8,irq);
    const unsigned count=quick ? VT_QUICK : 64;
    semantic_check(&VO->log,0x810,5,VO->witness[4],count);
    semantic_check(&VO->log,0x810,6,VO->witness[6]&8,0);
    if (quick) {
        /* Both source stores and type changes fit between visits.
         * Keep the changed source in the same active field. */
        const unsigned line=VO->witness[5]&1022;
        semantic_check(&VO->log,0x810,7,line>=328 && line<374,1);
    }
    for (unsigned i=0;i<VO->fields_seen;i++) {
        const struct vt_band *s=&t->band[i];
        semantic_check(&VO->log,i,0x811,s->inner,VO->witness[5]);
        semantic_check(&VO->log,i,0x812,s->early&8,0);
        semantic_check(&VO->log,i,0x813,s->late&8,8);
        semantic_check(&VO->log,i,0x814,s->outer,VO->control);
    }
    for (unsigned i=0;i<count;i++) {
        const struct vt_visit *v=&t->visit[i];
        const unsigned ctrl=quick ? vt_short_ctrl[i] : VO->control;
        const unsigned target=vt_target(quick,i);
        semantic_check(&VO->log,i,0x815,v->checksum,0);
        semantic_check(&VO->log,i,0x816,v->mi&8,quick && i<VT_FIELD && target<240 ? 0 : irq);
        semantic_check(&VO->log,i,0x817,v->control,ctrl);
        if (ctrl&3) {
            /* Late selection of RGBA32 in field 1 cannot start
             * the train. The next V opening can. */
            const bool active=VO->height && (!quick || (i>=VT_FIELD && target>=101));
            const unsigned events=active && (ctrl&2) ? (ctrl&1 ? 8 : 4) : 0;
            vt_train(v,i,target,events);
        } else {
            semantic_check(&VO->log,i,0x818,v->after,v->before);
            semantic_check(&VO->log,i,0x819,v->before,VO->programmed[4]);
        }
    }
    /* 2721 ends on a fresh head block in the upper bank only.
     * At H [160,720) the replicate controls end on blocks 3/4
     * or 7/8. Each has full hidden coverage from the CPU stores. */
    for (unsigned i=0;i<128;i++) {
        uint32_t expected=b->prepared[i];
        if (quick && i>=64 && i%4<2) {
            expected=vt_final_word(VB_PAD+i%64/4*2+i%4,0,true);
        } else if (type>=2 && !(VO->control&0x80) && VO->height && i%4<2) {
            unsigned block=(type==2 ? 3 : 7)+i/64;
            expected=vt_word(VB_PAD+32*block+i%64/4*2+i%4,VO->parameter);
        }
        semantic_check(&VO->log,0x81a,i,b->stopped[i],expected);
    }
}

static void vt_run(unsigned arg,bool quick)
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
    const unsigned vertical=quick ? 0x006501ff : empty ? 0x00250025 : 0x002501ff;
    VO->control=quick ? vt_short_ctrl[0] : controls[arg-0xc00];
    VO->aa=VO->control>>8&3;
    VO->width=320; VO->height=quick ? 205 : empty ? 0 : 237; VO->words=VB_WORDS;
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
    if (!quick) vo_ready();
    uint32_t start=TICKS_READ();
    if (band) {
        for (unsigned i=0;i<VO_LONG_HOLD;i++) {
            if (!sample(&t->band[i],frame,VO->control,VO->witness[5])) return;
            ++VO->fields_seen;
        }
    } else if (!quick) {
        while (TICKS_READ()-start<VT_HOLD) {}
    }
    VO->witness[1]=TICKS_READ()-start;
    VO->witness[2]=vo_vi[4];

    /* Leave the photographic hold untouched. Every running burst
     * starts at a fresh edge. No diagnostic reads until all are done. */
    for (unsigned i=0;i<(quick ? VT_QUICK : 64);i++) {
        if (quick && i && vt_short_ctrl[i]!=vt_short_ctrl[i-1]) {
            vo_vi[0]=vt_short_ctrl[i];
            dma_barrier();
        }
        if (quick && i==VT_QUICK-1) {
            for (unsigned j=VB_PAD;j<VB_PAD+64;j++) frame[j]=vt_final_word(j,arg,true);
            dma_barrier();
            VO->witness[5]=vo_vi[4];
        }
        unsigned target=VO->control&3 ? vt_target(quick,i) : 0;
        if (!sample(&t->visit[i],frame,0,target)) {
            semantic_check(&VO->log,i,0x81c,0,1);
            return;
        }
        VO->witness[4]++;
    }
    VO->witness[3]=*mi;
    VO->last_field=vo_vi[4];
    /* Park compare before clearing the pending interrupt. */
    vo_vi[3]=1023;
    dma_barrier();
    vo_vi[4]=0;
    dma_barrier();
    VO->witness[6]=*mi;
    accu_vi_stop_scanout();
    vo_line(b->stopped,NULL);

    unsigned bad=0;
    for (unsigned i=0;i<VB_WORDS;i++) bad+=frame[i]!=vt_final_word(i,arg,quick);
    semantic_check(&VO->log,0x81b,0,bad,0);
    vt_grade(t,vertical,quick);
}
