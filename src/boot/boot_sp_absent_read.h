#ifndef ACCU64_BOOT_SP_ABSENT_READ_H
#define ACCU64_BOOT_SP_ABSENT_READ_H

#include "boot_sp_data_turns.h"

#define CAR_MAGIC 0x43415231 /* CAR1 */
#define CAR_VERSION 1
#define CAR_ROWS 16
#define CAR_RAM_GUARD 0xa03e0800
#define CAR_ABSENT 0xa0be0804
#define CAR_VALUE 0x3956a7c8
#define CAR_STORE_WORD 0x27da9315

#define CAR_PRED_SLOT 0x20
#define CAR_LOAD_SLOT 0x24
#define CAR_OPEN 0
#define CAR_COMPLETE 4
#define CAR_DRAIN_OPEN 8
#define CAR_DRAIN_CLOSE 12
#define CAR_LOADED 16
#define CAR_DRAINED 20
#define CAR_MISMATCH 24
#define CAR_STORE_ADDRESS 28

#ifndef __ASSEMBLER__
enum {
    CAR_UNMAPPED_ROUTE, CAR_INSTALLED_ROUTE, CAR_DMEM_ROUTE, CAR_REG_ROUTE, CAR_ROUTES,
    CAR_SELECTORS = 7, CAR_ABSENT_WORDS = 3,
};
enum {
    CAR_BAD_CONTEXT = 1, CAR_BAD_POPULATION = 2, CAR_BAD_DATA = 4, CAR_BAD_TIME = 8, CAR_BAD_CAPTURE = 16,
};

struct car_stamp {
    struct bst_stamp timed;
    uint32_t store_address;
};

struct car_row {
    uint32_t arm, release, ri_before, ri_after;
    struct car_stamp stamp;
    uint32_t local_before[4], local_after[4], installed_after[4];
};

struct car_inventory {
    uint32_t mi_version, mi_mode, types[CAR_SELECTORS], absent[CAR_ABSENT_WORDS];
};

struct car_packet {
    uint32_t magic, version, profile, flags, visits, memory_size, code_pc, code_bytes;
    uint32_t installed, installed_after, enable_before, enable_value, enable_after, refresh_restored;
    uint32_t absent_address, installed_address, store_address, local_address;
    uint32_t mode[4], mode_after[4], original[4], restored[4];
    struct bst_state before, after;
    struct car_inventory opening, closing;
    struct car_row rows[CAR_ROWS];
};

static inline bool car_profile(unsigned profile)
{
    return profile - CAR_FORWARD <= CAR_REVERSE - CAR_FORWARD;
}

static inline unsigned car_arm(unsigned profile, unsigned visit)
{
    return profile == CAR_REVERSE ? CAR_ROWS - 1 - visit : visit;
}
#endif
#endif
