#ifndef ACCU64_BOOT_RDRAM_PACKET_H
#define ACCU64_BOOT_RDRAM_PACKET_H

#include <stdint.h>

enum {
    PROBE_MAGIC = 0x42524431,
    PROBE_VERSION = 4,
    PROBE_MIN_RDRAM = 0x00400000,
    PROBE_EXPANSION_RDRAM = 0x00800000,
    PROBE_BASE = 0x003e0000,
    PROBE_RESERVED = 0x7000,
    PROBE_CONTROL = 0x0036d000,
    PAGE_WORDS = 1024,
    PAGE_COUNT = 4,
    EXPANSION_COUNT = 2,
    EXPANSION_START = 0x005345a0,
    DONOR_COUNT = 3,
    SUMMARY_COUNT = 2,
};

static const uint32_t probe_donor_addresses[DONOR_COUNT] = {
    0x003675f4, 0x003695ec, 0x0036b5e4,
};

static const uint32_t probe_summary_addresses[SUMMARY_COUNT] = {
    0x00362e40, 0x00376d74,
};

#define PROBE_TAG_A UINT32_C(0x96e1025b)
#define PROBE_TAG_B UINT32_C(0x691efda4)
#define PROBE_ELF_A UINT32_C(0x3cb7d2a1)
#define PROBE_ELF_B UINT32_C(0xc3482d5e)

struct probe_page {
    uint32_t address, count_before, count_after, after_clear_or;
    uint32_t words[PAGE_WORDS];
};

struct probe_page_summary {
    uint32_t address, count_before, count_after;
    uint32_t word, nonzero_halfwords, after_clear_or;
};

struct boot_rdram_probe {
    uint32_t magic, version, ready, memory_size;
    uint32_t ri_in, ri_ready, entry_count, entry_flags;
    uint32_t stage1_image[2], initialized[2];
    uint32_t runtime_memory_size, runtime_flags, elf_address, elf_image[2], cleared_control[2];
    struct probe_page pages[PAGE_COUNT];
    uint32_t donor_count_before, donor_count_after;
    uint32_t donor_words[DONOR_COUNT], donor_cleared[DONOR_COUNT];
    struct probe_page_summary summaries[SUMMARY_COUNT];
    struct probe_page expansion[EXPANSION_COUNT];
};

#define PROBE_PACKET ((volatile struct boot_rdram_probe *)(0xa0000000u | PROBE_BASE))

_Static_assert(sizeof(struct boot_rdram_probe) == 24828, "Boot RDRAM packet format");
_Static_assert(sizeof(struct boot_rdram_probe) <= PROBE_RESERVED, "Report overlaps memory clear");

#endif
