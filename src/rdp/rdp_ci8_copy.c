#include "rdp_functional.h"
#include <string.h>

/* What bytes does COPY write to an 8-bit CI image when TLUT is enabled?
 * Read the raw palette halfwords, not decoded RGBA. Shift the destination
 * across byte lanes and partial bursts; compare threshold admission for
 * each output byte. Manual14.6 describes indexed framebuffers/cutouts;
 * SGI Command Summary tables6-10,19,21-22 describe the command path.
 * Exact independent byte footprints distinguish packing and rejection.
 * Count is only bounded recovery; there is no phase/timing verdict. */
enum { SAMPLES=64, FRAME_WIDTH=32, FRAME_HEIGHT=4, DRAW_Y=1, DRAW_HEIGHT=2 };
struct rci_vector {
    uint32_t x,width,compare,threshold,lookup,pattern;
    uint32_t expected[RDPF_PIXELS];
};
#include "rdp_ci8_copy_vectors.inc"
struct sample {
    uint32_t x,width,compare,threshold,lookup,pattern,height,words;
    struct rdpf_io io;
    uint32_t expected[RDPF_PIXELS],pixels[RDPF_PIXELS],source[RDPF_SOURCE_WORDS],palette[RDPF_PALETTE_WORDS];
    uint32_t commands[RDPF_COMMAND_WORDS];
};
struct packet {
    uint32_t magic,version,id,count,stride,complete,width,height;
    struct semantic_log log;
    struct rdpf_state state;
    struct sample samples[SAMPLES];
};
#define PACKET ((struct packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct sample)==2504 && offsetof(struct packet,samples)==128 &&
               sizeof(struct packet)<=ACCU_probe_packet_BYTES,"RCI1 capture capacity");
static void stage(const struct rci_vector *v)
{
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(rdpf_frame),ACCU_rdpf_frame_BYTES);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(rdpf_source),ACCU_rdpf_source_BYTES);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(rdpf_palette),ACCU_rdpf_palette_BYTES);
    volatile uint32_t *frame=rdpf_frame();
    volatile uint32_t *source=UncachedAddr(ACCU_SCRATCH(rdpf_source));
    volatile uint32_t *palette=UncachedAddr(ACCU_SCRATCH(rdpf_palette));
    for (unsigned i=0;i<RDPF_PIXELS;++i) frame[i]=rdpf_guard(i,0);
    for (unsigned i=0;i<RDPF_SOURCE_WORDS;++i) source[i]=rdpf_guard(i,1);
    for (unsigned i=0;i<RDPF_PALETTE_WORDS;++i) palette[i]=rdpf_guard(i,2);
    volatile uint8_t *bytes=(void *)(source+16);
    for (unsigned i=0;i<64;++i) bytes[i]=rci_source[v->pattern][i];
    volatile uint16_t *entries=(void *)(palette+16);
    for (unsigned i=0;i<256;++i) entries[i]=rci_palette[v->pattern][i];
}
static unsigned commands(const struct rci_vector *v)
{
    rdpf_clear_commands();unsigned n=0;
    const uint64_t som=SOM_CYCLE_COPY|((uint64_t)(2+v->lookup)<<46)|v->compare;
    rdpf_command(&n,0xe7000000,0);
    rdpf_command(&n,0xef000000|((som>>32)&0xffffff),(uint32_t)som);
    rdpf_command(&n,0xf9000000,v->threshold);
    rdpf_command(&n,0xed000000,(FRAME_WIDTH*4<<12)|(FRAME_HEIGHT*4));
    rdpf_command(&n,0xff480000|(FRAME_WIDTH-1),PhysicalAddr(ACCU_SCRATCH(rdpf_frame)+64));
    rdpf_command(&n,0xfd1000ff,PhysicalAddr(ACCU_SCRATCH(rdpf_palette)+64));
    rdpf_command(&n,0xf5000100,6u<<24);
    rdpf_command(&n,0xe6000000,0);
    rdpf_command(&n,0xf0000000,(6u<<24)|(255u<<14));
    rdpf_command(&n,0xe7000000,0);
    rdpf_command(&n,0xfd48001f,PhysicalAddr(ACCU_SCRATCH(rdpf_source)+64));
    rdpf_command(&n,0xf5480800,7u<<24); /* CI8, four qwords per texture row. */
    rdpf_command(&n,0xe6000000,0);
    rdpf_command(&n,0xf4000000,(7u<<24)|(31u*4<<12)|4);
    rdpf_command(&n,0xe7000000,0);
    rdpf_command(&n,0xf5480800,0);
    rdpf_command(&n,0xf2000000,(31u*4<<12)|4);
    /* COPY endpoints are inclusive. An eight-byte destination burst
     * consumes eight source indices with TLUT enabled and DSDX=4. */
    rdpf_command(&n,0xe4000000|((v->x+v->width-1)*4<<12)|((DRAW_Y+DRAW_HEIGHT-1)*4),
                  (v->x*4<<12)|(DRAW_Y*4));
    rdpf_command(&n,0,0x10000400);
    rdpf_command(&n,0xe9000000,0);
    return n;
}
static void observe(struct semantic_log *l,unsigned arm,const struct rci_vector *v,struct sample *s)
{
    for (unsigned i=0;i<RDPF_PIXELS;++i) {
        s->pixels[i]=rdpf_frame()[i];
        semantic_check(l,arm,32+i,s->pixels[i],v->expected[i]);
    }
    const volatile uint32_t *source=UncachedAddr(ACCU_SCRATCH(rdpf_source));
    for (unsigned i=0;i<RDPF_SOURCE_WORDS;++i) {
        uint32_t expected=rdpf_guard(i,1);
        if (i>=16 && i<32) {
            const uint8_t *b=rci_source[v->pattern]+(i-16)*4;
            expected=(uint32_t)b[0]<<24|(uint32_t)b[1]<<16|(uint32_t)b[2]<<8|b[3];
        }
        s->source[i]=source[i];semantic_check(l,arm,160+i,s->source[i],expected);
    }
    const volatile uint32_t *palette=UncachedAddr(ACCU_SCRATCH(rdpf_palette));
    for (unsigned i=0;i<RDPF_PALETTE_WORDS;++i) {
        const uint16_t *b=rci_palette[v->pattern];
        const uint32_t expected=i>=16 && i<144 ? (uint32_t)b[(i-16)*2]<<16|b[(i-16)*2+1] : rdpf_guard(i,2);
        s->palette[i]=palette[i];semantic_check(l,arm,224+i,s->palette[i],expected);
    }
}
static void run(struct accu_result *r,unsigned id,const struct rci_vector *vectors,unsigned count)
{
    assert(count<=SAMPLES);
    memset(PACKET,0,sizeof *PACKET);
    struct semantic_log *l=&PACKET->log;semantic_reset(l,id);
    PACKET->magic=0x52434931;PACKET->version=1;PACKET->id=id;
    PACKET->stride=sizeof(struct sample);PACKET->width=FRAME_WIDTH;PACKET->height=FRAME_HEIGHT;
    accu_probe_capture(id,PACKET,sizeof *PACKET);
    if (!rdpf_begin(r,l)) goto finish;
    for (unsigned arm=0;arm<count;++arm) {
        const struct rci_vector *v=&vectors[arm];
        struct sample *s=&PACKET->samples[PACKET->count++];
        s->x=v->x;s->width=v->width;s->compare=v->compare;s->threshold=v->threshold;
        s->lookup=v->lookup;s->pattern=v->pattern;s->height=DRAW_HEIGHT;
        memcpy(s->expected,v->expected,sizeof s->expected);
        stage(v);s->words=commands(v);
        for (unsigned i=0;i<RDPF_COMMAND_WORDS;++i) s->commands[i]=RDPF_COMMANDS[i];
        if (!rdpf_submit(l,arm,s->words,&s->io)) goto finish;
        observe(l,arm,v,s);
    }
finish:
    rdpf_cleanup();PACKET->state=*RDPF_STATE;
    semantic_check(l,0xffff,0xffff,PACKET->count,count);
    semantic_finish(r,l);PACKET->complete=1;
    accu_probe_capture(id,PACKET,offsetof(struct packet,samples)+PACKET->count*sizeof(struct sample));
}
static void alignment(struct accu_result *r) { run(r,2820,rci_group0,48); }
static void tails(struct accu_result *r) { run(r,2821,rci_group1,64); }
static void low(struct accu_result *r) { run(r,2822,rci_group2,48); }
static void high(struct accu_result *r) { run(r,2823,rci_group3,48); }
ACCU_TEST_TABLE(accu_rdp_ci8_copy_tests) = {
    {2820,"rdp.ci8-copy.alignment",alignment,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2821,"rdp.ci8-copy.tails",tails,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2822,"rdp.ci8-copy.alpha-low",low,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2823,"rdp.ci8-copy.alpha-high",high,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {0},
};
