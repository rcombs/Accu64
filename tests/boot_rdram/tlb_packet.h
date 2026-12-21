#ifndef ACCU64_BOOT_TLB_PACKET_H
#define ACCU64_BOOT_TLB_PACKET_H

enum {
    BOOT_TLB_MAGIC = 0x42544c31, /* BTL1 */
    BOOT_TLB_VERSION = 1,
    BOOT_TLB_ENTRIES = 32,
    BOOT_CURRENT_OFFSET = 0x6200,
    BOOT_TLB_OFFSET = 0x6c00,
    BOOT_TLB_MISS = 1u << 31,
};

struct boot_tlb_entry {
    uint32_t hi_upper, hi_lower, lo0, lo1, mask;
};

struct boot_tlb_registers {
    struct boot_tlb_entry entry;
    uint32_t index;
};

struct boot_tlb_probe {
    uint32_t tag, version, complete, initial_ri_select, flags;
    uint32_t count_begin, count_end, status, wired;
    struct boot_tlb_registers initial, restored;
    uint32_t original_asid_index, zero_asid_index;
    struct boot_tlb_entry entries[BOOT_TLB_ENTRIES];
};

#define BOOT_TLB_PACKET ((volatile struct boot_tlb_probe *)(0xa0000000u | (PROBE_BASE + BOOT_TLB_OFFSET)))
#define BOOT_CURRENT_PACKET ((volatile struct accu_ipl3_current *)(0xa0000000u | (PROBE_BASE + BOOT_CURRENT_OFFSET)))

_Static_assert(sizeof(struct boot_tlb_probe) == 732, "BTL1 boot capture layout");
_Static_assert(sizeof(struct boot_rdram_probe) <= BOOT_TLB_OFFSET &&
               BOOT_TLB_OFFSET + sizeof(struct boot_tlb_probe) <= PROBE_RESERVED,
               "BTL1 must fit in the reserved IPL3 snapshot area");

#endif
