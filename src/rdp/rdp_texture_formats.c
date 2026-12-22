#include "rdp_functional.h"
#include <string.h>

/* Do native format/palette bits reach all sampled RGB and alpha channels?
 * SGI RDP Command Summary pp.3-11 (types, TMEM, loads),25-29 (mux/modes),
 * 37 (YUV); N64 Programming Manual12.4-12.6,14.3. The manual's restrictions
 * determine upload reinterpretation, split-bank row pitches and YUV padding.
 * These are exact functional checks, not performance or filtering bounds.
 * Generated independent numeric references precede their ROM consumer.
 * Alpha is routed into RGB separately, avoiding framebuffer coverage bits.
 * YUV has no native alpha contract; its explicitly chosen conversion uses
 * small UV offsets and coefficients128,0,0,128,0,0 with exact RGB answers. */
enum { ID=2600, VECTORS=28, SAMPLES=54, DRAW_X=4, DRAW_Y=2, TW=8, TH=2 };
struct rtf_vector {
    uint32_t family,pattern,format,size,lut,bank,width,stride,line;
    uint8_t source[64];
    uint32_t expected[16];
};
#include "rdp_texture_format_vectors.inc"
struct sample {
    uint32_t family,pattern,alpha,format,size,lut,bank,source_stride;
    struct rdpf_io io;
    uint32_t expected[16],pixels[RDPF_PIXELS],source[RDPF_SOURCE_WORDS],palette[RDPF_PALETTE_WORDS];
    uint32_t commands[RDPF_COMMAND_WORDS];
};
struct packet {
    uint32_t magic,version,id,count,stride,complete,width,height;
    struct semantic_log log;
    struct rdpf_state state;
    struct sample samples[SAMPLES];
};
#define PACKET ((struct packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct sample)==2056 && offsetof(struct packet,samples)==128 &&
               sizeof(struct packet)<=ACCU_probe_packet_BYTES &&
               sizeof rtf_vectors/sizeof *rtf_vectors==VECTORS,"RTF1 capture ABI and capacity");

static void stage(const struct rtf_vector *v)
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
    const uint16_t *data=v->lut==2 ? rtf_palette2 : rtf_palette1;
    for (unsigned i=0; i<256; ++i) entries[i]=data[i];
}

static unsigned commands(const struct rtf_vector *v,bool alpha)
{
    rdpf_clear_commands();
    unsigned n=0;
    uint64_t som=SOM_RGBDITHER_NONE|SOM_ALPHADITHER_NONE|SOM_COVERAGE_DEST_ZAP|(UINT64_C(15)<<32);
    if (v->format!=1) som |= SOM_TF0_RGB|SOM_TF1_RGB;
    if (v->lut) som |= (uint64_t)(v->lut+1)<<46;
    const uint64_t cc=alpha ? RDPQ_COMBINER1((1,0,TEX0_ALPHA,0),(0,0,0,1)) : RDPQ_COMBINER_TEX;
    rdpf_command(&n,0xe7000000,0);
    rdpf_command(&n,0xef000000|((som>>32)&0xffffff),(uint32_t)som);
    rdpf_command(&n,0xed000000,(RDPF_WIDTH*4<<12)|(RDPF_HEIGHT*4));
    rdpf_command(&n,0xff180000|(RDPF_WIDTH-1),PhysicalAddr(ACCU_SCRATCH(rdpf_frame)+64));
    rdpf_command(&n,0xfc000000|((cc>>32)&0xffffff),(uint32_t)cc);
    rdpf_command(&n,0xec000000|(128u<<13),128u<<18);
    if (v->lut) {
        rdpf_command(&n,0xfd100000|255,PhysicalAddr(ACCU_SCRATCH(rdpf_palette)+64));
        /* TLUT loading uses a 4-bit tile address calculation with a 16-bit
         * source image, which replicates each entry into all four banks. */
        rdpf_command(&n,0xf5000100,6u<<24);
        rdpf_command(&n,0xe6000000,0);
        rdpf_command(&n,0xf0000000,(6u<<24)|(255u<<14));
        rdpf_command(&n,0xe7000000,0);
    }
    /* Sub-byte formats use a complete padded RGBA16 upload row. Rendering
     * reinterprets its bits with the native format/size. Split-bank RGBA32
     * and YUV use their own native load path and half-width TMEM pitch. */
    const unsigned load_size=v->size<2 ? 2 : v->size;
    const unsigned load_format=v->size<2 ? 0 : v->format;
    const unsigned load_width=v->size<2 ? v->stride/2 : v->width;
    rdpf_command(&n,0xfd000000|(load_format<<21)|(load_size<<19)|(load_width-1),
                  PhysicalAddr(ACCU_SCRATCH(rdpf_source)+64));
    rdpf_command(&n,0xf5000000|(load_format<<21)|(load_size<<19)|(v->line<<9),7u<<24);
    rdpf_command(&n,0xe6000000,0);
    rdpf_command(&n,0xf4000000,(7u<<24)|(((load_width-1)*4)<<12)|((TH-1)*4));
    rdpf_command(&n,0xe7000000,0);
    rdpf_command(&n,0xf5000000|(v->format<<21)|(v->size<<19)|(v->line<<9),
                  (v->bank<<20)|0x00080200);
    rdpf_command(&n,0xf2000000,(((v->width-1)*4)<<12)|((TH-1)*4));
    rdpf_command(&n,0xe4000000|(((DRAW_X+TW)*4)<<12)|((DRAW_Y+TH)*4),
                  (DRAW_X*4<<12)|(DRAW_Y*4));
    rdpf_command(&n,0,0x04000400);
    rdpf_command(&n,0xe9000000,0);
    return n;
}

static void observe(struct semantic_log *l,unsigned arm,const struct rtf_vector *v,struct sample *s)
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
    const uint16_t *entries=v->lut==2 ? rtf_palette2 : rtf_palette1;
    for (unsigned i=0; i<RDPF_PALETTE_WORDS; ++i) {
        s->palette[i]=palette[i];
        const uint32_t expected=i>=16 && i<144 ?
            (uint32_t)entries[(i-16)*2]<<16|entries[(i-16)*2+1] : rdpf_guard(i,2);
        semantic_check(l,arm,224+i,s->palette[i],expected);
    }
    for (unsigned i=0; i<RDPF_COMMAND_WORDS; ++i) s->commands[i]=RDPF_COMMANDS[i];
}

static void test(struct accu_result *r)
{
    memset(PACKET,0,sizeof *PACKET);
    struct semantic_log *l=&PACKET->log;
    semantic_reset(l,ID);
    PACKET->magic=0x52544631; PACKET->version=1; PACKET->id=ID;
    PACKET->stride=sizeof(struct sample); PACKET->width=RDPF_WIDTH; PACKET->height=RDPF_HEIGHT;
    accu_probe_capture(ID,PACKET,sizeof *PACKET);
    if (!rdpf_begin(r,l)) goto finish;
    for (unsigned i=0; i<VECTORS; ++i) {
        const struct rtf_vector *v=&rtf_vectors[i];
        for (unsigned alpha=0; alpha<(v->format==1 ? 1u : 2u); ++alpha) {
            const unsigned arm=PACKET->count++;
            struct sample *s=&PACKET->samples[arm];
            s->family=v->family; s->pattern=v->pattern; s->alpha=alpha;
            s->format=v->format; s->size=v->size; s->lut=v->lut; s->bank=v->bank;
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
    accu_probe_capture(ID,PACKET,offsetof(struct packet,samples)+PACKET->count*sizeof(struct sample));
}
ACCU_TEST_TABLE(accu_rdp_texture_format_tests) = {
    {ID,"rdp.texture.format-and-palette",test,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {0},
};
