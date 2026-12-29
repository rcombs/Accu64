#ifndef ACCU64_BOOT_THERMAL_H
#define ACCU64_BOOT_THERMAL_H

enum {
    BTF_MAGIC = 0x42544631, /* BTF1 */
    BTF_COARSE = 50, BTF_FINE = 30, BTF_STRIDE = 8,
    BTF_WINDOWS = 8, BTF_WORK = 0xa03e0100, BTF_SAVED = 0xa03e3880,
    BTF_TAP_BYTES = 16,
};

/* CCH1's storage is also used for the pre-enable SP-only sweep.
   Its opcode word instead holds the refined aperture's signed aim. */
struct btf_bank {
    uint32_t begin, count, anchor[4], ri;
    uint32_t row[ACCU_IPL3_DIVIDER_MARKS];
};

struct btf_window {
    uint32_t goal, before, after, flags, origin, aim[2], vi, ri;
    struct btf_bank leading, trailing;
    uint8_t reference[BHE_PHASES][BTF_TAP_BYTES];
    uint8_t tap[BHE_ROWS][BTF_TAP_BYTES];
};

struct btf_report {
    struct cch_report early;
    uint32_t magic, profile, flags, count, first, start, end, runner, pc;
    struct bhe_state before, after;
    struct btf_window window[BTF_WINDOWS];
};

_Static_assert(BTF_COARSE + BTF_FINE + 2 == CCH_CUTS + CCH_TAPS &&
               BTF_SAVED >= (ACCU_IPL3_BUDGET_WAIT_CODE | 0x20000000u) + 96 &&
               BTF_SAVED + sizeof(struct btf_report) <= ACCU_IPL3_DIVIDER_CURRENT_ADDRESS &&
               BTF_WORK + sizeof(struct bhe_group) + sizeof(struct blh_bank) <= ACCU_IPL3_BUDGET_ADDRESS,
               "BTF1 reuses the diagnostic snapshot without extending the boot RAM reservation");

static inline int btf_cold_age(unsigned i, int aim, bool reverse)
{
    if (i < BTF_COARSE) {
        const unsigned slot = reverse ? BTF_COARSE - 1 - i : i;
        return slot * BHE_PERIOD / BTF_COARSE;
    }
    if (i < BTF_COARSE + BTF_FINE) {
        const unsigned j = i - BTF_COARSE;
        return aim + 3 * (int)(reverse ? BTF_FINE - 1 - j : j) - 43;
    }
    return aim + (((i == BTF_COARSE + BTF_FINE) != reverse) ? -500 : 500);
}

#endif
