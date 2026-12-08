#ifndef ACCU64_BOOT_IPL3_H
#define ACCU64_BOOT_IPL3_H

/* Loader handoff below the development payload at DMEM offset 0x40. */
#define ACCU_IPL3_COUNT_ADDRESS 0xa4000010
#define ACCU_IPL3_COUNT_MAGIC 0x41434331
#define ACCU_IPL3_MODE_ADDRESS 0xa4000028
#define ACCU_IPL3_MODE_MAGIC 0x41554d31
#define ACCU_IPL3_CLEAR_FROM 0x40

#ifndef __ASSEMBLER__
#include <stdint.h>

struct accu_ipl3_count {
    uint32_t magic, first, before_reset, after_reset, stage2_offer, stage2_entry;
};

struct accu_ipl3_mode {
    uint32_t magic, installed, command[4];
};

_Static_assert(ACCU_IPL3_COUNT_ADDRESS + sizeof(struct accu_ipl3_count) == ACCU_IPL3_MODE_ADDRESS,
               "IPL3 Count record must end before MODE ledger");
_Static_assert((ACCU_IPL3_MODE_ADDRESS & 0xfff) + sizeof(struct accu_ipl3_mode) == ACCU_IPL3_CLEAR_FROM,
               "IPL3 clear must preserve both records");
#endif
#endif
