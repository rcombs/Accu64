#include "rdp_functional.h"
#include <string.h>

/* Does the combiner round once at the product and preserve its nine-bit
 * intermediate value until the next cycle? N64 Programming Manual12.6
 * specifies the two-stage equation and sources; SGI RDP Command Summary
 * table19 encodes each raw slot. Independent integer references distinguish
 * early eight-bit saturation, ordinary signed extension and special A/B/D
 * expansion. Nontextured, unshaded triangles isolate programmed constants
 * from texture sampling and vertex interpolation. Alpha intermediates travel
 * through RGB, independently of the framebuffer's coverage byte. */
enum { SAMPLES=192, DRAW_X=4, DRAW_Y=2, TW=8, TH=2 };
struct rcp_vector {
    uint32_t mode,b0,d0,stage1,b1,d1,prim,env;
    int32_t raw0r,raw0g,raw0b,raw1r,raw1g,raw1b,alpha0;
    uint32_t reserved,expected[16];
};
#include "rdp_precision_vectors.inc"
struct sample {
    uint32_t fields[16];
    struct rdpf_io io;
    uint32_t expected[16],pixels[RDPF_PIXELS],commands[RDPF_COMMAND_WORDS];
};
struct packet {
    uint32_t magic,version,id,count,stride,complete,width,height;
    struct semantic_log log;
    struct rdpf_state state;
    struct sample samples[SAMPLES];
};
#define PACKET ((struct packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct sample)==1192 && offsetof(struct packet,samples)==128 &&
               sizeof(struct packet)<=ACCU_probe_packet_BYTES,"RCP1 capture ABI and capacity");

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
static unsigned sub(unsigned selector,bool a)
{
    /* ENV, PRIM, alpha ONE, ZERO. RGB fixtures never select index2:
     * RGB B=6 is KEYCENTER, while alpha B=6 is ONE. */
    switch (selector&3) {
    case 0:return 5;
    case 1:return 3;
    case 2:return 6;
    default:return a ? 7 : 8;
    }
}
static unsigned add(unsigned selector)
{
    switch (selector) {
    case 0:return 7;
    case 1:return 3;
    case 2:return 5;
    default:return 6;
    }
}
static uint64_t combine(const struct rcp_vector *v)
{
    const unsigned a=v->b0&256 ? 6 : 3;
    uint64_t cc=v->mode==2 ? rgb(0,8,8,16,7) : rgb(0,a,sub(v->b0,false),10,add(v->d0));
    cc |= v->mode==2 ? alpha(0,a,sub(v->b0,true),5,add(v->d0)) : alpha(0,7,7,7,6);
    cc |= alpha(1,7,7,7,6);
    if (!v->mode) return cc|rgb(1,a,sub(v->b0,false),10,add(v->d0));
    if (v->mode==2) return cc|rgb(1,3,5,7,5); /* (PRIM-ENV)*COMBINED_ALPHA+ENV */
    switch (v->stage1) {
    case 1:return cc|rgb(1,0,sub(v->b1,false),12,add(v->d1));
    case 2:return cc|rgb(1,3,0,12,add(v->d1));
    case 3:return cc|rgb(1,3,5,0,add(v->d1));
    case 4:return cc|rgb(1,3,5,12,0);
    default:return cc|rgb(1,8,8,16,0);
    }
}
static unsigned commands(const struct rcp_vector *v)
{
    rdpf_clear_commands();
    unsigned n=0;
    uint64_t som=SOM_TF0_RGB|SOM_TF1_RGB|SOM_RGBDITHER_NONE|SOM_ALPHADITHER_NONE|
        SOM_COVERAGE_DEST_ZAP|(UINT64_C(15)<<32);
    if (v->mode) som |= SOM_CYCLE_2;
    const uint64_t cc=combine(v);
    rdpf_command(&n,0xe7000000,0);
    rdpf_command(&n,0xef000000|((som>>32)&0xffffff),(uint32_t)som);
    rdpf_command(&n,0xed000000,(RDPF_WIDTH*4<<12)|(RDPF_HEIGHT*4));
    rdpf_command(&n,0xff180000|(RDPF_WIDTH-1),PhysicalAddr(ACCU_SCRATCH(rdpf_frame)+64));
    rdpf_command(&n,0xfc000000|((cc>>32)&0xffffff),(uint32_t)cc);
    rdpf_command(&n,0xfa000000,v->prim);
    rdpf_command(&n,0xfb000000,v->env);

    /* Vertical raw edges form a fully covered constant 8x2 raster window.
     * No texture/shade/Z coefficient block is present. */
    rdpf_command(&n,0x08800000|((DRAW_Y+TH)*4),((DRAW_Y+TH)*4<<16)|(DRAW_Y*4));
    rdpf_command(&n,(DRAW_X+TW)<<16,0);
    rdpf_command(&n,DRAW_X<<16,0);
    rdpf_command(&n,(DRAW_X+TW)<<16,0);
    rdpf_command(&n,0xe9000000,0);
    return n;
}
static void stage(void)
{
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(rdpf_frame),ACCU_rdpf_frame_BYTES);
    for (unsigned i=0; i<RDPF_PIXELS; ++i) rdpf_frame()[i]=rdpf_guard(i,0);
}
static void observe(struct semantic_log *l,unsigned arm,const struct rcp_vector *v,struct sample *s)
{
    const volatile uint32_t *frame=rdpf_frame();
    for (unsigned i=0; i<RDPF_PIXELS; ++i) {
        s->pixels[i]=frame[i];
        const unsigned index=i-RDPF_FRAME_PREFIX,x=index%RDPF_WIDTH,y=index/RDPF_WIDTH;
        if (i>=RDPF_FRAME_PREFIX && i<RDPF_FRAME_PREFIX+RDPF_FRAME_WORDS &&
            x>=DRAW_X && x<DRAW_X+TW && y>=DRAW_Y && y<DRAW_Y+TH)
            semantic_check(l,arm,32+i,s->pixels[i]&0xffffff00,
                           v->expected[(y-DRAW_Y)*TW+x-DRAW_X]&0xffffff00);
        else semantic_check(l,arm,32+i,s->pixels[i],rdpf_guard(i,0));
    }
    for (unsigned i=0; i<RDPF_COMMAND_WORDS; ++i) s->commands[i]=RDPF_COMMANDS[i];
}
static void run(struct accu_result *r,unsigned id,const struct rcp_vector *vectors,unsigned count)
{
    assert(count==SAMPLES);
    memset(PACKET,0,sizeof *PACKET);
    struct semantic_log *l=&PACKET->log;
    semantic_reset(l,id);
    PACKET->magic=0x52435031; PACKET->version=1; PACKET->id=id;
    PACKET->stride=sizeof(struct sample); PACKET->width=RDPF_WIDTH; PACKET->height=RDPF_HEIGHT;
    accu_probe_capture(id,PACKET,sizeof *PACKET);
    if (!rdpf_begin(r,l)) goto finish;
    for (unsigned arm=0; arm<count; ++arm) {
        const struct rcp_vector *v=&vectors[arm];
        struct sample *s=&PACKET->samples[PACKET->count++];
        memcpy(s->fields,v,sizeof s->fields);memcpy(s->expected,v->expected,sizeof s->expected);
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
ROW(rounding,2630,rcp_rounding)
ROW(clamping,2631,rcp_clamping)
ROW(combined_a,2632,rcp_combined_a)
ROW(combined_b,2633,rcp_combined_b)
ROW(combined_c,2634,rcp_combined_c)
ROW(combined_d,2635,rcp_combined_d)
ROW(combined_alpha,2636,rcp_combined_alpha)
#undef ROW
ACCU_TEST_TABLE(accu_rdp_precision_tests) = {
    {2630,"rdp.combiner.rounding",rounding,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2631,"rdp.combiner.clamp-nine-bit",clamping,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2632,"rdp.combiner.combined-a",combined_a,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2633,"rdp.combiner.combined-b",combined_b,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2634,"rdp.combiner.combined-c",combined_c,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2635,"rdp.combiner.combined-d",combined_d,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2636,"rdp.combiner.combined-alpha",combined_alpha,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {0},
};
