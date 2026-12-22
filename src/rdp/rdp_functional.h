#ifndef ACCU64_RDP_FUNCTIONAL_H
#define ACCU64_RDP_FUNCTIONAL_H

#include "rdp_test.h"
#include "cpu/semantic.h"
#include "probe_capture.h"
#include <assert.h>

/* Untimed pixel fixtures share storage and bounded device ownership, not a
 * registry. All callbacks/working state belong to the including test overlay
 * or these named scratch views. No new resident test state is required. */
enum {
    RDPF_COMMAND_WORDS=128, RDPF_PIXELS=128, RDPF_SOURCE_WORDS=64, RDPF_PALETTE_WORDS=160,
    RDPF_WIDTH=16, RDPF_HEIGHT=6, RDPF_FRAME_PREFIX=16, RDPF_FRAME_WORDS=96,
    ACCU_rdpf_source_OFFSET=0x2000, ACCU_rdpf_source_BYTES=256,
    ACCU_rdpf_palette_OFFSET=0x3000, ACCU_rdpf_palette_BYTES=640,
    ACCU_rdpf_commands_OFFSET=0x4000, ACCU_rdpf_commands_BYTES=512,
    ACCU_rdpf_live_OFFSET=0x6000, ACCU_rdpf_live_BYTES=32,
    ACCU_rdpf_frame_OFFSET=0x10000, ACCU_rdpf_frame_BYTES=512,
};
ACCU_SCRATCH_CHECK(rdpf_source,256,64);
ACCU_SCRATCH_CHECK(rdpf_palette,640,64);
ACCU_SCRATCH_CHECK(rdpf_commands,512,64);
ACCU_SCRATCH_CHECK(rdpf_live,32,32);
ACCU_SCRATCH_CHECK(rdpf_frame,512,64);
ACCU_SCRATCH_BEFORE(rdpf_source,rdpf_palette);
ACCU_SCRATCH_BEFORE(rdpf_palette,rdpf_commands);
ACCU_SCRATCH_BEFORE(rdpf_commands,rdpf_live);
ACCU_SCRATCH_BEFORE(rdpf_live,rdpf_frame);
ACCU_SCRATCH_BEFORE(rdpf_frame,probe_packet);
struct rdpf_state {
    uint32_t claimed,log,status,mask,dp,restored_status,restored_mask,restored_dp;
};
struct rdpf_io {
    uint32_t begin,end,start_seen,end_seen,current,status,mi,ack,elapsed,complete;
};
#define RDPF_STATE ((struct rdpf_state *)ACCU_SCRATCH(rdpf_live))
#define RDPF_COMMANDS ((volatile uint32_t *)UncachedAddr(ACCU_SCRATCH(rdpf_commands)))
_Static_assert(sizeof(struct rdpf_state)==ACCU_rdpf_live_BYTES && sizeof(struct rdpf_io)==40,
               "Functional RDP fixture ABI");

static void rdpf_cleanup(void)
{
    struct rdpf_state *s=RDPF_STATE;
    struct semantic_log *l=(void *)(uintptr_t)s->log;
    if (s->claimed&4) {
        /* A finite list normally drains at FullSync. On failure, discard
         * outstanding work before restoring the previous DPC flags. */
        dpc[DPC_STATUS]=0x25; /* Clear XBUS/FREEZE, set FLUSH. */
        const uint32_t start=TICKS_READ();
        while (dpc[DPC_STATUS]&0x778)
            if (TICKS_READ()-start>=1406250) break;
        semantic_check(l,0xffff,0xff10,dpc[DPC_STATUS]&0x778,0);
        s->claimed &= ~4u;
    }
    if (s->claimed&2) {
        accu_rdp_restore();
        s->restored_mask=*(volatile uint32_t *)0xa430000c;
        s->restored_dp=dpc[DPC_STATUS];
        semantic_check(l,0xffff,0xff11,s->restored_mask,s->mask);
        semantic_check(l,0xffff,0xff12,s->restored_dp&7,s->dp&7);
        semantic_check(l,0xffff,0xff13,*mi_interrupt&MI_DP,0);
        s->claimed &= ~2u;
    }
    if (s->claimed&1) {
        C0_WRITE_STATUS(s->status);
        s->restored_status=C0_STATUS();
        semantic_check(l,0xffff,0xff14,s->restored_status,s->status);
        s->claimed &= ~1u;
    }
}

static bool rdpf_begin(struct accu_result *r,struct semantic_log *l)
{
    *RDPF_STATE=(struct rdpf_state){.claimed=1,.log=(uintptr_t)l,.status=C0_STATUS(),
        .mask=*(volatile uint32_t *)0xa430000c,.dp=dpc[DPC_STATUS]};
    accu_on_cleanup(rdpf_cleanup);
    C0_WRITE_STATUS(RDPF_STATE->status&~1u);
    const bool claimed=accu_rdp_claim(r);
    if (claimed) {
        RDPF_STATE->claimed |= 2;
        accu_on_cleanup(rdpf_cleanup);
    }
    semantic_check(l,0xffff,0xff00,claimed,1);
    return claimed;
}

static inline uint32_t rdpf_guard(unsigned word,unsigned site)
{
    return 0x6b7c8d5au ^ (word*0x01010100u) ^ (site*0x13572468u);
}
static inline volatile uint32_t *rdpf_frame(void)
{
    return (volatile uint32_t *)UncachedAddr(ACCU_SCRATCH(rdpf_frame));
}
static inline void rdpf_command(unsigned *n,uint32_t hi,uint32_t lo)
{
    assert(*n+2<=RDPF_COMMAND_WORDS);
    RDPF_COMMANDS[(*n)++]=hi; RDPF_COMMANDS[(*n)++]=lo;
}
static void rdpf_clear_commands(void)
{
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(rdpf_commands),ACCU_rdpf_commands_BYTES);
    for (unsigned i=0; i<RDPF_COMMAND_WORDS; ++i) RDPF_COMMANDS[i]=0;
}
static bool rdpf_submit(struct semantic_log *l,unsigned arm,unsigned words,struct rdpf_io *io)
{
    io->begin=PhysicalAddr(ACCU_SCRATCH(rdpf_commands)); io->end=io->begin+4*words;
    RDPF_STATE->claimed |= 4;
    __asm__ volatile("sync" ::: "memory");
    dpc[DPC_START]=io->begin;
    __asm__ volatile("sync" ::: "memory");
    const uint32_t start=TICKS_READ();
    dpc[DPC_END]=io->end;
    /* Completion and pixel values are scored; poll cadence is not timed.
     * Count's fixed 30 ms budget introduces no SDK data loads or RI reads. */
    do {
        io->current=dpc[DPC_CURRENT]; io->status=dpc[DPC_STATUS]; io->mi=*mi_interrupt;
        io->complete=io->current==io->end && (io->mi&MI_DP) && !(io->status&0x778);
    } while (!io->complete && TICKS_READ()-start<1406250);
    io->elapsed=TICKS_READ()-start;
    io->start_seen=dpc[DPC_START]; io->end_seen=dpc[DPC_END];
    if (io->complete) RDPF_STATE->claimed &= ~4u;
    *mi_mode=0x800;
    __asm__ volatile("sync" ::: "memory");
    io->ack=*mi_interrupt;
    semantic_check(l,arm,0,io->complete,1);
    semantic_check(l,arm,1,io->start_seen,io->begin);
    semantic_check(l,arm,2,io->end_seen,io->end);
    semantic_check(l,arm,3,io->current,io->end);
    semantic_check(l,arm,4,io->status&0x778,0);
    semantic_check(l,arm,5,io->mi&MI_DP,MI_DP);
    semantic_check(l,arm,6,io->ack&MI_DP,0);
    return io->complete;
}
#endif
