#include "fault.h"
#include "cpu/count_phase.h"
#include "icache_bank_gate.inc"
#include "icache_demand_locality_layout.h"
#include "icache_vi_compare_layout.h"
#include "icache_vi_enable_layout.h"
#include "icache_vi_rows_layout.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "rdram_fixtures.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>

enum {
    ID = ACCU_ICACHE_REDIRECT_COLLISION, MAGIC = 0x49435231,
    COLLIDE = 0, REWARM, RELOCATE, MODES,
    VISITS = 8, ICACHE_BYTES = 0x4000,
    BAD_DEVICE = 1, BAD_CODE = 2, BAD_EXECUTION = 4, BAD_TIMING = 8, BAD_REFRESH = 16, BAD_PHASE = 32,
};

#define ICACHE_INDEX(slot) ((ACCU_SCRATCH_BASE + ACCU_##slot##_OFFSET) % ICACHE_BYTES)
_Static_assert(ICACHE_INDEX(redirect_body) + ACCU_redirect_body_BYTES <= ICACHE_INDEX(redirect_runner) &&
               ICACHE_INDEX(redirect_runner) + ACCU_redirect_runner_BYTES <= ICACHE_INDEX(redirect_relocated),
               "Runner and return path must stay outside the live target");
_Static_assert(ACCU_SCRATCH_BASE + ACCU_redirect_runner_OFFSET == COLLISION_RUNNER,
               "Runner prefill address must match the installed image");
_Static_assert(COLLISION_CHECKPOINT_WORD % 3 == 0 &&
               COLLISION_CHECKPOINT_WORD / 8 == (COLLISION_CHECKPOINT_WORD + 3) / 8 &&
               COLLISION_CHECKPOINT_WORD + 3 <= 3 * COLLISION_STEPS,
               "Both checkpoint reads replace body NOPs in one cache line");
_Static_assert(ICACHE_INDEX(redirect_helper) == ICACHE_INDEX(redirect_body) + 0x40 &&
               ICACHE_INDEX(redirect_helper) + ACCU_redirect_helper_BYTES <=
                   ICACHE_INDEX(redirect_body) + ACCU_redirect_body_BYTES &&
               ACCU_redirect_helper_OFFSET != ACCU_redirect_body_OFFSET + 0x40,
               "Helper and its sequential line must alias the specified body indices");
_Static_assert(ICACHE_INDEX(redirect_relocated) >= ICACHE_INDEX(redirect_body) + ACCU_redirect_body_BYTES &&
               ICACHE_INDEX(redirect_relocated) + ACCU_redirect_relocated_BYTES <= ICACHE_BYTES,
               "Relocated helper and its sequential line use disjoint indices");

extern const uint32_t icache_collision_body[], icache_collision_helper[], icache_collision_runner[];
/* Unsized assembly labels keep overlay words out of GP-relative small data. */
extern const uint32_t icache_collision_checkpoint[];
struct observation {
    uint32_t start, returned, synced, value, helper_lines;
    uint32_t edge_lo, edge_hi, ri;
    uint32_t pre[2], post[2], checkpoint[2], origin, phase;
};
typedef void (*runner_fn)(uintptr_t, uintptr_t, unsigned, struct observation *);
_Static_assert(sizeof(struct observation) == 64 && offsetof(struct observation, phase) == COLLISION_PHASE &&
               offsetof(struct observation, checkpoint) == COLLISION_CHECKPOINT,
               "Collision runner ABI");

struct device_state {
    uint32_t vi_control, beam, h_start, v_start, ai_control, ai_len, ai_status;
    uint32_t sp_status, sp_full, sp_busy, dpc_status, mi, pi, si, refresh;
};

struct collision_report {
    uint32_t magic, version, ready, failed, completed, tv;
    uint32_t body, helper, relocated, runner;
    struct device_state before, after;
    struct observation visits[VISITS][MODES];
};
#define report (*(struct collision_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof report == 1696 && sizeof report <= ACCU_probe_packet_BYTES, "Collision packet layout");

static struct device_state devices(void)
{
    volatile const uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;
    volatile const uint32_t *const sp = (void *)0xa4040000u;
    volatile const uint32_t *const pi = (void *)0xa4600010u, *const si = (void *)0xa4800018u;
    volatile const uint32_t *const ri_refresh = (void *)0xa4700010u;
    return (struct device_state){vi[0], vi[4], vi[9], vi[10], ai[2], ai[1], ai[3],
                                 sp[4], sp[5], sp[6], dpc[DPC_STATUS], *mi_interrupt,
                                 *pi, *si, *ri_refresh};
}

static bool quiet(struct device_state s)
{
    return !(s.vi_control & 3) && !s.h_start && s.v_start == 0x03ff0000 &&
           !s.ai_control && !s.ai_len && !(s.ai_status & 0xc0000000) &&
           (s.sp_status & 0xd) == 1 && !s.sp_full && !s.sp_busy &&
           !(s.dpc_status & (DPC_BUSY | 7)) && !(s.mi & 0x37) &&
           !((s.pi | s.si) & 3) && (s.refresh & 0xff);
}

struct program {
    void *dest;
    const uint32_t *words;
    unsigned bytes, size;
};

static void install(const struct program *p)
{
    data_cache_hit_writeback_invalidate(p->dest, p->size);
    volatile uint32_t *const code = UncachedAddr(p->dest);
    for (unsigned i = 0; i < p->size / 4; ++i)
        code[i] = i < p->bytes / 4 ? p->words[i] : 0;
    __asm__ volatile("sync" ::: "memory");
    inst_cache_hit_invalidate(p->dest, p->size);
}

static bool code_intact(const struct program *p)
{
    volatile const uint32_t *const code = UncachedAddr(p->dest);
    for (unsigned i = 0; i < p->size / 4; ++i) {
        const uint32_t expected = i < p->bytes / 4 ? p->words[i] : 0;
        if (code[i] != expected)
            return false;
    }
    return true;
}

/* The two controls take the same 296-clock resident path. The console
 * phase sweep localizes the collision cost to the prefix that recovers
 * the displaced body lines. The remaining resident tail takes 168 clocks. */
static void score(void)
{
    static const unsigned collision_cost[] = {345, 344, 346};
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned mode = 0; mode < MODES; ++mode) {
            const struct observation *const row = &report.visits[visit][mode];
            const uint32_t width = row->edge_hi - row->edge_lo;
            const uint32_t age = row->start - row->edge_hi;
            if (!(row->ri & ICACHE_BANK_ENABLED) || !width || width > 128 ||
                    age < ICACHE_BANK_SETTLE || age > 256) {
                report.failed |= BAD_REFRESH;
                continue;
            }
            const uint32_t stamps[] = {row->pre[0], row->pre[1], row->start, row->returned, row->post[0], row->post[1]};
            const uint32_t half = stamps[1] - stamps[0] - 1;
            uint32_t cycles;
            const uint32_t checkpoint_delta = row->checkpoint[1] - row->checkpoint[0];
            if (!accu_count_phase_cycles(stamps, &cycles) ||
                (2 * ((row->start - row->origin) % 3) + half) != row->phase ||
                checkpoint_delta < 1 || checkpoint_delta > 2) {
                report.failed |= BAD_PHASE;
                continue;
            }
            if (row->value != ((COLLISION_STEPS * 4) ^ 0x3c59) ||
                row->helper_lines != 8 || row->synced - row->returned > 32)
                report.failed |= BAD_EXECUTION;
            const unsigned extra = mode == COLLIDE ? collision_cost[row->phase % 3] : 0;
            const int32_t prefix = 2 * (row->checkpoint[0] - row->start) + checkpoint_delta - 1 - half;
            const bool whole_ok = accu_timing_in_range(cycles, 296 + extra, 296 + extra);
            const bool prefix_ok = accu_timing_in_range(prefix, 128 + extra, 128 + extra);
            const bool suffix_ok = accu_timing_in_range((int32_t)cycles - prefix, 168, 168);
            if (!whole_ok || !prefix_ok || !suffix_ok)
                report.failed |= BAD_TIMING;
        }
}

static void __attribute__((noipa)) test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    memset(&report, 0, sizeof report);
    report.magic = MAGIC;
    report.version = 3;
    report.tv = get_tv_type();
    report.body = (uintptr_t)ACCU_SCRATCH(redirect_body);
    report.helper = (uintptr_t)ACCU_SCRATCH(redirect_helper);
    report.relocated = (uintptr_t)ACCU_SCRATCH(redirect_relocated);
    report.runner = (uintptr_t)ACCU_SCRATCH(redirect_runner);

    uint32_t origin;
    if (!accu_probe_quiet_ntsc_video() || !accu_rdp_entry_phase(&origin)) {
        report.failed = BAD_DEVICE;
        goto finish;
    }
    report.before = devices();
    if (!quiet(report.before)) {
        report.failed = BAD_DEVICE;
        goto finish;
    }

    uint32_t body[COLLISION_BODY_BYTES / sizeof(uint32_t)];
    memcpy(body, icache_collision_body, sizeof body);
    body[COLLISION_CHECKPOINT_WORD] = icache_collision_checkpoint[0];
    body[COLLISION_CHECKPOINT_WORD + 3] = icache_collision_checkpoint[1];
    const struct program programs[] = {
        {ACCU_SCRATCH(redirect_body), body, COLLISION_BODY_BYTES, ACCU_redirect_body_BYTES},
        {ACCU_SCRATCH(redirect_helper), icache_collision_helper, COLLISION_HELPER_BYTES, ACCU_redirect_helper_BYTES},
        {ACCU_SCRATCH(redirect_relocated), icache_collision_helper, COLLISION_HELPER_BYTES, ACCU_redirect_relocated_BYTES},
        {ACCU_SCRATCH(redirect_runner), icache_collision_runner, COLLISION_RUNNER_BYTES, ACCU_redirect_runner_BYTES},
    };
    for (unsigned i = 0; i < sizeof programs / sizeof *programs; ++i)
        install(&programs[i]);

    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    const runner_fn run = (runner_fn)(uintptr_t)report.runner;
    /* Exercise the return path and the colliding helper before the first
     * scored call. The runner reinstalls all target tags on every call. */
    struct observation prepared = {.origin = origin};
    run(report.body, report.helper, true, &prepared);
    if (prepared.value != ((COLLISION_STEPS * 4) ^ 0x3c59) || prepared.helper_lines != 8)
        report.failed |= BAD_EXECUTION;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < MODES; ++i) {
            const unsigned mode = visit & 1 ? MODES - 1 - i : i;
            const uintptr_t helper = mode == RELOCATE ? report.relocated : report.helper;
            struct observation *const row = &report.visits[visit][mode];
            row->origin = origin;
            row->phase = visit % 6;
            run(report.body, helper, mode == REWARM, row);
            ++report.completed;
        }

    C0_WRITE_STATUS(status);

    report.after = devices();
    if (!quiet(report.after) || report.before.dpc_status != report.after.dpc_status ||
        ((report.before.refresh ^ report.after.refresh) & ~0x10000u))
        report.failed |= BAD_DEVICE;
    for (unsigned i = 0; i < sizeof programs / sizeof *programs; ++i)
        if (!code_intact(&programs[i]))
            report.failed |= BAD_CODE;
    score();

finish:
    report.ready = 1;
    data_cache_hit_writeback(&report, sizeof report);
    accu_probe_capture(ID, &report, sizeof report);
    accu_exact_scored(result, report.failed, BAD_TIMING);
}

void accu_icache_demand_repeat(struct accu_result *);
void accu_icache_demand_locality(struct accu_result *);
void accu_icache_closed_line(struct accu_result *);
void accu_icache_vi_rows(struct accu_result *);
void accu_icache_vi_row_phase(struct accu_result *);
void accu_icache_vi_row_train(struct accu_result *);
void accu_icache_vi_intervals(struct accu_result *, unsigned argument);
void accu_icache_line_sweep(struct accu_result *, unsigned);
void accu_icache_vi_compare(struct accu_result *, unsigned);
void accu_icache_vi_enable(struct accu_result *, unsigned);

static void __attribute__((section(".text.accu64.after_scopes.final.98.icache_demand_repeat")))
dispatch(struct accu_result *result)
{
    if (accu_test_argument() == 1)
        accu_icache_demand_repeat(result);
    else if (accu_test_argument() == 2)
        accu_icache_demand_locality(result);
    else
        test(result);
}

static const struct accu_parameter_range idr_range[] = {
    {1, 1, 1, "Repeated demand fills"},
    {2, 2, 1, "Demand refill locality"},
};

static const struct accu_parameters idr_parameters = {
    .ranges = idr_range,
    .range_count = sizeof idr_range / sizeof *idr_range,
};

const struct accu_test_meta accu_meta_1513 = {
    .parameters = &idr_parameters,
};

/* Tail-dispatch into the selected setup. A compiler jump table in the
   same read-only section as the resident options would pin this entry. */
static void __attribute__((section(".text.accu64.after_scopes.final.103.icache_far_sweep"), optimize("no-jump-tables")))
icl_dispatch(struct accu_result *result)
{
    const unsigned argument = accu_test_selected_argument;
    if (argument == VRW_PROFILE)
        accu_icache_vi_rows(result);
    else if (argument == VRP_PROFILE)
        accu_icache_vi_row_phase(result);
    else if (argument == VRT_PROFILE)
        accu_icache_vi_row_train(result);
    else if (argument == VRV_PROFILE || argument == VRV_FOUR_LINE_PROFILE)
        accu_icache_vi_intervals(result, argument);
    else if (argument == VFE_FORWARD || argument == VFE_REVERSE)
        accu_icache_vi_enable(result, argument);
    else if (argument >= IVC_FORWARD_ARGUMENT && argument <= IVD_REVERSE_ARGUMENT)
        accu_icache_vi_compare(result, argument);
    else if (argument)
        accu_icache_line_sweep(result, argument);
    else
        accu_icache_closed_line(result);
}

#define ICL_SCOPE_DATA __attribute__((section(".rodata.accu64.after_scopes.final.103.icache_far_sweep")))
static const char icl_forward[] ICL_SCOPE_DATA = "Far edge sweep";
static const char icl_train[] ICL_SCOPE_DATA = "Guarded near train";
static const char icl_single[] ICL_SCOPE_DATA = "Far refill isolation";
static const char icl_single_reverse[] ICL_SCOPE_DATA = "Far refill isolation, reverse first";
static const char icl_checkpoint[] ICL_SCOPE_DATA = "Pair-eight checkpoints";
static const char icl_compare[] ICL_SCOPE_DATA = "Far refill at VI compare";
static const char icl_rdram_controls[] ICL_SCOPE_DATA = "Far refill RDRAM controls";
static const char icl_cause[] ICL_SCOPE_DATA = "Far refill vs. VI Cause";
static const char icl_data[] ICL_SCOPE_DATA = "Data demand vs. VI Cause";
static const char icl_enable[] ICL_SCOPE_DATA = "First VI enable";
static const char icl_arrival[] ICL_SCOPE_DATA = "VI, refill and refresh";
static const struct accu_parameter_range icl_range[] ICL_SCOPE_DATA = {
    {1, 2, 1, icl_forward},
    {3, 4, 1, icl_train},
    {5, 5, 1, icl_single},
    {6, 6, 1, icl_single_reverse},
    {7, 7, 1, icl_checkpoint},
    {8, 8, 1, icl_compare},
    {9, 14, 1, icl_rdram_controls},
    {IVC_FORWARD_ARGUMENT, IVC_REVERSE_ARGUMENT, 1, icl_cause},
    {IVD_FORWARD_ARGUMENT, IVD_REVERSE_ARGUMENT, 1, icl_data},
    {VFE_FORWARD, VFE_REVERSE, 1, icl_enable},
    {ICL_ARRIVAL_PAUSED, VRW_PROFILE, 1, icl_arrival},
    {VRP_PROFILE, VRP_PROFILE, 1, "VI row release phase"},
    {VRT_PROFILE, VRT_PROFILE, 1, "VI row same-field phase"},
    {VRV_PROFILE, VRV_FOUR_LINE_PROFILE, 1, "VI same-field intervals"},
};

static const struct accu_parameters icl_parameters ICL_SCOPE_DATA = {
    .ranges = icl_range,
    .range_count = sizeof icl_range / sizeof *icl_range,
};

const struct accu_test_meta accu_meta_2414 ICL_SCOPE_DATA = {
    .parameters = &icl_parameters,
};
#undef ICL_SCOPE_DATA

ACCU_TEST_TABLE(accu_icache_redirect_collision_tests) = {
    ACCU_ON_DEMAND(ID, "cpu.icache-redirect-collision", dispatch,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_1513),
    {ACCU_ICACHE_CLOSED_LINE, "cpu.icache-refill-closed-line", icl_dispatch,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2414},
    {0},
};
