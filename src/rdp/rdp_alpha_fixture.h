#ifndef ACCU64_RDP_ALPHA_FIXTURE_H
#define ACCU64_RDP_ALPHA_FIXTURE_H
#include "rdp_functional.h"
#include <string.h>

/* What does the eight-sample mask become after alpha modulation, write
 * gating, coverage storage and blending? Manual15.2/15.3/15.5 defines this
 * pipeline; SGI Command Summary12/13/19/20 defines the raw primitive/mux.
 * Independent references keep both full framebuffer words and all input
 * constants. Black-color controls isolate coverage from blend arithmetic;
 * numeric cases then expose five-bit factors, bypass and normalization.
 * This fixture is functional: Count supplies bounded recovery, not a band.
 * Every live state/observation belongs to named scratch or the owning overlay. */
enum { RDA_SAMPLES=256, RDA_COMMANDS=64, RDA_X=4, RDA_Y=2,
       RDA_TWO=1,RDA_SHADED=2,RDA_PAIR=4,RDA_UNIFORM=8 };
struct rda_shape {
    int32_t left,right,dl,dr;
    uint32_t top,bottom,count,cvbit;
};
struct rda_vector {
    uint8_t kind,mode,shape,shade;
    uint16_t parameter,depth;
    uint32_t som,prim,env,fog,blend,memory;
    uint8_t alpha_expected,cvg_expected;
    uint32_t expected0,expected1;
};
#include "rdp_alpha_shapes.inc"
struct rda_sample {
    uint32_t fields[16];
    struct rdpf_io io;
    uint32_t pixels[RDPF_PIXELS],commands[RDA_COMMANDS];
};
struct rda_packet {
    uint32_t magic,version,id,count,stride,complete,width,height;
    struct semantic_log log;
    struct rdpf_state state;
    struct rda_sample samples[RDA_SAMPLES];
};
#define RDA_PACKET ((struct rda_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct rda_shape)==32 && sizeof(struct rda_vector)==44 &&
               sizeof(struct rda_sample)==872 && offsetof(struct rda_packet,samples)==128 &&
               sizeof(struct rda_packet)<=ACCU_probe_packet_BYTES,"RAC1 fixture ABI and capacity");

static uint64_t rda_rgb(unsigned pass,unsigned a,unsigned b,unsigned c,unsigned d)
{
    if (!pass) return (uint64_t)a<<52|(uint64_t)b<<28|(uint64_t)c<<47|(uint64_t)d<<15;
    return (uint64_t)a<<37|(uint64_t)b<<24|(uint64_t)c<<32|(uint64_t)d<<6;
}
static uint64_t rda_alpha(unsigned pass,unsigned a,unsigned b,unsigned c,unsigned d)
{
    if (!pass) return (uint64_t)a<<44|(uint64_t)b<<12|(uint64_t)c<<41|(uint64_t)d<<9;
    return (uint64_t)a<<21|(uint64_t)b<<3|(uint64_t)c<<18|d;
}
static unsigned rda_commands(const struct rda_vector *v)
{
    rdpf_clear_commands();
    unsigned n=0;
    const uint64_t som=SOM_TF0_RGB|SOM_TF1_RGB|SOM_RGBDITHER_NONE|SOM_ALPHADITHER_NONE|
        (UINT64_C(15)<<32)|((v->mode&RDA_TWO) ? SOM_CYCLE_2 : 0);
    const uint64_t cc=rda_rgb(0,8,8,16,3)|rda_alpha(0,7,7,7,3)|
        rda_rgb(1,8,8,16,(v->mode&RDA_TWO) ? 0 : 3)|rda_alpha(1,7,7,7,v->kind==10 ? 5 : 3);
    rdpf_command(&n,0xe7000000,0);
    if (v->mode&RDA_UNIFORM) {
        /* The first two-cycle blend consumes the preceding memory-color
         * latch. Seed it with an explicit preceding image read, preserving
         * the uniform source word. PipeSync alone does not initialize it.
         * This pixel is included in the full-frame comparison below. */
        const uint64_t seedcc=rda_rgb(0,8,8,16,3)|rda_alpha(0,7,7,7,3)|
            rda_rgb(1,8,8,16,3)|rda_alpha(1,7,7,7,3);
        rdpf_command(&n,0xef000000|((som>>32)&0xffffff),0x4348);
        rdpf_command(&n,0xff180000|(RDPF_WIDTH-1),PhysicalAddr(ACCU_SCRATCH(rdpf_frame)+64));
        rdpf_command(&n,0xfc000000|((seedcc>>32)&0xffffff),(uint32_t)seedcc);
        rdpf_command(&n,0xfa000000,(v->memory&0xffffff00)|255);
        rdpf_command(&n,0xed008008,0x0000c00c);
        rdpf_command(&n,0x0880000c,0x000c0008);
        rdpf_command(&n,3u<<16,0);
        rdpf_command(&n,2u<<16,0);
        rdpf_command(&n,3u<<16,0);
        rdpf_command(&n,0xe7000000,0);
    }
    rdpf_command(&n,0xef000000|((som>>32)&0xffffff),v->som);
    rdpf_command(&n,0xff180000|(RDPF_WIDTH-1),PhysicalAddr(ACCU_SCRATCH(rdpf_frame)+64));
    rdpf_command(&n,0xfc000000|((cc>>32)&0xffffff),(uint32_t)cc);
    rdpf_command(&n,0xfa000000,v->prim);
    rdpf_command(&n,0xfb000000,v->env);
    rdpf_command(&n,0xf8000000,v->fog);
    /* With depth compare/update disabled, primitive DZ still supplies the
     * documented blender shifters. No depth-buffer address is borrowed. */
    rdpf_command(&n,0xee000000,(0x1234u<<16)|v->depth);

    const struct rda_shape *s=&rda_shapes[v->shape];
    const unsigned passes=(v->mode&RDA_PAIR) ? 2 : 1;
    for (unsigned pass=0; pass<passes; ++pass) {
        const unsigned x=RDA_X+pass*2;
        const unsigned threshold=(v->mode&RDA_PAIR) ?
            (v->alpha_expected<255-pass ? v->alpha_expected+pass : 255) : v->blend&255;
        rdpf_command(&n,0xe7000000,0);
        rdpf_command(&n,0xf9000000,(v->blend&0xffffff00)|threshold);
        rdpf_command(&n,0xed000000|(x*4<<12)|(RDA_Y*4),((x+1)*4<<12)|((RDA_Y+1)*4));

        /* Exact quarter-pixel vertical/diagonal edges. Scissoring to a single
         * pixel prevents slants used for seven-sample controls touching a
         * neighbor. Fractional-Y cases have vertical edges, so the previous-
         * scanline X coefficient convention introduces no offset ambiguity. */
        const uint32_t opcode=(v->mode&RDA_SHADED) ? 0x0c800000 : 0x08800000;
        rdpf_command(&n,opcode|(RDA_Y*4+s->bottom),
                      ((RDA_Y*4+s->bottom)<<16)|(RDA_Y*4+s->top));
        rdpf_command(&n,(uint32_t)((int32_t)(x<<16)+(s->right+s->dr*(int32_t)s->bottom)*16384),0);
        rdpf_command(&n,(uint32_t)((int32_t)(x<<16)+s->left*16384),(uint32_t)(s->dl*65536));
        rdpf_command(&n,(uint32_t)((int32_t)(x<<16)+s->right*16384),(uint32_t)(s->dr*65536));
        if (v->mode&RDA_SHADED) {
            /* Constant shade alpha, zero gradients. RGB combiner inputs stay
             * programmed constants; only the blender's shade-alpha mux uses it. */
            for (unsigned word=0; word<16; word+=2)
                rdpf_command(&n,0,word==0 ? v->shade : 0);
        }
    }
    rdpf_command(&n,0xe9000000,0);
    assert(n<=RDA_COMMANDS);
    return n;
}
static void rda_stage(const struct rda_vector *v)
{
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(rdpf_frame),ACCU_rdpf_frame_BYTES);
    for (unsigned i=0; i<RDPF_PIXELS; ++i) rdpf_frame()[i]=
        (v->mode&RDA_UNIFORM) && i>=RDPF_FRAME_PREFIX && i<RDPF_FRAME_PREFIX+RDPF_FRAME_WORDS ?
        v->memory : rdpf_guard(i,0);
    rdpf_frame()[RDPF_FRAME_PREFIX+RDA_Y*RDPF_WIDTH+RDA_X]=v->memory;
    if (v->mode&RDA_PAIR) rdpf_frame()[RDPF_FRAME_PREFIX+RDA_Y*RDPF_WIDTH+RDA_X+2]=v->memory;
}
static void rda_reference(struct rda_sample *s,const struct rda_vector *v)
{
#define REF(i,key) s->fields[i]=v->key
    REF(0,kind);REF(1,mode);REF(2,shape);REF(3,shade);REF(4,parameter);REF(5,depth);
    REF(6,som);REF(7,prim);REF(8,env);REF(9,fog);REF(10,blend);REF(11,memory);
    REF(12,alpha_expected);REF(13,cvg_expected);REF(14,expected0);REF(15,expected1);
#undef REF
}
static void rda_observe(struct semantic_log *l,unsigned arm,const struct rda_vector *v,struct rda_sample *s)
{
    const volatile uint32_t *frame=rdpf_frame();
    for (unsigned i=0; i<RDPF_PIXELS; ++i) {
        uint32_t expected=(v->mode&RDA_UNIFORM) && i>=RDPF_FRAME_PREFIX &&
            i<RDPF_FRAME_PREFIX+RDPF_FRAME_WORDS ? v->memory : rdpf_guard(i,0);
        if (i==RDPF_FRAME_PREFIX+RDA_Y*RDPF_WIDTH+RDA_X) expected=v->expected0;
        if ((v->mode&RDA_PAIR) && i==RDPF_FRAME_PREFIX+RDA_Y*RDPF_WIDTH+RDA_X+2) expected=v->expected1;
        s->pixels[i]=frame[i];
        semantic_check(l,arm,32+i,s->pixels[i],expected);
    }
    for (unsigned i=0; i<RDA_COMMANDS; ++i) s->commands[i]=RDPF_COMMANDS[i];
}
static void rda_run(struct accu_result *r,unsigned id,const struct rda_vector *vectors,unsigned count)
{
    assert(count<=RDA_SAMPLES);
    memset(RDA_PACKET,0,sizeof *RDA_PACKET);
    struct semantic_log *l=&RDA_PACKET->log;
    semantic_reset(l,id);
    RDA_PACKET->magic=0x52414331;RDA_PACKET->version=1;RDA_PACKET->id=id;
    RDA_PACKET->stride=sizeof(struct rda_sample);RDA_PACKET->width=RDPF_WIDTH;RDA_PACKET->height=RDPF_HEIGHT;
    accu_probe_capture(id,RDA_PACKET,sizeof *RDA_PACKET);
    if (!rdpf_begin(r,l)) goto finish;
    for (unsigned arm=0; arm<count; ++arm) {
        const struct rda_vector *v=&vectors[arm];
        struct rda_sample *s=&RDA_PACKET->samples[RDA_PACKET->count++];
        rda_reference(s,v);rda_stage(v);
        const unsigned words=rda_commands(v);
        if (!rdpf_submit(l,arm,words,&s->io)) goto finish;
        rda_observe(l,arm,v,s);
    }
finish:
    rdpf_cleanup();RDA_PACKET->state=*RDPF_STATE;
    semantic_check(l,0xffff,0xffff,RDA_PACKET->count,count);
    semantic_finish(r,l);RDA_PACKET->complete=1;
    accu_probe_capture(id,RDA_PACKET,offsetof(struct rda_packet,samples)+RDA_PACKET->count*sizeof(struct rda_sample));
}
#endif
