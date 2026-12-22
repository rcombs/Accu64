#include "rdp_functional.h"
#include <string.h>

/* Which physical texture tile and pixel reaches each raw combiner input?
 * N64 Programming Manual13.7 predicts mip/detail/sharpen selection;12.6
 * specifies combiner routing. SGI RDP Command Summary tables12/14 encode
 * triangle level/gradients, and19 the raw mux. Explicit selectors avoid SDK
 * texture-name remapping between cycles. Uniform IA16 tags isolate tile and
 * alpha selection; spatial tags distinguish current from pipelined pixels.
 * All addressing, pixels, guards, completion and restoration are ROM scored.
 * The Count budget is bounded recovery, not a scored latency assumption. */
enum { MAX_SAMPLES=171, DRAW_X=4, DRAW_Y=2, TW=8, TH=2 };
struct rcy_vector {
    uint32_t kind,mode,cycle,tile,maximum;
    int32_t ds,dt;
    uint32_t minimum,route,alpha,pattern,spatial,tile0,tile1;
    int32_t fraction;
    uint32_t reserved,expected[16];
};
#include "rdp_cycle_vectors.inc"
struct sample {
    uint32_t fields[16];
    struct rdpf_io io;
    uint32_t expected[16],pixels[RDPF_PIXELS],source[RDPF_SOURCE_WORDS];
    uint32_t commands[RDPF_COMMAND_WORDS];
};
struct packet {
    uint32_t magic,version,id,count,stride,complete,width,height;
    struct semantic_log log;
    struct rdpf_state state;
    struct sample samples[MAX_SAMPLES];
};
#define PACKET ((struct packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct sample)==1448 && offsetof(struct packet,samples)==128 &&
               sizeof(struct packet)<=ACCU_probe_packet_BYTES,"RCY1 capture ABI and capacity");

static void stage(const struct rcy_vector *v)
{
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(rdpf_frame),ACCU_rdpf_frame_BYTES);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(rdpf_source),ACCU_rdpf_source_BYTES);
    volatile uint32_t *frame=rdpf_frame();
    volatile uint32_t *source=UncachedAddr(ACCU_SCRATCH(rdpf_source));
    for (unsigned i=0; i<RDPF_PIXELS; ++i) frame[i]=rdpf_guard(i,0);
    for (unsigned i=0; i<RDPF_SOURCE_WORDS; ++i) source[i]=rdpf_guard(i,1);
    volatile uint16_t *tex=(void *)(source+16);
    for (unsigned i=0; i<64; ++i) tex[i]=rcy_textures[v->spatial][v->pattern][i];
}

/* Raw RGB fields, not SDK logical texture names. Alpha output is always ONE:
 * alpha observations instead travel through RGB and avoid framebuffer coverage.
 * A/B=8,C=16,D=7 select zero; D=0 selects previous COMBINED. */
static uint64_t mux(unsigned pass,unsigned a,unsigned b,unsigned c,unsigned d)
{
    if (!pass) return (uint64_t)a<<52|(uint64_t)b<<28|(uint64_t)c<<47|(uint64_t)d<<15|
        UINT64_C(7)<<44|UINT64_C(7)<<12|UINT64_C(7)<<41|UINT64_C(6)<<9;
    return (uint64_t)a<<37|(uint64_t)b<<24|(uint64_t)c<<32|(uint64_t)d<<6|
        UINT64_C(7)<<21|UINT64_C(7)<<3|UINT64_C(7)<<18|UINT64_C(6);
}
static uint64_t tex_mux(unsigned pass,unsigned raw,bool alpha)
{
    return alpha ? mux(pass,6,8,7+raw,7) : mux(pass,8,8,16,raw);
}
static uint64_t combine(const struct rcy_vector *v)
{
    if (v->kind==2) return mux(0,3,8,13,5)|mux(1,8,8,16,0);
    if (v->cycle==1) return tex_mux(0,v->route==4 ? 1 : 2,v->alpha)|
        tex_mux(1,v->route==4 ? 1 : 2,v->alpha);
    const unsigned first=v->route==1 || v->route==3 ? 2 : 1;
    return tex_mux(0,first,v->alpha)|(v->route<2 ? mux(1,8,8,16,0) : tex_mux(1,v->route==2 ? 1 : 2,v->alpha));
}

static unsigned commands(const struct rcy_vector *v)
{
    rdpf_clear_commands();
    unsigned n=0;
    uint64_t som=SOM_TF0_RGB|SOM_TF1_RGB|SOM_RGBDITHER_NONE|SOM_ALPHADITHER_NONE|
        SOM_COVERAGE_DEST_ZAP|(UINT64_C(15)<<32);
    if (v->cycle==2) som |= SOM_CYCLE_2;
    if (v->kind==1 || v->kind==2) {
        som |= SOM_TEXTURE_LOD;
        if (v->mode==1) som |= SOM_TEXTURE_SHARPEN;
        if (v->mode==2) som |= SOM_TEXTURE_DETAIL;
    }
    const uint64_t cc=combine(v);
    rdpf_command(&n,0xe7000000,0);
    rdpf_command(&n,0xef000000|((som>>32)&0xffffff),(uint32_t)som);
    rdpf_command(&n,0xed000000|(DRAW_X*4<<12)|(DRAW_Y*4),
                  ((DRAW_X+TW)*4<<12)|((DRAW_Y+TH)*4));
    rdpf_command(&n,0xff180000|(RDPF_WIDTH-1),PhysicalAddr(ACCU_SCRATCH(rdpf_frame)+64));
    rdpf_command(&n,0xfc000000|((cc>>32)&0xffffff),(uint32_t)cc);
    rdpf_command(&n,0xfa000000|(v->minimum<<8),0x406070ff);
    rdpf_command(&n,0xfb000000,0x807080ff);

    /* Load all eight tagged rows once. The numeric source precompensates the
     * odd-row word exchange, since each descriptor subsequently samples T=0. */
    rdpf_command(&n,0xfd700007,PhysicalAddr(ACCU_SCRATCH(rdpf_source)+64));
    rdpf_command(&n,0xf5700400,7u<<24);
    rdpf_command(&n,0xe6000000,0);
    rdpf_command(&n,0xf4000000,(7u<<24)|(28u<<12)|28u);
    rdpf_command(&n,0xe7000000,0);
    for (unsigned tile=0; tile<8; ++tile) {
        /* Spatial references repeat every eight S texels. Uniform tags clamp
         * both axes so large LOD derivatives cannot address another row. */
        rdpf_command(&n,0xf5700400|(tile*2),(tile<<24)|(v->spatial ? 0x00080030 : 0x00080200));
        rdpf_command(&n,0xf2000000,(tile<<24)|(28u<<12));
    }

    /* Vertical edges span X=0..16; the scissor selects X=4..12. Unlike
     * rectangles, textured triangles supply max LOD. Coefficients use
     * 1/32-texel units in their integer halves; perspective is disabled.
     * Spatial rows use separate one-row primitives, each ending at the
     * scissor bottom, so the next-pixel check never borrows a following
     * scanline's initial coordinate. Every drawn pixel remains scored. */
    const unsigned passes=v->spatial ? 2 : 1;
    for (unsigned row=0; row<passes; ++row) {
        const unsigned top=DRAW_Y+row;
        const unsigned bottom=v->spatial ? top+1 : DRAW_Y+TH;
        const unsigned yh=v->spatial ? top-1 : 1;
        const unsigned yl=v->spatial ? bottom : 5;
        rdpf_command(&n,0xe7000000,0);
        rdpf_command(&n,0xed000000|(DRAW_X*4<<12)|(top*4),
                      ((DRAW_X+TW)*4<<12)|(bottom*4));
        /* Mip references take X differences toward increasing X. Use the
         * matching traversal direction; complement-based negative magnitudes
         * differ by one at exact mip boundaries if this direction reverses. */
        const int32_t start_s=v->spatial ? 16*32 : -5*v->ds;
        const uint32_t near_x=v->spatial ? 0 : 16u<<16;
        const uint32_t major_x=v->spatial ? 16u<<16 : 0;
        const uint32_t tri[24]={
            0x0a000000|(v->spatial ? 0 : 0x800000)|(yl*4)|(v->maximum<<19)|(v->tile<<16),
            (yl*4<<16)|(yh*4), near_x,0,major_x,0,near_x,0,
            (uint32_t)(uint16_t)start_s<<16, 1u<<16,
            (uint32_t)(uint16_t)v->ds<<16,0, 0,0,0,0,
            (uint16_t)v->dt,0,(uint16_t)v->dt,0, 0,0,0,0,
        };
        for (unsigned i=0; i<24; i+=2) rdpf_command(&n,tri[i],tri[i+1]);
    }
    rdpf_command(&n,0xe9000000,0);
    return n;
}

static void observe(struct semantic_log *l,unsigned arm,const struct rcy_vector *v,struct sample *s)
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
    const uint16_t *tex=rcy_textures[v->spatial][v->pattern];
    for (unsigned i=0; i<RDPF_SOURCE_WORDS; ++i) {
        s->source[i]=source[i];
        const unsigned j=(i-16)*2;
        const uint32_t expected=i>=16 && i<48 ? (uint32_t)tex[j]<<16|tex[j+1] : rdpf_guard(i,1);
        semantic_check(l,arm,160+i,s->source[i],expected);
    }
    for (unsigned i=0; i<RDPF_COMMAND_WORDS; ++i) s->commands[i]=RDPF_COMMANDS[i];
}

static void run(struct accu_result *r,unsigned id,const struct rcy_vector *vectors,unsigned count)
{
    assert(count<=MAX_SAMPLES);
    memset(PACKET,0,sizeof *PACKET);
    struct semantic_log *l=&PACKET->log;
    semantic_reset(l,id);
    PACKET->magic=0x52435931; PACKET->version=1; PACKET->id=id;
    PACKET->stride=sizeof(struct sample); PACKET->width=RDPF_WIDTH; PACKET->height=RDPF_HEIGHT;
    accu_probe_capture(id,PACKET,sizeof *PACKET);
    if (!rdpf_begin(r,l)) goto finish;
    for (unsigned arm=0; arm<count; ++arm) {
        const struct rcy_vector *v=&vectors[arm];
        struct sample *s=&PACKET->samples[PACKET->count++];
        memcpy(s->fields,v,sizeof s->fields);memcpy(s->expected,v->expected,sizeof s->expected);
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
#define ROW(name,id,vectors) static void name(struct accu_result *r) { run(r,id,vectors,sizeof vectors/sizeof *vectors); }
ROW(routing,2620,rcy_routing)
ROW(normal_rgb,2621,rcy_lod_0_0)
ROW(normal_alpha,2622,rcy_lod_0_1)
ROW(sharp_rgb,2623,rcy_lod_1_0)
ROW(sharp_alpha,2624,rcy_lod_1_1)
ROW(detail_rgb,2625,rcy_lod_2_0)
ROW(detail_alpha,2626,rcy_lod_2_1)
ROW(fractions,2627,rcy_fractions)
ROW(spatial,2628,rcy_spatial)
ROW(limits,2629,rcy_fraction_limits)
#undef ROW
ACCU_TEST_TABLE(accu_rdp_cycle_tests) = {
    {2620,"rdp.texture.cycle-routing",routing,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2621,"rdp.texture.lod-rgb",normal_rgb,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2622,"rdp.texture.lod-alpha",normal_alpha,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2623,"rdp.texture.sharpen-rgb",sharp_rgb,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2624,"rdp.texture.sharpen-alpha",sharp_alpha,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2625,"rdp.texture.detail-rgb",detail_rgb,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2626,"rdp.texture.detail-alpha",detail_alpha,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2627,"rdp.texture.lod-fraction",fractions,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2628,"rdp.texture.pipeline-pixel",spatial,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2629,"rdp.texture.lod-limit-fraction",limits,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {0},
};
