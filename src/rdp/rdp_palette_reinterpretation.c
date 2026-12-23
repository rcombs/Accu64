#include "rdp_functional.h"
#include <string.h>

/* Does the palette layout survive LoadBlock vs LoadTLUT and tile-size
 * reinterpretation? LoadBlock preserves distinct lanes; LoadTLUT replicates
 * each entry. Compare exact RGB and separately routed alpha at integer and
 * quarter-texel positions, with/without neighboring-texel sampling.
 * SGI Command Summary tables6-10,19,21-22 and Programming Manual13.9/14.3
 * define the path. Deliberate RGBA4/8/16/32 palette reinterpretation follows
 * PeterLemon TEXRECT_Palette; independent numeric inputs replace its images.
 * This is an untimed functional fixture; all observations belong to scratch. */
enum { VECTORS=40, SAMPLES=80, DRAW_X=4, DRAW_Y=2, TW=8, TH=1 };
struct rpr_vector {
    uint32_t size,lut,bank,pattern,method,sampling,width,stride,line;
    uint8_t source[64];
    uint32_t expected[8];
};
#include "rdp_palette_reinterpretation_vectors.inc"
struct sample {
    uint32_t method,pattern,alpha,sampling,size,lut,bank,source_stride;
    struct rdpf_io io;
    uint32_t expected[8],pixels[RDPF_PIXELS],source[RDPF_SOURCE_WORDS],palette[RDPF_PALETTE_WORDS];
    uint32_t commands[RDPF_COMMAND_WORDS];
};
struct packet {
    uint32_t magic,version,id,count,stride,complete,width,height;
    struct semantic_log log;
    struct rdpf_state state;
    struct sample samples[SAMPLES];
};
#define PACKET ((struct packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct sample)==2024 && offsetof(struct packet,samples)==128 &&
               sizeof(struct packet)<=ACCU_probe_packet_BYTES &&
               sizeof rpr_group0/sizeof *rpr_group0==VECTORS,"RPR1 capture ABI and capacity");

static void stage(const struct rpr_vector *v)
{
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(rdpf_frame),ACCU_rdpf_frame_BYTES);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(rdpf_source),ACCU_rdpf_source_BYTES);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(rdpf_palette),ACCU_rdpf_palette_BYTES);
    volatile uint32_t *frame=rdpf_frame();
    volatile uint32_t *source=UncachedAddr(ACCU_SCRATCH(rdpf_source));
    volatile uint32_t *palette=UncachedAddr(ACCU_SCRATCH(rdpf_palette));
    for (unsigned i=0; i<RDPF_PIXELS; ++i) frame[i]=rdpf_guard(i,0);
    for (unsigned i=0; i<RDPF_SOURCE_WORDS; ++i) source[i]=rdpf_guard(i,1);
    for (unsigned i=0; i<RDPF_PALETTE_WORDS; ++i) palette[i]=rdpf_guard(i,2);
    volatile uint8_t *bytes=(void *)(source+16);
    for (unsigned i=0; i<64; ++i) bytes[i]=v->source[i];
    volatile uint16_t *entries=(void *)(palette+16);
    const uint16_t *data=rpr_palette[v->pattern];
    for (unsigned i=0; i<256; ++i) entries[i]=data[i];
}

static unsigned commands(const struct rpr_vector *v,bool alpha)
{
    rdpf_clear_commands();
    unsigned n=0;
    uint64_t som=SOM_RGBDITHER_NONE|SOM_ALPHADITHER_NONE|SOM_COVERAGE_DEST_ZAP|(UINT64_C(15)<<32);
    som |= SOM_TF0_RGB|SOM_TF1_RGB;
    if (v->sampling==1) som |= SOM_SAMPLE_BILINEAR;
    if (v->lut) som |= (uint64_t)(v->lut+1)<<46;
    const uint64_t cc=alpha ? RDPQ_COMBINER1((1,0,TEX0_ALPHA,0),(0,0,0,1)) : RDPQ_COMBINER_TEX;
    rdpf_command(&n,0xe7000000,0);
    rdpf_command(&n,0xef000000|((som>>32)&0xffffff),(uint32_t)som);
    rdpf_command(&n,0xed000000,(RDPF_WIDTH*4<<12)|(RDPF_HEIGHT*4));
    rdpf_command(&n,0xff180000|(RDPF_WIDTH-1),PhysicalAddr(ACCU_SCRATCH(rdpf_frame)+64));
    rdpf_command(&n,0xfc000000|((cc>>32)&0xffffff),(uint32_t)cc);
    rdpf_command(&n,0xec000000|(128u<<13),128u<<18);
    if (v->method) {
        /* A raw 512-byte LoadBlock makes 64 palette entries with distinct
         * lane values. All used indices are below64, so no stale TMEM is read. */
        rdpf_command(&n,0xfd080000,PhysicalAddr(ACCU_SCRATCH(rdpf_palette)+64));
        rdpf_command(&n,0xf5880100,6u<<24); /* I8 load tile, upper TMEM. */
        rdpf_command(&n,0xe6000000,0);
        rdpf_command(&n,0xf3000000,(6u<<24)|(511u<<12));
    } else {
        rdpf_command(&n,0xfd10003f,PhysicalAddr(ACCU_SCRATCH(rdpf_palette)+64));
        rdpf_command(&n,0xf5000100,6u<<24);
        rdpf_command(&n,0xe6000000,0);
        rdpf_command(&n,0xf0000000,(6u<<24)|(63u<<14));
    }
    rdpf_command(&n,0xe7000000,0);
    /* Even RGBA32 render tiles interpret a lower-bank halfword's high byte
     * as the palette index. Load the same linear RGBA16 rows for sizes16/32;
     * splitting native RGBA32 uploads would test a different input layout. */
    const unsigned load_width=v->stride/2;
    rdpf_command(&n,0xfd100000|(load_width-1),PhysicalAddr(ACCU_SCRATCH(rdpf_source)+64));
    rdpf_command(&n,0xf5100000|(v->line<<9),7u<<24);
    rdpf_command(&n,0xe6000000,0);
    rdpf_command(&n,0xf4000000,(7u<<24)|(((load_width-1)*4)<<12)|4);
    rdpf_command(&n,0xe7000000,0);
    rdpf_command(&n,0xf5000000|(v->size<<19)|(v->line<<9),(v->bank<<20)|0x00080200);
    rdpf_command(&n,0xf2000000,(((v->width-1)*4)<<12)|4);
    rdpf_command(&n,0xe4000000|(((DRAW_X+TW)*4)<<12)|((DRAW_Y+TH)*4),
                  (DRAW_X*4<<12)|(DRAW_Y*4));
    const unsigned fraction=v->sampling ? 8 : 0;
    rdpf_command(&n,(fraction<<16)|fraction,0x04000400);
    rdpf_command(&n,0xe9000000,0);
    return n;
}

static void observe(struct semantic_log *l,unsigned arm,const struct rpr_vector *v,struct sample *s)
{
    const volatile uint32_t *frame=rdpf_frame();
    for (unsigned i=0; i<RDPF_PIXELS; ++i) {
        s->pixels[i]=frame[i];
        const unsigned index=i-RDPF_FRAME_PREFIX, x=index%RDPF_WIDTH,y=index/RDPF_WIDTH;
        if (i>=RDPF_FRAME_PREFIX && i<RDPF_FRAME_PREFIX+RDPF_FRAME_WORDS &&
            x>=DRAW_X && x<DRAW_X+TW && y>=DRAW_Y && y<DRAW_Y+TH) {
            const uint32_t rgba=v->expected[(y-DRAW_Y)*TW+x-DRAW_X];
            const uint32_t alpha=rgba&255;
            const uint32_t expected=s->alpha ? alpha<<24|alpha<<16|alpha<<8 : rgba&0xffffff00;
            semantic_check(l,arm,32+i,s->pixels[i]&0xffffff00,expected);
        } else semantic_check(l,arm,32+i,s->pixels[i],rdpf_guard(i,0));
    }
    const volatile uint32_t *source=UncachedAddr(ACCU_SCRATCH(rdpf_source));
    for (unsigned i=0; i<RDPF_SOURCE_WORDS; ++i) {
        s->source[i]=source[i];
        uint32_t expected=rdpf_guard(i,1);
        if (i>=16 && i<32) {
            const uint8_t *b=v->source+(i-16)*4;
            expected=(uint32_t)b[0]<<24|(uint32_t)b[1]<<16|(uint32_t)b[2]<<8|b[3];
        }
        semantic_check(l,arm,160+i,s->source[i],expected);
    }
    const volatile uint32_t *palette=UncachedAddr(ACCU_SCRATCH(rdpf_palette));
    const uint16_t *entries=rpr_palette[v->pattern];
    for (unsigned i=0; i<RDPF_PALETTE_WORDS; ++i) {
        s->palette[i]=palette[i];
        const uint32_t expected=i>=16 && i<144 ?
            (uint32_t)entries[(i-16)*2]<<16|entries[(i-16)*2+1] : rdpf_guard(i,2);
        semantic_check(l,arm,224+i,s->palette[i],expected);
    }
    for (unsigned i=0; i<RDPF_COMMAND_WORDS; ++i) s->commands[i]=RDPF_COMMANDS[i];
}

static void run(struct accu_result *r,unsigned id,const struct rpr_vector *vectors)
{
    memset(PACKET,0,sizeof *PACKET);
    struct semantic_log *l=&PACKET->log;
    semantic_reset(l,id);
    PACKET->magic=0x52505231; PACKET->version=1; PACKET->id=id;
    PACKET->stride=sizeof(struct sample); PACKET->width=RDPF_WIDTH; PACKET->height=RDPF_HEIGHT;
    accu_probe_capture(id,PACKET,sizeof *PACKET);
    if (!rdpf_begin(r,l)) goto finish;
    for (unsigned i=0; i<VECTORS; ++i) {
        const struct rpr_vector *v=&vectors[i];
        for (unsigned alpha=0; alpha<2; ++alpha) {
            const unsigned arm=PACKET->count++;
            struct sample *s=&PACKET->samples[arm];
            s->method=v->method; s->pattern=v->pattern; s->alpha=alpha;
            s->sampling=v->sampling; s->size=v->size; s->lut=v->lut; s->bank=v->bank;
            s->source_stride=v->stride; memcpy(s->expected,v->expected,sizeof s->expected);
            stage(v);
            const unsigned words=commands(v,alpha);
            if (!rdpf_submit(l,arm,words,&s->io)) goto finish;
            observe(l,arm,v,s);
        }
    }
finish:
    rdpf_cleanup(); PACKET->state=*RDPF_STATE;
    semantic_check(l,0xffff,0xffff,PACKET->count,SAMPLES);
    semantic_finish(r,l); PACKET->complete=1;
    accu_probe_capture(id,PACKET,offsetof(struct packet,samples)+PACKET->count*sizeof(struct sample));
}
static void point(struct accu_result *r) { run(r,2810,rpr_group0); }
static void filter(struct accu_result *r) { run(r,2811,rpr_group1); }
static void lanes(struct accu_result *r) { run(r,2812,rpr_group2); }
ACCU_TEST_TABLE(accu_rdp_palette_reinterpretation_tests) = {
    {2810,"rdp.palette.reinterpret-point",point,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2811,"rdp.palette.reinterpret-filter",filter,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2812,"rdp.palette.lane-filter",lanes,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {0},
};
