/* A physical scanout companion to 2717. Reuse its relocated worker,
 * including the phase gate, load PC, bracketed edges and close at 166.
 * No USB traffic, tag updates or diagnostic reads in the aperture. */
#include "vi_contended_line_layout.h"
#include "refresh.h"
#include "scratch_code.h"

struct vp_case { unsigned step, start, delay, count; };
static const struct vp_case vp_cases[]={
    {896,108,3720,16}, {896,108,3840,16}, {896,108,3960,16},
    {512,108,64,320}, {896,108,64,320}, {896,76,3840,16},
    {896,108,128,16}, {896,108,6400,16}
};
struct vp_visit {
    struct vlc_clock clock;
    uint32_t line[128];
};
enum {
    VP_OFFSET=offsetof(struct vo_packet,window)+sizeof(struct vo_banks),
    VP_BYTES=VP_OFFSET+VO_LONG_HOLD*sizeof(struct vp_visit)
};
_Static_assert((unsigned)VP_BYTES<=ACCU_probe_packet_BYTES && sizeof(struct vp_visit)==584, "pressure packet");
_Static_assert(VLC_CODE==ACCU_SCRATCH_BASE+ACCU_vi_output_frame_OFFSET+4*VB_WORDS &&
               VLC_CODE+VLC_CODE_BYTES<=ACCU_SCRATCH_BASE+ACCU_probe_packet_OFFSET,"VLC worker");
extern const uint32_t vp_image[],vp_image_end[];

/* The first 16 cells after the source margin identify the field and
 * hold. The rest is one sequence in physical word order across all
 * three AA rows. The spare low color/alpha bits encode the word index.
 * Both halfwords are odd and coverage is full. */
static uint32_t vp_word(unsigned i,unsigned field)
{
    if (!i) return 0x40010001;
    unsigned x=i-VB_PAD;
    uint32_t hash=(i/8+1)*0x9e3779b9u;
    hash=(hash^(hash>>16))*0x85ebca6bu;
    unsigned g=32+56*(hash>>30);
    if (x>=16 && x<144) {
        unsigned code=0x8000 | ((VO->parameter&31)<<9) | field;
        g=code>>((x-16)/8)&1 ? 224 : 24;
    }
    return ((g+((i>>4)&7))<<24) | ((g+1)<<16) | ((g+((i>>7)&15))<<8) | 0xe1 | ((i&15)<<1);
}

static void vp_verify(const struct vp_visit *v,const struct vp_case *test,unsigned field)
{
    const struct vlc_clock *c=&v->clock;
    const unsigned opening=c->open[0]-c->edge160[1], finish=c->finish-c->edge160[1];
    const unsigned phase=2*((c->open[0]-VO->witness[0])%3)+c->open[1]-c->open[0];
    semantic_check(&VO->log,field,0x451,phase,VO->witness[1]);
    semantic_check(&VO->log,field,0x452,c->open[2]-c->open[0],1);
    semantic_check(&VO->log,field,0x453,c->completed,c->loaded ? test->count : 0);
    semantic_check(&VO->log,field,0x454,c->bad_load,0);
    semantic_check(&VO->log,field,0x455,c->beam_end&1022,166);
    semantic_check(&VO->log,field,0x456,c->control,VO->control);
    semantic_check(&VO->log,field,0x457,(c->ri_before&c->ri_after)>>17&1,1);
    semantic_check(&VO->log,field,0x458,opening>=test->delay && opening<=test->delay+96 &&
        finish>=opening && finish<=VLC_WINDOW && c->edge158[1]-c->edge158[0]<=128 &&
        c->edge160[1]-c->edge160[0]<=128,1);
    if (VO->witness[2] && field+1<VO_LONG_HOLD) return;
    /* No deterministic lag is assumed for loaded active visits. */
    unsigned bad=0;
    for (unsigned i=0;i<128;i++) {
        unsigned lane=i%64/16, bank=i/64;
        uint32_t expected=vb_seed(i);
        if (lane<3 && i%4<2) {
            unsigned center=(test->step==896 ? 552 : 312)+8*bank;
            unsigned offset=center+(lane==1 ? -320 : lane==2 ? 320 : 0)+i%16/4*2+i%4;
            expected=vp_word(VB_PAD+offset,field);
        }
        uint32_t actual=v->line[i];
        if (actual==expected) continue;
        if (!c->loaded || test->delay==128 || test->delay==6400 || i%4>=2) { ++bad; continue; }
        unsigned j=((actual>>1)&15)|((actual>>20)&0x70)|((((actual>>8)-(actual>>16)+1)&15)<<7);
        if (actual!=vb_seed(i) && (j<VB_PAD-320 || j>=VB_PAD+320+(test->step==896 ? 568 : 328) ||
            (i^j)&1 || vp_word(j,field)!=actual)) ++bad;
    }
    semantic_check(&VO->log,field,0x459,bad,0);
}

static void vp_run(unsigned arg)
{
    const struct vp_case *test=&vp_cases[(arg&31)/4];
    struct vo_banks *b=vo_banks();
    struct vp_visit *visits=(void *)(ACCU_SCRATCH(probe_packet)+VP_OFFSET);
    volatile uint32_t *p=vo_frame();
    VO->width=320; VO->height=1; VO->words=VB_WORDS;
    VO->witness[1]=arg&2 ? 5 : 2;
    /* 0: map and reseed each blank. 1 and 2: uninterrupted VI_CTRL
     * with either no port accesses or two read-only loads in blank. */
    unsigned port=(arg-0x900)/32;
    VO->witness[2]=port;
    unsigned bytes=(uintptr_t)vp_image_end-(uintptr_t)vp_image;
    bool ready=bytes<=VLC_CODE_BYTES && !accu_refresh_devices_busy() && accu_rdp_entry_phase(VO->witness);
    semantic_check(&VO->log,0x450,0,ready,1);
    if (!ready) return;
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(vi_output_frame),4*VB_WORDS);
    for (unsigned i=0;i<VB_WORDS;i++) p[i]=vp_word(i,0);
    dma_barrier();
    for (unsigned i=0;i<128;i++) b->stopped[i]=vb_seed(i);
    vo_line(b->prepared,b->stopped);
    accu_install_code((void *)VLC_CODE,vp_image,bytes);
    struct vo_scan scan={VO->control,PhysicalAddr(p+VB_PAD),320,
        (test->start<<16)|(test->start+640),test->step,0,VB_LINE};
    if (!vo_start(scan)) return;
    for (unsigned i=0;i<2;i++) if (!vo_field()) return;
    vo_ready();
    for (unsigned f=0;f<VO_LONG_HOLD;f++) {
        struct vp_visit *v=&visits[f];
        struct vlc_clock *c=&v->clock;
        c->onset=test->delay; c->iterations=test->count; c->loaded=arg&1;
        typedef bool (*worker)(struct vlc_clock *,volatile const uint32_t *,uint32_t,unsigned);
        if (!((worker)VLC_CODE)(c,p,VO->witness[0],VO->witness[1])) return;
        ++VO->fields_seen;
        if (!port) vo_blank_line(v->line,NULL);
        else if (f+1==VO_LONG_HOLD) {
            vo_vi[0]=0;
            dma_barrier();
            vo_line(v->line,NULL);
        } else if (port==2) {
            v->line[0]=vo_vi[14];
            v->line[1]=vo_vi[15];
        }
        vp_verify(v,test,f);
        unsigned bad=0;
        for (unsigned i=VB_PAD+16;i<VB_PAD+144;i++) {
            bad+=p[i]!=vp_word(i,f);
            if (f+1<VO_LONG_HOLD) p[i]=vp_word(i,f+1);
        }
        semantic_check(&VO->log,f,0x45a,bad,0);
        if (!port && f+1<VO_LONG_HOLD) {
            vo_blank_line(b->stopped,b->prepared);
            vo_vi[0]=VO->control;
            dma_barrier();
        }
    }
    vo_vi[0]=0;
    dma_barrier();
    vo_line(b->stopped,NULL);
    for (unsigned i=0;i<128;i++)
        semantic_check(&VO->log,0x46f,i,b->stopped[i],visits[VO_LONG_HOLD-1].line[i]);
    unsigned bad=0;
    for (unsigned i=0;i<VB_WORDS;i++) bad+=p[i]!=vp_word(i,VO_LONG_HOLD-1);
    semantic_check(&VO->log,0x450,1,bad,0);
    for (unsigned i=1;i<14;i++) if (i!=4) semantic_check(&VO->log,0x450,i+1,vo_vi[i],VO->programmed[i]);
}
