#include "semantic.h"

static struct semantic_tlb_entry saved[32], caller;
static uint32_t wired, lladdr;
static bool claimed;

static struct semantic_tlb_entry registers(void)
{
    struct semantic_tlb_entry e;
    __asm__ volatile("dmfc0 %0,$10; mfc0 %1,$2; mfc0 %2,$3; mfc0 %3,$5; mfc0 %4,$0"
                     : "=r"(e.hi), "=r"(e.lo0), "=r"(e.lo1), "=r"(e.mask), "=r"(e.index));
    return e;
}

void semantic_tlb_regs(struct semantic_tlb_entry e)
{
    __asm__ volatile("dmtc0 %0,$10; nop; nop; nop; mtc0 %1,$2; nop; nop; nop;"
                     "mtc0 %2,$3; nop; nop; nop; mtc0 %3,$5; nop; nop; nop;"
                     "mtc0 %4,$0; nop; nop; nop" ::"r"(e.hi),
                     "r"(e.lo0), "r"(e.lo1), "r"(e.mask), "r"(e.index)
                     : "memory");
}

struct semantic_tlb_entry semantic_tlb_read(unsigned index)
{
    C0_WRITE_INDEX(index);
    __asm__ volatile("tlbr; nop; nop; nop" ::: "memory");
    return registers();
}

void semantic_tlb_write(struct semantic_tlb_entry e)
{
    semantic_tlb_regs(e);
    __asm__ volatile("tlbwi; nop; nop; nop" ::: "memory");
}

void semantic_tlb_end(void)
{
    if (!claimed)
        return;
    for (unsigned i = 0; i < 32; ++i) {
        semantic_tlb_write(saved[i]);
        struct semantic_tlb_entry e = semantic_tlb_read(i);
        /* PageMask-covered VPN2 bits are unused; TLBWI normalizes cold
           power-on contents, as in the existing indexed TLB fixture. */
        semantic_cleanup_check(0xfd00 + i * 4, e.hi, saved[i].hi & ~(uint64_t)saved[i].mask);
        semantic_cleanup_check(0xfd01 + i * 4, e.lo0, saved[i].lo0);
        semantic_cleanup_check(0xfd02 + i * 4, e.lo1, saved[i].lo1);
        semantic_cleanup_check(0xfd03 + i * 4, e.mask, saved[i].mask);
    }
    semantic_tlb_regs(caller);
    struct semantic_tlb_entry regs = registers();
    semantic_cleanup_check(0xfd82, regs.hi, caller.hi);
    semantic_cleanup_check(0xfd83, regs.lo0, caller.lo0);
    semantic_cleanup_check(0xfd84, regs.lo1, caller.lo1);
    semantic_cleanup_check(0xfd85, regs.mask, caller.mask);
    semantic_cleanup_check(0xfd86, regs.index, caller.index);
    __asm__ volatile("mtc0 %0,$6; nop; nop; nop; mtc0 %1,$17; nop; nop; nop" ::"r"(wired),
                     "r"(lladdr)
                     : "memory");
    semantic_cleanup_check(0xfd80, C0_WIRED(), wired);
    uint32_t actual;
    __asm__ volatile("mfc0 %0,$17" : "=r"(actual));
    semantic_cleanup_check(0xfd81, actual, lladdr);
    claimed = false;
    semantic_cpu_end();
}

bool semantic_tlb_begin(struct accu_result *r)
{
    if (!semantic_cpu_begin(r))
        return false;
    caller = registers();
    __asm__ volatile("mfc0 %0,$6; mfc0 %1,$17" : "=r"(wired), "=r"(lladdr));
    for (unsigned i = 0; i < 32; ++i)
        saved[i] = semantic_tlb_read(i);
    claimed = true;
    accu_on_cleanup(semantic_tlb_end);
    for (unsigned i = 0; i < 32; ++i)
        semantic_tlb_write((struct semantic_tlb_entry){.hi = 0x60000000u + i * 0x2000, .index = i});
    semantic_tlb_regs((struct semantic_tlb_entry){0});
    return true;
}
