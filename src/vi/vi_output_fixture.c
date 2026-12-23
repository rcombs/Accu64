#include "rdp/rdp_functional.h"
#include "rdp/rdp_vi.h"
#include "test_policy.h"
#include <stdio.h>
#include <string.h>
#include <usb.h>

/* Can the same checked coverage chart be scanned through each VI filter
 * configuration without corrupting its source or machine state? This row
 * grades the fixture, not pixels on the analog cable. The capture parameter
 * holds the actual scanout after an explicit READY marker for host comparison.
 * N64 Programming Manual30.1 and osVi describe the downstream filters;
 * RDP Command Summary12/13/19/20 define the source/coverage construction.
 * All state, command lists, complete before/after sources and verdicts live
 * in named scratch. Small untimed emitters belong to this owning overlay. */
enum { VO_WIDTH=160, VO_HEIGHT=60, VO_PREFIX=16, VO_WORDS=VO_WIDTH*VO_HEIGHT+32,
       VO_LISTS=64, VO_CAPTURE=0x100, VO_HOLD=180,
       ACCU_vi_output_frame_OFFSET=0x10000, ACCU_vi_output_frame_BYTES=VO_WORDS*4 };
ACCU_SCRATCH_CHECK(vi_output_frame,VO_WORDS*4,64);
ACCU_SCRATCH_BEFORE(rdpf_live,vi_output_frame);
ACCU_SCRATCH_BEFORE(vi_output_frame,probe_packet);
struct vo_list { struct rdpf_io io; uint32_t words,commands[RDPF_COMMAND_WORDS]; };
struct vo_packet {
    uint32_t magic,version,id,parameter,width,height,bpp,aa,profile,control,lists,complete,words,fields_requested,started,ended;
    struct semantic_log log;
    struct rdpf_state rdp;
    uint32_t saved[14],programmed[14],restored[14];
    uint32_t first_field,last_field,fields_seen,video_owned,witness[8];
    uint32_t source[2][VO_WORDS];
    struct vo_list list[VO_LISTS];
};
#define VO ((struct vo_packet *)ACCU_SCRATCH(probe_packet))
static volatile uint32_t *const vo_vi=(void *)0xa4400000;
_Static_assert(sizeof(struct vo_list)==556 && offsetof(struct vo_packet,source)==376 &&
               sizeof(struct vo_packet)==113016 && sizeof(struct vo_packet)<=ACCU_probe_packet_BYTES,
               "VOS1 packet ABI and capacity");

static inline volatile uint32_t *vo_frame(void)
{
    return (volatile uint32_t *)UncachedAddr(ACCU_SCRATCH(vi_output_frame));
}
static uint32_t vo_rgb(unsigned x,unsigned y)
{
    if (y<4) {
        const unsigned code=(VO->id-2700)|(VO->profile<<3)|128;
        return ((code>>(x/20))&1) ? 0xffffff : 0;
    }
    if (y<8) return 0xffffff;
    if (y<40) { unsigned g=((y-8)/2)*17; return g*0x010101; }
    if (y<48) { const uint32_t rgb[]={0xff0000,0x00ff00,0x0000ff,0x808080};return rgb[(y-40)/2]; }
    const unsigned g=((y<56 ? y : x)&1) ? 224 : 32;
    return g*0x010101;
}
static uint32_t vo_pixel(unsigned x,unsigned y,bool witness)
{
    const unsigned cvg=x/20;
    if (witness && y==6 && x%20==10) {
        const unsigned g=((VO->bpp==16 ? 248 : 255)*(cvg+1))/8;
        if (VO->bpp==32) return g*0x01010100|0xe0;
        return (g>>3)*0x0842|1;
    }
    const uint32_t rgb=vo_rgb(x,y);
    if (VO->bpp==32) return rgb<<8|cvg<<5;
    return ((rgb>>19)&31)<<11|((rgb>>11)&31)<<6|((rgb>>3)&31)<<1|cvg>>2;
}
static void vo_source(unsigned snapshot,bool witness)
{
    const unsigned active=VO_WIDTH*VO_HEIGHT/(VO->bpp==16 ? 2 : 1);
    unsigned mismatches=0;
    for (unsigned word=0;word<VO_WORDS;++word) {
        uint32_t expected=rdpf_guard(word,7);
        if (word>=VO_PREFIX && word<VO_PREFIX+active) {
            const unsigned pixel=(word-VO_PREFIX)*(VO->bpp==16 ? 2 : 1);
            const unsigned x=pixel%VO_WIDTH,y=pixel/VO_WIDTH;
            expected=vo_pixel(x,y,witness);
            if (VO->bpp==16) expected=expected<<16|vo_pixel(x+1,y,witness);
        }
        const uint32_t actual=vo_frame()[word];
        if (snapshot<2) VO->source[snapshot][word]=actual;
        if (actual!=expected) {
            if (!mismatches) semantic_check(&VO->log,0x100+snapshot,word,actual,expected);
            ++mismatches;
        }
    }
    semantic_check(&VO->log,0x100+snapshot,VO_WORDS,mismatches,0);
}
static void vo_cleanup(void)
{
    if (VO->video_owned) {
        accu_vi_stop_scanout();
        for (unsigned i=1;i<14;++i) if (i!=4) vo_vi[i]=VO->saved[i];
        vo_vi[4]=0;vo_vi[0]=VO->saved[0];
        __asm__ volatile("sync" ::: "memory");
        for (unsigned i=0;i<14;++i) {
            VO->restored[i]=vo_vi[i];
            if (i!=4) semantic_check(&VO->log,0xfffe,i,VO->restored[i],VO->saved[i]);
        }
        VO->video_owned=0;
    }
    rdpf_cleanup();
}
static bool vo_submit(unsigned n)
{
    assert(VO->lists<VO_LISTS);
    rdpf_command(&n,0xe9000000,0);
    struct vo_list *s=&VO->list[VO->lists++];s->words=n;
    for (unsigned i=0;i<RDPF_COMMAND_WORDS;++i) s->commands[i]=RDPF_COMMANDS[i];
    return rdpf_submit(&VO->log,VO->lists-1,n,&s->io);
}
static uint32_t vo_mux(unsigned a,unsigned m,unsigned b)
{
    return a<<26|m<<22|b<<18|a<<24|m<<20|b<<16;
}
static unsigned vo_prefix(bool fill,bool witness)
{
    rdpf_clear_commands();unsigned n=0;
    const uint64_t som=SOM_TF0_RGB|SOM_TF1_RGB|SOM_RGBDITHER_NONE|SOM_ALPHADITHER_NONE|
        (UINT64_C(15)<<32)|(fill ? SOM_CYCLE_FILL : 0);
    const uint32_t low=witness ? 0x424c|vo_mux(1,1,1) : 0x5148|vo_mux(1,0,2);
    /* RGB/alpha direct Primitive in both combiner cycles. */
    const uint64_t cc=(UINT64_C(8)<<52)|(UINT64_C(8)<<28)|(UINT64_C(16)<<47)|(UINT64_C(3)<<15)|
        (UINT64_C(7)<<44)|(UINT64_C(7)<<12)|(UINT64_C(7)<<41)|(UINT64_C(3)<<9)|
        (UINT64_C(8)<<37)|(UINT64_C(8)<<24)|(UINT64_C(16)<<32)|(UINT64_C(3)<<6)|
        (UINT64_C(7)<<21)|(UINT64_C(7)<<3)|(UINT64_C(7)<<18)|3;
    rdpf_command(&n,0xe7000000,0);
    rdpf_command(&n,0xef000000|((som>>32)&0xffffff),fill ? 0 : low);
    rdpf_command(&n,0xff000000|((VO->bpp==32 ? 3 : 2)<<19)|(VO_WIDTH-1),
                  PhysicalAddr(ACCU_SCRATCH(vi_output_frame)+VO_PREFIX*4));
    rdpf_command(&n,0xed000000,(VO_WIDTH*4<<12)|(VO_HEIGHT*4));
    rdpf_command(&n,0xfc000000|((cc>>32)&0xffffff),(uint32_t)cc);
    rdpf_command(&n,0xf8000000,0);
    rdpf_command(&n,0xee000000,(0x1234u<<16)|(witness ? 0x8000 : 0));
    rdpf_command(&n,0xfa000000,255);
    return n;
}
static void vo_rect(unsigned *n,unsigned x0,unsigned y0,unsigned x1,unsigned y1)
{
    rdpf_command(n,0x08800000|(y1*4),((y1*4)<<16)|(y0*4));
    rdpf_command(n,x1<<16,0);rdpf_command(n,x0<<16,0);rdpf_command(n,x1<<16,0);
}
static bool vo_patch(unsigned *n,unsigned x0,unsigned y0,unsigned x1,unsigned y1)
{
    if (*n+14>RDPF_COMMAND_WORDS) {
        if (!vo_submit(*n)) return false;
        *n=vo_prefix(false,false);
    }
    const unsigned cvg=x0/20,alpha=cvg ? cvg*32 : 255;
    rdpf_command(n,0xe7000000,0);
    rdpf_command(n,0xfa000000,vo_rgb(x0,y0)<<8|alpha);
    vo_rect(n,x0,y0,x1,y1);
    return true;
}
static bool vo_render(void)
{
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(vi_output_frame),ACCU_vi_output_frame_BYTES);
    for (unsigned i=0;i<VO_WORDS;++i) vo_frame()[i]=rdpf_guard(i,7);
    /* Fill mode clears hidden RGBA16 coverage as well as visible color.
     * CPU zeroing cannot establish those hidden bits. */
    unsigned n=vo_prefix(true,false);
    rdpf_command(&n,0xf7000000,0);
    rdpf_command(&n,0xf6000000|((VO_WIDTH-1)*4<<12)|((VO_HEIGHT-1)*4),0);
    if (!vo_submit(n)) return false;
    n=vo_prefix(false,false);
    for (unsigned col=0;col<8;++col) {
        const unsigned x=col*20;
        if (!vo_patch(&n,x,0,x+20,4) || !vo_patch(&n,x,4,x+20,8)) return false;
        for (unsigned y=8;y<48;y+=2) if (!vo_patch(&n,x,y,x+20,y+2)) return false;
        for (unsigned y=48;y<56;++y) if (!vo_patch(&n,x,y,x+20,y+1)) return false;
        for (unsigned a=x;a<x+20;++a) if (!vo_patch(&n,a,56,a+1,60)) return false;
    }
    return vo_submit(n);
}
static bool vo_witness(void)
{
    /* Destructive readback after physical capture: image-read memory alpha
     * includes the two hidden RGBA16 coverage bits. Primitive DZ encoding15
     * fixes both shifters at zero; white*(coverage+1)/8 becomes visible RGB.
     * Z compare/update stay disabled. ZAP writes coverage7. */
    unsigned n=vo_prefix(false,true);
    for (unsigned col=0;col<8;++col) vo_rect(&n,col*20+10,6,col*20+11,7);
    if (!vo_submit(n)) return false;
    for (unsigned col=0;col<8;++col) {
        const unsigned pixel=6*VO_WIDTH+col*20+10;
        VO->witness[col]=VO->bpp==32 ? vo_frame()[VO_PREFIX+pixel] :
            ((volatile uint16_t *)(vo_frame()+VO_PREFIX))[pixel];
        semantic_check(&VO->log,0x200,col,VO->witness[col],vo_pixel(col*20+10,6,true));
    }
    return true;
}
static bool vo_field(void)
{
    const uint32_t start=TICKS_READ();uint32_t previous=vo_vi[4]&0x3fe;
    do {
        const uint32_t current=vo_vi[4]&0x3fe;
        if (current<previous) { VO->last_field=current;return true; }
        previous=current;
    } while (TICKS_READ()-start<2000000);
    return false;
}
static bool vo_video(void)
{
    const uint32_t values[]={0,PhysicalAddr(ACCU_SCRATCH(vi_output_frame)+VO_PREFIX*4),VO_WIDTH,1023,0,
        0x03e52239,525,3093,0x0c150c15,0,0x03ff0000,0x000e0204,256,256};
    for (unsigned i=1;i<14;++i) if (i!=4) vo_vi[i]=values[i];
    const bool started=accu_vi_start_scanout(VO->control,0x006c02ec,0x002501ff);
    semantic_check(&VO->log,0x300,0,started,1);
    if (!started) return false;
    VO->first_field=vo_vi[4];
    for (unsigned i=0;i<14;++i) {
        VO->programmed[i]=vo_vi[i];
        const uint32_t expected=i==0 ? VO->control : i==9 ? 0x006c02ec : i==10 ? 0x002501ff : values[i];
        if (i!=4) semantic_check(&VO->log,0x300,1+i,VO->programmed[i],expected);
    }
    /* Settle two complete fields before allowing an analog snapshot. */
    for (unsigned i=0;i<2;++i) {
        const bool crossed=vo_field();semantic_check(&VO->log,0x301,i,crossed,1);
        if (!crossed) return false;
    }
    if (VO->parameter&VO_CAPTURE) {
        if (usb_getcart()!=CART_NONE) {
            char ready[96];int bytes=snprintf(ready,sizeof ready,"ACCU64/1 VOSREADY %u %08x %08x %u\n",
                (unsigned)VO->id,(unsigned)VO->parameter,(unsigned)VO->control,VO_HOLD);
            if (bytes>0 && (size_t)bytes<sizeof ready) usb_write(DATATYPE_TEXT,ready,bytes);
        }
        for (unsigned i=0;i<VO_HOLD;++i) {
            const bool crossed=vo_field();semantic_check(&VO->log,0x302,i,crossed,1);
            if (!crossed) return false;
            ++VO->fields_seen;
        }
    }
    for (unsigned i=0;i<14;++i) if (i!=4)
        semantic_check(&VO->log,0x303,i,vo_vi[i],VO->programmed[i]);
    return true;
}
static void vo_run(struct accu_result *r,unsigned id,unsigned bpp,unsigned aa)
{
    if (get_tv_type()!=TV_NTSC) { accu_skip(r,ACCU_SKIP_TV_REGION);return; }
    memset(VO,0,sizeof *VO);semantic_reset(&VO->log,id);
    VO->magic=0x564f5331;VO->version=1;VO->id=id;VO->parameter=accu_test_argument();
    VO->width=VO_WIDTH;VO->height=VO_HEIGHT;VO->bpp=bpp;VO->aa=aa;VO->profile=VO->parameter&15;
    VO->control=0x3000|(bpp==32 ? 3 : 2)|(aa<<8)|((VO->profile&1) ? 8 : 0)|
        ((VO->profile&2) ? 4 : 0)|((VO->profile&4) ? 16 : 0)|((VO->profile&8) ? 0x10000 : 0);
    VO->words=VO_WORDS;VO->fields_requested=VO->parameter&VO_CAPTURE ? VO_HOLD : 0;
    for (unsigned i=0;i<14;++i) VO->saved[i]=vo_vi[i];
    accu_probe_capture(id,VO,sizeof *VO);VO->started=TICKS_READ();
    if (!rdpf_begin(r,&VO->log)) goto finish;
    accu_on_cleanup(vo_cleanup);VO->video_owned=1;accu_vi_stop_scanout();
    if (!vo_render()) goto finish;
    vo_source(0,false);
    if (!vo_video()) goto finish;
    accu_vi_stop_scanout();vo_source(1,false);
    if (!vo_witness()) goto finish;
    vo_source(2,true);
finish:
    vo_cleanup();VO->rdp=*RDPF_STATE;VO->ended=TICKS_READ();
    semantic_check(&VO->log,0xffff,0,VO->fields_seen,VO->fields_requested);
    semantic_finish(r,&VO->log);VO->complete=1;
    accu_probe_capture(id,VO,sizeof *VO);
}
static const struct accu_parameter_range vo_ranges[]={
    {1,15,1,"Filter flags: gamma1, gamma-dither2, divot4, dedither8"},
    {0x100,0x10f,1,"Analog capture: READY then 180 fields; low nibble selects filters"},
};
static const struct accu_parameters vo_parameters={.ranges=vo_ranges,.range_count=2};
const struct accu_test_meta accu_vi_output_meta={.parameters=&vo_parameters};
#define ROW(fn,id,bits,aa) static void fn(struct accu_result *r) { vo_run(r,id,bits,aa); }
ROW(vo16aa0,2700,16,0) ROW(vo16aa1,2701,16,1) ROW(vo16aa2,2702,16,2) ROW(vo16aa3,2703,16,3)
ROW(vo32aa0,2704,32,0) ROW(vo32aa1,2705,32,1) ROW(vo32aa2,2706,32,2) ROW(vo32aa3,2707,32,3)
#undef ROW
#define ENTRY(id,label,fn) {id,label,fn,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI,.meta=&accu_vi_output_meta}
ACCU_TEST_TABLE(accu_vi_output_tests)={
    ENTRY(2700,"vi.output-source.rgba16-aa0",vo16aa0),ENTRY(2701,"vi.output-source.rgba16-aa1",vo16aa1),
    ENTRY(2702,"vi.output-source.rgba16-aa2",vo16aa2),ENTRY(2703,"vi.output-source.rgba16-aa3",vo16aa3),
    ENTRY(2704,"vi.output-source.rgba32-aa0",vo32aa0),ENTRY(2705,"vi.output-source.rgba32-aa1",vo32aa1),
    ENTRY(2706,"vi.output-source.rgba32-aa2",vo32aa2),ENTRY(2707,"vi.output-source.rgba32-aa3",vo32aa3),{0},
};
#undef ENTRY
