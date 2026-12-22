#include "pi_instruction_layout.h"
#include "cpu/semantic.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "probe_capture.h"
#include <string.h>

/* A PI write to executable RAM must not make a warm I-cache coherent.
 * Mr-Wiseguy's cache tests (149b01d4, cachetests.cpp) distinguish stale DMA
 * code from published code. This independent fixture adds wrong-tag and
 * wrong-index controls, RAM witnesses, cursors, interrupts and full guards.
 * VR4300 UM pp.402-405: I Hit Invalidate compares tags; Index Invalidate
 * selects by index. The 16 KiB I-cache makes +0x4000 the same index with a
 * different physical tag. Appendix D has no applicable restriction.
 * PI transfer direction follows the N64 programming manual ch.8 and the
 * osPiRawStartDma reference. Interrupts stay disabled so the SDK cannot
 * acknowledge the owned PI completion or evict the warmed instruction path.
 * This is untimed functional coverage; Count only bounds completion.
 * The assembler contains and warms the complete path after entry, so caller
 * functions cannot evict the target between warming, DMA and execution. */
enum { ID=2004, MODES=5, ARMS=20, GUARD=0x89abcdef,
       ACCU_pip_prefix_OFFSET=PIP_CODE_OFFSET-32, ACCU_pip_prefix_BYTES=32,
       ACCU_pip_code_OFFSET=PIP_CODE_OFFSET, ACCU_pip_code_BYTES=PIP_CODE_BYTES,
       ACCU_pip_suffix_OFFSET=PIP_CODE_OFFSET+PIP_CODE_BYTES, ACCU_pip_suffix_BYTES=32,
       ACCU_pip_alias_OFFSET=PIP_CODE_OFFSET+PIP_TARGET+0x4000, ACCU_pip_alias_BYTES=128 };
ACCU_SCRATCH_CHECK(pip_prefix,32,32);
ACCU_SCRATCH_CHECK(pip_code,PIP_CODE_BYTES,32);
ACCU_SCRATCH_CHECK(pip_suffix,32,32);
ACCU_SCRATCH_CHECK(pip_alias,128,32);
ACCU_SCRATCH_BEFORE(pip_prefix,pip_code);
ACCU_SCRATCH_BEFORE(pip_code,pip_suffix);
ACCU_SCRATCH_BEFORE(pip_suffix,pip_alias);
ACCU_SCRATCH_BEFORE(pip_alias,probe_packet);
struct trace {
    uint32_t mode,target,source,old_marker,preset,pre,stale,post,ram_word,done,flags;
    uint32_t before,after,dram,cart,mi,ack,elapsed;
};
struct packet {
    uint32_t magic,version,id,count,stride,complete,source,source_bytes;
    struct semantic_log log;
    uint32_t saved_dram,saved_cart,claimed,saved_status;
    struct trace samples[ARMS];
};
#define PACKET ((struct packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct trace)==72 && offsetof(struct trace,flags)==40 &&
               offsetof(struct trace,elapsed)==68 && offsetof(struct packet,samples)==112 &&
               sizeof(struct packet)<=ACCU_probe_packet_BYTES,"PIP1 assembly/export ABI");
extern const uint32_t pip_image[];
static volatile uint32_t *const pi=(void *)0xa4600000;
static volatile const uint32_t *const mi=(void *)0xa4300008;
#define verdict (PACKET->log)

static bool idle(void)
{
    const uint32_t start=TICKS_READ();
    while (pi[4]&3) if (TICKS_READ()-start>=1406250) return false;
    return true;
}
static void cleanup(void)
{
    if (PACKET->claimed & 2) {
        if (!idle()) { pi[4]=1; __asm__ volatile("sync" ::: "memory"); }
        if (idle()) {
            pi[4]=2; pi[0]=PACKET->saved_dram; pi[1]=PACKET->saved_cart;
            __asm__ volatile("sync" ::: "memory");
            PACKET->claimed &= ~2u;
            semantic_check(&verdict,0xffff,0xff00,pi[0],PACKET->saved_dram);
            semantic_check(&verdict,0xffff,0xff01,pi[1],PACKET->saved_cart);
            semantic_check(&verdict,0xffff,0xff02,*mi&16,0);
        } else semantic_check(&verdict,0xffff,0xff03,pi[4]&3,0);
    }
    if (PACKET->claimed & 1) {
        C0_WRITE_STATUS(PACKET->saved_status);
        semantic_check(&verdict,0xffff,0xff04,C0_STATUS(),PACKET->saved_status);
        PACKET->claimed &= ~1u;
    }
}

static void test(struct accu_result *r)
{
    memset(PACKET,0,sizeof *PACKET);
    semantic_reset(&verdict,ID);
    PACKET->magic=0x50495031; PACKET->version=1; PACKET->id=ID;
    PACKET->stride=sizeof(struct trace);
    accu_probe_capture(ID,PACKET,sizeof *PACKET);
    PACKET->saved_status=C0_STATUS(); PACKET->claimed=1;
    accu_on_cleanup(cleanup); C0_WRITE_STATUS(PACKET->saved_status & ~1u);
    /* Existing DragonFS padding supplies NOP instructions without another
     * asset or cartridge write. Select a complete aligned 32-byte range. */
    const bool fs=dfs_init(DFS_DEFAULT_LOCATION)==DFS_ESUCCESS;
    const uint32_t bytes=fs ? dfs_rom_size("/0pad") : 0;
    const uint32_t base=bytes==444 ? dfs_rom_addr("/0pad")&0x1fffffffu : 0;
    const uint32_t source=(base+31)&~31u;
    PACKET->source=source; PACKET->source_bytes=bytes;
    semantic_check(&verdict,0xffff,0,bytes,444);
    semantic_check(&verdict,0xffff,1,base && source+32<=base+bytes,1);
    semantic_check(&verdict,0xffff,2,idle(),1);
    if (verdict.failures) goto finish;
    PACKET->saved_dram=pi[0]; PACKET->saved_cart=pi[1];
    PACKET->claimed |= 2;
    semantic_check(&verdict,0xffff,3,pi[4]&15,0);
    semantic_check(&verdict,0xffff,4,*mi&16,0);
    const volatile uint32_t *rom=(void *)(source|0xa0000000u);
    for (unsigned i=0; i<8; ++i) semantic_check(&verdict,0xffff,8+i,rom[i],0);
    if (verdict.failures) goto finish;

    for (unsigned placement=0; placement<2; ++placement)
        for (unsigned payload=0; payload<2; ++payload)
            for (unsigned mode=0; mode<MODES; ++mode) {
                const unsigned arm=PACKET->count++;
                struct trace *s=&PACKET->samples[arm];
                const unsigned target=PIP_TARGET+placement*64;
                s->mode=mode; s->source=source;
                s->target=(uintptr_t)ACCU_SCRATCH(pip_code)+target;
                s->old_marker=payload ? 0x69ac : 0x1357; s->preset=payload ? 0x3579 : 0x2468;
                data_cache_hit_writeback_invalidate(ACCU_SCRATCH(pip_prefix),32);
                data_cache_hit_writeback_invalidate(ACCU_SCRATCH(pip_suffix),32);
                volatile uint32_t *prefix=UncachedAddr(ACCU_SCRATCH(pip_prefix));
                volatile uint32_t *suffix=UncachedAddr(ACCU_SCRATCH(pip_suffix));
                for (unsigned i=0; i<8; ++i) prefix[i]=suffix[i]=GUARD^i;
                accu_install_code(ACCU_SCRATCH(pip_code),pip_image,PIP_CODE_BYTES);
                const uint32_t old=SEM_I(13,0,2,s->old_marker);
                accu_install_code((void *)(uintptr_t)s->target,&old,4);
                void (*worker)(struct trace *)=(void *)((uintptr_t)ACCU_SCRATCH(pip_code)|0x20000000u);
                worker(s);

                semantic_check(&verdict,arm,16,s->flags,0);
                semantic_check(&verdict,arm,17,s->done,PIP_DONE);
                semantic_check(&verdict,arm,18,s->pre,s->old_marker);
                semantic_check(&verdict,arm,19,s->stale,s->old_marker);
                semantic_check(&verdict,arm,20,s->post,mode==1 || mode==2 ? s->preset : s->old_marker);
                semantic_check(&verdict,arm,21,s->ram_word,0);
                semantic_check(&verdict,arm,22,s->before&15,0);
                semantic_check(&verdict,arm,23,s->after&15,8);
                semantic_check(&verdict,arm,24,s->dram,PhysicalAddr((void *)(uintptr_t)s->target)+32);
                semantic_check(&verdict,arm,25,s->cart,source+32);
                semantic_check(&verdict,arm,26,s->mi&16,16);
                semantic_check(&verdict,arm,27,s->ack&16,0);
                if (s->flags) goto finish;
                /* These are runtime DMA payload/guard checks. Only the selected
                 * 32-byte line may change; its return and caller stay intact. */
                volatile const uint32_t *ram=UncachedAddr(ACCU_SCRATCH(pip_code));
                for (unsigned i=0; i<PIP_CODE_BYTES/4; ++i)
                    semantic_check(&verdict,arm,32+i,ram[i],
                                   i>=target/4 && i<(target+32)/4 ? 0 : pip_image[i]);
                for (unsigned i=0; i<8; ++i) {
                    semantic_check(&verdict,arm,544+i,prefix[i],GUARD^i);
                    semantic_check(&verdict,arm,552+i,suffix[i],GUARD^i);
                }
            }
finish:
    cleanup();
    semantic_check(&verdict,0xffff,0xffff,PACKET->count,ARMS);
    semantic_finish(r,&verdict); PACKET->log=verdict; PACKET->complete=1;
    accu_probe_capture(ID,PACKET,offsetof(struct packet,samples)+PACKET->count*sizeof(struct trace));
}
ACCU_TEST_TABLE(accu_pi_instruction_tests) = {
    {ID,"pi.dma.icache-publication",test,.flags=ACCU_TEST_QUIET|ACCU_TEST_CLEAR_PI},
    {0},
};
