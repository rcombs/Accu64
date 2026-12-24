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
enum { VT_ID=2721, VO_WIDTH=160, VO_HEIGHT=60, VO_PREFIX=16, VO_WORDS=VO_WIDTH*VO_HEIGHT+32,
       VO_LISTS=64, VO_CAPTURE=0x100, VO_HOLD=180, VO_VISUAL=0x110, VO_WINDOW=0x200, VO_LONG_HOLD=300,
       ACCU_vi_output_frame_OFFSET=0x10000, ACCU_vi_output_frame_BYTES=VO_WORDS*4+64 };
ACCU_SCRATCH_CHECK(vi_output_frame,VO_WORDS*4+64,64);
ACCU_SCRATCH_BEFORE(rdpf_live,vi_output_frame);
ACCU_SCRATCH_BEFORE(vi_output_frame,probe_packet);
struct vo_list { struct rdpf_io io; uint32_t words,commands[RDPF_COMMAND_WORDS]; };
/* Stopped samples in VI_TEST_ADDR order. Only explicit captures use
 * the diagnostic port. Ordinary VOS1 packets keep their original ABI. */
struct vo_banks {
    uint32_t address, original[128], prepared[128], stopped[128], restored[128];
};
struct vo_packet {
    uint32_t magic,version,id,parameter,width,height,bpp,aa,profile,control,lists,complete,words,fields_requested,started,ended;
    struct semantic_log log;
    struct rdpf_state rdp;
    uint32_t saved[14],programmed[14],restored[14];
    uint32_t first_field,last_field,fields_seen,video_owned,witness[8];
    union {
        struct {
            uint32_t source[2][VO_WORDS];
            struct vo_list list[VO_LISTS];
        };
        struct vo_banks window;
    };
};
struct vo_retained {
    struct vo_packet chart;
    struct vo_banks banks;
};
#define VO ((struct vo_packet *)ACCU_SCRATCH(probe_packet))
static volatile uint32_t *const vo_vi=(void *)0xa4400000;
_Static_assert(sizeof(struct vo_list)==556 && offsetof(struct vo_packet,source)==376 &&
               sizeof(struct vo_packet)==113016 && sizeof(struct vo_packet)<=ACCU_probe_packet_BYTES,
               "VOS1 packet ABI and capacity");

_Static_assert(sizeof(struct vo_retained)<=ACCU_probe_packet_BYTES,"retained chart packet");

static struct vo_banks *vo_banks(void)
{
    if (VO->id==VT_ID || VO->parameter>=VO_WINDOW) return &VO->window;
    return &((struct vo_retained *)VO)->banks;
}

/* VI_CTRL and VI_TEST_ADDR/VI_STAGED_DATA, N64brew VI rev 5791.
 * Used while stopped or in the explicit vertical-blank variants. All four lanes are required to
 * define a complete group, including the final commit write. */
static void vo_transfer(uint32_t *readback,const uint32_t *write,uint32_t ctrl)
{
    vo_vi[0]=ctrl;
    dma_barrier();
    if (write) for (unsigned i=0;i<128;i++) {
        vo_vi[14]=i;
        vo_vi[15]=write[i];
    }
    for (unsigned i=0;i<128;i++) {
        vo_vi[14]=i;
        readback[i]=vo_vi[15];
        if (write) semantic_check(&VO->log,0x410,i,readback[i],write[i]);
    }
    vo_vi[14]=vo_banks()->address;
    dma_barrier();
}

static void vo_line(uint32_t *readback,const uint32_t *write)
{
    vo_transfer(readback,write,0x3880);
    vo_vi[0]=0;
    dma_barrier();
}

static void vo_blank_line(uint32_t *readback,const uint32_t *write)
{
    /* Preserve the pixel type and sync while borrowing the port in V blank. */
    vo_transfer(readback,write,VO->control|0x880);
}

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
    if (VO->magic==0x564f4931 && VO->witness[3]) {
        volatile uint32_t *mask=(void *)0xa430000c;
        unsigned restore=0;
        for (unsigned i=0;i<6;i++)
            restore|=(VO->witness[2]&(1u<<i) ? 2u : 1u)<<(2*i);
        vo_vi[4]=0;
        *mask=restore;
        dma_barrier();
        semantic_check(&VO->log,0x802,2,*mask,VO->witness[2]);
        VO->witness[3]=0;
    }
    if (VO->video_owned) {
        accu_vi_stop_scanout();
        if (VO->video_owned==2) {
            struct vo_banks *banks=vo_banks();
            vo_line(banks->restored,banks->original);
            semantic_check(&VO->log,0x411,14,vo_vi[14],banks->address);
        }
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
struct vo_scan {
    uint32_t ctrl, origin, pitch, horizontal, dx, dy, vertical;
};

/* The shared launcher crosses an empty field before opening the
 * programmed windows. No live writes or timed CPU work during capture. */
static bool vo_start(struct vo_scan scan)
{
    const uint32_t values[]={scan.ctrl,scan.origin,scan.pitch,1023,0,
        0x03e52239,525,3093,0x0c150c15,scan.horizontal,scan.vertical ? scan.vertical : 0x002501ff,0x000e0204,scan.dx,scan.dy};
    for (unsigned i=1;i<14;++i)
        if (i!=4 && i!=9 && i!=10) vo_vi[i]=values[i];
    const bool started=accu_vi_start_scanout(values[0],values[9],values[10]);
    semantic_check(&VO->log,0x300,0,started,1);
    if (!started) return false;
    VO->first_field=vo_vi[4];
    for (unsigned i=0;i<14;++i) {
        VO->programmed[i]=vo_vi[i];
        if (i!=4) semantic_check(&VO->log,0x300,1+i,VO->programmed[i],values[i]);
    }
    return true;
}

static void vo_ready(void)
{
    if (usb_getcart()!=CART_NONE) {
        char ready[96];int bytes=snprintf(ready,sizeof ready,"ACCU64/1 VOSREADY %u %08x %08x %u\n",
            (unsigned)VO->id,(unsigned)VO->parameter,(unsigned)VO->control,(unsigned)VO->fields_requested);
        if (bytes>0 && (size_t)bytes<sizeof ready) usb_write(DATATYPE_TEXT,ready,bytes);
    }
}

static bool vo_video(struct vo_scan scan)
{
    if (!vo_start(scan)) return false;
    /* Settle two complete fields before allowing an analog snapshot. */
    for (unsigned i=0;i<2;++i) {
        const bool crossed=vo_field();semantic_check(&VO->log,0x301,i,crossed,1);
        if (!crossed) return false;
    }
    if (VO->fields_requested) {
        vo_ready();
        for (unsigned i=0;i<VO->fields_requested;++i) {
            const bool crossed=vo_field();semantic_check(&VO->log,0x302,i,crossed,1);
            if (!crossed) return false;
            ++VO->fields_seen;
        }
    }
    for (unsigned i=0;i<14;++i) if (i!=4)
        semantic_check(&VO->log,0x303,i,vo_vi[i],VO->programmed[i]);
    return true;
}
#include "vi_output_bands.inc"
#include "vi_output_window.inc"
#include "vi_output_banks.inc"
#include "vi_output_pressure.inc"
#include "vi_output_commit.inc"
#include "vi_output_deadline.inc"
#include "vi_output_irq.inc"
#include "vi_output_raster.inc"
#include "vi_output_type.inc"

static void vo_run(struct accu_result *r,unsigned id,unsigned bpp,unsigned aa)
{
    if (get_tv_type()!=TV_NTSC) { accu_skip(r,ACCU_SKIP_TV_REGION);return; }
    const unsigned arg=accu_test_argument();
    const bool quick=id==VT_ID, window=quick || arg>=VO_WINDOW, retained=arg>=VO_VISUAL && !window;
    unsigned magic=0x564f5331;
    size_t bytes=sizeof *VO;
    if (quick || arg>=0xc00) { magic=0x564f5432; bytes=quick ? VT_SHORT : VT_BYTES; }
    else if (arg>=0xb00) { magic=0x564f5231; bytes=VR_BYTES; }
    else if (arg>=0xae0) { magic=0x564f4431; bytes=VD_BYTES; }
    else if (arg>=0xac0) { magic=0x564f4931; bytes=VIQ_BYTES; }
    else if (arg>=0xa00) { magic=0x564f4331; bytes=VC_BYTES; }
    else if (arg>=0x900) { magic=0x564f5031; bytes=VP_BYTES; }
    else if (window) { magic=arg>=0x800 ? 0x564f4231 : 0x56485732; bytes=VP_OFFSET; }
    else if (retained) { magic=0x56524231; bytes=sizeof(struct vo_retained); }
    memset(VO,0,bytes);
    semantic_reset(&VO->log,id);
    VO->magic=magic;
    VO->version=1;VO->id=id;VO->parameter=arg;
    VO->width=VO_WIDTH;VO->height=VO_HEIGHT;VO->bpp=bpp;VO->aa=aa;
    VO->profile=window ? 0 : retained ? vo_band_gamma(arg) : arg&15;
    VO->control=0x3000|(bpp==32 ? 3 : 2)|(aa<<8)|((VO->profile&1) ? 8 : 0)|
        ((VO->profile&2) ? 4 : 0)|((VO->profile&4) ? 16 : 0)|((VO->profile&8) ? 0x10000 : 0);
    VO->words=VO_WORDS;
    VO->fields_requested=arg>=VO_VISUAL ? VO_LONG_HOLD : arg&VO_CAPTURE ? VO_HOLD : 0;
    for (unsigned i=0;i<14;++i) VO->saved[i]=vo_vi[i];
    accu_probe_capture(id,VO,bytes);VO->started=TICKS_READ();
    if (!rdpf_begin(r,&VO->log)) goto finish;
    accu_on_cleanup(vo_cleanup);VO->video_owned=1;accu_vi_stop_scanout();
    if (quick || arg>=VO_VISUAL) {
        struct vo_banks *banks=vo_banks();
        banks->address=vo_vi[14];
        vo_line(banks->original,NULL);
        VO->video_owned=2;
    }
    if (window) {
        if (quick || arg>=0xc00) vt_run(arg,quick);
        else if (arg>=0xb00) vr_run(arg);
        else if (arg>=0xae0) vd_run(arg);
        else if (arg>=0xac0) viq_run(arg);
        else if (arg>=0xa00) vc_run(arg);
        else if (arg>=0x900) vp_run(arg);
        else if (arg>=0x800) vb_run(arg);
        else vo_window(arg);
        goto finish;
    }
    if (retained && !vo_prepare_band(arg)) goto finish;
    if (!vo_render()) goto finish;
    vo_source(0,false);
    if (!vo_video(vo_band_scan(arg))) goto finish;
    accu_vi_stop_scanout();
    if (retained) vo_check_band(arg);
    vo_source(1,false);
    if (!vo_witness()) goto finish;
    vo_source(2,true);
finish:
    vo_cleanup();VO->rdp=*RDPF_STATE;VO->ended=TICKS_READ();
    semantic_check(&VO->log,0xffff,0,VO->fields_seen,VO->fields_requested);
    semantic_finish(r,&VO->log);VO->complete=1;
    accu_probe_capture(id,VO,bytes);
}

/* Controller labels are limited to 19 characters. Expose the same
 * numbered options to USB and the menu, scoped to the applicable row. */
#define VO_OPTION(arg,label) {arg,arg,1,label}
#define VO_COMMON \
    {1,15,1,"Filter flags: gamma1, gamma-dither2, divot4, dedither8"}, \
    {0x100,0x10f,1,"Analog capture: READY then 180 fields; low nibble selects filters"}, \
    VO_OPTION(0x200,"Window 200-600"), VO_OPTION(0x201,"Wide 140-676"), \
    VO_OPTION(0x202,"Window 201-600"), VO_OPTION(0x203,"Window 200-601"), \
    VO_OPTION(0x204,"Window 232-632"), VO_OPTION(0x205,"Black control"), \
    VO_OPTION(0x206,"Flat control"), VO_OPTION(0x207,"Half scale 512"), \
    VO_OPTION(0x208,"X increment 513"), VO_OPTION(0x209,"Offset 2 pixels"), \
    VO_OPTION(0x20a,"Offset half pixel")
#define VO_HALF_PULSES {0x72d,0x731,1,"Pulse 512 W13-17"}
#define VO_COMMIT_CONTROLS \
    {0xa50,0xa5f,1,"Offer H140 dx256"}, {0xa60,0xa6f,1,"Offer H140 dx512"}, \
    {0xa70,0xa7f,1,"Upper H140 dx64"}, {0xa80,0xa8f,1,"Upper H140 dx32"}, \
    {0xa90,0xa9f,1,"Upper H140 dx256"}, {0xaa0,0xaaf,1,"Upper H140 dx1024"}, \
    {0xab0,0xabf,1,"Lower H140 dx1024"}, {0xae0,0xaef,1,"End race up"}, \
    {0xaf0,0xaff,1,"End race down"}, {0xac0,0xacf,1,"IRQ deadline up"}, \
    {0xad0,0xadf,1,"IRQ deadline down"}

static const struct accu_parameter_range vo_ranges[]={VO_COMMON};
static const struct accu_parameter_range vo_pressure_ranges[]={
    VO_COMMON,
    {0x900,0x903,1,"16 reads at 3720"}, {0x904,0x907,1,"16 reads at 3840"},
    {0x908,0x90b,1,"16 reads at 3960"}, {0x90c,0x90f,1,"320 reads dx512"},
    {0x910,0x913,1,"320 reads dx896"}, {0x914,0x917,1,"16 reads H76"},
    {0x918,0x91b,1,"16 reads early"}, {0x91c,0x91f,1,"16 reads late"},
    {0x928,0x929,1,"3960 no port"}, {0x948,0x949,1,"3960 port reads"},
};
static const struct accu_parameter_range vo_half_ranges[]={VO_COMMON,VO_HALF_PULSES};
static const struct accu_parameter_range vo_band_ranges[]={
    VO_OPTION(BAND_ORIGINAL,"Original guards"), VO_OPTION(BAND_CHANGED,"Changed guards"),
    VO_OPTION(BAND_PRIMED,"Primed bars"), VO_OPTION(BAND_DIRECT,"Direct bars"),
    VO_OPTION(BAND_TAG,"Primed tags"), VO_OPTION(BAND_DIRECT_TAG,"Direct tags"),
    VO_OPTION(BAND_ROW59,"Prime row 59"), VO_OPTION(BAND_ROW29,"Prime row 29"),
    VO_OPTION(BAND_MENU_RED,"Red menu"), VO_OPTION(BAND_MENU_GREEN,"Green menu"),
    VO_OPTION(BAND_ZERO_PAD,"Gamma zero pad"), VO_OPTION(BAND_COLOR_PAD,"Gamma red-green"),
    VO_OPTION(BAND_GAMMA,"Gamma primed bars"),
    VO_OPTION(BAND_H127,"Tag H127 dx256"), VO_OPTION(BAND_H128,"Tag H128 dx256"),
    VO_OPTION(BAND_16_DX512,"Tag H108 dx512"), VO_OPTION(BAND_16_DX513,"Tag H108 dx513"),
    VO_OPTION(BAND_GUARD_GREEN,"Green guards"), VO_OPTION(BAND_GUARD_MAGENTA,"Magenta guards"),
    VO_OPTION(BAND_FULL,"All lanes"), VO_OPTION(BAND_ASCENDING,"Lane masks 0-3"),
    VO_OPTION(BAND_DESCENDING,"Lane masks 3-0"), VO_COMMON,
    {0x820,0x823,1,"Slot 24 dark"},
    {0x824,0x827,1,"Slot 24 light"},
    {0xa00,0xa03,1,"Offer 3302"}, {0xa04,0xa07,1,"Offer 3b02"},
    {0xa08,0xa0b,1,"Offer 3382"}, {0xa0c,0xa0f,1,"Offer 3b82"},
    {0xa10,0xa13,1,"Bright slot sham"},
    {0xa20,0xa2f,1,"Offer sweep 3382"}, {0xa30,0xa3f,1,"Offer sweep 3302"},
    {0xa40,0xa4f,1,"Offer sweep 3b82"},
    VO_COMMIT_CONTROLS,
    {0xb00,0xb0f,1,"Raster 3302"}, {0xb10,0xb1f,1,"Raster 3b02"},
    {0xb20,0xb2f,1,"Raster 3382"}, {0xb30,0xb3f,1,"Raster 3b82"},
    VO_OPTION(0xb40,"CPU moving bar"), VO_OPTION(0xb41,"Bar + port reads")
};
static const struct accu_parameter_range vo_sweep_ranges[]={
    VO_OPTION(BAND_STRIPES32,"Direct stripes 32"),
    VO_OPTION(BAND_H63,"Prime H63 dx256"), VO_OPTION(BAND_H64,"Prime H64 dx256"),
    VO_OPTION(BAND_DX512,"Prime H56 dx512"), VO_OPTION(BAND_DX513,"Prime H56 dx513"),
    VO_OPTION(BAND_MAGENTA,"Magenta H56"), VO_OPTION(BAND_CYAN,"Cyan H56"),
    VO_OPTION(BAND_RED_GREEN,"Red-green H56"), VO_COMMON,
    {0x800,0x807,1,"Bank one line"},
    {0x808,0x80f,1,"Bank full height"},
    {0xa20,0xa2f,1,"Offer sweep 3383"}, VO_COMMIT_CONTROLS,
    VO_OPTION(0xc00,"Type 0 blank"), VO_OPTION(0xc01,"Type 1"),
    VO_OPTION(0xc02,"Type 2 RGBA16"), VO_OPTION(0xc03,"Type 3 RGBA32"),
    VO_OPTION(0xc04,"Type 1 swap banks"), VO_OPTION(0xc05,"Type 1 invert RAM"),
    VO_OPTION(0xc06,"Type 1 TEST_MODE"), VO_OPTION(0xc07,"Type 3 TEST_MODE"),
    VO_OPTION(0xc08,"Type 3 empty V"), VO_OPTION(0xc09,"Type 3-1-3"),
    VO_OPTION(0xc0a,"Type 3-1-3 TEST"), VO_OPTION(0xc0b,"Type 3-3-3"),
    VO_OPTION(0xc0c,"Type 2-1-2"), VO_OPTION(0xc0d,"Type 1 AA0"),
    VO_OPTION(0xc0e,"Type 1 AA1"), VO_OPTION(0xc0f,"Type 1 AA2"),
    VO_OPTION(0x20b,"Window 108-748"),
    VO_OPTION(0x20c,"Window 105-759"), VO_OPTION(0x20d,"Window 104-760"),
    {0x303,0x318,1,"Pulse S320 W3-24"}, {0x323,0x338,1,"Pulse S321 W3-24"},
    {0x343,0x358,1,"Pulse S448 W3-24"}, {0x363,0x378,1,"Pulse S449 W3-24"},
    {0x70d,0x711,1,"Pulse 511 W13-17"}, VO_HALF_PULSES, {0x74d,0x751,1,"Pulse 513 W13-17"},
    {0x400,0x420,1,"X step sweep"}, {0x430,0x43b,1,"Offset dx1024"},
    {0x440,0x44b,1,"Offset dx512"}, {0x450,0x45b,1,"Offset dx768"},
    {0x500,0x520,1,"Left 184-216"}, {0x540,0x560,1,"Right 584-616"},
    {0x580,0x5c0,1,"Pan -32 to +32"}, {0x600,0x614,1,"Outer left"},
    {0x615,0x617,1,"Left 107-105"}, {0x620,0x638,1,"Outer right"},
    {0x639,0x63b,1,"Right 757-759"}
};
#define VO_PARAMS(name,options) \
    static const struct accu_parameters name##_parameters={.ranges=options,.range_count=sizeof(options)/sizeof(options[0])}; \
    const struct accu_test_meta name={.parameters=&name##_parameters}
VO_PARAMS(accu_vi_output_meta,vo_ranges);
VO_PARAMS(accu_vi_pressure_meta,vo_pressure_ranges);
VO_PARAMS(accu_vi_half_meta,vo_half_ranges);
VO_PARAMS(accu_vi_band_meta,vo_band_ranges);
VO_PARAMS(accu_vi_sweep_meta,vo_sweep_ranges);
#define ROW(fn,id,bits,aa) static void fn(struct accu_result *r) { vo_run(r,id,bits,aa); }
ROW(vo16aa0,2700,16,0) ROW(vo16aa1,2701,16,1) ROW(vo16aa2,2702,16,2) ROW(vo16aa3,2703,16,3)
ROW(vo32aa0,2704,32,0) ROW(vo32aa1,2705,32,1) ROW(vo32aa2,2706,32,2) ROW(vo32aa3,2707,32,3)
ROW(vo_type_quick,VT_ID,32,3)
#undef ROW
#define ENTRY(id,label,fn,options) {id,label,fn,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI,.meta=&options}
ACCU_TEST_TABLE(accu_vi_output_tests)={
    ENTRY(2700,"vi.output-source.rgba16-aa0",vo16aa0,accu_vi_output_meta),ENTRY(2701,"vi.output-source.rgba16-aa1",vo16aa1,accu_vi_half_meta),
    ENTRY(2702,"vi.output-source.rgba16-aa2",vo16aa2,accu_vi_half_meta),ENTRY(2703,"vi.output-source.rgba16-aa3",vo16aa3,accu_vi_band_meta),
    ENTRY(2704,"vi.output-source.rgba32-aa0",vo32aa0,accu_vi_pressure_meta),ENTRY(2705,"vi.output-source.rgba32-aa1",vo32aa1,accu_vi_output_meta),
    ENTRY(2706,"vi.output-source.rgba32-aa2",vo32aa2,accu_vi_output_meta),ENTRY(2707,"vi.output-source.rgba32-aa3",vo32aa3,accu_vi_sweep_meta),
    {VT_ID,"vi.type1.fetch-gate",vo_type_quick,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {0},
};
#undef ENTRY
