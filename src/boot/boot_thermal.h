#ifndef ACCU64_BOOT_THERMAL_H
#define ACCU64_BOOT_THERMAL_H

enum {
    BTF_MAGIC = 0x42544631, /* BTF1 */
    BTF_WINDOWS = 8, BTF_WORK = 0xa03e0100, BTF_SAVED = 0xa03e3880,
};

/* CCH1's storage is also used for the pre-enable SP-only sweep.
   Its opcode word instead holds the refined aperture's signed aim. */
struct btf_bank {
    uint32_t begin, count, anchor[4], ri;
    uint32_t row[ACCU_IPL3_DIVIDER_MARKS];
};

struct btf_tap {
    uint32_t start;
    uint8_t gap[10];
    uint16_t data;
};

struct btf_window {
    uint32_t goal, before, after, flags, origin, aim[2], vi, ri;
    struct btf_bank leading, trailing;
    struct btf_tap reference[BHE_PHASES];
    struct btf_tap tap[BHE_ROWS];
};

struct btf_report {
    struct cch_report early;
    uint32_t magic, profile, flags, count, first, start, end, runner, pc;
    struct bhe_state before, after;
    struct btf_window window[BTF_WINDOWS];
};

struct bhc_replay {
    struct cch_report train;
    struct btf_bank bank[2];
};

struct brt_bank_cut {
    uint32_t open, close, ri;
};

struct brt_bank_edge {
    struct brt_bank_cut old, next;
};

struct brt_alloc {
    uint32_t goal, vi, open, close, sum;
};

struct brt_launch {
    uint32_t target, ready, goal, flags, vi;
    struct brt_bank_cut initial;
    struct brt_bank_edge edge[2];
    struct brt_alloc alloc[2];
};

enum {
    BHC_OFFSET = __builtin_offsetof(struct btf_report, window) + 2 * sizeof(struct btf_window),
    BHC_BYTES = BHC_OFFSET + sizeof(struct bhc_replay),
    BHC_IMEM_BYTES = ACCU_IPL3_DIVIDER_MANUAL_IMEM - CCH_WORK,
    BRT_LAUNCH = BTF_SAVED + BHC_OFFSET,
    BRT_CODE = 0x803e5600,
    BRT_DATA = 0x803e0200,
};

_Static_assert(BHC_BYTES <= sizeof(struct btf_report) &&
               BTF_WORK + BHC_IMEM_BYTES + sizeof(struct blh_bank) <= ACCU_IPL3_BUDGET_ADDRESS,
               "BHC reuses the boot report and work areas");

_Static_assert(BRT_LAUNCH + sizeof(struct brt_launch) < (BRT_CODE | 0x20000000u) &&
               (BRT_CODE | 0x20000000u) + 0x200 <= BTF_SAVED + sizeof(struct btf_report) &&
               sizeof(struct brt_timer) == sizeof(struct accu_ipl3_prepare) &&
               sizeof(struct brt_bank_cut) == 12 && __builtin_offsetof(struct brt_alloc, open) == 8,
               "BRT reuses the tail of the boot snapshot and the prepare ledger");

_Static_assert(BTF_COLD_COUNT == CCH_CUTS + CCH_TAPS && sizeof(struct btf_tap) == 16 &&
               BTF_SAVED >= (ACCU_IPL3_BUDGET_WAIT_CODE | 0x20000000u) + 96 &&
               BTF_SAVED + sizeof(struct btf_report) <= ACCU_IPL3_DIVIDER_CURRENT_ADDRESS &&
               BTF_WORK + sizeof(struct bhe_group) + sizeof(struct blh_bank) <= ACCU_IPL3_BUDGET_ADDRESS,
               "BTF1 reuses the diagnostic snapshot without extending the boot RAM reservation");

#endif
