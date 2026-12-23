#include "rdp_functional.h"
#include <string.h>

/* How do source size, tile size, starting S and address wrapping affect
 * LoadTLUT's complete write footprint? Seed every TMEM halfword, perform
 * one load, then COPY all 4096 bytes into a guarded image. Each strip uses
 * T=0 and a different TMEM base, avoiding odd-row interchange in the dump.
 * SGI Command Summary tables6-10,19,21-22,40-41 define the command path.
 * Source16/tile4 is the documented palette load; other encodings probe
 * undocumented packing. These are exact functional checks, not timings. */
enum { RTL_SAMPLES=12, RTL_SUBMITS=5, RTL_IMAGE_WORDS=1056, RTL_INPUT_WORDS=512,
       ACCU_rtl_seed_OFFSET=0x2000, ACCU_rtl_seed_BYTES=4224,
       ACCU_rtl_input_OFFSET=0x5000, ACCU_rtl_input_BYTES=2048,
       ACCU_rtl_frame_OFFSET=0x10000, ACCU_rtl_frame_BYTES=4224 };
ACCU_SCRATCH_CHECK(rtl_seed,4224,64);
ACCU_SCRATCH_CHECK(rtl_input,2048,64);
ACCU_SCRATCH_CHECK(rtl_frame,4224,64);
ACCU_SCRATCH_BEFORE(rtl_seed,rdpf_commands);
ACCU_SCRATCH_BEFORE(rdpf_commands,rtl_input);
ACCU_SCRATCH_BEFORE(rtl_input,rdpf_live);
ACCU_SCRATCH_BEFORE(rdpf_live,rtl_frame);
ACCU_SCRATCH_BEFORE(rtl_frame,probe_packet);
struct rtl_vector {
    uint16_t source_size,tile_size,base,sl,count,source_offset,pattern;
    uint16_t expected[2048];
};
#include "rdp_tlut_load_vectors.inc"
struct rtl_sample {
    uint32_t fields[8];
    struct rdpf_io io[RTL_SUBMITS];
    uint32_t commands[RTL_SUBMITS][RDPF_COMMAND_WORDS];
    uint32_t frame[RTL_IMAGE_WORDS],seed[RTL_IMAGE_WORDS],input[RTL_INPUT_WORDS];
};
struct rtl_packet {
    uint32_t magic,version,id,count,stride,complete,width,height;
    struct semantic_log log;
    struct rdpf_state state;
    struct rtl_sample samples[RTL_SAMPLES];
};
#define RTL_PACKET ((struct rtl_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(offsetof(struct rtl_packet,samples)==128 && sizeof(struct rtl_packet)<=ACCU_probe_packet_BYTES,
               "RTL1 capture capacity");
static uint16_t rtl_seed(unsigned i,unsigned pattern)
{
    return ((i*0x9e37u+pattern*0x3197u)^0xa55au)&0xffff;
}
static uint8_t rtl_source(unsigned i,unsigned pattern)
{
    return ((i*29u+(i>>3)*17u+pattern*53u)^0xb6u)&255;
}
static void rtl_stage(const struct rtl_vector *v)
{
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(rtl_seed),ACCU_rtl_seed_BYTES);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(rtl_input),ACCU_rtl_input_BYTES);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(rtl_frame),ACCU_rtl_frame_BYTES);
    volatile uint32_t *seed=UncachedAddr(ACCU_SCRATCH(rtl_seed));
    volatile uint32_t *frame=UncachedAddr(ACCU_SCRATCH(rtl_frame));
    volatile uint32_t *input=UncachedAddr(ACCU_SCRATCH(rtl_input));
    for (unsigned i=0;i<RTL_IMAGE_WORDS;++i) {
        seed[i]=i>=16 && i<1040 ? (uint32_t)rtl_seed((i-16)*2,v->pattern)<<16|
            rtl_seed((i-16)*2+1,v->pattern) : rdpf_guard(i,1);
        frame[i]=rdpf_guard(i,0);
    }
    for (unsigned i=0;i<RTL_INPUT_WORDS;++i) input[i]=rdpf_guard(i,2);
    volatile uint8_t *bytes=(void *)(input+16);
    for (unsigned i=0;i<1536;++i) bytes[i]=rtl_source(i,v->pattern);
}
static unsigned rtl_load(const struct rtl_vector *v)
{
    rdpf_clear_commands();unsigned n=0;
    assert(!(v->source_offset&7)); /* Manual13.11: image pointers are 8-byte aligned. */
    rdpf_command(&n,0xe7000000,0);
    rdpf_command(&n,0xef200000,0);
    rdpf_command(&n,0xfd100000,PhysicalAddr(ACCU_SCRATCH(rtl_seed)+64));
    rdpf_command(&n,0xf5100000,7u<<24);
    rdpf_command(&n,0xe6000000,0);
    rdpf_command(&n,0xf3000000,(7u<<24)|(2047u<<12));
    rdpf_command(&n,0xe7000000,0);
    rdpf_command(&n,0xfd000000|(v->source_size<<19)|511,
                  PhysicalAddr(ACCU_SCRATCH(rtl_input)+64)+v->source_offset);
    rdpf_command(&n,0xf5000000|(v->tile_size<<19)|v->base,7u<<24);
    rdpf_command(&n,0xe6000000,0);
    rdpf_command(&n,0xf0000000|(v->sl*4<<12),(7u<<24)|((v->sl+v->count-1)*4<<12));
    rdpf_command(&n,0xe9000000,0);
    return n;
}
static unsigned rtl_dump(unsigned batch)
{
    rdpf_clear_commands();unsigned n=0;
    rdpf_command(&n,0xe7000000,0);
    rdpf_command(&n,0xef200000,0);
    rdpf_command(&n,0xff10003f,PhysicalAddr(ACCU_SCRATCH(rtl_frame)+64));
    rdpf_command(&n,0xed000000,(64u*4<<12)|(32u*4));
    for (unsigned strip=batch*8;strip<(batch+1)*8;++strip) {
        rdpf_command(&n,0xe7000000,0);
        rdpf_command(&n,0xf5102000|(strip*16),0x00080200);
        rdpf_command(&n,0xf2000000,63u*4<<12);
        rdpf_command(&n,0xe4000000|(63u*4<<12)|(strip*4),strip*4);
        rdpf_command(&n,0,0x10000400);
    }
    rdpf_command(&n,0xe9000000,0);
    return n;
}
static void rtl_observe(struct semantic_log *l,unsigned arm,const struct rtl_vector *v,struct rtl_sample *s)
{
    const volatile uint32_t *frame=UncachedAddr(ACCU_SCRATCH(rtl_frame));
    const volatile uint32_t *seed=UncachedAddr(ACCU_SCRATCH(rtl_seed));
    const volatile uint32_t *input=UncachedAddr(ACCU_SCRATCH(rtl_input));
    for (unsigned i=0;i<RTL_IMAGE_WORDS;++i) {
        s->frame[i]=frame[i];s->seed[i]=seed[i];
        const bool payload=i>=16 && i<1040;
        const uint32_t expected=payload ? (uint32_t)v->expected[(i-16)*2]<<16|
            v->expected[(i-16)*2+1] : rdpf_guard(i,0);
        semantic_check(l,arm,64+i,s->frame[i],expected);
        semantic_check(l,arm,1200+i,s->seed[i],payload ?
            (uint32_t)rtl_seed((i-16)*2,v->pattern)<<16|rtl_seed((i-16)*2+1,v->pattern) : rdpf_guard(i,1));
    }
    for (unsigned i=0;i<RTL_INPUT_WORDS;++i) {
        uint32_t expected=rdpf_guard(i,2);
        if (i>=16 && i<400) {
            const unsigned j=(i-16)*4;
            expected=(uint32_t)rtl_source(j,v->pattern)<<24|(uint32_t)rtl_source(j+1,v->pattern)<<16|
                (uint32_t)rtl_source(j+2,v->pattern)<<8|rtl_source(j+3,v->pattern);
        }
        s->input[i]=input[i];semantic_check(l,arm,2300+i,s->input[i],expected);
    }
}
static void rtl_run(struct accu_result *r,unsigned id,const struct rtl_vector *vectors,unsigned count)
{
    memset(RTL_PACKET,0,sizeof *RTL_PACKET);
    struct semantic_log *l=&RTL_PACKET->log;semantic_reset(l,id);
    RTL_PACKET->magic=0x52544c31;RTL_PACKET->version=1;RTL_PACKET->id=id;
    RTL_PACKET->stride=sizeof(struct rtl_sample);RTL_PACKET->width=64;RTL_PACKET->height=32;
    accu_probe_capture(id,RTL_PACKET,sizeof *RTL_PACKET);
    if (!rdpf_begin(r,l)) goto finish;
    for (unsigned arm=0;arm<count;++arm) {
        const struct rtl_vector *v=&vectors[arm];
        struct rtl_sample *s=&RTL_PACKET->samples[RTL_PACKET->count++];
        s->fields[0]=v->source_size;s->fields[1]=v->tile_size;s->fields[2]=v->base;
        s->fields[3]=v->sl;s->fields[4]=v->count;s->fields[5]=v->source_offset;s->fields[6]=v->pattern;
        rtl_stage(v);
        for (unsigned pass=0;pass<RTL_SUBMITS;++pass) {
            const unsigned words=pass ? rtl_dump(pass-1) : rtl_load(v);
            s->fields[7] |= words<<(pass ? 8 : 0);
            for (unsigned i=0;i<RDPF_COMMAND_WORDS;++i) s->commands[pass][i]=RDPF_COMMANDS[i];
            if (!rdpf_submit(l,arm,words,&s->io[pass])) goto finish;
        }
        rtl_observe(l,arm,v,s);
    }
finish:
    rdpf_cleanup();RTL_PACKET->state=*RDPF_STATE;
    semantic_check(l,0xffff,0xffff,RTL_PACKET->count,count);
    semantic_finish(r,l);RTL_PACKET->complete=1;
    accu_probe_capture(id,RTL_PACKET,offsetof(struct rtl_packet,samples)+RTL_PACKET->count*sizeof(struct rtl_sample));
}
static void matrix0(struct accu_result *r) { rtl_run(r,2800,rtl_group0,12); }
static void matrix1(struct accu_result *r) { rtl_run(r,2801,rtl_group1,12); }
static void boundaries(struct accu_result *r) { rtl_run(r,2802,rtl_group2,8); }
ACCU_TEST_TABLE(accu_rdp_tlut_load_tests) = {
    {2800,"rdp.tlut.packing-0",matrix0,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2801,"rdp.tlut.packing-1",matrix1,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {2802,"rdp.tlut.boundaries",boundaries,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {0},
};
