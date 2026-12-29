#ifndef ACCU64_BOOT_HORIZONTAL_EPOCH_H
#define ACCU64_BOOT_HORIZONTAL_EPOCH_H

#define BHE_FORWARD 0x41
#define BHE_REVERSE 0x42
#define BLH_FORWARD 0x43
#define BLH_REVERSE 0x44
#define BHE_CODE 0x803e2000
#define BHE_CODE_BYTES 0x500
#define BHE_IMEM 0xa4001800
#define BHE_SAVED 0xa03e3a00
#define BHE_PERIOD 1972
#define BHE_ACTIVE 48
#define BHE_PHASES 6
#define BHE_ROWS (BHE_ACTIVE + BHE_PHASES)
#define BHE_GROUPS 3
#define BHE_STRIDE_LINES 32
#define BHE_TAG 0x54bc
#define BLH_PITCH 8
#define BLH_STACK 0xa03e2000

#ifndef __ASSEMBLER__
#include <stdint.h>

enum {
    BHE_MAGIC = 0x42484531, /* BHE1 */
    BLH_MAGIC = 0x424c4831, /* BLH1 */
    BHE_BAD_CONTEXT = 1, BHE_BAD_ANCHOR = 2, BHE_BAD_STAMP = 4,
    BHE_BAD_CODE = 8, BHE_BAD_REFERENCE = 16, BHE_BAD_TIMING = 32,
    BLH_BAD_BANK = 64,
};

static inline int boot_horizontal_profile(unsigned p)
{
    return p == BHE_FORWARD || p == BHE_REVERSE;
}

static inline int boot_local_horizontal_profile(unsigned p)
{
    return p == BLH_FORWARD || p == BLH_REVERSE;
}

extern __attribute__((far)) void boot_local_horizontal_on_stack(unsigned profile, unsigned stage);

struct bhe_state {
    uint32_t vi[14], ri, sp, full, busy, pi, si, dpc, current, end, cause, status, compare;
};

struct bhe_tap {
    uint32_t open[3], close[3], entry, first, second, terminal, drain, tag;
};

struct bhe_group {
    uint32_t goal, anchor[2], before, after, count, bad, origin;
    struct bhe_tap reference[BHE_PHASES];
    struct bhe_tap row[BHE_ROWS];
};

struct bhe_report {
    uint32_t magic, version, profile, flags, start, end, pc, runner;
    struct bhe_state before, after;
    struct bhe_group group[BHE_GROUPS];
};

struct blh_bank {
    uint32_t begin, count, anchor[4];
    uint32_t row[ACCU_IPL3_DIVIDER_MARKS][ACCU_IPL3_DIVIDER_STRIDE / 4];
};

struct blh_stage {
    uint32_t start, end, bad;
    struct bhe_state before, after;
    struct blh_bank leading, trailing;
    struct bhe_group sp;
};

struct blh_report {
    uint32_t magic, version, profile, flags, pc, runner, pitch, bank_code;
    struct blh_stage stage[2];
};

_Static_assert(sizeof(struct bhe_tap) == 48 && sizeof(struct bhe_group) == 2912 &&
               sizeof(struct bhe_report) == 8976 &&
               sizeof(struct blh_report) == 9272 &&
               BHE_SAVED + sizeof(struct bhe_report) <= 0xa03e6100 &&
               BHE_SAVED + sizeof(struct blh_report) <= 0xa03e6100 &&
               BHE_CODE + BHE_CODE_BYTES + 0x100 <= 0x803e2800,
               "BHE1 fits between the existing boot ledgers");
#endif
#endif
