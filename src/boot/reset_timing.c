#include "accu64.h"
#include "boot_ipl3.h"
#include "flashcart.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "reset_timing_layout.h"
#include "reset_retrap_layout.h"
#include "reset_timing_train.h"
#include "reset_vector_layout.h"
#include "reset_divider_layout.h"
#include "reset_warm_dma_layout.h"
#include "scope_mailbox.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <stdio.h>
#include <string.h>
#include <usb.h>

enum {
    RIT_ID = 4057, RIT_MAGIC = 0x52495431, /* RIT1 */
    RIT_PACKET_VERSION = 2,
    RIT_COOKIE = 0x524954a5, RIT_TAIL = 0xa52d78a5,
    RIT_RESET = 1, RIT_SDK_PRENMI, RIT_APPLICATION_WATCH, RIT_RESET_WATCH,
    RIT_PROGRESS_DPC = RIT_MULT_PROFILE + 1,
    RIT_PROGRESS_HEAD, RIT_PROGRESS_TAIL, RIT_PROGRESS_MIDDLE, RIT_PROGRESS_STORE,
    RIT_TRAMPOLINE_HEAD, RIT_TRAMPOLINE_TAIL, RIT_TRAMPOLINE_MIDDLE, RIT_TRAMPOLINE_ENTRY,
    RIT_PROGRESS_SI = RIT_SI_ACTIVE_PROFILE, RIT_PROGRESS_SI_SHAM,
    RIT_REPLY_SHAM = 0x12, RIT_REPLY_STORE, RIT_REPLY_READ_0, RIT_REPLY_READ_4K,
    RIT_REPLY_READ_9K, RIT_REPLY_READ_16K, RIT_REPLY_STORE_16K,
    RIT_REPLY_MATCHED_STORE, RIT_REPLY_MATCHED_READ, RIT_REPLY_NEXT_WRITE,
    RIT_REPLY_HOT_FIRST, RIT_REPLY_HOT_LAST = RIT_REPLY_HOT_FIRST + 24,
    RIT_REPLY_SI_RELAY,
    RIT_REPLY_HOT_STEP = 64,
    RIT_PHASE_ANCHORED = 0x40, RIT_PHASE_UNANCHORED = 0x60,
    RIT_PHASE_TURNAROUND = 0x80, RIT_PHASE_TURNAROUND_CONTROL = 0x4c,
    RIT_ENTRY_FIRST = 0x90, RIT_ENTRY_STORE, RIT_ENTRY_BUSY, RIT_ENTRY_DPC,
    RIT_PAIR_UNINTERRUPTED = 0x94, RIT_PAIR_HOT, RIT_PAIR_DWELL, RIT_PAIR_TAIL,
    RIT_CADENCE_TIGHT = 0x98, RIT_CADENCE_SHAM, RIT_CADENCE_EDGE, RIT_CADENCE_DELAY,
    RIT_CADENCE_LONG, RIT_CADENCE_LONG_SHAM,
    RIT_SPLIT_HEAD, RIT_SPLIT_MIDDLE, RIT_SPLIT_TAIL, RIT_SPLIT_SP_TAIL,
    RIT_BANK_HEAD_NEAR, RIT_BANK_HEAD_FAR, RIT_BANK_TAIL_NEAR, RIT_BANK_TAIL_FAR,
    RIT_BANK_TRAIN_NEAR, RIT_BANK_TRAIN_FAR,
    RIT_TAIL_GRID_BASE, RIT_TAIL_GRID_HALF, RIT_TAIL_GRID_PERIOD, RIT_TAIL_GRID_CONTROL,
    RIT_BANK_MIDDLE_NEAR = 0xac, RIT_BANK_MIDDLE_FAR, RIT_BANK_TRAIN_HEAD,
    RIT_STORE_GRID_FIRST = 0xaf, RIT_STORE_GRID_LAST = 0xb6,
    RIT_STORE_GRID_SI_BASE, RIT_STORE_GRID_SI_HALF, RIT_STORE_GRID_SI_PERIOD,
    RIT_BANK_REISSUE_FIRST = 0xc0, RIT_BANK_REISSUE_EDGE = 0xc4, RIT_BANK_REISSUE_LAST = 0xc5,
    RIT_TIMER_ACTIVE = 0xc6, RIT_TIMER_SHAM,
    RIT_TIMER_ORIGIN_BASE, RIT_TIMER_ORIGIN_WORD, RIT_TIMER_ORIGIN_FAR, RIT_TIMER_ORIGIN_SHAM,
    RIT_TIMER_CARRY, RIT_TIMER_CARRY_LOW, RIT_TIMER_CARRY_HIGH, RIT_TIMER_CARRY_SHAM,
    RIT_BANK_REISSUE_AGE = 2472, RIT_BANK_REISSUE_STEP = 6,
    RIT_BANK_REISSUE_EDGE_AGE = 2534, RIT_BANK_REISSUE_EDGE_STEP = 8,
    RIT_CADENCE_EARLY_DWELL = 360, RIT_CADENCE_STANDBY_FLOOR = 28, RIT_CADENCE_SETTLED_FLOOR = 31,
    /* The hot handler adds about 24 Count after this deadline. Its
       shortest body is about 324 Count, making the added dwell ~1200. */
    RIT_PAIR_COMMAND_DEADLINE = 1500,
    RIT_TAIL_GRID_DEADLINE = 896, RIT_TAIL_GRID_STEP = 24,
    /* The a8 store body is 342 Count. Nonzero deadlines precede the
       existing exit stamp by about 24 Count. Retain the realized body. */
    RIT_STORE_GRID_EARLY = 318, RIT_STORE_GRID_STEP = 6,
    RIT_STORE_GRID_FIRST_STATUS_EPC = 0xa40015dcu,
    RIT_PHASE_STORE_BASE = 2460, RIT_PHASE_STORE_STEP = 12,
    RIT_PHASE_EARLY_READ_EPC = 0xa40015c8u,
    RIT_PHASE_ANCHOR_WRITE_EPC = 0xa40015d0u,
    RIT_PHASE_ANCHOR_WRITE_WATCH = 0x1fc007f1u,
    RIT_ARMED = 1,
    RIT_TIMEOUT = 0, RIT_PRESS_SEEN, RIT_WARM_ENTRY, RIT_WATCH_RETURN,
    RIT_BAD_SETUP = 1, RIT_BAD_COOKIE = 2, RIT_BAD_STAGE = 4, RIT_BAD_WATCH = 8,
    RIT_BAD_RESTORE = 16, RIT_BAD_ANCHOR = 32,
    RIT_BAD_COUNT = 64,
    RIT_CHECKPOINTS = 3, RIT_POLL_EPC = 4, RIT_COUNT_FORWARD = 8, RIT_COUNT_ZERO_ALIAS = 16,
    RIT_EXCEPTION_MODE = 0x0040001e, RIT_WATCH_CODE = 23 << 2,
    RIT_SP_STATUS_WATCH = 0x04040012u,
    RIT_SP_STATUS_WRITE_WATCH = 0x04040011u,
    RIT_SP_BUSY_WATCH = 0x0404001au,
    RIT_SP_STATUS_WRITE_EPC = 0xbfc00030u,
    RIT_SP_BUSY_EPC = 0xbfc00038u,
    RIT_DPC_STATUS_WATCH = 0x0410000au,
    RIT_TAIL_WATCH = 0x04000ffau,
    RIT_VECTOR_BYTES = 0x80,
    RIT_REPLY_TAIL_WATCH = 0x04000ffau, RIT_REPLY_TAIL_EPC = 0xa40011f8u,
    RIT_REPLY_WRITE_WATCH = 0x1fc007f9u, RIT_REPLY_WRITE_EPC = 0xa40015ecu,
    RIT_REPLY_READ_WATCH = 0x1fc007fau, RIT_REPLY_READ_EPC = 0xa4001600u,
    RIT_REPLY_NEXT_WRITE_EPC = 0xa400162cu,
    RIT_RELOCATION_WATCH = 0x04000001u, RIT_RELOCATION_EPC = 0xa4000048u,
};

struct rit_reply_visit {
    uint32_t epc, watchlo, hits, dwell;
};

static const struct rit_reply_visit reply_visits[] = {
    {RIT_REPLY_TAIL_EPC, RIT_REPLY_TAIL_WATCH, 1, UINT32_MAX},
    {RIT_REPLY_WRITE_EPC, RIT_REPLY_WRITE_WATCH, 2, 0},
    {RIT_REPLY_READ_EPC, RIT_REPLY_READ_WATCH, 3, 0},
    {RIT_REPLY_READ_EPC, RIT_REPLY_READ_WATCH, 3, 4000},
    {RIT_REPLY_READ_EPC, RIT_REPLY_READ_WATCH, 3, 9000},
    {RIT_REPLY_READ_EPC, RIT_REPLY_READ_WATCH, 3, 16000},
    {RIT_REPLY_WRITE_EPC, RIT_REPLY_WRITE_WATCH, 2, 16000},
    {RIT_REPLY_WRITE_EPC, RIT_REPLY_WRITE_WATCH, 2, UINT32_MAX},
    {RIT_REPLY_READ_EPC, RIT_REPLY_READ_WATCH, 3, 0},
    {RIT_REPLY_NEXT_WRITE_EPC, RIT_REPLY_WRITE_WATCH, 4, UINT32_MAX},
};

struct rit_reply_step {
    uint32_t epc, next_watchlo, dwell;
};

struct rit_reply_hit {
    uint32_t trap[4], leave;
};

static const uint16_t phase_read_targets[] = {896, 960, 992, 1024, 1056, 1088, 1152};
/* Deadlines precede the existing closing stamp. The untouched zero-deadline
 * handlers take about 324 Count, so these deadlines target the requested
 * increments after accounting for the fixed exit work. */
static const uint16_t phase_turnaround_targets[][2] = {
    {397, 0}, {541, 0}, {733, 0}, {1261, 0},
    {0, 349}, {0, 397}, {0, 493}, {0, 685},
    {445, 0}, {493, 0},
};
enum {
    RIT_PHASE_VISITS = 4 * sizeof phase_read_targets / sizeof phase_read_targets[0],
    RIT_TURNAROUND_VISITS = sizeof phase_turnaround_targets / sizeof phase_turnaround_targets[0],
};

struct rit_phase_program {
    uint32_t cursor, slot;
    struct rit_reply_step step[5];
};

struct rit_phase_record {
    struct rit_reply_hit hit[5];
    uint32_t hits, initial_watchlo, exit_ops;
};

_Static_assert(sizeof(struct rit_reply_hit) == RIT_PHASE_HIT_BYTES &&
               RIT_PHASE_SLOT == RIT_PHASE_PLAN + offsetof(struct rit_phase_program, slot),
               "RIT1 phase script layout");

struct rit_reply_program {
    uint32_t cursor;
    struct rit_reply_step step[4];
    uint32_t route, last_route, hot_wait;
};

struct rit_reply_record {
    struct rit_reply_hit earlier[2];
    uint32_t hits, wait_open, wait_close, final_watchlo, tail_watchlo;
    struct rit_reply_hit relay;
};

_Static_assert(sizeof(reply_visits) / sizeof(reply_visits[0]) == RIT_REPLY_HOT_FIRST - RIT_REPLY_SHAM &&
               sizeof(struct rit_reply_step) == RIT_REPLY_STEP_BYTES &&
               RIT_REPLY_ROUTE == RIT_REPLY_CURSOR + offsetof(struct rit_reply_program, route) &&
               RIT_REPLY_LAST_ROUTE == RIT_REPLY_CURSOR + offsetof(struct rit_reply_program, last_route) &&
               RIT_REPLY_HOT_WAIT == RIT_REPLY_CURSOR + offsetof(struct rit_reply_program, hot_wait),
               "RIT1 reply profiles and script");

struct rit_progress_cut {
    uint32_t watchlo, epc, bd;
};

/* NTSC IPL2 runs from its stock SP IMEM copy. VR4300 §6.4.17
   selects data loads with R=1 and stores with W=1, across 8 bytes.
   The copy store is in a non-linking branch's delay slot. */
static const struct rit_progress_cut progress_cuts[] = {
    {RIT_DPC_STATUS_WATCH, RIT_DPC_WATCH_EPC, 0},
    {0x04000042u, 0xa40011acu, 0}, /* First source load after the copy */
    {RIT_TAIL_WATCH, RIT_PROGRESS_TAIL_EPC, 0}, /* Read ahead into the final granule */
    {0x04000802u, RIT_PROGRESS_TAIL_EPC, 0}, /* Same read, interior granule */
    {0x04000ff9u, 0xa4001110u, 0x80000000u}, /* Initial copy, actual store at EPC + 4 */
    /* The stock loader's DMEM trampoline reads one cartridge word per
       trip from 0x10001040. All three cuts hit the loop's same LW. */
    {0x10001042u, 0xa4000000u, 0},
    {0x10001ffau, 0xa4000000u, 0},
    {0x10001822u, 0xa4000000u, 0},
    {RIT_RELOCATION_WATCH, RIT_RELOCATION_EPC, 0}, /* First store of the relocated copy loop */
    {RIT_TAIL_WATCH, RIT_SI_STATUS_EPC, 0}, /* First tail Watch rearms for SI_STATUS */
    {RIT_TAIL_WATCH, RIT_PROGRESS_TAIL_EPC, 0}, /* Same tail handler, disabled rearm */
};

_Static_assert(sizeof(progress_cuts) / sizeof(progress_cuts[0]) ==
               RIT_PROGRESS_SI_SHAM - RIT_PROGRESS_DPC + 1, "RIT1 progress profiles");

struct rit_checkpoint {
    uint32_t count, inverse;
};

struct rit_record {
    uint32_t cookie, nonce, inverse, version, profile;
    uint32_t begin, negative, positive, cause;
    struct rit_checkpoint checkpoint[2];
    uint32_t state, guard, watch_lo;
};

struct rit_call_record {
    uint32_t guard_low, product_high, product_low, guard_high;
    uint32_t input_a, input_b, open, close, target, returned;
};

struct rit_si_record {
    uint32_t tail[4];
    uint32_t tail_leave, si_watchlo, hits, tail_watchlo;
};

struct rit_live_count {
    uint32_t live, committed, error_epc;
};

struct rit_entry_latch {
    struct rit_live_count count;
    uint32_t leave, next_watch, hits;
    struct rit_reply_hit next;
    uint32_t tap, tail_watch;
};

struct rit_entry_observation {
    uint32_t sample_pc, update_pc, store_pc, update_end;
    uint32_t anchor, age_limit, aperture;
};

struct rit_entry_record {
    struct rit_entry_latch latch;
    struct rit_entry_observation observation;
};

struct rit_retrap_hit {
    uint32_t trap[4], error_epc, live, committed, rearm;
    uint32_t leave, backing, pad, phase[3], close_pc, unused;
};

struct rit_retrap_trace {
    uint32_t count, error, options, terminal_epc, terminal_watch, alias, unused[2];
    struct rit_retrap_hit hit[RRT_HITS];
};

struct rit_retrap_record {
    struct rit_entry_record first;
    struct rit_retrap_trace trace;
    uint32_t runway_end, eret_pc;
};

struct rit_split_record {
    struct rit_phase_record phase;
    struct rit_live_count count;
    struct rit_entry_observation observation;
};

struct rit_bank_edge {
    uint32_t lo, hi, value;
};

struct rit_bank_cut {
    uint32_t vi_control, h_sync, leap, v_sync;
    struct rit_bank_edge first, last;
};

struct rit_bank_meta {
    uint32_t ri_before, witness;
};

struct rit_bank_record {
    struct rit_split_record split;
    struct rit_bank_cut cut[2];
    struct rit_bank_meta meta[2];
    uint16_t lines[2];
};

struct rit_bank_train {
    uint32_t nonce, count, flags;
    struct {
        uint16_t close_step;
        uint8_t old_open_back, old_close_back, new_open_back, line_step;
        uint16_t value_half;
    } edge[RIT_BANK_EDGES];
};

struct rit_bank_train_record {
    struct rit_bank_record anchor;
    struct rit_bank_train train[2];
};

struct rit_cadence_latch {
    uint32_t tail[4], armed, start, tail_leave, stock_leave;
};

struct rit_cadence_trace {
    uint32_t close[RIT_CADENCE_READS][3], middle[3], release;
};

struct rit_cadence_record {
    struct rit_cadence_latch latch;
    struct rit_cadence_trace warm, settled;
    uint32_t settled_start, first_pc, middle_pc, read_stride, dwell, port;
};

struct rit_grid_witness {
    struct rit_phase_record phase;
    struct rit_reply_hit epoch;
};

struct rit_tail_grid_record {
    struct rit_grid_witness grid;
    uint32_t warm_start;
    struct rit_cadence_trace warm;
    uint32_t settled_start;
    struct rit_cadence_trace settled;
};

struct rit_timer_record {
    struct rit_grid_witness grid;
    uint32_t read_pc, port, settled_encoding;
    struct rit_timer_trace warm, settled;
};

struct rit_grid_saved {
    struct rit_reply_hit hit[5];
    uint32_t epoch_trap[4];
    uint32_t nonce;
    uint32_t leave;
};

_Static_assert(offsetof(struct rit_grid_saved, epoch_trap) == RIT_GRID_ENTRY - RIT_GRID_RETAIN &&
               offsetof(struct rit_grid_saved, nonce) == RIT_GRID_NONCE - RIT_GRID_RETAIN &&
               offsetof(struct rit_grid_saved, leave) == RIT_GRID_LEAVE - RIT_GRID_RETAIN &&
               RIT_GRID_IPL3_FIRST == ACCU_IPL3_COUNT_ADDRESS + offsetof(struct accu_ipl3_count, first) &&
               RIT_GRID_EPOCH_WATCH == ((ACCU_IPL3_MODE_ADDRESS & 0x1fffffffu) | 1u) &&
               RIT_GRID_LATE >= RIT_CADENCE_HOT + RIT_CADENCE_HOT_BYTES &&
               RIT_GRID_SAVE + 40 <= ACCU_SCRATCH_BASE + 0x20000000u + ACCU_semantic_trap_OFFSET &&
               RIT_GRID_LATE + RIT_GRID_LATE_BYTES <= RIT_GRID_SAVE - 0x20000000u,
               "RIT1 same-epoch serial witness layout");

struct rit_long_trace {
    uint32_t close[4][3], min_gap, max_gap, min_offer, max_offer, integrity, reads, release;
};

struct rit_long_record {
    struct rit_cadence_latch latch;
    struct rit_long_trace warm, settled;
    uint32_t settled_start, read_pc, port;
};

enum {
    RIT_ENTRY_NO_ANCHOR, RIT_ENTRY_CHECKPOINT, RIT_ENTRY_TRANSITION, RIT_ENTRY_REGISTER,
    RIT_ENTRY_SETTLE = 16, RIT_ENTRY_HOT_LIMIT = 7,
};

struct rvw_hit {
    uint32_t vector[3], issue[3], committed, error_epc;
    uint32_t before[2], after[2], returned, saved_tag[2], trap[3];
};

struct rvw_record {
    struct rvw_hit reset, local[2];
    uint32_t sample, clean_begin, clean_end, update, store, wait_return, local_access;
    uint32_t region, slots, reset_cycles[2], local_cycles[2][2];
};

struct rvd_cut {
    uint32_t open[3], close[3];
};

struct rvd_trace {
    uint32_t pre_si, pre_mi, post_si, post_mi, quiet_start, done;
    struct rvd_cut cut[RVD_READS];
};

struct rvd_record {
    struct rvw_record vector;
    struct rvd_trace train[2];
    uint32_t mask[2];
    uint32_t delay[3];
    uint32_t pre_delay[3], target[2];
};

struct rwd_pair {
    uint32_t before, si, between, mi, after;
};

struct rwd_trace {
    uint32_t gap, dram_old;
    struct rwd_pair pre;
    uint32_t offer[3], offer_after;
    struct rwd_pair first, last_pending, edge, last_partial, complete;
    uint32_t ack_si, ack_mi, dram_restored, guard_left, guard_right, done;
    struct rvd_cut ram;
    struct rwd_pair ready;
};

struct rwd_record {
    struct rvw_record vector;
    struct rwd_trace pre, early;
};

_Static_assert(sizeof(struct rwd_trace) == RWD_TRACE_BYTES &&
               offsetof(struct rwd_trace, pre) == RWD_PRE &&
               offsetof(struct rwd_trace, offer) == RWD_OFFER &&
               offsetof(struct rwd_trace, first) == RWD_FIRST_PAIR &&
               offsetof(struct rwd_trace, complete) == RWD_COMPLETE &&
               offsetof(struct rwd_trace, ram) == RWD_RAM_OPEN &&
               offsetof(struct rwd_trace, ready) == RWD_READY &&
               RVD_PRE + RWD_TRACE_BYTES <= RVD_EARLY &&
               RVD_EARLY + RWD_TRACE_BYTES <= RWD_BUFFER - 4 &&
               !(RWD_BUFFER & 63u) &&
               RWD_BUFFER + 68 <= RIT_BANK_TRAIN_ADDRESS + RIT_BANK_TRAIN_STRIDE &&
               RVD_CODE + RWD_CODE_BYTES <= RVD_SAVE - 0x20000000u,
               "Disjoint warm SI code, observation records and private destination");

_Static_assert(offsetof(struct rvd_trace, cut) == RVD_CUTS &&
               sizeof(struct rvd_cut) == RVD_CUT_BYTES &&
               RVD_PRE + sizeof(struct rvd_trace) <= RVD_EARLY &&
               sizeof(struct rvd_trace) == RVF_TAPS &&
               RVD_PRE + RVQ_ADDRESS + sizeof(uint32_t) <= RVD_EARLY &&
               RVD_EARLY + RVQ_ADDRESS + sizeof(uint32_t) <=
                   RIT_BANK_TRAIN_ADDRESS + RIT_BANK_TRAIN_STRIDE &&
               RVD_CODE + RVD_CODE_BYTES <= RVD_SAVE - 0x20000000u,
               "Disjoint copied divider witness and retained trains");

_Static_assert(sizeof(struct rvw_hit) == RVW_HIT_BYTES &&
               offsetof(struct rvw_hit, issue) == RVW_ISSUE_TAPS &&
               offsetof(struct rvw_hit, before) == RVW_BEFORE &&
               offsetof(struct rvw_hit, after) == RVW_AFTER &&
               offsetof(struct rvw_hit, saved_tag) == RVW_TAG_SAVE &&
               RVW_TRACE + RVW_HIT_BYTES <= RIT_RETAIN &&
               2 * RVW_HIT_BYTES <= RIT_BANK_TRAIN_STRIDE &&
               RVW_WAIT == ACCU_SCRATCH_BASE + ACCU_semantic_rsp_code_OFFSET &&
               RVW_WAIT_BYTES == ACCU_semantic_rsp_code_BYTES && RVW_WAIT + RVW_WAIT_BYTES <= RVW_HANDLER,
               "Fixed Reset wait, disjoint handler and retained vector witnesses");

struct rit_packet {
    uint32_t magic, version, profile, reset, stage, failed, flags;
    uint32_t sp, busy, vi, ri, cpu_status, error_epc, watch_lo, watch_hi;
    uint32_t poll_start, poll_end, period, budget;
    uint32_t ipl3_magic, ipl3_first, count_before, count_after, elf_count;
    uint32_t watch_start, watch_end, watch_site, watch_read, watch_vector, watch_restored;
    uint32_t trap[4];
    struct rit_record retained;
    union {
        struct rit_call_record call;
        struct rit_si_record si;
        struct rit_reply_record reply;
        struct rit_phase_record phase;
        struct rit_entry_record entry;
        struct rit_retrap_record retrap;
        struct rit_split_record split;
        struct rit_bank_record bank;
        struct rit_bank_train_record bank_train;
        struct rit_cadence_record cadence;
        struct rit_long_record long_cadence;
        struct rit_tail_grid_record tail_grid;
        struct rit_timer_record timer_train;
        struct rvw_record vector;
        struct rvd_record divider;
        struct rwd_record warm_dma;
    };
};

struct rit_early_record {
    uint32_t trap[4];
    uint32_t arm, config, disarmed, receipt;
    union {
        struct {
            union {
                struct rit_call_record call;
                struct rit_si_record si;
                struct rit_reply_hit reply_earlier[2];
            };
            uint32_t progress_watchlo, progress_leave;
            uint32_t reply_hits, reply_wait_open, reply_wait_close, reply_final_watchlo;
        };
        struct rit_entry_latch entry;
        struct rit_cadence_latch cadence;
    };
};

#define RIT_RECORD (*(volatile struct rit_record *)RIT_RETAIN)
#define RIT_EARLY (*(volatile struct rit_early_record *)RIT_EARLY_RECORD)
#define RIT_PACKET (*(struct rit_packet *)ACCU_SCRATCH(probe_packet))
#define RIT_REPLY_PROGRAM (*(volatile struct rit_reply_program *)RIT_REPLY_CURSOR)
#define RIT_RELAY_HIT (*(volatile struct rit_reply_hit *)RIT_REPLY_RELAY_HIT)
#define RIT_PHASE_PROGRAM (*(volatile struct rit_phase_program *)RIT_PHASE_PLAN)
#define RIT_PHASE_HITS ((volatile struct rit_reply_hit *)RIT_PHASE_RECORD)
#define RIT_GRID_SAVED (*(volatile struct rit_grid_saved *)RIT_GRID_RETAIN)
#define RIT_CADENCE_TRACE (*(volatile struct rit_cadence_trace *)RIT_CADENCE_RECORD)
#define RIT_LONG_TRACE (*(volatile struct rit_long_trace *)RIT_CADENCE_RECORD)
#define RIT_TIMER_TRACE (*(volatile struct rit_timer_trace *)RIT_TIMER_RECORD)
#define RIT_BANK_META_RECORD ((volatile struct rit_bank_meta *)RIT_BANK_META)
#define RIT_RETRAP_TRACE (*(volatile struct rit_retrap_trace *)RRT_TRACE)
#define RIT_BANK_PRE (*(volatile struct rit_bank_cut *)RIT_BANK_LAUNCH)
#define RIT_BANK_POST (*(volatile struct rit_bank_cut *)RIT_BANK_TERMINAL)

_Static_assert(sizeof(struct rit_record) == 64 && offsetof(struct rit_record, begin) == RIT_BEGIN &&
               offsetof(struct rit_record, checkpoint) == RIT_SAMPLE_A &&
               offsetof(struct rit_record, checkpoint[1]) == RIT_SAMPLE_B &&
               offsetof(struct rit_record, state) == RIT_STATE &&
               !((RIT_RETAIN + RIT_SAMPLE_A) & 15) &&
               offsetof(struct rit_packet, retained) == 136 && offsetof(struct rit_packet, call) == 200 &&
               offsetof(struct rit_packet, reply.relay) == 260 &&
               offsetof(struct rit_packet, phase.hits) == 300,
               "RIT1 low-memory handoff and export");
_Static_assert(offsetof(struct rit_packet, cadence) == 200 &&
               sizeof(struct rit_cadence_trace) == RIT_CADENCE_TRACE_BYTES &&
               offsetof(struct rit_cadence_trace, middle) == RIT_CADENCE_MIDDLE &&
               offsetof(struct rit_cadence_trace, release) == RIT_CADENCE_RELEASE &&
               offsetof(struct rit_early_record, cadence.tail) == RIT_CADENCE_TAIL &&
               offsetof(struct rit_early_record, cadence.armed) == RIT_CADENCE_ARMED &&
               offsetof(struct rit_early_record, cadence.start) == RIT_CADENCE_START &&
               offsetof(struct rit_early_record, cadence.tail_leave) == RIT_CADENCE_TAIL_LEAVE &&
               offsetof(struct rit_early_record, cadence.stock_leave) == RIT_CADENCE_STOCK_LEAVE &&
               RIT_CADENCE_RECORD + RIT_CADENCE_TRACE_BYTES <= 0xa0000300u &&
               RIT_PHASE_HOT + RIT_PHASE_HOT_BYTES <= RIT_CADENCE_HOT &&
               RIT_CADENCE_HOT + RIT_CADENCE_HOT_BYTES <= (RIT_CADENCE_SAVE - 0x20000000u) &&
               RIT_CADENCE_TAIL_RA + 8 <= ACCU_SCRATCH_BASE + 0x20000000u + ACCU_semantic_trap_OFFSET,
               "RIT1 cadence record, code and preserved registers");
_Static_assert(offsetof(struct rit_packet, long_cadence) == 200 &&
               sizeof(struct rit_long_trace) == RIT_CADENCE_LONG_BYTES &&
               offsetof(struct rit_long_trace, release) == RIT_CADENCE_LONG_RELEASE &&
               RIT_CADENCE_LONG_BYTES <= RIT_CADENCE_TRACE_BYTES &&
               RIT_CADENCE_SAVE + 28 * sizeof(uint64_t) == RIT_CADENCE_LONG_HI &&
               RIT_CADENCE_LONG_LO + 8 <= RIT_CADENCE_ACTIVE &&
               RIT_CADENCE_LONG_READS == 3 * RIT_CADENCE_LONG_BLOCK,
               "RIT1 long trace, register storage and retained checkpoints");
_Static_assert(sizeof(struct rit_timer_trace) == RIT_TIMER_TRACE_BYTES &&
               offsetof(struct rit_timer_trace, start) == RIT_TIMER_START &&
               offsetof(struct rit_timer_trace, release) == RIT_TIMER_RELEASE &&
               RIT_TIMER_RECORD >= RIT_GRID_RETAIN + sizeof(struct rit_grid_saved) &&
               RIT_TIMER_RECORD + RIT_TIMER_TRACE_BYTES <= RIT_GRID_RETAIN + RIT_BANK_TRAIN_STRIDE &&
               offsetof(struct rit_timer_record, warm) == 144 &&
               RIT_TIMER_IDLE_LOOPS(RIT_TIMER_CARRY_WORDS - RIT_TIMER_CARRY_STEP_WORDS) >= 0x10000 &&
               RIT_TIMER_IDLE_LOOPS(RIT_TIMER_CARRY_WORDS + RIT_TIMER_CARRY_STEP_WORDS) < 0x20000 &&
               (RIT_TIMER_CARRY_AGE & 0xffff) == 0 && (RIT_CADENCE_LONG_AGE & 0xffff) == 0,
               "RIT1 MODE-clear train layout");
_Static_assert(offsetof(struct rit_early_record, entry) == RIT_ENTRY_RECORD &&
               offsetof(struct rit_early_record, entry.count.live) == RIT_ENTRY_LIVE &&
               offsetof(struct rit_early_record, entry.count.committed) == RIT_ENTRY_COMMITTED &&
               offsetof(struct rit_early_record, entry.count.error_epc) == RIT_ENTRY_ERROR_EPC &&
               offsetof(struct rit_early_record, entry.next) == RIT_ENTRY_NEXT &&
               offsetof(struct rit_early_record, entry.next.leave) == RIT_ENTRY_NEXT_LEAVE &&
               offsetof(struct rit_early_record, entry.tail_watch) == RIT_ENTRY_TAIL_WATCH &&
               offsetof(struct rit_packet, entry) == 200 && sizeof(struct rit_entry_record) == 80,
               "RIT1 entry timing record");
_Static_assert(offsetof(struct rit_packet, split) == 200 &&
               offsetof(struct rit_split_record, count) == sizeof(struct rit_phase_record) &&
               sizeof(struct rit_split_record) == 152, "RIT1 same-boot split packet");
_Static_assert(offsetof(struct rit_packet, bank) == 200 &&
               sizeof(struct rit_bank_record) == 252 &&
               sizeof(struct rit_bank_cut) == RIT_BANK_CUT_BYTES &&
               offsetof(struct rit_bank_cut, first) == RIT_BANK_EDGE_FIRST &&
               offsetof(struct rit_bank_cut, last) == RIT_BANK_EDGE_LAST &&
               2 * sizeof(struct rit_bank_meta) == RIT_BANK_META_BYTES &&
               RIT_BANK_META_BYTES + sizeof(((struct rit_bank_record *)0)->lines) <= RIT_PHASE_HIT_BYTES &&
               RIT_BANK_LAUNCH + RIT_BANK_CUT_BYTES <= RIT_PHASE_RECORD + 5 * RIT_PHASE_HIT_BYTES &&
               RIT_BANK_TERMINAL + RIT_BANK_CUT_BYTES <= RIT_EARLY_RECORD + RIT_PROGRESS_WATCHLO &&
               RIT_BANK_HOT + RIT_BANK_HOT_BYTES <= RIT_CADENCE_HOT + RIT_CADENCE_HOT_BYTES,
               "RIT1 BANK anchor records share the unused split and cadence storage");
_Static_assert(RIT_BANK_TRAIN_ADDRESS == ACCU_IPL3_REFRESH_ADDRESS &&
               2 * RIT_BANK_TRAIN_STRIDE <= sizeof(struct accu_ipl3_refresh) &&
               sizeof(struct rit_bank_train) == RIT_BANK_TRAIN_HEADER + 8 * RIT_BANK_EDGES &&
               offsetof(struct rit_bank_train, edge) == RIT_BANK_TRAIN_HEADER &&
               sizeof(struct rit_bank_train) <= RIT_BANK_TRAIN_STRIDE &&
               offsetof(struct rit_packet, bank_train.train) == 452 &&
               sizeof(struct rit_packet) <= ACCU_probe_packet_BYTES,
               "RIT1 retained BANK train and exported packet layout");
_Static_assert(offsetof(struct rit_record, nonce) == RIT_NONCE &&
               offsetof(struct rit_early_record, arm) == RIT_EARLY_ARM &&
               offsetof(struct rit_early_record, config) == RIT_EARLY_CONFIG &&
               offsetof(struct rit_early_record, disarmed) == RIT_EARLY_DISARMED &&
               offsetof(struct rit_early_record, receipt) == RIT_EARLY_RECEIPT &&
               offsetof(struct rit_early_record, call.open) == RIT_CALL_OPEN &&
               offsetof(struct rit_early_record, call.returned) == RIT_CALL_RETURN &&
               offsetof(struct rit_early_record, si.tail) == RIT_SI_TAIL_TRAP &&
               offsetof(struct rit_early_record, si.tail_leave) == RIT_SI_TAIL_LEAVE &&
               offsetof(struct rit_early_record, si.si_watchlo) == RIT_SI_ARMED_WATCHLO &&
               offsetof(struct rit_early_record, si.hits) == RIT_SI_HITS &&
               offsetof(struct rit_early_record, progress_watchlo) == RIT_PROGRESS_WATCHLO &&
               offsetof(struct rit_early_record, progress_leave) == RIT_PROGRESS_LEAVE &&
               offsetof(struct rit_early_record, reply_earlier[0]) == RIT_REPLY_FIRST &&
               offsetof(struct rit_early_record, reply_earlier[1]) == RIT_REPLY_SECOND &&
               offsetof(struct rit_early_record, reply_hits) == RIT_REPLY_HITS &&
               offsetof(struct rit_early_record, reply_wait_open) == RIT_REPLY_WAIT_OPEN &&
               offsetof(struct rit_early_record, reply_wait_close) == RIT_REPLY_WAIT_CLOSE &&
               offsetof(struct rit_early_record, reply_final_watchlo) == RIT_REPLY_FINAL_WATCHLO &&
               RIT_EARLY_RECORD + sizeof(struct rit_early_record) <= 0xa0000400u &&
               RIT_REPLY_RELAY_HIT >= RIT_VECTOR + 0x20000000u + RIT_VECTOR_BYTES &&
               RIT_REPLY_RELAY_HIT + sizeof(struct rit_reply_hit) <= 0xa0000300u &&
               RIT_PHASE_RECORD >= RIT_VECTOR + 0x20000000u + RIT_VECTOR_BYTES &&
               RIT_PHASE_RECORD + sizeof(((struct rit_phase_record *)0)->hit) <= 0xa0000300u,
               "RIT1 early Watch record");
_Static_assert(RIT_WAIT_CODE == ACCU_SCRATCH_BASE + ACCU_semantic_code_OFFSET &&
               RIT_WATCH_LOAD >= RIT_WAIT_CODE + ACCU_semantic_code_BYTES &&
               RIT_WATCH_SAMPLE + 16 <= RIT_RESET_RUNNER &&
               RIT_RESET_SAVE + sizeof(struct rit_reply_program) <= RIT_REPLY_DISPATCH &&
               RIT_REPLY_HOT + RIT_REPLY_HOT_BYTES <= RIT_REPLY_RELAY - 0x20000000u &&
               RIT_REPLY_RELAY - 0x20000000u + RIT_REPLY_RELAY_BYTES <= RIT_PHASE_HOT &&
               RIT_PHASE_HOT + RIT_PHASE_HOT_BYTES <= ACCU_SCRATCH_BASE + ACCU_semantic_trap_OFFSET &&
               RIT_PHASE_PLAN + sizeof(struct rit_phase_program) <= RIT_REPLY_DISPATCH,
               "RIT1 copied application code and handler record fit in scratch");

_Static_assert(sizeof(struct rit_retrap_hit) == RRT_RECORD_BYTES &&
               offsetof(struct rit_retrap_trace, hit) == RRT_RECORDS &&
               offsetof(struct rit_retrap_hit, error_epc) == RRT_ERROR_EPC &&
               offsetof(struct rit_retrap_hit, leave) == RRT_LEAVE &&
               offsetof(struct rit_retrap_hit, phase) == RRT_PHASE &&
               offsetof(struct rit_retrap_hit, close_pc) == RRT_CLOSE_PC &&
               sizeof(struct rit_retrap_trace) <= RIT_BANK_TRAIN_STRIDE &&
               RRT_SAVE + 9 * sizeof(uint64_t) <= RRT_CLOSE_UNCACHED,
               "Retained retrap trace and isolated cached publication line");

extern const uint32_t rit_retrap_runner[], rit_retrap_runner_end[];
extern const uint32_t rit_retrap_runway_end[], rit_retrap_eret[];
extern const uint32_t rit_wait[], rit_wait_end[], rit_watch_vector[], rit_watch_load[];
extern const uint32_t rit_wait_sample[], rit_wait_update[], rit_wait_store[], rit_wait_update_end[];
extern const uint32_t rit_watch_epc[], rit_watch_load_end[], rit_watch_handler[], rit_watch_handler_end[];
extern const uint32_t rit_reset_vector[], rit_reset_vector_end[];
extern const uint32_t rit_reset_runner[], rit_reset_runner_end[];
extern const uint32_t rit_entry_vector[], rit_entry_vector_end[], rit_entry_runner[], rit_entry_runner_end[];
extern const uint32_t rit_progress_runner[], rit_progress_runner_end[];
extern const uint32_t rit_si_runner[], rit_si_runner_end[];
extern const uint32_t rit_reply_runner[], rit_reply_runner_end[];
extern const uint32_t rit_reply_vector[], rit_reply_vector_end[];
extern const uint32_t rit_reply_dispatch[], rit_reply_dispatch_end[];
extern const uint32_t rit_reply_hot[], rit_reply_hot_end[];
extern const uint32_t rit_reply_relay[], rit_reply_relay_end[];
extern const uint32_t rit_phase_vector[], rit_phase_vector_end[];
extern const uint32_t rit_phase_hot[], rit_phase_hot_end[];
extern const uint32_t rit_grid_vector[], rit_grid_vector_end[], rit_grid_late[], rit_grid_late_end[];
extern const uint32_t rit_grid_call[], rit_grid_timer_call[], rit_timer_body[], rit_timer_end[], rit_timer_read[];
extern const uint32_t rit_timer_fill_limit[], rit_timer_first_port[], rit_timer_origin_fill[], rit_timer_origin_entry[];
extern const uint32_t rit_timer_origin_count[], rit_timer_origin_word[], rit_timer_origin_far[], rit_timer_origin_end[];
extern const uint32_t rit_timer_carry_high[], rit_timer_carry_low[], rit_timer_release_age[], rit_timer_carry_release_age[];
extern const uint32_t rit_timer_divide[], rit_timer_settled_entry[], rit_timer_settled_fill[], rit_timer_settled_end[];
extern const uint32_t rit_split_hot[], rit_split_hot_end[];
extern const uint32_t rit_split_close[], rit_bank_hot[], rit_bank_hot_end[], rit_bank_jump[];
extern const uint32_t rit_bank_train_hot[], rit_bank_train_hot_end[];
extern const uint32_t rit_cadence_vector[], rit_cadence_vector_end[];
extern const uint32_t rit_cadence_hot[], rit_cadence_end[], rit_cadence_body[];
extern const uint32_t rit_cadence_first[], rit_cadence_second[], rit_cadence_middle[];
extern const uint32_t rit_cadence_call[], rit_cadence_long_call[], rit_cadence_long_end[];
extern const uint32_t rit_cadence_long_body[], rit_cadence_long_read[];
extern void rit_prenmi_callback(void);
extern volatile uint32_t accu_boot_entry_words[];

static const volatile uint32_t *const rit_sp = (void *)0xa4040010u;
static const volatile uint32_t *const rit_vi = (void *)0xa4400000u;
static const volatile uint32_t *const rit_ri = (void *)0xa4700010u;

static bool rit_call_profile(unsigned profile)
{
    return profile == RIT_EMPTY_PROFILE || profile == RIT_MULT_PROFILE;
}

static bool rit_entry_profile(unsigned profile)
{
    return profile >= RIT_ENTRY_FIRST && profile <= RIT_ENTRY_DPC;
}

static bool rit_retrap_profile(unsigned profile)
{
    return profile >= RRT_FIRST && profile <= RRT_LAST;
}

/* Rearm only for stock MMIO, preserving all interrupted instructions.
   The write and busy-read EPCs are fixed by the NTSC IPL1 opening. */
static const struct rit_progress_cut entry_cuts[] = {
    {0, 0, 0},
    {RIT_SP_STATUS_WRITE_WATCH, RIT_SP_STATUS_WRITE_EPC, 0},
    {RIT_SP_BUSY_WATCH, RIT_SP_BUSY_EPC, 0},
    {RIT_DPC_STATUS_WATCH, RIT_DPC_WATCH_EPC, 0},
};

static const struct rit_progress_cut *rit_progress(unsigned profile)
{
    if (profile < RIT_PROGRESS_DPC || profile > RIT_PROGRESS_SI_SHAM)
        return NULL;
    return &progress_cuts[profile - RIT_PROGRESS_DPC];
}

static bool rit_si_profile(unsigned profile)
{
    return profile == RIT_PROGRESS_SI || profile == RIT_PROGRESS_SI_SHAM;
}

static bool rit_reply_profile(unsigned profile)
{
    return profile >= RIT_REPLY_SHAM && profile <= RIT_REPLY_SI_RELAY;
}

static bool rit_turnaround_profile(unsigned profile)
{
    return profile >= RIT_PHASE_TURNAROUND && profile < RIT_PHASE_TURNAROUND + RIT_TURNAROUND_VISITS;
}

static bool rit_pair_profile(unsigned profile)
{
    return profile >= RIT_PAIR_UNINTERRUPTED && profile <= RIT_PAIR_TAIL;
}

static bool rit_bank_reissue_profile(unsigned profile)
{
    return profile >= RIT_BANK_REISSUE_FIRST && profile <= RIT_BANK_REISSUE_LAST;
}

static unsigned rit_bank_age(unsigned profile)
{
    if (rit_bank_reissue_profile(profile)) {
        if (profile < RIT_BANK_REISSUE_EDGE)
            return RIT_BANK_REISSUE_AGE + (profile - RIT_BANK_REISSUE_FIRST) * RIT_BANK_REISSUE_STEP;
        return RIT_BANK_REISSUE_EDGE_AGE + (profile - RIT_BANK_REISSUE_EDGE) * RIT_BANK_REISSUE_EDGE_STEP;
    }
    return profile & 1 ? RIT_BANK_FAR : RIT_BANK_NEAR;
}

static bool rit_bank_train_profile(unsigned profile)
{
    return (profile >= RIT_BANK_TRAIN_NEAR && profile <= RIT_BANK_TRAIN_FAR) ||
           (profile >= RIT_BANK_MIDDLE_NEAR && profile <= RIT_BANK_TRAIN_HEAD) || rit_bank_reissue_profile(profile);
}

static bool rit_bank_profile(unsigned profile)
{
    return (profile >= RIT_BANK_HEAD_NEAR && profile <= RIT_BANK_TAIL_FAR) || rit_bank_train_profile(profile);
}

static bool rit_timer_origin_profile(unsigned profile)
{
    return profile >= RIT_TIMER_ORIGIN_BASE && profile <= RIT_TIMER_CARRY_SHAM;
}

static bool rit_timer_carry_profile(unsigned profile)
{
    return profile >= RIT_TIMER_CARRY && profile <= RIT_TIMER_CARRY_SHAM;
}

static unsigned rit_timer_carry_index(unsigned profile)
{
    return profile == RIT_TIMER_CARRY_SHAM ? 0 : profile - RIT_TIMER_CARRY;
}

static bool rit_timer_profile(unsigned profile)
{
    return profile == RIT_TIMER_ACTIVE || profile == RIT_TIMER_SHAM || rit_timer_origin_profile(profile);
}

static bool rit_timer_sham(unsigned profile)
{
    return profile == RIT_TIMER_SHAM || profile == RIT_TIMER_ORIGIN_SHAM || profile == RIT_TIMER_CARRY_SHAM;
}

static unsigned rit_timer_idle(unsigned profile)
{
    if (rit_timer_carry_profile(profile)) {
        static const unsigned words[] = {RIT_TIMER_CARRY_WORDS, RIT_TIMER_CARRY_WORDS - RIT_TIMER_CARRY_STEP_WORDS,
                                         RIT_TIMER_CARRY_WORDS + RIT_TIMER_CARRY_STEP_WORDS};
        return words[rit_timer_carry_index(profile)] * RIT_CADENCE_PERIOD;
    }
    if (profile == RIT_TIMER_ORIGIN_WORD)
        return RIT_CADENCE_PERIOD;
    return profile == RIT_TIMER_ORIGIN_FAR ? RIT_TIMER_ORIGIN_FAR_WORDS * RIT_CADENCE_PERIOD : 0;
}

static bool rit_grid_relocation_profile(unsigned profile)
{
    return profile == RIT_TAIL_GRID_CONTROL || profile == RIT_TIMER_ACTIVE || profile == RIT_TIMER_SHAM;
}

static bool rit_tail_grid_profile(unsigned profile)
{
    return (profile >= RIT_TAIL_GRID_BASE && profile <= RIT_TAIL_GRID_CONTROL) ||
           (profile >= RIT_STORE_GRID_FIRST && profile <= RIT_STORE_GRID_SI_PERIOD) || rit_timer_profile(profile);
}

static bool rit_store_grid_status(unsigned profile)
{
    return profile >= RIT_STORE_GRID_SI_BASE && profile <= RIT_STORE_GRID_SI_PERIOD;
}

static unsigned rit_store_grid_deadline(unsigned profile)
{
    if (profile >= RIT_STORE_GRID_FIRST && profile <= RIT_STORE_GRID_LAST)
        return RIT_STORE_GRID_EARLY + (profile - RIT_STORE_GRID_FIRST + 1) * RIT_STORE_GRID_STEP;
    if (rit_store_grid_status(profile) && profile != RIT_STORE_GRID_SI_BASE)
        return RIT_STORE_GRID_EARLY + (profile - RIT_STORE_GRID_SI_BASE) * RIT_TAIL_GRID_STEP;
    return 0;
}

static bool rit_split_profile(unsigned profile)
{
    return (profile >= RIT_SPLIT_HEAD && profile <= RIT_SPLIT_SP_TAIL) || rit_bank_profile(profile);
}

static const struct rit_progress_cut *rit_split_cut(unsigned profile)
{
    /* Catch the same DPC load after its instruction fetch. The
       second Watch disarms before the original access reissues. */
    if (rit_bank_reissue_profile(profile))
        return rit_progress(RIT_PROGRESS_DPC);
    switch (profile) {
    case RIT_SPLIT_HEAD:
    case RIT_BANK_HEAD_NEAR:
    case RIT_BANK_HEAD_FAR:
    case RIT_BANK_TRAIN_HEAD:
        return rit_progress(RIT_PROGRESS_HEAD);
    case RIT_SPLIT_MIDDLE:
    case RIT_BANK_MIDDLE_NEAR:
    case RIT_BANK_MIDDLE_FAR:
        return rit_progress(RIT_PROGRESS_MIDDLE);
    default:
        return rit_progress(RIT_PROGRESS_TAIL);
    }
}

static unsigned rit_phase_start_slot(unsigned profile)
{
    return rit_split_profile(profile) && profile != RIT_SPLIT_SP_TAIL ? RIT_SPLIT_DPC_SLOT : 0;
}

static uint32_t rit_phase_initial_watch(unsigned profile)
{
    if (!rit_split_profile(profile))
        return RIT_REPLY_TAIL_WATCH;
    return profile == RIT_SPLIT_SP_TAIL ? RIT_SP_STATUS_WATCH : RIT_DPC_STATUS_WATCH;
}

static bool rit_cadence_profile(unsigned profile)
{
    return profile >= RIT_CADENCE_TIGHT && profile <= RIT_CADENCE_LONG_SHAM;
}

static bool rit_long_profile(unsigned profile)
{
    return profile == RIT_CADENCE_LONG || profile == RIT_CADENCE_LONG_SHAM;
}

static unsigned rit_cadence_dwell(unsigned profile)
{
    return profile < RIT_CADENCE_EDGE || rit_long_profile(profile) ? 0 :
           RIT_CADENCE_EARLY_DWELL + (profile - RIT_CADENCE_EDGE) * RIT_CADENCE_PERIOD;
}

static bool rit_prepare_cadence(unsigned profile)
{
    const bool long_train = rit_long_profile(profile);
    const uint32_t *const end = long_train ? rit_cadence_long_end : rit_cadence_end;
    const size_t bytes = 4 * (end - rit_cadence_hot);
    if (bytes > RIT_CADENCE_HOT_BYTES)
        return false;
    accu_install_code((void *)RIT_CADENCE_HOT, rit_cadence_hot, bytes);
    if (long_train)
        accu_install_code((void *)(RIT_CADENCE_HOT + 4 * (rit_cadence_call - rit_cadence_hot)),
                          rit_cadence_long_call, sizeof(uint32_t));
    *(volatile uint32_t *)RIT_CADENCE_ACTIVE = profile != RIT_CADENCE_SHAM && profile != RIT_CADENCE_LONG_SHAM;
    *(volatile uint32_t *)RIT_CADENCE_DWELL = rit_cadence_dwell(profile);
    return true;
}

static bool rit_prepare_timer(unsigned profile, bool settled)
{
    const bool origin = rit_timer_origin_profile(profile) && !settled;
    const bool settled_grid = rit_timer_origin_profile(profile) && settled && !rit_timer_sham(profile);
    const uint32_t *const end = origin ? rit_timer_origin_end : settled_grid ? rit_timer_settled_end : rit_timer_end;
    const size_t bytes = sizeof(uint32_t) * (end - rit_timer_body);
    if (bytes > RIT_CADENCE_HOT_BYTES)
        return false;
    accu_install_code((void *)RIT_CADENCE_HOT, rit_timer_body, bytes);
    if (origin) {
        uint32_t *const code = (void *)RIT_CADENCE_HOT;
        const unsigned idle = rit_timer_idle(profile);
        const bool carry = rit_timer_carry_profile(profile);
        const uint32_t *const loops = carry ? rit_timer_carry_low + rit_timer_carry_index(profile) :
                                      !idle ? rit_timer_origin_count :
                                      idle == RIT_CADENCE_PERIOD ? rit_timer_origin_word : rit_timer_origin_far;
        accu_install_code(code + (rit_timer_fill_limit - rit_timer_body), rit_timer_origin_fill, sizeof *code);
        accu_install_code(code + (rit_timer_first_port - rit_timer_body), rit_timer_origin_entry, sizeof *code);
        accu_install_code(code + (rit_timer_origin_count - rit_timer_body), loops, sizeof *code);
        if (carry) {
            accu_install_code(code + (rit_timer_first_port - rit_timer_body) + 1, rit_timer_carry_high, sizeof *code);
            accu_install_code(code + (rit_timer_release_age - rit_timer_body), rit_timer_carry_release_age, sizeof *code);
        }
    } else if (settled_grid) {
        uint32_t *const code = (void *)RIT_CADENCE_HOT;
        accu_install_code(code + (rit_timer_fill_limit - rit_timer_body), rit_timer_settled_fill, sizeof *code);
        accu_install_code(code + (rit_timer_divide - rit_timer_body), rit_timer_settled_entry, sizeof *code);
    }
    RIT_TIMER_TRACE = (struct rit_timer_trace){0};
    *(volatile uint32_t *)RIT_CADENCE_ACTIVE = !rit_timer_sham(profile);
    *(volatile uint32_t *)RIT_TIMER_SETTLED = settled;
    return true;
}

static bool rit_phase_profile(unsigned profile)
{
    return (profile >= RIT_PHASE_ANCHORED && profile < RIT_PHASE_ANCHORED + RIT_PHASE_VISITS) ||
           (profile >= RIT_PHASE_UNANCHORED && profile < RIT_PHASE_UNANCHORED + RIT_PHASE_VISITS) ||
           rit_turnaround_profile(profile) || rit_pair_profile(profile) || rit_split_profile(profile) ||
           rit_tail_grid_profile(profile);
}

static unsigned rit_phase_plan(unsigned profile, struct rit_phase_program *plan)
{
    *plan = (struct rit_phase_program){
        .cursor = RIT_PHASE_PLAN + offsetof(struct rit_phase_program, step),
        .slot = RIT_PHASE_RECORD + rit_phase_start_slot(profile) * RIT_PHASE_HIT_BYTES,
    };
    if (rit_tail_grid_profile(profile)) {
        /* Preserve the #4057/94 prefix and let the original command
           store and polls run. No extra PIF or SI transaction precedes IPL3. */
        if (rit_grid_relocation_profile(profile)) {
            plan->step[0] = (struct rit_reply_step){RIT_REPLY_TAIL_EPC, RIT_RELOCATION_WATCH, 0};
            plan->step[1] = (struct rit_reply_step){RIT_RELOCATION_EPC, RIT_GRID_EPOCH_WATCH, 0};
            return 2;
        }
        const bool status = rit_store_grid_status(profile);
        const unsigned read_dwell = RIT_TAIL_GRID_DEADLINE +
            (profile < RIT_TAIL_GRID_CONTROL ? (profile - RIT_TAIL_GRID_BASE) * RIT_TAIL_GRID_STEP : 0);
        unsigned count = 0;
        plan->step[count++] = (struct rit_reply_step){RIT_REPLY_TAIL_EPC, RIT_REPLY_READ_WATCH, 0};
        plan->step[count++] = (struct rit_reply_step){RIT_PHASE_EARLY_READ_EPC, RIT_PHASE_ANCHOR_WRITE_WATCH, 0};
        plan->step[count++] = (struct rit_reply_step){
            RIT_PHASE_ANCHOR_WRITE_EPC, status ? RIT_SI_STATUS_WATCH : RIT_REPLY_READ_WATCH,
            rit_store_grid_deadline(profile),
        };
        if (status) {
            /* Reissue the first stock poll under the next, unrelated
               Watch. Let the later reads and writes run untrapped. */
            plan->step[count++] = (struct rit_reply_step){RIT_STORE_GRID_FIRST_STATUS_EPC, RIT_GRID_EPOCH_WATCH, 0};
        } else {
            plan->step[count++] = (struct rit_reply_step){RIT_REPLY_READ_EPC, RIT_REPLY_WRITE_WATCH, read_dwell};
            plan->step[count++] = (struct rit_reply_step){RIT_REPLY_NEXT_WRITE_EPC, RIT_GRID_EPOCH_WATCH, 0};
        }
        return count;
    }
    if (rit_split_profile(profile)) {
        const struct rit_progress_cut *const cut = rit_split_cut(profile);
        unsigned count = 0;
        if (profile == RIT_SPLIT_SP_TAIL)
            plan->step[count++] = (struct rit_reply_step){RIT_SP_WATCH_EPC, RIT_DPC_STATUS_WATCH, 0};
        plan->step[count++] = (struct rit_reply_step){RIT_DPC_WATCH_EPC, cut->watchlo, 0};
        plan->step[count++] = (struct rit_reply_step){cut->epc, 0, 0};
        return count;
    }

    const bool turnaround = rit_turnaround_profile(profile);
    const bool pair = rit_pair_profile(profile);
    const bool anchored = pair ? profile != RIT_PAIR_TAIL : turnaround || profile < RIT_PHASE_UNANCHORED;
    const bool command = profile == RIT_PAIR_HOT || profile == RIT_PAIR_DWELL;
    const uint32_t next_watch = pair && !command ? RIT_RELOCATION_WATCH : RIT_REPLY_WRITE_WATCH;
    const unsigned setting = pair ? 0 : turnaround ? RIT_PHASE_TURNAROUND_CONTROL - RIT_PHASE_ANCHORED :
                             profile - (anchored ? RIT_PHASE_ANCHORED : RIT_PHASE_UNANCHORED);
    const uint16_t *const delays = turnaround ? phase_turnaround_targets[profile - RIT_PHASE_TURNAROUND] : NULL;
    unsigned count = 0;
    plan->step[count++] = (struct rit_reply_step){
        RIT_REPLY_TAIL_EPC, anchored ? RIT_REPLY_READ_WATCH : next_watch, 0,
    };
    /* The original early read reissues before the intervening write
       supplies an anchor. The two Watch types and granules differ at
       each transition, so no access traps on its own reissue. */
    if (anchored) {
        plan->step[count++] = (struct rit_reply_step){
            RIT_PHASE_EARLY_READ_EPC, RIT_PHASE_ANCHOR_WRITE_WATCH, delays ? delays[0] : 0,
        };
        plan->step[count++] = (struct rit_reply_step){
            RIT_PHASE_ANCHOR_WRITE_EPC, next_watch, delays ? delays[1] : 0,
        };
    }
    if (pair) {
        /* VR4300 UM §6.4.17. Rearm the physical store Watch directly
           for relocation. The measured path leaves the stock reply
           and all polls intact, including in the command visitors. */
        if (command)
            plan->step[count++] = (struct rit_reply_step){
                RIT_REPLY_WRITE_EPC, RIT_RELOCATION_WATCH,
                profile == RIT_PAIR_DWELL ? RIT_PAIR_COMMAND_DEADLINE : 0,
            };
        plan->step[count++] = (struct rit_reply_step){RIT_RELOCATION_EPC, 0, 0};
        return count;
    }
    plan->step[count++] = (struct rit_reply_step){
        RIT_REPLY_WRITE_EPC, RIT_REPLY_READ_WATCH, RIT_PHASE_STORE_BASE + (setting % 4) * RIT_PHASE_STORE_STEP,
    };
    plan->step[count++] = (struct rit_reply_step){RIT_REPLY_READ_EPC, 0, phase_read_targets[setting / 4]};
    return count;
}

static bool rit_reply_relay_profile(unsigned profile)
{
    return profile == RIT_REPLY_NEXT_WRITE || profile == RIT_REPLY_SI_RELAY;
}

static struct rit_reply_visit rit_reply(unsigned profile)
{
    if (profile < RIT_REPLY_HOT_FIRST)
        return reply_visits[profile - RIT_REPLY_SHAM];
    if (profile == RIT_REPLY_SI_RELAY)
        return (struct rit_reply_visit){RIT_REPLY_RELAY_EPC, RIT_SI_STATUS_WATCH, 3, UINT32_MAX};
    return (struct rit_reply_visit){
        RIT_REPLY_READ_EPC, RIT_REPLY_READ_WATCH, 3, (profile - RIT_REPLY_HOT_FIRST) * RIT_REPLY_HOT_STEP,
    };
}

static void rit_prepare_reply(unsigned profile)
{
    /* The script can only set the next debug watch. All actual PIF
       accesses and their original source registers remain in IPL2. */
    const struct rit_reply_visit visit = rit_reply(profile);
    const bool hot = profile >= RIT_REPLY_HOT_FIRST && profile <= RIT_REPLY_HOT_LAST;
    const bool relay = rit_reply_relay_profile(profile);
    RIT_REPLY_PROGRAM = (struct rit_reply_program){
        .cursor = RIT_REPLY_CURSOR + offsetof(struct rit_reply_program, step),
        .step = {
            {RIT_REPLY_TAIL_EPC, visit.hits > 1 ? RIT_REPLY_WRITE_WATCH : 0, UINT32_MAX},
            {RIT_REPLY_WRITE_EPC, relay ? RIT_SI_STATUS_WATCH : visit.hits == 3 ? visit.watchlo : 0,
                                 visit.hits > 2 ? UINT32_MAX : visit.dwell},
            {relay ? RIT_REPLY_RELAY_EPC : visit.epc,
             visit.hits == 4 ? RIT_REPLY_WRITE_WATCH : 0, visit.dwell},
            {visit.epc, 0, UINT32_MAX},
        },
        .route = RIT_REPLY_DISPATCH,
        .last_route = hot ? RIT_REPLY_HOT : relay ? RIT_REPLY_RELAY : RIT_REPLY_DISPATCH,
        .hot_wait = hot ? visit.dwell : 0,
    };
}

static uint32_t rit_watch_hi(void)
{
    uint32_t hi;
    __asm__ volatile("mfc0 %0,$19" : "=r"(hi));
    return hi;
}

static void rit_write_watch(uint32_t lo, uint32_t hi)
{
    __asm__ volatile("mtc0 $zero,$18; mtc0 %1,$19; mtc0 %0,$18; nop; nop; nop"
                     :: "r"(lo), "r"(hi) : "memory");
}

static void rit_application_watch(struct rit_packet *p)
{
    /* This regular exception rehearsal has the application's vector
       and a single authored, side-effect-free SP_STATUS read. */
    if ((p->cpu_status & RIT_EXCEPTION_MODE) || (p->watch_lo & 3u) ||
        p->busy || (p->sp & 13u) != 1) {
        p->failed |= RIT_BAD_SETUP;
        return;
    }
    const uintptr_t load_bytes = (rit_watch_load_end - rit_watch_load) * sizeof(uint32_t);
    const uintptr_t handler_bytes = (rit_watch_handler_end - rit_watch_handler) * sizeof(uint32_t);
    if (load_bytes > RIT_WATCH_HANDLER - RIT_WATCH_LOAD ||
        handler_bytes > RIT_WATCH_SAMPLE - 0x20000000u - RIT_WATCH_HANDLER) {
        p->failed |= RIT_BAD_SETUP;
        return;
    }
    volatile uint32_t *const trap = (void *)RIT_WATCH_SAMPLE;
    const volatile uint32_t *const backing = UncachedAddr((void *)RIT_VECTOR);
    uint32_t saved_vector[4], epc;
    __asm__ volatile("mfc0 %0,$14" : "=r"(epc));
    C0_WRITE_STATUS(p->cpu_status & ~0xff01u);
    for (unsigned i = 0; i < 4; ++i) {
        saved_vector[i] = backing[i];
        trap[i] = 0;
    }
    accu_install_code((void *)RIT_WATCH_LOAD, rit_watch_load, load_bytes);
    accu_install_code((void *)RIT_WATCH_HANDLER, rit_watch_handler, handler_bytes);
    accu_install_code((void *)RIT_VECTOR, rit_watch_vector, sizeof saved_vector);

    p->watch_vector = RIT_VECTOR;
    p->watch_site = RIT_WATCH_LOAD + (rit_watch_epc - rit_watch_load) * sizeof(uint32_t);
    p->watch_start = C0_COUNT();
    rit_write_watch(RIT_SP_STATUS_WATCH, 0);
    p->watch_read = ((uint32_t (*)(void))RIT_WATCH_LOAD)();
    const uint32_t disarmed = C0_WATCHLO();
    p->watch_end = C0_COUNT();

    rit_write_watch(0, 0);
    accu_install_code((void *)RIT_VECTOR, saved_vector, sizeof saved_vector);
    __asm__ volatile("mtc0 %0,$14; nop; nop; nop" :: "r"(epc) : "memory");
    rit_write_watch(p->watch_lo, p->watch_hi);
    p->watch_restored = C0_WATCHLO() == p->watch_lo && rit_watch_hi() == p->watch_hi;
    for (unsigned i = 0; i < 4; ++i) {
        p->watch_restored &= backing[i] == saved_vector[i];
        p->trap[i] = trap[i];
    }
    C0_WRITE_STATUS(p->cpu_status);

    if ((p->trap[1] & 0x8000007cu) != RIT_WATCH_CODE ||
        p->trap[2] != p->watch_site || (p->trap[3] & 0x00400006u) != 2 ||
        p->trap[0] - p->watch_start > p->watch_end - p->watch_start ||
        (disarmed & 3u) || p->watch_read != p->sp || *rit_sp != p->sp)
        p->failed |= RIT_BAD_WATCH;
    if (!p->watch_restored)
        p->failed |= RIT_BAD_RESTORE;
    p->stage = RIT_WATCH_RETURN;
}

#include "reset_vector.inc"

static bool rit_cookie(const struct rit_record *record)
{
    return record->cookie == RIT_COOKIE && record->version == 1 &&
           record->nonce && record->inverse == ~record->nonce &&
           record->guard == (RIT_TAIL ^ record->nonce) &&
           (record->profile == RIT_RESET || record->profile == RIT_SDK_PRENMI || rit_vector_profile(record->profile) ||
            (record->profile >= RIT_RESET_WATCH && record->profile <= RIT_PROGRESS_SI_SHAM) ||
            rit_reply_profile(record->profile) || rit_phase_profile(record->profile) ||
            rit_entry_profile(record->profile) || rit_retrap_profile(record->profile) ||
            rit_cadence_profile(record->profile));
}

static void rit_check_call(struct rit_packet *p)
{
    const struct rit_call_record *call = &p->call;
    const bool multiply = p->profile == RIT_MULT_PROFILE;
    const uint64_t product = (uint64_t)RIT_INPUT_A * RIT_INPUT_B;
    const uint32_t high = multiply ? product >> 32 : RIT_PRODUCT_SENTINEL;
    const uint32_t low = multiply ? (uint32_t)product : RIT_PRODUCT_SENTINEL;
    if (call->target != (multiply ? RIT_MULT_TARGET : RIT_EMPTY_TARGET) ||
        call->returned != RIT_CALL_RETURNED ||
        call->input_a != RIT_INPUT_A || call->input_b != RIT_INPUT_B ||
        call->product_high != high || call->product_low != low ||
        call->guard_low != RIT_PRODUCT_GUARD_LOW || call->guard_high != RIT_PRODUCT_GUARD_HIGH ||
        call->open - p->trap[0] >= call->close - p->trap[0] ||
        call->close - p->trap[0] >= p->ipl3_first - p->trap[0])
        p->failed |= RIT_BAD_WATCH;
}

static void rit_check_si(struct rit_packet *p)
{
    const struct rit_si_record *const si = &p->si;
    const bool active = p->profile == RIT_PROGRESS_SI;
    const uint32_t tail_body = si->tail_leave - si->tail[0];
    const uint32_t tail_to_ipl3 = p->ipl3_first - si->tail[0];
    if (si->tail_watchlo != RIT_TAIL_WATCH || si->hits != (active ? 2u : 1u) ||
        si->si_watchlo != (active ? RIT_SI_STATUS_WATCH : 0u) ||
        (si->tail[1] & 0x8000007cu) != RIT_WATCH_CODE || si->tail[2] != RIT_PROGRESS_TAIL_EPC ||
        (si->tail[3] & 0x00400006u) != 2 || !tail_body || tail_body >= tail_to_ipl3 ||
        (active ? p->trap[0] - si->tail[0] <= tail_body || p->trap[0] - si->tail[0] >= tail_to_ipl3 :
                  p->trap[0] != si->tail[0] || p->watch_end != si->tail_leave))
        p->failed |= RIT_BAD_WATCH;
}

static bool rit_reply_hit_ok(const struct rit_reply_hit *hit, uint32_t epc, uint32_t first_ipl3)
{
    const uint32_t body = hit->leave - hit->trap[0];
    return (hit->trap[1] & 0x8000007cu) == RIT_WATCH_CODE && hit->trap[2] == epc &&
           (hit->trap[3] & 0x00400006u) == 2 && body && body < first_ipl3 - hit->trap[0];
}

static bool rit_cadence_taps(const uint32_t tap[3])
{
    /* VR4300 UM §6.3.3. Three CPU clocks between MFC0 taps give
       1 then 2 Count, or 2 then 1 Count, depending on the half. */
    return tap[2] - tap[0] == 3 && tap[1] - tap[0] - 1 <= 1;
}

static unsigned rit_cadence_clocks(const uint32_t *begin, const uint32_t *end)
{
    return 2 * (end[0] - begin[0]) + (end[1] - end[0]) - (begin[1] - begin[0]);
}

static bool rit_cadence_trace_ok(const struct rit_cadence_trace *t, uint32_t start, unsigned dwell,
                                 unsigned floor, bool sham)
{
    const uint32_t age = t->release - start;
    if (age < RIT_CADENCE_MATCHED_AGE || age > RIT_CADENCE_MATCHED_AGE + 8 || !rit_cadence_taps(t->middle))
        return false;
    uint32_t previous = 0;
    for (unsigned i = 0; i < RIT_CADENCE_READS; ++i) {
        const uint32_t next = t->close[i][0] - start;
        if (!rit_cadence_taps(t->close[i]) || next <= previous || next >= age)
            return false;
        if (i) {
            const unsigned clocks = rit_cadence_clocks(t->close[i - 1], t->close[i]);
            const unsigned word = 2 * RIT_CADENCE_PERIOD;
            /* The dependent-use closes supply the PIF word grid.
               Extra eligible words may be blocked by the background. */
            if (sham ? clocks != (i == 4 ? 19u : 10u) :
                       clocks < floor * word || clocks % word)
                return false;
        }
        previous = next;
    }
    /* The fourth close supplies the physical phase for the programmed
       fifth opening. */
    const uint32_t middle = t->middle[0] - start;
    const uint32_t *const fourth = t->close[3];
    return middle >= fourth[0] - start && middle < t->close[4][0] - start &&
           rit_cadence_clocks(fourth, t->middle) == (dwell ? 2 * dwell : 9);
}

static bool rit_long_trace_ok(const struct rit_long_trace *t, uint32_t start, unsigned floor, bool sham)
{
    const uint32_t age = t->release - start;
    const unsigned word = 2 * RIT_CADENCE_PERIOD;
    /* Every offer tap is within one word of its predecessor, with
       another four CPU clocks to the LW. The prior warm phase sweep
       proved an offer at +360 Count could still make the 28-word close. */
    if (age < RIT_CADENCE_LONG_AGE || age > RIT_CADENCE_LONG_AGE + 8 ||
        t->integrity || t->reads != RIT_CADENCE_LONG_READS ||
        !t->min_offer || t->min_offer > t->max_offer || t->max_offer > RIT_CADENCE_PERIOD ||
        !t->min_gap || t->min_gap > t->max_gap || t->max_gap >= 2 * age ||
        (sham ? t->max_gap > 2 * t->max_offer + 16 : t->min_gap < floor * word))
        return false;
    uint32_t previous = 0;
    for (unsigned i = 0; i < 4; ++i) {
        const uint32_t next = t->close[i][0] - start;
        if (!rit_cadence_taps(t->close[i]) || next <= previous || next >= age)
            return false;
        if (i) {
            const unsigned gaps = i == 1 ? RIT_CADENCE_LONG_BLOCK - 1 : RIT_CADENCE_LONG_BLOCK;
            const unsigned clocks = rit_cadence_clocks(t->close[i - 1], t->close[i]);
            if (clocks < gaps * t->min_gap || clocks > gaps * t->max_gap || (!sham && clocks % word))
                return false;
        }
        previous = next;
    }
    return true;
}

static bool rit_cadence_watch_ok(struct rit_packet *p, const struct rit_early_record *early, uint32_t release)
{
    const struct rit_cadence_latch *const latch = &early->cadence;
    p->watch_site = RIT_CADENCE_STOCK_WATCH;
    p->watch_end = latch->stock_leave;
    const struct rit_reply_hit tail = {
        {latch->tail[0], latch->tail[1], latch->tail[2], latch->tail[3]}, latch->tail_leave,
    };
    const struct rit_reply_hit stock = {
        {p->trap[0], p->trap[1], p->trap[2], p->trap[3]}, latch->stock_leave,
    };
    return early->receipt == p->retained.inverse && p->watch_restored &&
           early->progress_watchlo == RIT_REPLY_TAIL_WATCH && latch->armed == RIT_CADENCE_STOCK_WATCH &&
           (p->flags & RIT_CHECKPOINTS) && (p->flags & RIT_POLL_EPC) &&
           rit_reply_hit_ok(&tail, RIT_PROGRESS_TAIL_EPC, p->ipl3_first) &&
           rit_reply_hit_ok(&stock, RIT_CADENCE_STOCK_EPC, p->ipl3_first) &&
           latch->start - tail.trap[0] < release - tail.trap[0] &&
           release - tail.trap[0] < tail.leave - tail.trap[0] &&
           tail.leave - tail.trap[0] < stock.trap[0] - tail.trap[0];
}

static bool rit_repeat_cadence(struct rit_packet *p, unsigned profile, const uint32_t *entry,
                               uint32_t *start, void *trace, size_t bytes)
{
    /* Run the identical installed body once the warm loader has
       completed. Stop VI and mask IE during the settled comparison. */
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    C0_WRITE_STATUS(p->cpu_status & ~0xff01u);
    const bool ready = accu_probe_quiet_ntsc_video() && !accu_refresh_devices_busy() &&
                       rit_prepare_cadence(profile);
    if (ready) {
        RIT_CADENCE_TRACE = (struct rit_cadence_trace){0};
        const uint32_t settled = C0_COUNT();
        while (C0_COUNT() - settled < 32768) {}
        const uintptr_t body = RIT_CADENCE_HOT + 4 * (entry - rit_cadence_hot);
        ((void (*)(void))body)();
        *start = RIT_EARLY.cadence.start;
        memcpy(trace, (const void *)RIT_CADENCE_RECORD, bytes);
    }
    RIT_CADENCE_TRACE = (struct rit_cadence_trace){0};
    C0_WRITE_STATUS(p->cpu_status);
    return ready;
}

static bool rit_grid_trace_ordered(const struct rit_cadence_trace *t, uint32_t start, uint32_t budget)
{
    uint32_t previous = 0;
    const uint32_t end = t->release - start;
    for (unsigned i = 0; i < RIT_CADENCE_READS; ++i) {
        const uint32_t age = t->close[i][0] - start;
        if (age <= previous || age >= end)
            return false;
        previous = age;
    }
    return end < budget;
}

static void rit_read_tail_grid(struct rit_packet *p, const struct rit_early_record *early)
{
    struct rit_tail_grid_record *const r = &p->tail_grid;
    const struct rit_reply_hit *const epoch = &r->grid.epoch;
    r->warm_start = early->cadence.start;
    r->warm = RIT_CADENCE_TRACE;
    const uint32_t entry = epoch->trap[0], epc = epoch->trap[2];
    if (epc < 0xa4000040u || epc >= 0xa4001000u ||
        !rit_reply_hit_ok(epoch, epc, p->count_before) ||
        entry - p->ipl3_first >= p->budget || p->count_before - p->ipl3_first >= p->budget ||
        r->warm_start - entry >= epoch->leave - entry ||
        r->warm.release - entry >= epoch->leave - entry ||
        !rit_grid_trace_ordered(&r->warm, r->warm_start, p->budget))
        p->failed |= RIT_BAD_ANCHOR;
    if (p->failed)
        return;
    if (!rit_repeat_cadence(p, RIT_CADENCE_TIGHT, rit_cadence_body, &r->settled_start,
                            &r->settled, sizeof r->settled))
        p->failed |= RIT_BAD_SETUP;
    else if (!rit_grid_trace_ordered(&r->settled, r->settled_start, p->budget))
        p->failed |= RIT_BAD_ANCHOR;
}

static void rit_read_timer(struct rit_packet *p)
{
    struct rit_timer_record *const r = &p->timer_train;
    const struct rit_reply_hit *const epoch = &r->grid.epoch;
    const uint32_t entry = epoch->trap[0], leave = epoch->leave;
    const bool sham = rit_timer_sham(p->profile);
    r->warm = RIT_TIMER_TRACE;
    r->read_pc = RIT_CADENCE_HOT + sizeof(uint32_t) * (rit_timer_read - rit_timer_body);
    r->port = RIT_CADENCE_PORT;
    if (!rit_reply_hit_ok(epoch, RIT_GRID_MODE_EPC, p->count_before) ||
        entry - p->ipl3_first >= p->count_before - p->ipl3_first ||
        p->count_before - p->ipl3_first >= p->budget ||
        !((r->warm.start - entry) < (r->warm.release - entry) &&
          (r->warm.release - entry) < (leave - entry)) ||
        !rit_timer_trace_ok(&r->warm, RIT_CADENCE_STANDBY_FLOOR, sham, false,
                            rit_timer_carry_profile(p->profile) ? RIT_TIMER_CARRY_AGE : RIT_CADENCE_LONG_AGE) ||
        (rit_timer_origin_profile(p->profile) && !rit_timer_origin_ok(&r->warm, rit_timer_idle(p->profile)))) {
        p->failed |= RIT_BAD_ANCHOR;
        return;
    }

    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    C0_WRITE_STATUS(p->cpu_status & ~0xff01u);
    if (!accu_probe_quiet_ntsc_video() || accu_refresh_devices_busy() ||
        !rit_prepare_timer(p->profile, true)) {
        p->failed |= RIT_BAD_SETUP;
    } else {
        const uint32_t settled = C0_COUNT();
        while (C0_COUNT() - settled < 32768) {}
        ((void (*)(void))RIT_CADENCE_HOT)();
        r->settled = RIT_TIMER_TRACE;
        const bool settled_grid = rit_timer_origin_profile(p->profile) && !sham;
        r->settled_encoding = settled_grid;
        if (!rit_timer_trace_ok(&r->settled, RIT_CADENCE_SETTLED_FLOOR, sham, settled_grid, RIT_CADENCE_LONG_AGE))
            p->failed |= RIT_BAD_ANCHOR;
    }
    C0_WRITE_STATUS(p->cpu_status);
}

static void rit_read_cadence(struct rit_packet *p, const struct rit_early_record *early)
{
    struct rit_cadence_record *const r = &p->cadence;
    r->latch = early->cadence;
    r->warm = RIT_CADENCE_TRACE;
    r->first_pc = RIT_CADENCE_HOT + 4 * (rit_cadence_first - rit_cadence_hot);
    r->middle_pc = RIT_CADENCE_HOT + 4 * (rit_cadence_middle - rit_cadence_hot);
    r->read_stride = 4 * (rit_cadence_second - rit_cadence_first);
    r->dwell = rit_cadence_dwell(p->profile);
    r->port = RIT_CADENCE_PORT;
    const bool sham = p->profile == RIT_CADENCE_SHAM;
    if (!rit_cadence_watch_ok(p, early, r->warm.release))
        p->failed |= RIT_BAD_WATCH;
    if (!rit_cadence_trace_ok(&r->warm, r->latch.start, r->dwell, RIT_CADENCE_STANDBY_FLOOR, sham))
        p->failed |= RIT_BAD_ANCHOR;
    if (p->failed)
        return;
    if (!rit_repeat_cadence(p, p->profile, rit_cadence_body, &r->settled_start, &r->settled, sizeof r->settled))
        p->failed |= RIT_BAD_SETUP;
    else if (!rit_cadence_trace_ok(&r->settled, r->settled_start, r->dwell, RIT_CADENCE_SETTLED_FLOOR, sham))
        p->failed |= RIT_BAD_ANCHOR;
}

static void rit_read_long(struct rit_packet *p, const struct rit_early_record *early)
{
    struct rit_long_record *const r = &p->long_cadence;
    r->latch = early->cadence;
    r->warm = RIT_LONG_TRACE;
    r->read_pc = RIT_CADENCE_HOT + 4 * (rit_cadence_long_read - rit_cadence_hot);
    r->port = RIT_CADENCE_PORT;
    const bool sham = p->profile == RIT_CADENCE_LONG_SHAM;
    if (!rit_cadence_watch_ok(p, early, r->warm.release))
        p->failed |= RIT_BAD_WATCH;
    if (p->failed)
        return;
    if (!rit_long_trace_ok(&r->warm, r->latch.start, RIT_CADENCE_STANDBY_FLOOR, sham))
        p->failed |= RIT_BAD_ANCHOR;
    if (!rit_repeat_cadence(p, p->profile, rit_cadence_long_body, &r->settled_start, &r->settled, sizeof r->settled))
        p->failed |= RIT_BAD_SETUP;
    else if (!rit_long_trace_ok(&r->settled, r->settled_start, RIT_CADENCE_SETTLED_FLOOR, sham))
        p->failed |= RIT_BAD_ANCHOR;
}

static void rit_read_phase(struct rit_packet *p, const struct rit_early_record *early)
{
    struct rit_phase_program plan;
    const unsigned count = rit_phase_plan(p->profile, &plan);
    const bool split = rit_split_profile(p->profile);
    const unsigned slot = rit_phase_start_slot(p->profile);
    const bool grid = rit_tail_grid_profile(p->profile);
    const bool grid_seen = grid && RIT_GRID_SAVED.nonce == p->retained.nonce;
    const bool timer = rit_timer_profile(p->profile);
    struct rit_grid_witness *const witness = timer ? &p->timer_train.grid : &p->tail_grid.grid;
    struct rit_phase_record *phase = split ? &p->split.phase : grid ? &witness->phase : &p->phase;
    phase->hits = early->reply_hits;
    phase->initial_watchlo = early->progress_watchlo;
    phase->exit_ops = RIT_PHASE_EXIT_OPS;
    for (unsigned i = 0; i < count; ++i) {
        phase->hit[i] = grid_seen ? RIT_GRID_SAVED.hit[i] : RIT_PHASE_HITS[slot + i];
        if (!grid_seen)
            RIT_PHASE_HITS[slot + i] = (struct rit_reply_hit){0};
    }
    if (grid_seen) {
        for (unsigned i = 0; i < 4; ++i)
            witness->epoch.trap[i] = RIT_GRID_SAVED.epoch_trap[i];
        witness->epoch.leave = RIT_GRID_SAVED.leave;
        RIT_GRID_SAVED.nonce = 0;
    }
    const struct rit_reply_hit *last = &phase->hit[count - 1];
    memcpy(p->trap, last->trap, sizeof p->trap);
    p->watch_site = split ? rit_split_cut(p->profile)->watchlo :
                    rit_pair_profile(p->profile) || rit_grid_relocation_profile(p->profile) ? RIT_RELOCATION_WATCH :
                    rit_store_grid_status(p->profile) ? RIT_SI_STATUS_WATCH :
                    grid ? RIT_REPLY_WRITE_WATCH : RIT_REPLY_READ_WATCH;
    p->watch_end = last->leave;
    if (early->receipt != p->retained.inverse || !p->watch_restored ||
        phase->hits != count || phase->initial_watchlo != rit_phase_initial_watch(p->profile) ||
        !(p->flags & RIT_CHECKPOINTS) || !(p->flags & RIT_POLL_EPC) || (grid && !grid_seen)) {
        p->failed |= RIT_BAD_WATCH;
        return;
    }
    for (unsigned i = 0; i < count; ++i) {
        const struct rit_reply_hit *hit = &phase->hit[i];
        const uint32_t body = hit->leave - hit->trap[0];
        const uint32_t next = i + 1 < count ? phase->hit[i + 1].trap[0] : p->ipl3_first;
        if (!rit_reply_hit_ok(hit, plan.step[i].epc, p->ipl3_first) ||
            body < plan.step[i].dwell || next - hit->trap[0] <= body ||
            next - hit->trap[0] > p->ipl3_first - hit->trap[0])
            p->failed |= RIT_BAD_WATCH;
    }
    if (timer && !p->failed)
        rit_read_timer(p);
    else if (grid && !p->failed)
        rit_read_tail_grid(p, early);
}

static void rit_read_reply(struct rit_packet *p, const struct rit_early_record *early,
                           const struct rit_reply_visit *visit)
{
    const struct rit_reply_hit last = {{early->trap[0], early->trap[1], early->trap[2], early->trap[3]},
                                      early->progress_leave};
    p->reply = (struct rit_reply_record){
        .earlier = {early->reply_earlier[0], early->reply_earlier[1]},
        .hits = early->reply_hits, .wait_open = early->reply_wait_open, .wait_close = early->reply_wait_close,
        .final_watchlo = early->reply_final_watchlo, .tail_watchlo = early->progress_watchlo,
    };
    if (rit_reply_relay_profile(p->profile)) {
        p->reply.relay = RIT_RELAY_HIT;
        RIT_RELAY_HIT = (struct rit_reply_hit){0};
        if (visit->hits == 3 && memcmp(&p->reply.relay, &last, sizeof last) != 0)
            p->failed |= RIT_BAD_WATCH;
    }
    p->watch_site = visit->watchlo;
    p->watch_end = last.leave;
    const struct rit_reply_record *const reply = &p->reply;
    if (early->receipt != p->retained.inverse || !p->watch_restored || reply->final_watchlo ||
        reply->tail_watchlo != RIT_REPLY_TAIL_WATCH || reply->hits != visit->hits ||
        !(p->flags & RIT_CHECKPOINTS) || !(p->flags & RIT_POLL_EPC) ||
        !rit_reply_hit_ok(&last, visit->epc, p->ipl3_first)) {
        p->failed |= RIT_BAD_WATCH;
        return;
    }
    const uint32_t epcs[] = {RIT_REPLY_TAIL_EPC, RIT_REPLY_WRITE_EPC, RIT_REPLY_RELAY_EPC};
    const struct rit_reply_hit *const hits[] = { &reply->earlier[0], &reply->earlier[1], &reply->relay };
    for (unsigned i = 0; i + 1 < visit->hits; ++i) {
        const struct rit_reply_hit *const hit = hits[i];
        const uint32_t next = i + 2 == visit->hits ? last.trap[0] : hits[i + 1]->trap[0];
        if (!rit_reply_hit_ok(hit, epcs[i], p->ipl3_first) ||
            next - hit->trap[0] <= hit->leave - hit->trap[0] ||
            next - hit->trap[0] >= p->ipl3_first - hit->trap[0])
            p->failed |= RIT_BAD_WATCH;
    }
    if (visit->dwell != UINT32_MAX) {
        const uint32_t body = last.leave - last.trap[0];
        if (reply->wait_open - last.trap[0] >= reply->wait_close - last.trap[0] ||
            reply->wait_close - last.trap[0] >= body ||
            reply->wait_close - reply->wait_open < visit->dwell)
            p->failed |= RIT_BAD_WATCH;
    }
}

static void rit_observe_entry(const struct rit_packet *p, const struct rit_live_count *count,
                              uint32_t first, struct rit_entry_observation *record)
{
    record->sample_pc = RIT_WAIT_CODE + 4 * (rit_wait_sample - rit_wait);
    record->update_pc = RIT_WAIT_CODE + 4 * (rit_wait_update - rit_wait);
    record->store_pc = RIT_WAIT_CODE + 4 * (rit_wait_store - rit_wait);
    record->update_end = RIT_WAIT_CODE + 4 * (rit_wait_update_end - rit_wait);
    if (!(p->flags & RIT_CHECKPOINTS))
        return;
    const uint32_t positive = p->retained.positive;
    uint32_t latest = positive;
    bool committed_retained = false;
    for (unsigned i = 0; i < 2; ++i) {
        const uint32_t stamp = p->retained.checkpoint[i].count;
        if (!(p->flags & (1u << i)))
            continue;
        if (stamp - positive > latest - positive)
            latest = stamp;
        committed_retained |= stamp == count->committed;
    }
    if (first - latest >= p->budget)
        return;
    record->aperture = RIT_ENTRY_CHECKPOINT;
    record->anchor = latest;
    record->age_limit = first - latest;
    if (!committed_retained || count->live - latest > first - latest ||
        count->live - count->committed >= p->budget)
        return;

    /* The short loop uses ten CPU instruction slots including the
       branch delay slot. Require the MFC0 hazard slots to be past and
       a completed checkpoint with no nearby uncached update. Allow two
       additional Count for retirement and the unobserved Count half.
       ErrorEPC is a restart site (§6.3.12), so all remaining slots use
       the conservative interval to the observation itself. */
    record->anchor = count->live;
    record->age_limit = first - count->live;
    record->aperture = RIT_ENTRY_TRANSITION;
    const uint32_t from_commit = count->live - count->committed;
    if (count->error_epc >= record->sample_pc + 12 && count->error_epc < record->update_pc &&
        !(count->error_epc & 3u) && from_commit >= RIT_ENTRY_SETTLE &&
        from_commit < RIT_PERIOD && record->age_limit >= RIT_ENTRY_HOT_LIMIT) {
        record->aperture = RIT_ENTRY_REGISTER;
        record->age_limit = RIT_ENTRY_HOT_LIMIT;
    }
}

static void rit_read_entry(struct rit_packet *p, const struct rit_early_record *early)
{
    const struct rit_progress_cut *const cut = &entry_cuts[p->profile - RIT_ENTRY_FIRST];
    struct rit_entry_record *const record = &p->entry;
    record->latch = early->entry;
    const struct rit_entry_latch *const latch = &record->latch;
    p->watch_end = latch->leave;

    const uint32_t first = p->trap[0];
    const uint32_t body = latch->leave - first;
    const uint32_t to_ipl3 = p->ipl3_first - first;
    const bool rearm = cut->watchlo != 0;
    if (!body || body >= to_ipl3 || to_ipl3 >= p->budget || latch->next_watch != cut->watchlo ||
        latch->hits != 1u + rearm || latch->count.error_epc != p->error_epc ||
        latch->tap != (rearm ? latch->next.trap[0] : first))
        p->failed |= RIT_BAD_WATCH;
    if (rearm && (latch->next.trap[2] != cut->epc ||
                  (latch->next.trap[1] & 0x8000007cu) != (cut->bd | RIT_WATCH_CODE) ||
                  (latch->next.trap[3] & 0x00400006u) != 2 || latch->tail_watch ||
                  latch->next.trap[0] - first <= body ||
                  latch->next.leave - first <= latch->next.trap[0] - first ||
                  latch->next.leave - first >= to_ipl3))
        p->failed |= RIT_BAD_WATCH;
    rit_observe_entry(p, &latch->count, first, &record->observation);
}

#include "reset_retrap.inc"

static void rit_read_split(struct rit_packet *p, const struct rit_early_record *early)
{
    rit_read_phase(p, early);
    if (p->profile == RIT_SPLIT_SP_TAIL) {
        struct rit_split_record *const r = &p->split;
        r->count = early->entry.count;
        if (r->count.error_epc != p->error_epc)
            p->failed |= RIT_BAD_WATCH;
        rit_observe_entry(p, &r->count, r->phase.hit[0].trap[0], &r->observation);
    }
    if (rit_bank_profile(p->profile)) {
        const bool full_train = rit_bank_train_profile(p->profile);
        struct rit_bank_record *const r = full_train ? &p->bank_train.anchor : &p->bank;
        r->cut[0] = RIT_BANK_PRE;
        r->cut[1] = RIT_BANK_POST;
        r->meta[0] = RIT_BANK_META_RECORD[0];
        r->meta[1] = RIT_BANK_META_RECORD[1];
        const volatile uint16_t *const lines = (const void *)RIT_BANK_ORDINALS;
        r->lines[0] = lines[0];
        r->lines[1] = lines[1];
        const unsigned age = rit_bank_age(p->profile);
        for (unsigned i = 0; i < 2; ++i) {
            const struct rit_reply_hit *const hit = &r->split.phase.hit[i];
            const struct rit_bank_cut *const c = &r->cut[i];
            const uint32_t begin = hit->trap[0], span = hit->leave - begin;
            const unsigned source = r->meta[i].witness & 3;
            if (full_train) {
                volatile struct rit_bank_train *const saved =
                    (void *)(RIT_BANK_TRAIN_ADDRESS + i * RIT_BANK_TRAIN_STRIDE);
                struct rit_bank_train *const train = &p->bank_train.train[i];
                train->nonce = saved->nonce;
                train->count = saved->count;
                train->flags = saved->flags;
                saved->nonce = 0;
                if (train->nonce != p->retained.nonce || train->count > RIT_BANK_EDGES) {
                    p->failed |= RIT_BAD_ANCHOR;
                } else {
                    for (unsigned j = 0; j < train->count; ++j)
                        train->edge[j] = saved->edge[j];
                    if (source && (train->count != RIT_BANK_EDGES ||
                                   train->flags & (source == 1 ? 3u : 1u)))
                        p->failed |= RIT_BAD_ANCHOR;
                }
            }
            if (i && span < RIT_BANK_DRAIN)
                p->failed |= RIT_BAD_ANCHOR;
            /* Keep a stopped port diagnostic. A reported train must
               lie strictly inside its Watch and follow its deadline. */
            if (!source)
                continue;
            const unsigned gap = r->meta[i].witness >> 16;
            if (source > 2 || !gap ||
                (r->lines[i] && (r->lines[i] < RIT_BANK_EDGES - 1 || r->lines[i] > 2 * (RIT_BANK_EDGES - 1))) ||
                c->first.lo - begin >= c->first.hi - begin ||
                c->first.hi - begin >= c->last.lo - begin ||
                c->last.lo - begin >= c->last.hi - begin ||
                c->last.hi - begin >= span || (!i && hit->leave - c->last.hi < age))
                p->failed |= RIT_BAD_ANCHOR;
        }
    }
}

static void rit_read_reset_watch(struct rit_packet *p)
{
    const struct rit_early_record early = RIT_EARLY;
    const bool call = rit_call_profile(p->profile);
    const struct rit_progress_cut *const progress = rit_progress(p->profile);
    const bool si_active = p->profile == RIT_PROGRESS_SI;
    const uint32_t expected_epc = progress ? progress->epc : call ? RIT_DPC_WATCH_EPC : RIT_SP_WATCH_EPC;
    const uint32_t expected_bd = progress ? progress->bd : 0;
    RIT_EARLY.receipt = 0;
    for (unsigned i = 0; i < 4; ++i)
        p->trap[i] = early.trap[i];
    p->watch_vector = RIT_VECTOR;
    p->watch_site = progress ? early.progress_watchlo : (call ? RIT_DPC_STATUS_WATCH : RIT_SP_STATUS_WATCH) & ~7u;
    if (si_active)
        p->watch_site = early.si.si_watchlo;
    p->watch_start = early.arm;
    p->watch_end = progress ? early.progress_leave : p->ipl3_first;
    p->watch_read = early.config;
    p->watch_restored = early.disarmed == 0 && (p->watch_lo & 3u) == 0;
    if (rit_cadence_profile(p->profile)) {
        if (rit_long_profile(p->profile))
            rit_read_long(p, &early);
        else
            rit_read_cadence(p, &early);
        return;
    }
    if (rit_phase_profile(p->profile)) {
        if (rit_split_profile(p->profile))
            rit_read_split(p, &early);
        else
            rit_read_phase(p, &early);
        return;
    }
    if (rit_reply_profile(p->profile)) {
        const struct rit_reply_visit reply = rit_reply(p->profile);
        rit_read_reply(p, &early, &reply);
        return;
    }

    /* A passing warm packet after ERET witnesses reissue with the
       original bootstrap EPC, before the stock IPL3 Count stamp. */
    if (early.receipt != p->retained.inverse || !p->watch_restored ||
        (p->trap[1] & 0x8000007cu) != (expected_bd | RIT_WATCH_CODE) ||
        p->trap[2] != expected_epc ||
        (p->trap[3] & 0x00400006u) != 2 || p->ipl3_magic != ACCU_IPL3_COUNT_MAGIC)
        p->failed |= RIT_BAD_WATCH;
    if (rit_vector_profile(p->profile)) {
        rvw_read_reset(p);
        if (rit_vector_divider(p->profile))
            rvd_read_reset(p);
        else if (rit_warm_dma(p->profile))
            rwd_read_reset(p);
        return;
    }
    if (progress && (early.progress_watchlo != progress->watchlo || !(p->flags & 3u) ||
        !(p->flags & 4u) || early.progress_leave == p->trap[0] ||
        early.progress_leave - p->trap[0] >= p->ipl3_first - p->trap[0]))
        p->failed |= RIT_BAD_WATCH;
    if (call) {
        p->call = early.call;
        rit_check_call(p);
    }
    if (rit_si_profile(p->profile)) {
        p->si = early.si;
        p->si.tail_watchlo = early.progress_watchlo;
        rit_check_si(p);
    }
    if (rit_retrap_profile(p->profile))
        rit_read_retrap(p, &early);
    else if (rit_entry_profile(p->profile))
        rit_read_entry(p, &early);
}

static void rit_consume(struct rit_packet *p)
{
    p->stage = RIT_WARM_ENTRY;
    if (!rit_cookie(&p->retained) || p->retained.profile != p->profile)
        p->failed |= RIT_BAD_COOKIE;
    const bool sdk = p->profile == RIT_SDK_PRENMI;
    if (p->reset != RESET_WARM || p->retained.state != (sdk ? RIT_PRENMI_SDK : RIT_PRENMI) ||
        !(p->retained.cause & RIT_IP4))
        p->failed |= RIT_BAD_STAGE;
    if (!sdk && p->retained.positive - p->retained.negative > 32)
        p->failed |= RIT_BAD_ANCHOR;

    /* Select the latest intact checkpoint by its unsigned age from
       PRE-NMI. The sequence can cross the 32-bit Count rollover. */
    uint32_t latest_age = 0;
    for (unsigned i = 0; i < 2; ++i) {
        const struct rit_checkpoint *const sample = &p->retained.checkpoint[i];
        const uint32_t age = sample->count - p->retained.positive;
        if (sample->inverse == ~sample->count && age < p->budget) {
            p->flags |= 1u << i;
            if (latest_age < age)
                latest_age = age;
        }
    }
    if (!p->failed && (p->flags & RIT_CHECKPOINTS)) {
        /* Use one full fixture budget as the maximum supported checkpoint
           to IPL3 interval. This is shorter than half a Count lap
           (VR4300 UM §6.3.3). The later IPL3 Count write has its own taps. */
        const uint32_t latest = p->retained.positive + latest_age;
        const uint32_t elapsed = p->ipl3_first - latest;
        if (p->ipl3_magic != ACCU_IPL3_COUNT_MAGIC || !elapsed || elapsed >= p->budget)
            p->failed |= RIT_BAD_COUNT;
        else
            p->flags |= p->ipl3_first < p->budget ? RIT_COUNT_ZERO_ALIAS : RIT_COUNT_FORWARD;
    }
    if (p->error_epc >= p->poll_start && p->error_epc < p->poll_end && !(p->error_epc & 3))
        p->flags |= RIT_POLL_EPC;
    if (p->profile >= RIT_RESET_WATCH)
        rit_read_reset_watch(p);
}

static void rit_wait_reset_watch(struct rit_packet *p)
{
    const struct rit_progress_cut *const progress = rit_progress(p->profile);
    const bool reply = rit_reply_profile(p->profile);
    const bool reply_dispatch = reply && p->profile >= RIT_REPLY_MATCHED_STORE;
    const bool reply_relay = rit_reply_relay_profile(p->profile);
    const bool phase = rit_phase_profile(p->profile);
    const bool split = rit_split_profile(p->profile);
    const bool bank = rit_bank_profile(p->profile);
    const bool si = rit_si_profile(p->profile);
    const bool entry = rit_entry_profile(p->profile);
    const bool retrap = rit_retrap_profile(p->profile);
    const bool cadence = rit_cadence_profile(p->profile);
    const bool grid = rit_tail_grid_profile(p->profile);
    const uint32_t *const runner = retrap ? rit_retrap_runner : entry ? rit_entry_runner : reply ? rit_reply_runner : si ? rit_si_runner :
                                   progress ? rit_progress_runner : rit_reset_runner;
    const uint32_t *const runner_end = retrap ? rit_retrap_runner_end : entry ? rit_entry_runner_end : reply ? rit_reply_runner_end :
                                     si ? rit_si_runner_end :
                                     progress ? rit_progress_runner_end : rit_reset_runner_end;
    const uint32_t *const vector = cadence ? rit_cadence_vector : grid ? rit_grid_vector : (entry || retrap) ? rit_entry_vector : phase ? rit_phase_vector :
                                  reply_dispatch ? rit_reply_vector : rit_reset_vector;
    const uint32_t *const vector_end = cadence ? rit_cadence_vector_end : grid ? rit_grid_vector_end : (entry || retrap) ? rit_entry_vector_end : phase ? rit_phase_vector_end :
                                      reply_dispatch ? rit_reply_vector_end : rit_reset_vector_end;
    const size_t bytes = (vector_end - vector) * sizeof(uint32_t);
    const size_t runner_bytes = (runner_end - runner) * sizeof(uint32_t);
    const size_t dispatch_bytes = (rit_reply_dispatch_end - rit_reply_dispatch) * sizeof(uint32_t);
    const size_t hot_bytes = (rit_reply_hot_end - rit_reply_hot) * sizeof(uint32_t);
    const size_t relay_bytes = (rit_reply_relay_end - rit_reply_relay) * sizeof(uint32_t);
    const uint32_t *const phase_code = split ? rit_split_hot : rit_phase_hot;
    const size_t phase_bytes = ((split ? rit_split_hot_end : rit_phase_hot_end) - phase_code) * sizeof(uint32_t);
    const size_t grid_bytes = (rit_grid_late_end - rit_grid_late) * sizeof(uint32_t);
    const bool bank_train = rit_bank_train_profile(p->profile);
    const uint32_t *const bank_code = bank_train ? rit_bank_train_hot : rit_bank_hot;
    const size_t bank_bytes = ((bank_train ? rit_bank_train_hot_end : rit_bank_hot_end) - bank_code)
                              * sizeof(uint32_t);
    const size_t bank_limit = bank_train ? RIT_CADENCE_HOT_BYTES : RIT_BANK_HOT_BYTES;
    if (bytes > RIT_VECTOR_BYTES || runner_bytes > RIT_RESET_SAVE - RIT_RESET_RUNNER ||
        (reply_dispatch && (dispatch_bytes > RIT_REPLY_HOT + 0x20000000u - RIT_REPLY_DISPATCH ||
                            hot_bytes > RIT_REPLY_HOT_BYTES || relay_bytes > RIT_REPLY_RELAY_BYTES)) ||
        (phase && phase_bytes > RIT_PHASE_HOT_BYTES) || (bank && bank_bytes > bank_limit) ||
        (grid && grid_bytes > RIT_GRID_LATE_BYTES) ||
        (p->cpu_status & RIT_EXCEPTION_MODE)) {
        p->failed |= RIT_BAD_SETUP;
        return;
    }
    const volatile uint32_t *const backing = UncachedAddr((void *)RIT_VECTOR);
    uint32_t saved[RIT_VECTOR_BYTES / sizeof(uint32_t)];
    struct rit_reply_hit saved_relay;
    struct rit_reply_hit saved_phase[5];
    struct rit_cadence_trace saved_cadence;
    for (unsigned i = 0; i < bytes / sizeof(uint32_t); ++i)
        saved[i] = backing[i];
    RIT_EARLY = (struct rit_early_record){
        .call = {.guard_low = RIT_PRODUCT_GUARD_LOW, .guard_high = RIT_PRODUCT_GUARD_HIGH,
                 .product_high = RIT_PRODUCT_SENTINEL, .product_low = RIT_PRODUCT_SENTINEL},
    };
    if (si)
        RIT_EARLY.si = (struct rit_si_record){0};
    if (retrap)
        rit_prepare_retrap(p->profile - RRT_FIRST);
    if (entry)
        RIT_EARLY.entry = (struct rit_entry_latch){.next_watch = entry_cuts[p->profile - RIT_ENTRY_FIRST].watchlo};
    if (reply)
        rit_prepare_reply(p->profile);
    if (reply_relay) {
        saved_relay = RIT_RELAY_HIT;
        RIT_RELAY_HIT = (struct rit_reply_hit){0};
    }
    if (reply_dispatch) {
        accu_install_code((void *)(RIT_REPLY_DISPATCH - 0x20000000u), rit_reply_dispatch, dispatch_bytes);
        accu_install_code((void *)RIT_REPLY_HOT, rit_reply_hot, hot_bytes);
        accu_install_code((void *)(RIT_REPLY_RELAY - 0x20000000u), rit_reply_relay, relay_bytes);
    }
    if (cadence) {
        saved_cadence = RIT_CADENCE_TRACE;
        if (!rit_prepare_cadence(p->profile)) {
            p->failed |= RIT_BAD_SETUP;
            return;
        }
        RIT_CADENCE_TRACE = (struct rit_cadence_trace){0};
    } else if (phase) {
        struct rit_phase_program plan;
        rit_phase_plan(p->profile, &plan);
        RIT_PHASE_PROGRAM = plan;
        for (unsigned i = 0; i < 5; ++i) {
            saved_phase[i] = RIT_PHASE_HITS[i];
            RIT_PHASE_HITS[i] = (struct rit_reply_hit){0};
        }
        accu_install_code((void *)RIT_PHASE_HOT, phase_code, phase_bytes);
        if (grid) {
            RIT_GRID_SAVED.nonce = 0;
            const bool timer = rit_timer_profile(p->profile);
            const bool installed = timer ? rit_prepare_timer(p->profile, false) :
                                           rit_prepare_cadence(RIT_CADENCE_TIGHT);
            if (!installed) {
                p->failed |= RIT_BAD_SETUP;
                return;
            }
            accu_install_code((void *)RIT_GRID_LATE, rit_grid_late, grid_bytes);
            if (timer)
                accu_install_code((void *)(RIT_GRID_LATE + sizeof(uint32_t) * (rit_grid_call - rit_grid_late)),
                                  rit_grid_timer_call, sizeof(uint32_t));
        }
        if (bank) {
            const uintptr_t hook = RIT_PHASE_HOT + 4 * (rit_split_close - rit_split_hot);
            accu_install_code((void *)RIT_BANK_HOT, bank_code, bank_bytes);
            accu_install_code((void *)hook, rit_bank_jump, 2 * sizeof(uint32_t));
            *(volatile uint32_t *)RIT_BANK_RESUME = hook + 2 * sizeof(uint32_t);
            *(volatile uint32_t *)RIT_BANK_AGE = rit_bank_age(p->profile);
            RIT_BANK_POST = (struct rit_bank_cut){0};
        }
    } else {
        accu_install_code((void *)(RIT_RESET_RUNNER - 0x20000000u), runner, runner_bytes);
    }
    accu_install_code((void *)RIT_VECTOR, vector, bytes);

    /* All SP and USB setup has drained. The installed Count poll
       makes no SP access from this arm until NMI or a bounded timeout. */
    RIT_EARLY.arm = C0_COUNT();
    const uint32_t watchlo = phase ? rit_phase_initial_watch(p->profile) :
                             reply || cadence ? RIT_REPLY_TAIL_WATCH : progress ? progress->watchlo :
                             rit_call_profile(p->profile) ? RIT_DPC_STATUS_WATCH : RIT_SP_STATUS_WATCH;
    rit_write_watch(watchlo, 0);
    if (progress || reply || phase || cadence)
        RIT_EARLY.progress_watchlo = C0_WATCHLO();
    ((void (*)(unsigned, unsigned))RIT_WAIT_CODE)(p->budget, 0);
    rit_write_watch(p->watch_lo, p->watch_hi);
    accu_install_code((void *)RIT_VECTOR, saved, bytes);
    if (reply_relay)
        RIT_RELAY_HIT = saved_relay;
    if (cadence)
        RIT_CADENCE_TRACE = saved_cadence;
    if (phase)
        for (unsigned i = 0; i < 5; ++i)
            RIT_PHASE_HITS[i] = saved_phase[i];
    for (unsigned i = 0; i < bytes / sizeof(uint32_t); ++i)
        if (backing[i] != saved[i])
            p->failed |= RIT_BAD_RESTORE;
    if (C0_WATCHLO() != p->watch_lo || rit_watch_hi() != p->watch_hi || RIT_EARLY.receipt)
        p->failed |= RIT_BAD_RESTORE;
    RIT_EARLY.receipt = 0;
}

static void rit_arm(struct rit_packet *p)
{
    if (usb_getcart() != CART_SC64 || p->busy || (p->sp & 13u) != 1 ||
        (p->watch_lo & 3u) || (C0_CAUSE() & RIT_IP4) ||
        !(p->ri & 0x20000u) || p->poll_end - p->poll_start > ACCU_semantic_code_BYTES ||
        !accu_probe_quiet_ntsc_video()) {
        p->failed |= RIT_BAD_SETUP;
        return;
    }
    p->vi = *rit_vi;
    if (p->vi || accu_refresh_devices_busy()) {
        p->failed |= RIT_BAD_SETUP;
        return;
    }

    const bool vector = rit_vector_profile(p->profile);
    if (!vector)
        accu_install_code((void *)RIT_WAIT_CODE, rit_wait, p->poll_end - p->poll_start);
    C0_WRITE_STATUS(p->cpu_status & ~0xff01u);
    struct rit_record armed = {
        .cookie = RIT_COOKIE, .nonce = C0_COUNT() | 1, .version = 1,
        .profile = p->profile, .state = RIT_ARMED, .watch_lo = p->watch_lo,
    };
    armed.inverse = ~armed.nonce;
    armed.guard = RIT_TAIL ^ armed.nonce;
    RIT_RECORD = armed;
    __asm__ volatile("sync" ::: "memory");
    char ready[144];
    const int length = snprintf(ready, sizeof ready,
                                "ACCU64/1 RITCOLD %08lx %08lx %08lx %08lx %08lx %08lx\n"
                                "ACCU64/1 RITREADY %u %u %08lx\n",
                                (unsigned long)p->ipl3_magic, (unsigned long)p->ipl3_first,
                                (unsigned long)p->count_before, (unsigned long)p->count_after,
                                (unsigned long)p->elf_count, (unsigned long)p->ri,
                                RIT_ID, (unsigned)p->profile, (unsigned long)armed.nonce);
    usb_write(DATATYPE_TEXT, ready, length);
    if (!accu_sc64_wait_usb_write() || accu_refresh_devices_busy()) {
        p->failed |= RIT_BAD_SETUP;
    } else {
        const bool sdk = p->profile == RIT_SDK_PRENMI;
        if (sdk) {
            register_RESET_handler(rit_prenmi_callback);
            C0_WRITE_STATUS((p->cpu_status & ~0xff01u) | C0_INTERRUPT_PRENMI | 1u);
        }
        if (vector)
            rvw_wait_reset(p);
        else if (p->profile >= RIT_RESET_WATCH)
            rit_wait_reset_watch(p);
        else
            ((void (*)(unsigned, unsigned))RIT_WAIT_CODE)(p->budget, sdk);
        if (sdk) {
            C0_WRITE_STATUS(p->cpu_status & ~0xff01u);
            unregister_RESET_handler(rit_prenmi_callback);
        }
        const bool press = RIT_RECORD.state == (sdk ? RIT_PRENMI_SDK : RIT_PRENMI);
        p->stage = press ? RIT_PRESS_SEEN : RIT_TIMEOUT;
        if (!press || !(RIT_RECORD.cause & RIT_IP4))
            p->failed |= RIT_BAD_STAGE;
        if (press && !sdk && RIT_RECORD.positive - RIT_RECORD.negative > 32)
            p->failed |= RIT_BAD_ANCHOR;
    }
    p->retained = RIT_RECORD;
    RIT_RECORD.cookie = 0;
    C0_WRITE_STATUS(p->cpu_status);
}

static void reset_timing(struct accu_result *result)
{
    /* The physical harness needs the ROM footer. Consume a retained
       cookie before considering a new arm. */
    struct accu_scope_selection selection;
    if (get_tv_type() != TV_NTSC || !accu_scope_read_selection(&selection) ||
        selection.id != RIT_ID || selection.version != ACCU_SCOPE_CONFIG_VERSION ||
        selection.parameter != accu_test_argument()) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    struct rit_packet *const p = &RIT_PACKET;
    memset(p, 0, sizeof *p);
    p->magic = RIT_MAGIC;
    p->profile = selection.parameter;
    p->version = rit_bank_train_profile(p->profile) ? 4 :
                 rit_bank_profile(p->profile) ? 3 : RIT_PACKET_VERSION;
    p->reset = sys_reset_type();
    p->cpu_status = C0_STATUS();
    __asm__ volatile("mfc0 %0,$30" : "=r"(p->error_epc));
    p->watch_lo = C0_WATCHLO();
    p->watch_hi = rit_watch_hi();
    p->sp = *rit_sp;
    p->busy = accu_refresh_devices_busy();
    p->vi = *rit_vi;
    p->ri = *rit_ri;
    p->poll_start = RIT_WAIT_CODE;
    p->poll_end = RIT_WAIT_CODE + (rit_wait_end - rit_wait) * sizeof(uint32_t);
    if (rit_vector_profile(p->profile)) {
        p->poll_start = RVW_WAIT;
        p->poll_end = rvw_pc(rvw_wait_end);
    }
    p->period = RIT_PERIOD;
    p->budget = TICKS_FROM_MS(18000);
    const volatile struct accu_ipl3_count *const count = (void *)ACCU_IPL3_COUNT_ADDRESS;
    p->ipl3_magic = count->magic;
    p->ipl3_first = count->first;
    p->count_before = count->before_reset;
    p->count_after = count->after_reset;
    p->elf_count = ((volatile uint32_t *)UncachedAddr(accu_boot_entry_words))[0];

    if (p->profile == RIT_APPLICATION_WATCH) {
        rit_application_watch(p);
    } else if (p->reset == RESET_WARM || RIT_RECORD.cookie == RIT_COOKIE) {
        p->retained = RIT_RECORD;
        RIT_RECORD.cookie = 0;
        rit_consume(p);
    } else {
        accu_probe_save_video();
        accu_on_cleanup(accu_probe_restore_video);
        rit_arm(p);
    }
    if (p->stage == RIT_TIMEOUT && p->failed == RIT_BAD_STAGE && rit_cookie(&p->retained))
        accu_observe(result, p->stage);
    else
        accu_exact(result, p->failed, 0);
    size_t bytes = offsetof(struct rit_packet, call);
    if (rit_warm_dma(p->profile))
        bytes += sizeof p->warm_dma;
    else if (rit_first_resource(p->profile))
        bytes += sizeof p->divider;
    else if (rit_first_read(p->profile))
        bytes += offsetof(struct rvd_record, pre_delay);
    else if (rit_vector_divider(p->profile))
        bytes += offsetof(struct rvd_record, delay);
    else if (rit_vector_profile(p->profile))
        bytes += sizeof p->vector;
    else if (rit_call_profile(p->profile))
        bytes += sizeof p->call;
    else if (rit_si_profile(p->profile))
        bytes += sizeof p->si;
    else if (rit_reply_profile(p->profile)) {
        bytes += offsetof(struct rit_reply_record, relay);
        if (p->profile == RIT_REPLY_NEXT_WRITE)
            bytes += sizeof p->reply.relay;
    }
    else if (rit_bank_train_profile(p->profile))
        bytes += sizeof p->bank_train;
    else if (rit_bank_profile(p->profile))
        bytes += sizeof p->bank;
    else if (rit_split_profile(p->profile))
        bytes += sizeof p->split;
    else if (rit_timer_profile(p->profile))
        bytes += sizeof p->timer_train;
    else if (rit_tail_grid_profile(p->profile))
        bytes += sizeof p->tail_grid;
    else if (rit_phase_profile(p->profile))
        bytes += sizeof p->phase;
    else if (rit_retrap_profile(p->profile))
        bytes += sizeof p->retrap;
    else if (rit_entry_profile(p->profile))
        bytes += sizeof p->entry;
    else if (rit_long_profile(p->profile))
        bytes += sizeof p->long_cadence;
    else if (rit_cadence_profile(p->profile))
        bytes += sizeof p->cadence;
    accu_probe_capture(RIT_ID, p, bytes);
}

static const struct accu_parameter_range reset_ranges[] = {
    {1, 6, 1, "Reset poll, reset IRQ, application Watch, reset Watch, return-only, multiply"},
    {RIT_PROGRESS_DPC, RIT_PROGRESS_STORE, 1, "DPC read, DMEM head/tail/interior reads, DMEM tail store"},
    {RIT_TRAMPOLINE_HEAD, RIT_TRAMPOLINE_ENTRY, 1, "Second copy head/tail/interior reads, trampoline entry store"},
    {RIT_PROGRESS_SI, RIT_PROGRESS_SI_SHAM, 1, "Post-tail SI_STATUS read and matched tail-only control"},
    {RIT_REPLY_SHAM, RIT_REPLY_STORE_16K, 1, "PIF reply Watch, read delays and pre-store controls"},
    {RIT_REPLY_MATCHED_STORE, RIT_REPLY_NEXT_WRITE, 1, "Matched store-only, long read and next-write Watches"},
    {RIT_REPLY_HOT_FIRST, RIT_REPLY_HOT_LAST, 1, "Hot read Watch, 0 to 1536 Count wait in 64-Count steps"},
    {RIT_REPLY_SI_RELAY, RIT_REPLY_SI_RELAY, 1, "Post-read SI_STATUS relay without watching the next store"},
    {RIT_PHASE_ANCHORED, RIT_PHASE_ANCHORED + RIT_PHASE_VISITS - 1, 1, "PIF anchor, seven read targets by four store targets"},
    {RIT_PHASE_UNANCHORED, RIT_PHASE_UNANCHORED + RIT_PHASE_VISITS - 1, 1, "Unanchored PIF phase controls with the same targets"},
    {RIT_PHASE_TURNAROUND, RIT_PHASE_TURNAROUND + RIT_TURNAROUND_VISITS - 1, 1, "Independent early read and proxy store holdoffs"},
    {RVW_FIRST, RVW_LAST, 1, "First IPL1 Watch with cold or primed vector and reciprocal local controls"},
    {RVD_FIRST, RVD_LAST, 1, "Read-only PIF divider witness before PRE-NMI and at the first IPL1 Watch"},
    {RVF_FIRST, RVF_LAST, 1, "First warm PIF read with +0, +576 or +1152 CPU clocks, cold/hot vector pairs"},
    {RVQ_FIRST, RVQ_LAST, 1, "First warm RAM, ROM-address or MI read before recovery and RAM/ROM-address after"},
    {RWD_FIRST, RWD_LAST, 1, "First warm SI RD64B at early, intermediate and late issue times"},
    {RIT_ENTRY_FIRST, RIT_ENTRY_DPC, 1, "Live Reset Count and rearmed SP_STATUS, SP DMA busy and DPC reads"},
    {RIT_PAIR_UNINTERRUPTED, RIT_PAIR_TAIL, 1, "PIF write pair through relocation, command dwell and tail control"},
    {RIT_CADENCE_TIGHT, RIT_CADENCE_DELAY, 1, "Pre-exchange PIF LW cadence, annulled control and middle offer phase"},
    {RIT_CADENCE_LONG, RIT_CADENCE_LONG_SHAM, 1, "96 pre-exchange PIF loads and annulled control"},
    {RIT_SPLIT_HEAD, RIT_SPLIT_SP_TAIL, 1, "Same-boot DPC to DMEM Watch intervals and SP_STATUS prefix"},
    {RIT_BANK_HEAD_NEAR, RIT_BANK_TAIL_FAR, 1, "Same-boot Watch intervals with passive BANK anchors"},
    {RIT_BANK_TRAIN_NEAR, RIT_BANK_TRAIN_FAR, 1, "Same-boot tail Watch with two full BANK trains"},
    {RIT_TAIL_GRID_BASE, RIT_TAIL_GRID_CONTROL, 1, "Warm final PIF read deadlines and settled serial reference"},
    {RIT_BANK_MIDDLE_NEAR, RIT_BANK_MIDDLE_FAR, 1, "Same-boot interior Watch with two full BANK trains"},
    {RIT_BANK_TRAIN_HEAD, RIT_BANK_TRAIN_HEAD, 1, "Same-boot head Watch with two full BANK trains"},
    {RIT_STORE_GRID_FIRST, RIT_STORE_GRID_LAST, 1, "Warm early SW dwell sweep in six-Count steps"},
    {RIT_STORE_GRID_SI_BASE, RIT_STORE_GRID_SI_PERIOD, 1, "Warm early SW dwell with first natural SI_STATUS cut"},
    {RIT_BANK_REISSUE_FIRST, RIT_BANK_REISSUE_LAST, 1, "Short DPC reissue aperture across a BANK transition"},
    {RIT_TIMER_ACTIVE, RIT_TIMER_SHAM, 1, "96 post-exchange PIF loads at MODE clear and annulled control"},
    {RIT_TIMER_ORIGIN_BASE, RIT_TIMER_ORIGIN_SHAM, 1, "Last-store Watch with warm MODE-clear launch shifts and sham"},
    {RIT_TIMER_CARRY, RIT_TIMER_CARRY_SHAM, 1, "Warm MODE-clear timer carry and neighboring launches with sham"},
    {RRT_FIRST, RRT_LAST, 1, "IPL1 SP_STATUS retrap phase train and matched terminal Watches"},
};
static const struct accu_parameters reset_parameters = {
    .ranges = reset_ranges, .range_count = sizeof(reset_ranges) / sizeof(reset_ranges[0]),
};
const struct accu_test_meta accu_meta_4057 = {.parameters = &reset_parameters};

ACCU_TEST_TABLE(accu_reset_timing_tests) = {
    ACCU_ON_DEMAND(RIT_ID, "cpu.physical-reset-witness", reset_timing,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4057),
    {0},
};
