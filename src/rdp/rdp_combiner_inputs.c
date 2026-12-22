#include "rdp_functional.h"
#include <string.h>

/* Do primitive LOD, nine-bit conversion coefficients and key constants reach
 * the combiner with their native precision? N64 Programming Manual12.6 and
 * SGI RDP Command Summary tables19/22/28-30 define the muxes/fields. Raw key
 * inputs run with keying off. Key-width and halfway cases enable native
 * alpha fixup and observe thresholded writes (Manual15.5.4), including RGB
 * bypass of subtract-A. Each case replaces every relevant constant and mode.
 * Independent numeric answers and all frame guards are scored in the ROM. */
enum { SAMPLES=256, COMMANDS=64, DRAW_X=4, DRAW_Y=2, TW=8, TH=2 };
struct rci_vector {
    uint32_t kind,parameter,prim,env,fraction,k4,k5,center,scale;
    uint32_t width_r,width_g,width_b,threshold,alpha_expected,draw_mask,expected;
};
#include "rdp_input_vectors.inc"
struct sample {
    struct rci_vector reference;
    struct rdpf_io io;
    uint32_t pixels[RDPF_PIXELS],commands[COMMANDS];
};
struct packet {
    uint32_t magic,version,id,count,stride,complete,width,height;
    struct semantic_log log;
    struct rdpf_state state;
    struct sample samples[SAMPLES];
};
#define PACKET ((struct packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct rci_vector)==64 && sizeof(struct sample)==872 &&
               offsetof(struct packet,samples)==128 && sizeof(struct packet)<=ACCU_probe_packet_BYTES,
               "RCI1 capture ABI and capacity");

static uint64_t rgb(unsigned pass,unsigned a,unsigned b,unsigned c,unsigned d)
{
    if (!pass) return (uint64_t)a<<52|(uint64_t)b<<28|(uint64_t)c<<47|(uint64_t)d<<15;
    return (uint64_t)a<<37|(uint64_t)b<<24|(uint64_t)c<<32|(uint64_t)d<<6;
}
static uint64_t alpha(unsigned pass,unsigned a,unsigned b,unsigned c,unsigned d)
{
    if (!pass) return (uint64_t)a<<44|(uint64_t)b<<12|(uint64_t)c<<41|(uint64_t)d<<9;
    return (uint64_t)a<<21|(uint64_t)b<<3|(uint64_t)c<<18|d;
}
static uint64_t combine(const struct rci_vector *v)
{
    if (v->kind==1) return rgb(0,8,8,16,7)|alpha(0,3,5,6,5)|
        rgb(1,3,5,7,5)|alpha(1,7,7,7,6);
    uint64_t cc=alpha(0,7,7,7,6)|alpha(1,7,7,7,6);
    for (unsigned pass=0; pass<2; ++pass) {
        switch (v->kind) {
        case 0:cc |= rgb(pass,3,5,14,5);break; /* Primitive LOD fraction. */
        case 2:cc |= rgb(pass,3,7,10,5);break; /* K4 subtract-B. */
        case 3:cc |= rgb(pass,3,5,15,5);break; /* K5 multiplier-C. */
        case 4:cc |= rgb(pass,3,6,12,5);break; /* Key center, no fixup. */
        case 5:cc |= rgb(pass,3,5,6,5);break;  /* Key scale, no fixup. */
        default:cc |= rgb(pass,3,6,6,7);break;/* Full key equation. */
        }
    }
    return cc;
}
static unsigned commands(const struct rci_vector *v)
{
    rdpf_clear_commands();
    unsigned n=0;
    uint64_t som=SOM_TF0_RGB|SOM_TF1_RGB|SOM_RGBDITHER_NONE|SOM_ALPHADITHER_NONE|
        SOM_COVERAGE_DEST_ZAP|(UINT64_C(15)<<32);
    if (v->kind==1) som |= SOM_CYCLE_2;
    if (v->kind==6) som |= (UINT64_C(1)<<40)|1; /* KEY_EN and threshold alpha compare. */
    const uint64_t cc=combine(v);
    rdpf_command(&n,0xe7000000,0);
    rdpf_command(&n,0xef000000|((som>>32)&0xffffff),(uint32_t)som);
    rdpf_command(&n,0xed000000,(RDPF_WIDTH*4<<12)|(RDPF_HEIGHT*4));
    rdpf_command(&n,0xff180000|(RDPF_WIDTH-1),PhysicalAddr(ACCU_SCRATCH(rdpf_frame)+64));
    rdpf_command(&n,0xfc000000|((cc>>32)&0xffffff),(uint32_t)cc);
    rdpf_command(&n,0xfa000000|v->fraction,v->prim);
    rdpf_command(&n,0xfb000000,v->env);
    rdpf_command(&n,0xec000000,(v->k4<<9)|v->k5);
    rdpf_command(&n,0xeb000000,(v->width_r<<16)|((v->center>>24)<<8)|(v->scale>>24));
    rdpf_command(&n,0xea000000|(v->width_g<<12)|v->width_b,
                  ((v->center>>16)&255)<<24|((v->scale>>16)&255)<<16|
                  ((v->center>>8)&255)<<8|((v->scale>>8)&255));
    rdpf_command(&n,0xf9000000,v->threshold);

    /* Key alpha is bounded exactly by two adjacent comparisons. The left
     * half must write at threshold alpha; the right must reject alpha+1
     * (or write at the maximum255 endpoint). PipeSync drains the first
     * primitive before updating the blend threshold. Other inputs use one
     * fully covered 8x2 raster window, with both write-mask bits set. */
    const unsigned passes=v->kind==6 ? 2 : 1;
    for (unsigned half=0; half<passes; ++half) {
        const unsigned left=DRAW_X+(passes==2 ? half*TW/2 : 0);
        const unsigned right=left+(passes==2 ? TW/2 : TW);
        if (half) {
            rdpf_command(&n,0xe7000000,0);
            rdpf_command(&n,0xf9000000,v->threshold<255 ? v->threshold+1 : 255);
        }
        rdpf_command(&n,0x08800000|((DRAW_Y+TH)*4),((DRAW_Y+TH)*4<<16)|(DRAW_Y*4));
        rdpf_command(&n,right<<16,0);
        rdpf_command(&n,left<<16,0);
        rdpf_command(&n,right<<16,0);
    }
    rdpf_command(&n,0xe9000000,0);
    assert(n<=COMMANDS); /* Retain the complete executed list in every sample. */
    return n;
}
static void stage(void)
{
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(rdpf_frame),ACCU_rdpf_frame_BYTES);
    for (unsigned i=0; i<RDPF_PIXELS; ++i) rdpf_frame()[i]=rdpf_guard(i,0);
}
static void observe(struct semantic_log *l,unsigned arm,const struct rci_vector *v,struct sample *s)
{
    const volatile uint32_t *frame=rdpf_frame();
    for (unsigned i=0; i<RDPF_PIXELS; ++i) {
        s->pixels[i]=frame[i];
        const unsigned index=i-RDPF_FRAME_PREFIX,x=index%RDPF_WIDTH,y=index/RDPF_WIDTH;
        const bool draw=v->draw_mask&(x<DRAW_X+TW/2 ? 1u : 2u);
        if (draw && i>=RDPF_FRAME_PREFIX && i<RDPF_FRAME_PREFIX+RDPF_FRAME_WORDS &&
            x>=DRAW_X && x<DRAW_X+TW && y>=DRAW_Y && y<DRAW_Y+TH)
            semantic_check(l,arm,32+i,s->pixels[i]&0xffffff00,v->expected&0xffffff00);
        else semantic_check(l,arm,32+i,s->pixels[i],rdpf_guard(i,0));
    }
    for (unsigned i=0; i<COMMANDS; ++i) s->commands[i]=RDPF_COMMANDS[i];
}
static void run(struct accu_result *r,unsigned id,const struct rci_vector *vectors,unsigned count)
{
    assert(count<=SAMPLES);
    memset(PACKET,0,sizeof *PACKET);
    struct semantic_log *l=&PACKET->log;
    semantic_reset(l,id);
    PACKET->magic=0x52434931; PACKET->version=2; PACKET->id=id;
    PACKET->stride=sizeof(struct sample); PACKET->width=RDPF_WIDTH; PACKET->height=RDPF_HEIGHT;
    accu_probe_capture(id,PACKET,sizeof *PACKET);
    if (!rdpf_begin(r,l)) goto finish;
    for (unsigned arm=0; arm<count; ++arm) {
        const struct rci_vector *v=&vectors[arm];
        struct sample *s=&PACKET->samples[PACKET->count++];
        s->reference=*v;
        stage();
        const unsigned words=commands(v);
        if (!rdpf_submit(l,arm,words,&s->io)) goto finish;
        observe(l,arm,v,s);
    }
finish:
    rdpf_cleanup(); PACKET->state=*RDPF_STATE;
    semantic_check(l,0xffff,0xffff,PACKET->count,count);
    semantic_finish(r,l); PACKET->complete=1;
    accu_probe_capture(id,PACKET,offsetof(struct packet,samples)+PACKET->count*sizeof(struct sample));
}
#define ROW(name,id,vectors) static void name(struct accu_result *r) { run(r,id,vectors,sizeof vectors/sizeof *vectors); }
ROW(fraction_rgb,2640,rci_prim_fraction_rgb)
ROW(fraction_alpha,2641,rci_prim_fraction_alpha)
ROW(k4_low,2642,rci_k4_0)
ROW(k4_high,2643,rci_k4_1)
ROW(k5_low,2644,rci_k5_0)
ROW(k5_high,2645,rci_k5_1)
ROW(key_center,2646,rci_key_center)
ROW(key_scale,2647,rci_key_scale)
ROW(key_width,2648,rci_key_width)
ROW(key_ties,2649,rci_key_ties)
#undef ROW
ACCU_TEST_TABLE(accu_rdp_input_tests) = {
    {2640,"rdp.combiner.primitive-lod-rgb",fraction_rgb,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2641,"rdp.combiner.primitive-lod-alpha",fraction_alpha,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2642,"rdp.combiner.k4-low",k4_low,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2643,"rdp.combiner.k4-high",k4_high,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2644,"rdp.combiner.k5-low",k5_low,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2645,"rdp.combiner.k5-high",k5_high,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2646,"rdp.combiner.key-center",key_center,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2647,"rdp.combiner.key-scale",key_scale,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2648,"rdp.combiner.key-width-alpha",key_width,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2649,"rdp.combiner.key-halfway-alpha",key_ties,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {0},
};
