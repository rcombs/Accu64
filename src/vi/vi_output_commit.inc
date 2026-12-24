#include "vi_staged_write_layout.h"

/* Does a live lane-3 offer or even an address selection affect output?
 * Seed with VI stopped, select group 6 within a bank, run the last active line, then
 * inspect the storage in blank. Restart without touching either window. */
struct vc_visit {
    uint32_t lo,hi,first,last,fence,current,stop,control;
    uint32_t line[128];
};
enum { VC_BYTES=VP_OFFSET+VO_LONG_HOLD*sizeof(struct vc_visit) };
extern const uint32_t vo_write_image[];
_Static_assert((unsigned)VC_BYTES<=ACCU_probe_packet_BYTES && sizeof(struct vc_visit)==544 &&
               VSW_IMAGE_BYTES<=VLC_CODE_BYTES && VSW_SLOT==VB_TARGET, "commit packet and worker");

static void vc_run(unsigned arg)
{
    static const uint16_t delays[]={320,768,1152,1408,1536,1600,1664,1728,
                                    1792,1856,1920,1984,2048,2176,2304,2560};
    static const uint8_t masks[]={0,VSW_ADDRESS_ONLY,7,15};
    const bool bright=arg>=0xa10 && arg<0xa20;
    const unsigned mode=arg<0xa10 ? (arg&15)/4 : bright ? arg&3 :
                        arg<0xa30 ? 2 : arg<0xa40 ? 0 : arg<0xa50 ? 3 : 2;
    const unsigned mask=arg<0xa10 ? masks[arg&3] : bright ? 0 : 15;
    const unsigned delay=arg<0xa20 ? VSW_DELAY : delays[arg&15];
    struct vo_banks *b=vo_banks();
    struct vc_visit *visits=(void *)(ACCU_SCRATCH(probe_packet)+VP_OFFSET);
    volatile uint32_t *p=vo_frame();
    /* Does the first changed pixel track the pixel clock or the number of
     * pixels per eight-byte group? Keep the same lane stores and Count
     * schedule in both formats (VR4300 §6.3.3). H=140 avoids both of the
     * replicate thresholds in docs/vi-replicate.md. Double the increment
     * independently to change the number of dots per source pixel. */
    const unsigned start=arg>=0xa50 ? 140 : 127;
    /* At dx=64 two pixels span 32 dots, far wider than the CURRENT
     * bracket. Only the upper bank is common to both formats here. */
    const unsigned bank=arg>=0xa70 && arg<0xab0 ? 64 : 0;
    const unsigned target=bank+VB_TARGET;
    const unsigned dx=arg>=0xaa0 ? 1024 : arg>=0xa90 ? 256 : arg>=0xa80 ? 32 :
                      bank ? 64 : arg>=0xa60 ? 512 : 256;
    VO->width=dx==1024 ? 640 : dx==512 ? 320 : 160; VO->height=63; VO->words=VB_WORDS;
    VO->control|=(mode&1 ? 0x800 : 0)|(mode&2 ? 0x80 : 0);
    VO->witness[0]=mask; VO->witness[1]=delay; VO->witness[2]=bank;
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(vi_output_frame),4*VB_WORDS);
    for (unsigned i=0;i<VB_WORDS;i++) p[i]=vb_source(i);
    dma_barrier();
    for (unsigned i=0;i<128;i++) b->stopped[i]=vb_seed(i);
    /* Keep the other bank light. The upper-bank probe starts gray so
     * both window edges remain visible even before the write. */
    const unsigned other=target^64;
    b->stopped[other]=b->stopped[other+1]=vb_pixel(224);
    b->stopped[target]=b->stopped[target+1]=vb_pixel(bank ? 64 : bright ? 240 : 8);
    vo_line(b->prepared,b->stopped);
    accu_install_code((void *)VLC_CODE,vo_write_image,VSW_IMAGE_BYTES);
    vo_vi[14]=target;
    struct vo_scan scan={VO->control,PhysicalAddr(p+VB_PAD),VO->width,
                         (start<<16)|(start+608),dx,0,0x002500a3};
    if (!vo_start(scan)) return;
    for (unsigned i=0;i<2;i++) if (!vo_field()) return;
    vo_ready();
    for (unsigned f=0;f<VO_LONG_HOLD;f++) {
        struct vc_visit *v=&visits[f];
        typedef unsigned (*worker)(struct vc_visit *,unsigned,unsigned,unsigned);
        if (!((worker)VLC_CODE)(v,delay,mask|bank,VSW_ACTIVE_BEAM)) return;
        ++VO->fields_seen;
        vo_blank_line(v->line,NULL);
        semantic_check(&VO->log,f,0x461,v->control,VO->control);
        semantic_check(&VO->log,f,0x462,v->current&1022,VSW_ACTIVE_BEAM);
        semantic_check(&VO->log,f,0x463,v->stop,VSW_STOP_BEAM);
        semantic_check(&VO->log,f,0x464,v->hi-v->lo<=128 && v->first-v->hi>=delay &&
            v->first-v->hi<128+delay && v->fence-v->hi<2900,1);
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
    /* Check the committed group after all timed visits. A stored word
     * alone cannot establish when it reached the analog output. */
    if (mode==2 && mask==15) {
        static const uint32_t payload[]={0xf7bdf7bd,0xf7bdf7bd,255,0};
        for (unsigned f=0;f<VO_LONG_HOLD;f++)
            for (unsigned i=0;i<4;i++)
                semantic_check(&VO->log,f,0x470+i,visits[f].line[target+i],payload[i]);
    }
    for (unsigned i=0;i<128;i++)
        semantic_check(&VO->log,0x46f,i,b->stopped[i],visits[VO_LONG_HOLD-1].line[i]);
    unsigned bad=0;
    for (unsigned i=0;i<VB_WORDS;i++) bad+=p[i]!=vb_source(i);
    semantic_check(&VO->log,0x460,0,bad,0);
    for (unsigned i=1;i<14;i++) if (i!=4) semantic_check(&VO->log,0x460,i,vo_vi[i],VO->programmed[i]);
}
