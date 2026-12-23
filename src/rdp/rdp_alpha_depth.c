#include "rdp_functional.h"
#include <string.h>

/* Can a fragment preserve color yet still update Z, and which discarded
 * fragments leave both untouched? Initialize RGBA16 color/hidden coverage
 * and compressed Z by RDP FILL, draw a near textured foreground, and score
 * both images. A duplicate pixel then exposes hidden coverage through an
 * exact forced blend; a farther green pixel tests foreground occlusion.
 * Manual15.3/15.5 and SGI Command Summary tables19-22 define this path.
 * All colors, coverage and depths are exact; Count only bounds recovery. */
enum { RAD_SAMPLES=64, RAD_PHASES=2, RAD_X=4, RAD_Y=2,
       ACCU_rad_depth_OFFSET=0x8000, ACCU_rad_depth_BYTES=512 };
ACCU_SCRATCH_CHECK(rad_depth,512,64);
ACCU_SCRATCH_BEFORE(rdpf_live,rad_depth);
ACCU_SCRATCH_BEFORE(rad_depth,rdpf_frame);
struct rad_vector {
    uint32_t aa,force,memory_factor,control,memory_color,texture,alpha,count,
             admitted,color,depth,witness,final_color,final_depth,som,stored;
};
#include "rdp_alpha_depth_vectors.inc"
struct sample {
    struct rad_vector vector;
    struct rdpf_io io[RAD_PHASES];
    uint32_t commands[RAD_PHASES][RDPF_COMMAND_WORDS];
    uint32_t pixels[RAD_PHASES][RDPF_PIXELS],depth[RAD_PHASES][RDPF_PIXELS];
    uint32_t source[RAD_PHASES][RDPF_SOURCE_WORDS];
};
struct packet {
    uint32_t magic,version,id,count,stride,complete,width,height;
    struct semantic_log log;
    struct rdpf_state state;
    struct sample samples[RAD_SAMPLES];
};
#define PACKET ((struct packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct rad_vector)==64 && sizeof(struct sample)==3728 &&
               offsetof(struct packet,samples)==128 && sizeof(struct packet)<=ACCU_probe_packet_BYTES,
               "RAD1 capture capacity");
static uint64_t rad_modes(void)
{
    return SOM_TF0_RGB|SOM_TF1_RGB|SOM_RGBDITHER_NONE|SOM_ALPHADITHER_NONE|(UINT64_C(15)<<32);
}
static void mode(unsigned *n,uint64_t som)
{
    rdpf_command(n,0xef000000|((som>>32)&0xffffff),(uint32_t)som);
}
static void combine(unsigned *n,uint64_t cc)
{
    rdpf_command(n,0xfc000000|((cc>>32)&0xffffff),(uint32_t)cc);
}
static uint32_t mux(unsigned p,unsigned a,unsigned m,unsigned b)
{
    return p<<30|a<<26|m<<22|b<<18|p<<28|a<<24|m<<20|b<<16;
}
static void rect(unsigned *n,unsigned x,unsigned width,unsigned s)
{
    rdpf_command(n,0xe4000000|((x+width)*4<<12)|((RAD_Y+1)*4),(x*4<<12)|(RAD_Y*4));
    rdpf_command(n,s<<16,0); /* Constant texel coordinate across duplicate pixels. */
}
static void stage(void)
{
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(rdpf_frame),ACCU_rdpf_frame_BYTES);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(rad_depth),ACCU_rad_depth_BYTES);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(rdpf_source),ACCU_rdpf_source_BYTES);
    volatile uint32_t *z=UncachedAddr(ACCU_SCRATCH(rad_depth));
    volatile uint32_t *source=UncachedAddr(ACCU_SCRATCH(rdpf_source));
    for (unsigned i=0;i<RDPF_PIXELS;++i) {
        rdpf_frame()[i]=rdpf_guard(i,0);z[i]=rdpf_guard(i,3);
    }
    for (unsigned i=0;i<RDPF_SOURCE_WORDS;++i) source[i]=rdpf_guard(i,1);
    for (unsigned i=16;i<20;++i) source[i]=0xf800f801; /* Red, alternating alpha0/255, 4x2. */
}
static unsigned foreground(const struct rad_vector *v)
{
    rdpf_clear_commands();unsigned n=0;
    rdpf_command(&n,0xe7000000,0);
    mode(&n,SOM_CYCLE_FILL);
    rdpf_command(&n,0xed000000,(RDPF_WIDTH*4<<12)|(RDPF_HEIGHT*4));
    rdpf_command(&n,0xff100000|(RDPF_WIDTH-1),PhysicalAddr(ACCU_SCRATCH(rad_depth)+64));
    rdpf_command(&n,0xf7000000,0xfffcfffc);
    rdpf_command(&n,0xf6000000|((RDPF_WIDTH-1)*4<<12)|((RDPF_HEIGHT-1)*4),0);
    rdpf_command(&n,0xe7000000,0);
    rdpf_command(&n,0xff100000|(RDPF_WIDTH-1),PhysicalAddr(ACCU_SCRATCH(rdpf_frame)+64));
    rdpf_command(&n,0xf7000000,0x003f003f); /* Blue, stored coverage7 including hidden bits. */
    rdpf_command(&n,0xf6000000|((RDPF_WIDTH-1)*4<<12)|((RDPF_HEIGHT-1)*4),0);
    rdpf_command(&n,0xe7000000,0);
    rdpf_command(&n,0xfd100003,PhysicalAddr(ACCU_SCRATCH(rdpf_source)+64));
    rdpf_command(&n,0xf5100200,7u<<24);
    rdpf_command(&n,0xe6000000,0);
    rdpf_command(&n,0xf4000000,(7u<<24)|(12u<<12)|4);
    rdpf_command(&n,0xe7000000,0);
    rdpf_command(&n,0xf5100200,0x00080200);
    rdpf_command(&n,0xf2000000,(12u<<12)|4);
    mode(&n,rad_modes()|v->som|(v->texture==1 ? SOM_SAMPLE_BILINEAR : 0));
    rdpf_command(&n,0xfe000000,PhysicalAddr(ACCU_SCRATCH(rad_depth)+64));
    rdpf_command(&n,0xee000000,1024u<<16); /* Near primitive Z, zero DZ. */
    combine(&n,RDPQ_COMBINER_TEX);
    rect(&n,RAD_X,4,v->texture==2 ? 32 : v->texture==1 ? 16 : 0);
    rdpf_command(&n,0xe9000000,0);
    return n;
}
static unsigned witnesses(void)
{
    rdpf_clear_commands();unsigned n=0;
    rdpf_command(&n,0xe7000000,0);
    /* This destructive read of x6 converts all three stored coverage bits
     * to a visible gray. Z compare/update stay off, and DZ=0x8000 fixes
     * the memory-alpha shifter at zero. Other duplicate pixels retain Z. */
    mode(&n,rad_modes()|0x4244|mux(0,1,2,1));
    combine(&n,RDPQ_COMBINER_FLAT);
    rdpf_command(&n,0xfa000000,0x000000ff);
    rdpf_command(&n,0xf9000000,0xffffff00);
    rdpf_command(&n,0xf8000000,0);
    rdpf_command(&n,0xee000000,0x8000);
    rect(&n,RAD_X+2,1,0);
    rdpf_command(&n,0xe7000000,0);
    /* If foreground admission updated Z, this farther green pixel fails
     * the opaque comparison even when foreground RGB stayed blue. */
    mode(&n,rad_modes()|0x4074|mux(0,0,0,0));
    combine(&n,RDPQ_COMBINER_FLAT);
    rdpf_command(&n,0xfa000000,0x00ff00ff);
    rdpf_command(&n,0xee000000,2048u<<16);
    rect(&n,RAD_X,1,0);
    rdpf_command(&n,0xe9000000,0);
    return n;
}
static uint32_t expected_word(const struct rad_vector *v,unsigned pass,unsigned i,bool depth)
{
    if (i<16 || i>=64) return rdpf_guard(i,depth ? 3 : 0);
    uint32_t result=0;
    for (unsigned half=0;half<2;++half) {
        const unsigned pixel=(i-16)*2+half,x=pixel%RDPF_WIDTH,y=pixel/RDPF_WIDTH;
        unsigned value=depth ? 0xfffc : 0x003f;
        if (y==RAD_Y && x>=RAD_X && x<RAD_X+4) {
            value=depth ? v->depth : v->color;
            if (pass && x==RAD_X) value=depth ? v->final_depth : v->final_color;
            if (pass && x==RAD_X+2 && !depth) value=v->witness;
        }
        result=(result<<16)|value;
    }
    return result;
}
static void observe(struct semantic_log *l,unsigned arm,unsigned pass,const struct rad_vector *v,struct sample *s)
{
    const volatile uint32_t *z=UncachedAddr(ACCU_SCRATCH(rad_depth));
    const volatile uint32_t *source=UncachedAddr(ACCU_SCRATCH(rdpf_source));
    const unsigned stamp=arm*RAD_PHASES+pass;
    for (unsigned i=0;i<RDPF_PIXELS;++i) {
        s->pixels[pass][i]=rdpf_frame()[i];s->depth[pass][i]=z[i];
        semantic_check(l,stamp,32+i,s->pixels[pass][i],expected_word(v,pass,i,false));
        semantic_check(l,stamp,160+i,s->depth[pass][i],expected_word(v,pass,i,true));
    }
    for (unsigned i=0;i<RDPF_SOURCE_WORDS;++i) {
        s->source[pass][i]=source[i];
        semantic_check(l,stamp,288+i,s->source[pass][i],i>=16 && i<20 ? 0xf800f801 : rdpf_guard(i,1));
    }
}
static void run(struct accu_result *r,unsigned id,const struct rad_vector *vectors)
{
    memset(PACKET,0,sizeof *PACKET);
    struct semantic_log *l=&PACKET->log;semantic_reset(l,id);
    PACKET->magic=0x52414431;PACKET->version=1;PACKET->id=id;
    PACKET->stride=sizeof(struct sample);PACKET->width=RDPF_WIDTH;PACKET->height=RDPF_HEIGHT;
    accu_probe_capture(id,PACKET,sizeof *PACKET);
    if (!rdpf_begin(r,l)) goto finish;
    for (unsigned arm=0;arm<48;++arm) {
        const struct rad_vector *v=&vectors[arm];
        struct sample *s=&PACKET->samples[PACKET->count++];s->vector=*v;
        stage();
        for (unsigned pass=0;pass<RAD_PHASES;++pass) {
            const unsigned words=pass ? witnesses() : foreground(v);
            for (unsigned i=0;i<RDPF_COMMAND_WORDS;++i) s->commands[pass][i]=RDPF_COMMANDS[i];
            if (!rdpf_submit(l,arm*RAD_PHASES+pass,words,&s->io[pass])) goto finish;
            observe(l,arm,pass,v,s);
        }
    }
finish:
    rdpf_cleanup();PACKET->state=*RDPF_STATE;
    semantic_check(l,0xffff,0xffff,PACKET->count,48);
    semantic_finish(r,l);PACKET->complete=1;
    accu_probe_capture(id,PACKET,offsetof(struct packet,samples)+PACKET->count*sizeof(struct sample));
}
#define ROW(n) static void row##n(struct accu_result *r) { run(r,2830+n,rad_group##n); }
ROW(0) ROW(1) ROW(2) ROW(3) ROW(4) ROW(5) ROW(6) ROW(7)
#undef ROW
ACCU_TEST_TABLE(accu_rdp_alpha_depth_tests) = {
    {2830,"rdp.alpha-z.aa0-force0-inverse",row0,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2831,"rdp.alpha-z.aa0-force0-memory",row1,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2832,"rdp.alpha-z.aa0-force1-inverse",row2,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2833,"rdp.alpha-z.aa0-force1-memory",row3,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2834,"rdp.alpha-z.aa1-force0-inverse",row4,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2835,"rdp.alpha-z.aa1-force0-memory",row5,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2836,"rdp.alpha-z.aa1-force1-inverse",row6,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2837,"rdp.alpha-z.aa1-force1-memory",row7,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {0},
};
