#ifndef ACCU64_BOOT_IPL3_H
#define ACCU64_BOOT_IPL3_H

/* Loader handoff below the development payload at DMEM offset 0x40. */
#define ACCU_IPL3_COUNT_ADDRESS 0xa4000010
#define ACCU_IPL3_COUNT_MAGIC 0x41434331
#define ACCU_IPL3_MODE_ADDRESS 0xa4000028
#define ACCU_IPL3_MODE_MAGIC 0x41554d31
#define ACCU_IPL3_CLEAR_FROM 0x40
#define ACCU_IPL3_REFRESH_ADDRESS 0xa03e6280

#ifndef __ASSEMBLER__
#include <stdint.h>

struct accu_ipl3_count {
    uint32_t magic, first, before_reset, after_reset, stage2_offer, stage2_entry;
};

struct accu_ipl3_mode {
    uint32_t magic, installed, command[4];
};

enum {
    ACCU_IPL3_REFRESH_MAGIC = 0x42524631, /* BRF1 */
    ACCU_IPL3_REFRESH_IMMEDIATE = 1,
    ACCU_IPL3_REFRESH_DELAYED = 2,
    ACCU_IPL3_REFRESH_DELAY = 900,
    ACCU_IPL3_REFRESH_READS = 192,
    ACCU_IPL3_REFRESH_BANK = 1u << 16,
    ACCU_IPL3_REFRESH_AUTO = 1u << 17,
};

struct accu_ipl3_refresh_read {
    uint32_t before, value, after;
};

struct accu_ipl3_refresh {
    uint32_t magic, profile, nreads, first, before_wait, before_reset, after_reset;
    uint32_t vi_control, vi_h_sync, vi_v_sync, sp_status, sp_dma_full, sp_dma_busy;
    uint32_t enable_before, enable_value;
    struct accu_ipl3_refresh_read reads[ACCU_IPL3_REFRESH_READS];
};

enum {
    ACCU_IPL3_CURRENT_MAGIC = 0x43525431, /* CRT1 */
    ACCU_IPL3_CURRENT_SLOTS = 4,
    ACCU_IPL3_CURRENT_MISSING = 0xff,
    ACCU_IPL3_MANUAL_FULL = 1,
    ACCU_IPL3_AUTO_CROSSED = 2,
};

struct accu_ipl3_current_trial {
    uint32_t manual; /* Trials, two preceding bit counts, final bit count (MSB first). */
    int32_t target;
    uint32_t automatic; /* Trials, prior readback, terminal readback, winning seed. */
    uint32_t result; /* Completed passes, reserved, final restored readback, flags. */
};

struct accu_ipl3_current {
    uint32_t magic, initial_ri_select, memory_size, installed;
    struct accu_ipl3_current_trial trials[ACCU_IPL3_CURRENT_SLOTS];
    uint32_t command[ACCU_IPL3_CURRENT_SLOTS];
};

_Static_assert(ACCU_IPL3_COUNT_ADDRESS + sizeof(struct accu_ipl3_count) == ACCU_IPL3_MODE_ADDRESS,
               "IPL3 Count record must end before MODE ledger");
_Static_assert((ACCU_IPL3_MODE_ADDRESS & 0xfff) + sizeof(struct accu_ipl3_mode) == ACCU_IPL3_CLEAR_FROM,
               "IPL3 clear must preserve both records");
#endif
#endif
