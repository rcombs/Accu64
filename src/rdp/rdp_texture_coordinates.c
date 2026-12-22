#include "rdp_functional.h"
#include <string.h>

/* Do tile addressing and filtering preserve the documented fixed-point
 * coordinates? N64 Programming Manual 13.4 specifies shifts, origin,
 * clamp/mask/mirror; 12.5 and 14.1 specify point, three-point and midpoint
 * averaging. Two nonlinear RGBA16 textures distinguish neighboring taps.
 * The generated references use independent integer addressing/interpolation.
 * Pixel checks ignore only the framebuffer's low coverage byte. No elapsed
 * time is graded: the shared fixed 30 ms wait bounds device ownership. */
enum { TRANSFORMS=177, FILTERS=162, EDGES=144, DRAW_X=4, DRAW_Y=2, TW=8, TH=2 };
struct rco_vector {
    uint32_t kind,mode,smask,tmask,smirror,tmirror,sclamp,tclamp,sshift,tshift;
    uint32_t sl,tl,sh,th;
    int32_t s,t,dsdx,dtdy;
    uint32_t pattern,reserved;
    uint32_t expected[16];
};
#include "rdp_coordinate_vectors.inc"
struct sample {
    uint32_t fields[20];
    struct rdpf_io io;
    uint32_t expected[16],pixels[RDPF_PIXELS],source[RDPF_SOURCE_WORDS];
    uint32_t commands[RDPF_COMMAND_WORDS];
};
struct packet {
    uint32_t magic,version,id,count,stride,complete,width,height;
    struct semantic_log log;
    struct rdpf_state state;
    struct sample samples[TRANSFORMS];
};
#define PACKET ((struct packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct sample)==1464 && offsetof(struct packet,samples)==128 &&
               sizeof(struct packet)<=ACCU_probe_packet_BYTES &&
               sizeof rco_transforms/sizeof *rco_transforms==TRANSFORMS &&
               sizeof rco_filters/sizeof *rco_filters==FILTERS &&
               sizeof rco_filter_edges/sizeof *rco_filter_edges==EDGES,"RCO1 capture ABI and capacity");

static void stage(const struct rco_vector *v)
{
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(rdpf_frame),ACCU_rdpf_frame_BYTES);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(rdpf_source),ACCU_rdpf_source_BYTES);
    volatile uint32_t *frame=rdpf_frame();
    volatile uint32_t *source=UncachedAddr(ACCU_SCRATCH(rdpf_source));
    for (unsigned i=0; i<RDPF_PIXELS; ++i) frame[i]=rdpf_guard(i,0);
    for (unsigned i=0; i<RDPF_SOURCE_WORDS; ++i) source[i]=rdpf_guard(i,1);
    volatile uint16_t *tex=(void *)(source+16);
    for (unsigned i=0; i<64; ++i) tex[i]=rco_textures[v->pattern][i];
}

static unsigned commands(const struct rco_vector *v)
{
    rdpf_clear_commands();
    unsigned n=0;
    uint64_t som=SOM_TF0_RGB|SOM_TF1_RGB|SOM_RGBDITHER_NONE|SOM_ALPHADITHER_NONE|
        SOM_COVERAGE_DEST_ZAP|(UINT64_C(15)<<32);
    if (v->mode) som |= v->mode==1 ? SOM_SAMPLE_BILINEAR : SOM_SAMPLE_MEDIAN;
    const uint64_t cc=RDPQ_COMBINER_TEX;
    rdpf_command(&n,0xe7000000,0);
    rdpf_command(&n,0xef000000|((som>>32)&0xffffff),(uint32_t)som);
    rdpf_command(&n,0xed000000,(RDPF_WIDTH*4<<12)|(RDPF_HEIGHT*4));
    rdpf_command(&n,0xff180000|(RDPF_WIDTH-1),PhysicalAddr(ACCU_SCRATCH(rdpf_frame)+64));
    rdpf_command(&n,0xfc000000|((cc>>32)&0xffffff),(uint32_t)cc);

    /* Load an untransformed complete tile; only the render descriptor below
     * carries the tested address operations. Each row occupies two TMEM words. */
    rdpf_command(&n,0xfd100007,PhysicalAddr(ACCU_SCRATCH(rdpf_source)+64));
    rdpf_command(&n,0xf5100400,7u<<24);
    rdpf_command(&n,0xe6000000,0);
    rdpf_command(&n,0xf4000000,(7u<<24)|(28u<<12)|28u);
    rdpf_command(&n,0xe7000000,0);
    const uint32_t tile=(v->tclamp<<19)|(v->tmirror<<18)|(v->tmask<<14)|(v->tshift<<10)|
        (v->sclamp<<9)|(v->smirror<<8)|(v->smask<<4)|v->sshift;
    rdpf_command(&n,0xf5100400,tile);
    rdpf_command(&n,0xf2000000|(v->sl<<12)|v->tl,(v->sh<<12)|v->th);
    rdpf_command(&n,0xe4000000|(((DRAW_X+TW)*4)<<12)|((DRAW_Y+TH)*4),
                  (DRAW_X*4<<12)|(DRAW_Y*4));
    rdpf_command(&n,(uint32_t)(uint16_t)v->s<<16|(uint16_t)v->t,
                  (uint32_t)(uint16_t)v->dsdx<<16|(uint16_t)v->dtdy);
    rdpf_command(&n,0xe9000000,0);
    return n;
}

static void observe(struct semantic_log *l,unsigned arm,const struct rco_vector *v,struct sample *s)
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
    const volatile uint32_t *source=UncachedAddr(ACCU_SCRATCH(rdpf_source));
    for (unsigned i=0; i<RDPF_SOURCE_WORDS; ++i) {
        s->source[i]=source[i];
        const unsigned j=(i-16)*2;
        const uint32_t expected=i>=16 && i<48 ?
            (uint32_t)rco_textures[v->pattern][j]<<16|rco_textures[v->pattern][j+1] : rdpf_guard(i,1);
        semantic_check(l,arm,160+i,s->source[i],expected);
    }
    for (unsigned i=0; i<RDPF_COMMAND_WORDS; ++i) s->commands[i]=RDPF_COMMANDS[i];
}

static void run(struct accu_result *r,unsigned id,const struct rco_vector *vectors,unsigned count)
{
    memset(PACKET,0,sizeof *PACKET);
    struct semantic_log *l=&PACKET->log;
    semantic_reset(l,id);
    PACKET->magic=0x52434f31; PACKET->version=1; PACKET->id=id;
    PACKET->stride=sizeof(struct sample); PACKET->width=RDPF_WIDTH; PACKET->height=RDPF_HEIGHT;
    accu_probe_capture(id,PACKET,sizeof *PACKET);
    if (!rdpf_begin(r,l)) goto finish;
    for (unsigned arm=0; arm<count; ++arm) {
        const struct rco_vector *v=&vectors[arm];
        struct sample *s=&PACKET->samples[PACKET->count++];
        memcpy(s->fields,v,sizeof s->fields);
        memcpy(s->expected,v->expected,sizeof s->expected);
        stage(v);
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
static void transforms(struct accu_result *r) { run(r,2610,rco_transforms,TRANSFORMS); }
static void filters(struct accu_result *r) { run(r,2611,rco_filters,FILTERS); }
static void edges(struct accu_result *r) { run(r,2612,rco_filter_edges,EDGES); }
ACCU_TEST_TABLE(accu_rdp_coordinate_tests) = {
    {2610,"rdp.texture.coordinates",transforms,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2611,"rdp.texture.filters",filters,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2612,"rdp.texture.filter-edges",edges,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {0},
};
