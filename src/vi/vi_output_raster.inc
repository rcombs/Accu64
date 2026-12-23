/* Uninterrupted control. Never change VI_CTRL or enter the diagnostic
 * port between fields. Even the address register stays untouched in
 * operation 0. One final stopped map covers the last field only. */
struct vr_sample { uint32_t start,end,address,data,current; };
enum { VR_LINES=40, VR_BYTES=VP_OFFSET+VO_LONG_HOLD*VR_LINES*sizeof(struct vr_sample) };
_Static_assert((unsigned)VR_BYTES<=ACCU_probe_packet_BYTES,"raster trace");
extern const uint32_t vo_raster_image[];

static void vr_run(unsigned arg)
{
    struct vo_banks *b=vo_banks();
    struct vr_sample *samples=(void *)(ACCU_SCRATCH(probe_packet)+VP_OFFSET);
    volatile uint32_t *p=vo_frame();
    const bool bar=arg>=0xb40;
    const unsigned op=bar ? (arg&1 ? 15 : 12) : arg&15;
    VO->width=160; VO->height=bar ? 237 : 63; VO->words=VB_WORDS;
    VO->control|=(arg&16 ? 0x800 : 0)|(bar || (arg&32) ? 0x80 : 0);
    VO->witness[0]=op; VO->witness[1]=VR_LINES;
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(vi_output_frame),4*VB_WORDS);
    for (unsigned i=0;i<VB_WORDS;i++) p[i]=vb_source(i);
    dma_barrier();
    for (unsigned i=0;i<128;i++) b->stopped[i]=vb_seed(i);
    b->stopped[VB_TARGET]=b->stopped[VB_TARGET+1]=vb_pixel(8);
    vo_line(b->prepared,b->stopped);
    accu_install_code((void *)VLC_CODE,vo_raster_image,VSW_IMAGE_BYTES);
    vo_vi[14]=VB_TARGET;
    struct vo_scan scan={VO->control,PhysicalAddr(p+VB_PAD),160,0x007f02df,256,0,bar ? 0x002501ff : 0x002500a3};
    if (!vo_start(scan)) return;
    for (unsigned i=0;i<2;i++) if (!vo_field()) return;
    vo_ready();
    for (unsigned f=0;f<VO_LONG_HOLD;f++) {
        for (unsigned y=0;y<VR_LINES;y++) {
            struct vr_sample *v=&samples[f*VR_LINES+y];
            typedef unsigned (*worker)(struct vr_sample *,unsigned,unsigned,unsigned);
            unsigned beam=60+(bar ? 10 : 2)*y;
            unsigned light=bar ? y-(f/4)%36<4 : (y/8)&1;
            unsigned ctrl=((worker)VLC_CODE)(v,beam,op,light);
            if (!ctrl) return;
            semantic_check(&VO->log,f,y,ctrl,VO->control);
            semantic_check(&VO->log,f,64+y,v->current&1022,beam);
        }
        if (!vo_field()) return;
        ++VO->fields_seen;
    }
    for (unsigned i=0;i<14;i++) if (i!=4) semantic_check(&VO->log,0x470,i,vo_vi[i],VO->programmed[i]);
    accu_vi_stop_scanout();
    vo_line(b->stopped,NULL);
    unsigned bad=0;
    for (unsigned i=0;i<VB_WORDS;i++) bad+=p[i]!=vb_source(i);
    semantic_check(&VO->log,0x470,14,bad,0);
}
