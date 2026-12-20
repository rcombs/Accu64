/* Included by the open Stage 1 loader, with RDRAM ready and before ELF load. */
#include "boot_tlb_packet.h"

#define BOOT_TLB_READ(reg, out) asm volatile ("mfc0 %0,$" #reg : "=r"(out) : : "memory")
#define BOOT_TLB_WRITE(reg, value) \
    asm volatile ("mtc0 %0,$" #reg "; nop; nop; nop; nop; nop; nop; nop" : : "r"(value) : "memory")

static inline __attribute__((always_inline)) void boot_tlb_read(volatile struct boot_tlb_entry *entry)
{
    uint32_t upper, lower, lo0, lo1, mask;
    /* Stage 1 uses a 32-bit GPR ABI. Split the full hardware EntryHi
       in registers before passing either half back to the compiler. */
    asm volatile (
        ".set push; .set noreorder; .set mips3;"
        "dmfc0 %0,$10; nop; nop; dsrl32 %1,%0,0; .set pop"
        : "=&r"(lower), "=&r"(upper) : : "memory");
    BOOT_TLB_READ(2, lo0);
    BOOT_TLB_READ(3, lo1);
    BOOT_TLB_READ(5, mask);
    entry->hi_upper = upper;
    entry->hi_lower = lower;
    entry->lo0 = lo0;
    entry->lo1 = lo1;
    entry->mask = mask;
}

static inline __attribute__((always_inline)) uint32_t boot_tlb_probe_zero(uint32_t asid)
{
    uint32_t index;
    /* VR4300 UM §5.4.11 and Appendix B. Separate CP0 writes from TLBP,
       TLBP from the Index read, and TLBP from any memory reference. */
    asm volatile (
        ".set push; .set noreorder; mtc0 %1,$10;"
        "nop; nop; nop; nop; nop; nop; nop; tlbp;"
        "nop; nop; nop; nop; nop; nop; nop; mfc0 %0,$0; nop; nop; .set pop"
        : "=r"(index) : "r"(asid) : "memory");
    return index;
}

static inline __attribute__((always_inline)) void capture_boot_tlb(uint32_t ri_in, uint32_t flags)
{
    volatile struct boot_tlb_probe *const report = BOOT_TLB_PACKET;
    struct boot_tlb_entry initial;
    uint32_t index, status, wired;
    report->tag = 0;
    report->complete = 0;
    report->initial_ri_select = ri_in;
    report->flags = flags;
    BOOT_TLB_READ(12, status);
    BOOT_TLB_READ(6, wired);
    report->status = status;
    report->wired = wired;
    report->count_begin = C0_COUNT();
    BOOT_TLB_READ(0, index);
    boot_tlb_read(&initial);
    report->initial.entry.hi_upper = initial.hi_upper;
    report->initial.entry.hi_lower = initial.hi_lower;
    report->initial.entry.lo0 = initial.lo0;
    report->initial.entry.lo1 = initial.lo1;
    report->initial.entry.mask = initial.mask;
    report->initial.index = index;
    BOOT_TLB_WRITE(5, 0u);
    report->original_asid_index = boot_tlb_probe_zero(initial.hi_lower & 0xff);
    report->zero_asid_index = boot_tlb_probe_zero(0);

    /* TLBR only transfers an existing entry to CP0. No TLB slot is written. */
    for (uint32_t i = 0; i < BOOT_TLB_ENTRIES; ++i) {
        BOOT_TLB_WRITE(0, i);
        asm volatile (
            ".set push; .set noreorder; tlbr;"
            "nop; nop; nop; nop; nop; nop; nop; .set pop" : : : "memory");
        boot_tlb_read(&report->entries[i]);
    }

    uint32_t combined, low;
    asm volatile (
        ".set push; .set noreorder; .set mips3;"
        "dsll32 %0,%2,0; dsll32 %1,%3,0; dsrl32 %1,%1,0; or %0,%0,%1; dmtc0 %0,$10;"
        "nop; nop; nop; nop; nop; nop; nop; .set pop"
        : "=&r"(combined), "=&r"(low) : "r"(initial.hi_upper), "r"(initial.hi_lower) : "memory");
    BOOT_TLB_WRITE(5, initial.mask);
    BOOT_TLB_WRITE(2, initial.lo0);
    BOOT_TLB_WRITE(3, initial.lo1);
    BOOT_TLB_WRITE(0, index);
    boot_tlb_read(&report->restored.entry);
    BOOT_TLB_READ(0, index);
    report->restored.index = index;
    report->count_end = C0_COUNT();
    report->complete = BOOT_TLB_ENTRIES;
    report->version = BOOT_TLB_VERSION;
    asm volatile ("sync" : : : "memory");
    report->tag = BOOT_TLB_MAGIC;
    asm volatile ("sync" : : : "memory");
}

#undef BOOT_TLB_READ
#undef BOOT_TLB_WRITE
