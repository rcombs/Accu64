#ifndef ACCU64_BOOT_IPL3_H
#define ACCU64_BOOT_IPL3_H

/* Loader handoff below the development payload at DMEM offset 0x40. */
#define ACCU_IPL3_COUNT_ADDRESS 0xa4000010
#define ACCU_IPL3_COUNT_MAGIC 0x41434331
#define ACCU_IPL3_MODE_ADDRESS 0xa4000028
#define ACCU_IPL3_MODE_MAGIC 0x41554d31
#define ACCU_IPL3_CLEAR_FROM 0x40
#define ACCU_IPL3_REFRESH_ADDRESS 0xa03e6280
#define ACCU_IPL3_EPOCH_CODE 0xa4001c00
#define ACCU_IPL3_EPOCH_IMEM 0xa4001000
#define ACCU_IPL3_EPOCH_CLOCK 0x2b
#define ACCU_IPL3_EPOCH_CONTROL 0x2c
#define ACCU_IPL3_EPOCH_RESET 0x2d
#define ACCU_IPL3_EPOCH_UNBROKEN 0x2e
#define ACCU_IPL3_EPOCH_MAGIC 0x42454331 /* BEC1 */
#define ACCU_IPL3_DIVIDER_IMEM 0xa4001000
#define ACCU_IPL3_DIVIDER_CURRENT_IMEM 0xa4001980
#define ACCU_IPL3_DIVIDER_RESET 0xa4001c00
#define ACCU_IPL3_DIVIDER_MANUAL_IMEM 0xa4001ca0
#define ACCU_IPL3_DIVIDER_CURRENT_ADDRESS 0xa03e6100
#define ACCU_IPL3_DIVIDER_MANUAL_ADDRESS 0xa03e6ee0
#define ACCU_IPL3_DIVIDER_CODE 0x8036d400
#define ACCU_IPL3_DIVIDER_GROUPS 3
#define ACCU_IPL3_DIVIDER_MARKS 20
#define ACCU_IPL3_DIVIDER_STRIDE 36
#define ACCU_IPL3_DIVIDER_SPAN 512
#define ACCU_IPL3_DIVIDER_NOMINAL 1972
#define ACCU_IPL3_AUTO_IMEM 0xa4001100
#define ACCU_IPL3_AUTO_CODE 0xa4001800
#define ACCU_IPL3_AUTO_BOUNDARY_IMEM 0xa4001660
#define ACCU_IPL3_BUDGET_ADDRESS 0xa03e1000
#define ACCU_IPL3_CACHE_DRAIN_ADDRESS 0xa03e1c00
#define ACCU_IPL3_PREPARE_ADDRESS 0xa03e1c40
#define ACCU_IPL3_BUDGET_CODE 0x803e3000
#define ACCU_IPL3_PRECLEAR_CODE 0x803e3400
#define ACCU_IPL3_BUDGET_WAIT_CODE 0x803e3800
#define ACCU_IPL3_BUDGET_DELAY 900
#define ACCU_IPL3_PRECLEAR_LANDING_TICKS 3
#define ACCU_IPL3_PRECLEAR_ADDRESS 0xa03e2800
#define ACCU_IPL3_PRECLEAR_GROUPS 2
#define ACCU_IPL3_BUDGET_MANUAL_IMEM 0xa4001d00
#define ACCU_IPL3_BUDGET_SAMPLES_IMEM 0xa4001f00
#define ACCU_IPL3_BUDGET_VI_IMEM 0xa4001f40
#define ACCU_IPL3_PREPARE_IMEM 0xa4001f60
#define ACCU_IPL3_PREPARE_STAMPS 16

/* In the Mode 2 budget path the automatic boundary trace is unused.
   Keep the cold cuts in its IMEM gap while automatic MODE runs. */
#define CCH_FORWARD 0x45
#define CCH_REVERSE 0x46
#define CCH_TRACE 0xa4001660
#define CCH_SAVED 0xa03e3a00
#define CCH_WORK 0xa4001100
#define CCH_WITNESS 0xa4001800
#define CCH_RUNNER 0xa4001900
#define CCH_CENTER 7852506
#define CCH_STRIDE 12
#define CCH_SLOTS 30
#define CCH_CUTS (2 * CCH_SLOTS + 4)
#define CCH_TAPS 18
#define BTF_FORWARD 0x47
#define BTF_REVERSE 0x48
#define BTF_COARSE 50
#define BTF_FINE 30
#define BTF_STRIDE 4
#define BTF_COLD_COUNT (BTF_COARSE + BTF_FINE + 2)
#define BTF_COLD_FLAGS 8
#define BTF_COLD_DONE 12
#define BTF_COLD_CENTER 24
#define BTF_COLD_AIM 28
#define BTF_COLD_ROWS 88
#define BHT_FORWARD 0x49
#define BHT_REVERSE 0x4a
#define BHC_FORWARD 0x4b
#define BHC_REVERSE 0x4c
#define BRT_FIRST 0x50
#define BRT_LAST 0x59
#define BRT_WORK_BEFORE 1
#define BRT_KEEP_COUNT 2
#define BRT_OBSERVE_BEFORE 4
#define BRT_ENABLE_PAIR 8
#define BRT_SHORT_TRIPS 4
#define BRT_LONG_TRIPS 12
#define BRT_LAUNCH_AGE 19800000u
#define BHT_BLIND 20
#define BHT_VISITS 128
#define BHT_TAPS 20
#define BHT_PITCH 5
#define BHT_REFINE_PITCH 7
#define BHT_STEP 197
#define BHT_TRAIN 0xa4001800
#define BHT_TIMER_COPY 0xa4001200
#define BHT_FIRST_TAPS 0xa40012a0
#define BHT_AIM_CODE 0xa4001300
#define BHT_CAPACITY (CCH_CUTS + CCH_TAPS)
#define BHT_FORMAT_MAGIC 0x4248544c /* BHTL */
#define BHT_FORMAT BTF_COLD_ROWS
#define BHT_FOCUS (BHT_FORMAT + 4)
#define BHT_NEXCEPT (BHT_FOCUS + 4)
#define BHT_LAUNCH (BHT_NEXCEPT + 4)
#define BHT_EXCEPT (BHT_LAUNCH + BHT_VISITS)
#define BHT_ANOMALIES (BHT_CAPACITY - 3 - BHT_VISITS / 4 - 2)
#define BHT_PCS (BTF_COLD_ROWS + 4 * (BHT_CAPACITY - 2))
#define BHT_TRACE_MAGIC 0x42485431 /* BHT1 */

#ifndef __ASSEMBLER__
#include <stdint.h>
#include "boot/boot_horizontal_epoch.h"

enum {
    CCH_MAGIC = 0x43434831, /* CCH1 */
    CCH_BAD_CONTEXT = 1, CCH_BAD_STAMP = 2, CCH_BAD_OPCODE = 4,
};

struct cch_state {
    uint32_t select, refresh, control, hsync, vsync, start, sp;
};

struct cch_report {
    uint32_t magic, profile, flags, count, begin, end, center, opcode;
    struct cch_state before, after;
    uint32_t row[CCH_CUTS + CCH_TAPS];
};

_Static_assert(sizeof(struct cch_report) == 416 &&
               CCH_TRACE + sizeof(struct cch_report) == ACCU_IPL3_AUTO_CODE,
               "Cold Compare ledger fits between the MODE ledger and image");
_Static_assert(__builtin_offsetof(struct cch_report, flags) == BTF_COLD_FLAGS &&
               __builtin_offsetof(struct cch_report, count) == BTF_COLD_DONE &&
               __builtin_offsetof(struct cch_report, center) == BTF_COLD_CENTER &&
               __builtin_offsetof(struct cch_report, opcode) == BTF_COLD_AIM &&
               __builtin_offsetof(struct cch_report, row) == BTF_COLD_ROWS &&
               BHT_ANOMALIES > 0 && CCH_WORK + 4 * (BHT_TAPS + 1) <= BHT_TIMER_COPY &&
               BHT_TIMER_COPY + ACCU_IPL3_DIVIDER_MANUAL_IMEM - ACCU_IPL3_DIVIDER_RESET <= BHT_FIRST_TAPS &&
               BHT_FIRST_TAPS + 4 * (BHT_BLIND / 2) <= BHT_AIM_CODE,
               "BTF1 pre-enable runner uses the CCH1 ledger offsets");

static inline int boot_compare_horizontal_profile(unsigned p)
{
    return p == CCH_FORWARD || p == CCH_REVERSE;
}

static inline int boot_thermal_profile(unsigned p)
{
    return p == BTF_FORWARD || p == BTF_REVERSE;
}

static inline int boot_pretrain_profile(unsigned p)
{
    return p - BHT_FORWARD <= BHC_REVERSE - BHT_FORWARD || p - BRT_FIRST <= BRT_LAST - BRT_FIRST;
}

static inline int boot_reset_transfer_profile(unsigned p)
{
    return p - BRT_FIRST <= BRT_LAST - BRT_FIRST;
}

static inline int boot_train_calibration_profile(unsigned p)
{
    return p == BHC_FORWARD || p == BHC_REVERSE;
}

static inline int boot_pretrain_reverse(unsigned p)
{
    return p == BHT_REVERSE || p == BHC_REVERSE ||
           (boot_reset_transfer_profile(p) && (p & BRT_OBSERVE_BEFORE));
}

struct accu_ipl3_count {
    uint32_t magic, first, before_reset, after_reset, stage2_offer, stage2_entry;
};

/* Disjoint from the prepare-cut profiles. Stage 1 publishes this
   through the prepare ledger before the ordinary IMEM clear. */
struct brt_timer {
    uint32_t profile, opcode, before_trips, after_trips;
    uint32_t before[2], after[2];
};

/* The samples alternate Count and DPC CLOCK in each epoch. The
   controls and the reset pair use register-only slots for DPC reads. */
struct accu_ipl3_epoch {
    uint32_t magic, profile, code;
    uint32_t old[5], new[5];
};

static inline int accu_ipl3_epoch_pair(uint32_t profile)
{
    return profile - ACCU_IPL3_EPOCH_RESET <= ACCU_IPL3_EPOCH_UNBROKEN - ACCU_IPL3_EPOCH_RESET;
}

static inline int accu_ipl3_epoch_profile(uint32_t profile)
{
    return profile - ACCU_IPL3_EPOCH_CLOCK <= ACCU_IPL3_EPOCH_UNBROKEN - ACCU_IPL3_EPOCH_CLOCK;
}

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
    ACCU_IPL3_TRANSPORT_MAGIC = 0x42555431, /* BUT1 */
    ACCU_IPL3_TRANSPORT_PRINT = 3,
    ACCU_IPL3_TRANSPORT_SHAM = 4,
    ACCU_IPL3_PI_DOMAIN_WORDS = 8,
};

/* Uses the refresh ledger slot on a disjoint cold selector. */
struct accu_ipl3_transport {
    uint32_t magic, profile;
    uint32_t select_before, select_after, stamp_before, stamp_after;
    uint32_t pi_before, pi_after, before_init, after_init, before_print, after_print, finished;
    uint32_t pipe, init_pc, wrapper_pc, print_target, sham_target;
    uint32_t pi[ACCU_IPL3_PI_DOMAIN_WORDS];
};
_Static_assert(sizeof(struct accu_ipl3_transport) <= sizeof(struct accu_ipl3_refresh),
               "Transport record must fit the preserved boot ledger slot");

enum {
    ACCU_IPL3_DIVIDER_MAGIC = 0x42524432, /* BRD2 */
    ACCU_IPL3_DIVIDER_IMMEDIATE = 5,
    ACCU_IPL3_DIVIDER_DELAYED = 6,
    ACCU_IPL3_DIVIDER_ROWS = ACCU_IPL3_DIVIDER_GROUPS * ACCU_IPL3_DIVIDER_MARKS,
    ACCU_IPL3_DIVIDER_SETUP = 1, ACCU_IPL3_DIVIDER_PI = 2,
};

static inline int accu_ipl3_divider_profile(uint32_t profile)
{
    return profile == ACCU_IPL3_DIVIDER_IMMEDIATE || profile == ACCU_IPL3_DIVIDER_DELAYED;
}

enum {
    ACCU_IPL3_AUTO_EARLY = 0x0b, ACCU_IPL3_AUTO_LATE = 0x0c,
    ACCU_IPL3_BUDGET_NOW = 0x20, ACCU_IPL3_BUDGET_WAIT = 0x21,
    ACCU_IPL3_PRECLEAR_NOW = 0x22, ACCU_IPL3_PRECLEAR_WAIT = 0x23,
    ACCU_IPL3_CACHE_DRAIN_NOW = 0x24, ACCU_IPL3_CACHE_DRAIN_WAIT = 0x25,
    ACCU_IPL3_BUDGET_CONTINUOUS = 0x31,
    ACCU_IPL3_PREPARE_TAPS = 0x32, ACCU_IPL3_PREPARE_SHAM = 0x33,
    ACCU_IPL3_HANDOFF_FORWARD = 0x4d, ACCU_IPL3_HANDOFF_REVERSE = 0x4e,
    ACCU_IPL3_AUTO_MAGIC = 0x41554f31, /* AUO1 */
    ACCU_IPL3_AUTO_CODES = 64,
    ACCU_IPL3_AUTO_UNTAPPED = 0x0d, ACCU_IPL3_AUTO_SHAM = 0x0e,
    ACCU_IPL3_AUTO_STORE_MINUS_2 = 0x0f, ACCU_IPL3_AUTO_STORE_PLUS_2 = 0x12,
    ACCU_IPL3_AUTO_WAIT_DELAY = 0x13, ACCU_IPL3_AUTO_WAIT_RETURN = 0x14,
    ACCU_IPL3_AUTO_CONSUMED = 0x1a,
    ACCU_IPL3_AUTO_BOUNDARY_MAGIC = 0x41554231, /* AUB1 */
};

static inline int accu_ipl3_prepare_profile(uint32_t profile)
{
    return profile == ACCU_IPL3_PREPARE_TAPS || profile == ACCU_IPL3_PREPARE_SHAM;
}

static inline int accu_ipl3_handoff_profile(uint32_t profile)
{
    return profile == ACCU_IPL3_HANDOFF_FORWARD || profile == ACCU_IPL3_HANDOFF_REVERSE;
}

static inline __attribute__((always_inline)) int accu_ipl3_budget_continuous(uint32_t profile)
{
#ifdef ACCU64_BOOT_CACHE_DRAIN
    return profile - ACCU_IPL3_BUDGET_CONTINUOUS <= ACCU_IPL3_PREPARE_SHAM - ACCU_IPL3_BUDGET_CONTINUOUS ||
           profile - BHE_FORWARD <= BHC_REVERSE - BHE_FORWARD ||
           accu_ipl3_handoff_profile(profile) ||
           (boot_reset_transfer_profile(profile) && (profile & BRT_KEEP_COUNT));
#else
    (void)profile;
    return 0;
#endif
}

static inline int accu_ipl3_budget_profile(uint32_t profile)
{
#ifdef ACCU64_BOOT_LEGACY_BUDGET_PROFILES
    const unsigned last = ACCU_IPL3_PRECLEAR_WAIT;
#else
    const unsigned last = ACCU_IPL3_CACHE_DRAIN_WAIT;
#endif
    return profile >= ACCU_IPL3_BUDGET_NOW && profile <= last;
}

static inline int accu_ipl3_preclear_profile(uint32_t profile)
{
#ifdef ACCU64_BOOT_LEGACY_BUDGET_PROFILES
    return profile == ACCU_IPL3_PRECLEAR_NOW || profile == ACCU_IPL3_PRECLEAR_WAIT;
#else
    return profile >= ACCU_IPL3_PRECLEAR_NOW && profile <= ACCU_IPL3_CACHE_DRAIN_WAIT;
#endif
}

static inline int accu_ipl3_cache_drain_profile(uint32_t profile)
{
    return profile == ACCU_IPL3_CACHE_DRAIN_NOW || profile == ACCU_IPL3_CACHE_DRAIN_WAIT;
}

static inline unsigned accu_ipl3_budget_delay(uint32_t profile)
{
    return (profile == ACCU_IPL3_BUDGET_WAIT || profile == ACCU_IPL3_PRECLEAR_WAIT
#ifndef ACCU64_BOOT_LEGACY_BUDGET_PROFILES
            || profile == ACCU_IPL3_CACHE_DRAIN_WAIT
#endif
            ) ? ACCU_IPL3_BUDGET_DELAY : 0;
}

static inline int accu_ipl3_auto_boundary_profile(uint32_t profile)
{
    return profile >= ACCU_IPL3_AUTO_UNTAPPED && profile <= ACCU_IPL3_AUTO_CONSUMED;
}

static inline int accu_ipl3_auto_profile(uint32_t profile)
{
    return profile >= ACCU_IPL3_AUTO_EARLY && profile <= ACCU_IPL3_AUTO_CONSUMED;
}

static inline __attribute__((always_inline)) int accu_ipl3_calibration_profile(uint32_t profile)
{
    return accu_ipl3_divider_profile(profile) || accu_ipl3_auto_profile(profile) || accu_ipl3_budget_profile(profile);
}

struct accu_ipl3_divider_marker {
    uint32_t before, old, open[2], value, close[2], after, confirm;
};

struct accu_ipl3_divider_trial {
    uint32_t before, after, counts;
};

struct accu_ipl3_divider {
    uint32_t magic, profile, count, flags;
    uint32_t first, wait, calibration_enter, calibration_exit;
    uint32_t compare_first[4], compare[4], reset[4];
    struct accu_ipl3_divider_trial chip[4];
    uint32_t vi[3], sp[3], ri_select, dpc_before;
    uint32_t enable, enable_store, readback[3];
    uint32_t install_before, install_after, pi[2], code, dpc_after;
    uint32_t anchor[3], marker_end, clear_entry, clear_offer_end, clear_drained;
    struct accu_ipl3_divider_marker markers[ACCU_IPL3_DIVIDER_ROWS];
};

_Static_assert(sizeof(struct accu_ipl3_divider_marker) == ACCU_IPL3_DIVIDER_STRIDE &&
               sizeof(struct accu_ipl3_divider) <= 0x980 &&
               ACCU_IPL3_DIVIDER_IMEM + sizeof(struct accu_ipl3_divider) <= ACCU_IPL3_DIVIDER_CURRENT_IMEM,
               "Divider ledger must fit before the TLB report and the current-path staging");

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

struct accu_ipl3_auto_cut {
    uint32_t entry, issue, spin_begin, spin_end, readback;
};

struct accu_ipl3_auto_stage_slot {
    struct accu_ipl3_auto_cut interior, restore;
    uint32_t chip_id, manufacturer, device_type;
    uint32_t launch, next, stop_read, stop_decision, restored;
    uint32_t readback[ACCU_IPL3_AUTO_CODES];
};

struct accu_ipl3_auto_header {
    uint32_t magic, profile, interior_code, code, pre_reset, reset, enable;
};

struct accu_ipl3_auto_stage {
    struct accu_ipl3_auto_header header;
    struct accu_ipl3_auto_stage_slot slot[ACCU_IPL3_CURRENT_SLOTS];
};

struct accu_ipl3_auto_slot {
    struct accu_ipl3_auto_cut interior, restore;
    uint32_t chip_id, manufacturer, device_type;
    uint32_t launch, next, stop_read, stop_decision, restored;
    uint8_t readback[ACCU_IPL3_AUTO_CODES];
};

struct accu_ipl3_auto {
    struct accu_ipl3_auto_header header;
    struct accu_ipl3_auto_slot slot[ACCU_IPL3_CURRENT_SLOTS];
};

enum {
    ACCU_IPL3_BUDGET_MAGIC = 0x42415031, /* BAP1 */
    ACCU_IPL3_BUDGET_SP_MAX = 12,
    ACCU_IPL3_BUDGET_PI_MAX = 8,
    ACCU_IPL3_PRECLEAR_MAGIC = 0x42504331, /* BPC1 */
    ACCU_IPL3_PRECLEAR_ROWS = ACCU_IPL3_PRECLEAR_GROUPS * ACCU_IPL3_DIVIDER_MARKS,
};

struct accu_ipl3_budget_dma {
    uint32_t dram, device, bytes, before, after, decoded, drained;
};

/* Lives in the cold snapshot reservation on the budget selectors.
   Those selectors use the space for timing rather than page/TLB capture. */
struct accu_ipl3_budget {
    uint32_t magic, profile, flags, sp_count, pi_count;
    uint32_t vi_before[4], vi_enable[4], vi_landing[4];
    uint32_t clear_init, stage2_drained, stage3_enter, stage3_drained;
    uint32_t landing, observed_end, handoff;
    uint32_t wait[4];
    uint32_t transport[3];
    uint32_t compare_after_reset[4];
    struct accu_ipl3_budget_dma sp[ACCU_IPL3_BUDGET_SP_MAX], pi[ACCU_IPL3_BUDGET_PI_MAX];
    struct accu_ipl3_budget_dma stage2, phdr, cleanup[2];
    struct accu_ipl3_auto auto_path;
    uint16_t manual[ACCU_IPL3_CURRENT_SLOTS][ACCU_IPL3_AUTO_CODES];
};

struct accu_ipl3_preclear {
    uint32_t magic, count, span, enter, exit;
    uint32_t ri[3], compare[3], vi[2][6];
    uint32_t wait_landing[2], anchor[3], marker_end;
    struct accu_ipl3_divider_marker markers[ACCU_IPL3_PRECLEAR_ROWS];
};

enum { ACCU_IPL3_CACHE_DRAIN_MAGIC = 0x42434331 }; /* BCC1 */

struct accu_ipl3_cache_drain {
    uint32_t magic;
    uint32_t d_clear, i_clear, stage2_wait, stage2_status;
    uint32_t segment, output, output_bytes, cache_done, segment_wait, segment_status;
};

struct accu_ipl3_prepare {
    uint32_t selector, entry, header_words, image_words;
    uint32_t stamp[4];
};

static inline uint32_t accu_ipl3_read_compare(void)
{
    uint32_t value;
    asm volatile ("mfc0 %0,$11" : "=r"(value) : : "memory");
    return value;
}

_Static_assert(ACCU_IPL3_BUDGET_ADDRESS + sizeof(struct accu_ipl3_budget) <= ACCU_IPL3_CACHE_DRAIN_ADDRESS &&
               ACCU_IPL3_CACHE_DRAIN_ADDRESS + sizeof(struct accu_ipl3_cache_drain) <= ACCU_IPL3_PREPARE_ADDRESS &&
               ACCU_IPL3_PREPARE_ADDRESS + sizeof(struct accu_ipl3_prepare) <= ACCU_IPL3_PRECLEAR_ADDRESS &&
               ACCU_IPL3_BUDGET_VI_IMEM + 8 * sizeof(uint32_t) <= ACCU_IPL3_PREPARE_IMEM &&
               ACCU_IPL3_PREPARE_IMEM + sizeof(struct accu_ipl3_prepare) <= 0xa4002000u &&
               __builtin_offsetof(struct accu_ipl3_prepare, stamp) == ACCU_IPL3_PREPARE_STAMPS &&
               ACCU_IPL3_PRECLEAR_ADDRESS + sizeof(struct accu_ipl3_preclear) <= ACCU_IPL3_BUDGET_CODE + 0x20000000u &&
               sizeof(struct accu_ipl3_preclear) <= ACCU_IPL3_DIVIDER_CURRENT_IMEM - ACCU_IPL3_DIVIDER_IMEM &&
               ACCU_IPL3_BUDGET_MANUAL_IMEM + sizeof(((struct accu_ipl3_budget *)0)->manual) ==
                   ACCU_IPL3_BUDGET_SAMPLES_IMEM,
               "Both boot ledgers fit before the copied code and below the surviving IMEM state");

struct accu_ipl3_auto_boundary_sample {
    uint32_t tap, first, second;
};

struct accu_ipl3_auto_boundary {
    uint32_t magic, profile, tap_pc, wait_pc, read_pc;
    uint32_t sp_status, sp_full, sp_busy, ri_before;
    struct accu_ipl3_auto_boundary_sample sample[ACCU_IPL3_CURRENT_SLOTS];
};

_Static_assert(ACCU_IPL3_AUTO_IMEM + sizeof(struct accu_ipl3_auto_stage) <= ACCU_IPL3_AUTO_BOUNDARY_IMEM &&
               ACCU_IPL3_AUTO_BOUNDARY_IMEM + sizeof(struct accu_ipl3_auto_boundary) <= ACCU_IPL3_AUTO_CODE &&
               sizeof(struct accu_ipl3_auto) == 572 && sizeof(struct accu_ipl3_auto_boundary) == 84,
               "Automatic calibration staging fits before the copied IMEM code");

enum {
    ACCU_IPL3_DIVIDER_CURRENT_MAGIC = 0x42435431, /* BCT1 */
    ACCU_IPL3_AUTO_TAIL_FIRST = 29,
    ACCU_IPL3_AUTO_TAIL_COUNT = 64 - ACCU_IPL3_AUTO_TAIL_FIRST,
};

/* IMEM takes word stores. Keep the actual six-bit return used by the
   algorithm, in program order, and pack it only after the last marker. */
struct accu_ipl3_divider_current_trial {
    uint32_t automatic_begin;
    uint32_t readback[ACCU_IPL3_AUTO_TAIL_COUNT];
};

struct accu_ipl3_divider_current {
    uint32_t magic, profile;
    uint32_t automatic_begin[ACCU_IPL3_CURRENT_SLOTS];
    uint8_t readback[ACCU_IPL3_CURRENT_SLOTS][ACCU_IPL3_AUTO_TAIL_COUNT];
};

_Static_assert(ACCU_IPL3_DIVIDER_CURRENT_IMEM +
               ACCU_IPL3_CURRENT_SLOTS * sizeof(struct accu_ipl3_divider_current_trial) <=
               ACCU_IPL3_DIVIDER_RESET && sizeof(struct accu_ipl3_divider_current) == 164,
               "Current-path IMEM staging and packed console record");

enum {
    ACCU_IPL3_MANUAL_FIRST = 11,
    ACCU_IPL3_MANUAL_BLOCKS = 3,
    ACCU_IPL3_MANUAL_SAMPLES = 10,
    ACCU_IPL3_MANUAL_CODES = 64,
    ACCU_IPL3_MANUAL_ZERO = 0,
    ACCU_IPL3_MANUAL_NONZERO = 1,
    ACCU_IPL3_MANUAL_TERMINAL = 2,
};

struct accu_ipl3_manual_cut {
    uint32_t before_mode, before_block, after_block;
};

struct accu_ipl3_manual_work {
    struct accu_ipl3_manual_cut cut;
    float hits; /* Exact count before the original normalization. */
};

struct accu_ipl3_manual_workspace {
    struct accu_ipl3_manual_work code[ACCU_IPL3_MANUAL_CODES];
    uint32_t discard[ACCU_IPL3_MANUAL_SAMPLES];
};

struct accu_ipl3_manual_staging {
    uint32_t bytes[ACCU_IPL3_MANUAL_BLOCKS][ACCU_IPL3_MANUAL_SAMPLES];
    struct accu_ipl3_manual_cut cut[ACCU_IPL3_MANUAL_BLOCKS];
    uint32_t hits[ACCU_IPL3_MANUAL_BLOCKS], first_zero, first_nonzero;
};

struct accu_ipl3_manual_slot {
    struct accu_ipl3_manual_cut cut[ACCU_IPL3_MANUAL_BLOCKS];
    uint8_t bytes[ACCU_IPL3_MANUAL_BLOCKS][ACCU_IPL3_MANUAL_SAMPLES];
    uint8_t hits[ACCU_IPL3_MANUAL_BLOCKS], first_zero, first_nonzero, present;
};

struct accu_ipl3_divider_manual {
    struct accu_ipl3_manual_slot slot[ACCU_IPL3_CURRENT_SLOTS];
};

_Static_assert(sizeof(struct accu_ipl3_manual_workspace) <=
               sizeof(((struct accu_ipl3_divider *)0)->markers),
               "Manual calibration scratch is released before divider markers");
_Static_assert(ACCU_IPL3_DIVIDER_MANUAL_IMEM +
               ACCU_IPL3_CURRENT_SLOTS * sizeof(struct accu_ipl3_manual_staging) <= 0xa4002000u &&
               sizeof(struct accu_ipl3_divider_manual) == 288,
               "Manual stage capture fits in halted IMEM and the saved packet");

_Static_assert(ACCU_IPL3_COUNT_ADDRESS + sizeof(struct accu_ipl3_count) == ACCU_IPL3_MODE_ADDRESS,
               "IPL3 Count record must end before MODE ledger");
_Static_assert((ACCU_IPL3_MODE_ADDRESS & 0xfff) + sizeof(struct accu_ipl3_mode) == ACCU_IPL3_CLEAR_FROM,
               "IPL3 clear must preserve both records");
#endif
#endif
