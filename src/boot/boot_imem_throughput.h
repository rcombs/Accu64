#ifndef ACCU64_BOOT_IMEM_THROUGHPUT_H
#define ACCU64_BOOT_IMEM_THROUGHPUT_H

/* These IMEM ranges belong only to the cold diagnostic until Stage 1
   clears IMEM for its SP DMA zero source. */
#define EIT_FORWARD 0x2f
#define EIT_REVERSE 0x30
#define EIT_REJECTED 0x40000000u
#define EIT_MAGIC 0x45495431
#define EIT_TRACE 0xa4001000
#define EIT_TARGET 0xa4001800
#define EIT_EARLY_CALLER 0xa4001c00
#define EIT_DATA 0xa4001f00
#define EIT_SAVED 0xa03e6280
#define EIT_IMAGE_BYTES 0x80
#define EIT_RUNNER_BYTES 0xe0
#define EIT_A 0x13579bdf
#define EIT_B 0x2468ace1
#define EIT_HI 0x02c03a92
#define EIT_LO 0x8b51d2ff
#define EIT_SENTINEL 0x72ba408c
#define EIT_GUARD 0xc52c694d

#define EIT_OPEN 0
#define EIT_CLOSE 12
#define EIT_ENTRY 24
#define EIT_TERMINAL 28
#define EIT_DRAIN 32
#define EIT_TRIPS 36
#define EIT_MISMATCH 40
#define EIT_PRODUCT_LO 44
#define EIT_PRODUCT_HI 48
#define EIT_PRODUCT_USE 52
#define EIT_DONE 56

#ifndef __ASSEMBLER__
#include <stdbool.h>
#include <stdint.h>

enum {
    EIT_ALU, EIT_LOCAL, EIT_MULTIPLY, EIT_FORMS,
    EIT_LENGTHS = 3, EIT_VISITS = EIT_FORMS * EIT_LENGTHS, EIT_DATA_WORDS = 6,
    EIT_SP_IO_FULL = 1u << 4,
    EIT_BAD_CONTEXT = 1, EIT_BAD_PATH = 2, EIT_BAD_MEMORY = 4,
    EIT_BAD_PAUSE = 8, EIT_BAD_RESTORE = 16,
};

struct boot_imem_stamps {
    uint32_t open[3], close[3], entry, terminal, drain;
    uint32_t trips, mismatch, product_lo, product_hi, product_use, done;
};

struct boot_imem_visit {
    struct boot_imem_stamps stamp;
    uint32_t form, requested, flags, clocks, half[2];
    uint32_t guard[4], ri[3], resume[2], data[EIT_DATA_WORDS];
};

struct boot_imem_state {
    uint32_t count, ri_select, ri_refresh, vi, horizontal, leap, v_start;
    uint32_t sp, sp_full, sp_busy, pi, pc;
};

struct boot_imem_epoch {
    uint32_t magic, profile, first, selector_entry, visits, flags, origin;
    struct boot_imem_state before, after;
    struct boot_imem_visit rows[EIT_VISITS];
};

static inline bool boot_imem_profile(unsigned profile)
{
    return profile == EIT_FORWARD || profile == EIT_REVERSE;
}
#endif
#endif
