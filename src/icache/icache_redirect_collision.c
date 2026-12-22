#include "fault.h"
#include "icache_bank_gate.inc"
#include "icache_demand_locality_layout.h"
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
    BAD_DEVICE = 1, BAD_CODE = 2, BAD_EXECUTION = 4, BAD_TIMING = 8, BAD_REFRESH = 16,
};

#define ICACHE_INDEX(slot) ((ACCU_SCRATCH_BASE + ACCU_##slot##_OFFSET) % ICACHE_BYTES)
_Static_assert(ICACHE_INDEX(redirect_runner) + ACCU_redirect_runner_BYTES <= ICACHE_INDEX(redirect_body),
               "Runner and return path must stay outside the live target");
_Static_assert(ACCU_SCRATCH_BASE + ACCU_redirect_runner_OFFSET == COLLISION_RUNNER,
               "Runner prefill address must match the installed image");
_Static_assert(ICACHE_INDEX(redirect_helper) == ICACHE_INDEX(redirect_body) + 0x40 &&
               ICACHE_INDEX(redirect_helper) + ACCU_redirect_helper_BYTES <=
                   ICACHE_INDEX(redirect_body) + ACCU_redirect_body_BYTES &&
               ACCU_redirect_helper_OFFSET != ACCU_redirect_body_OFFSET + 0x40,
               "Helper and its sequential line must alias the specified body indices");
_Static_assert(ICACHE_INDEX(redirect_relocated) >= ICACHE_INDEX(redirect_body) + ACCU_redirect_body_BYTES &&
               ICACHE_INDEX(redirect_relocated) + ACCU_redirect_relocated_BYTES <= ICACHE_BYTES,
               "Relocated helper and its sequential line use disjoint indices");

extern const uint32_t icache_collision_body[], icache_collision_helper[], icache_collision_runner[];
struct observation {
    uint32_t start, returned, synced, value, helper_lines;
    uint32_t edge_lo, edge_hi, ri;
};
typedef void (*runner_fn)(uintptr_t, uintptr_t, unsigned, struct observation *);
_Static_assert(sizeof(struct observation) == 32 && offsetof(struct observation, ri) == 28,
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
_Static_assert(sizeof report == 928 && sizeof report <= ACCU_probe_packet_BYTES, "Collision packet layout");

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

/* The helper displaces the return path only in COLLIDE. Rewarming the
 * target or moving the same helper should recover the 148-tick path.
 * Check the computed value and helper coverage before interpreting the
 * longer return as an instruction refill penalty. */
static void score(void)
{
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned mode = 0; mode < MODES; ++mode) {
            const struct observation *const row = &report.visits[visit][mode];
            const uint32_t duration = row->returned - row->start;
            const uint32_t width = row->edge_hi - row->edge_lo;
            const uint32_t age = row->start - row->edge_hi;
            if (!(row->ri & ICACHE_BANK_ENABLED) || !width || width > 128 ||
                    age < ICACHE_BANK_SETTLE || age > 256) {
                report.failed |= BAD_REFRESH;
                continue;
            }
            if (row->value != ((COLLISION_STEPS * 4) ^ 0x3c59) ||
                row->helper_lines != 8 || row->synced - row->returned > 32)
                report.failed |= BAD_EXECUTION;
            if (!accu_timing_in_range(duration, mode == COLLIDE ? 320 : 148, mode == COLLIDE ? 326 : 148))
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
    report.version = 2;
    report.tv = get_tv_type();
    report.body = (uintptr_t)ACCU_SCRATCH(redirect_body);
    report.helper = (uintptr_t)ACCU_SCRATCH(redirect_helper);
    report.relocated = (uintptr_t)ACCU_SCRATCH(redirect_relocated);
    report.runner = (uintptr_t)ACCU_SCRATCH(redirect_runner);

    if (!accu_probe_quiet_ntsc_video()) {
        report.failed = BAD_DEVICE;
        goto finish;
    }
    report.before = devices();
    if (!quiet(report.before)) {
        report.failed = BAD_DEVICE;
        goto finish;
    }

    const struct program programs[] = {
        {ACCU_SCRATCH(redirect_body), icache_collision_body, COLLISION_BODY_BYTES, ACCU_redirect_body_BYTES},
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
    struct observation prepared = {0};
    run(report.body, report.helper, true, &prepared);
    if (prepared.value != ((COLLISION_STEPS * 4) ^ 0x3c59) || prepared.helper_lines != 8)
        report.failed |= BAD_EXECUTION;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < MODES; ++i) {
            const unsigned mode = visit & 1 ? MODES - 1 - i : i;
            const uintptr_t helper = mode == RELOCATE ? report.relocated : report.helper;
            run(report.body, helper, mode == REWARM, &report.visits[visit][mode]);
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
void accu_icache_line_sweep(struct accu_result *, unsigned);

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

/* Preserve the original Default setup and enter it without a dispatcher
   stack frame. The sweep owns its independent setup and schedule. */
static void __attribute__((section(".text.accu64.after_scopes.final.103.icache_far_sweep")))
icl_dispatch(struct accu_result *result)
{
    const unsigned argument = accu_test_selected_argument;
    if (argument)
        accu_icache_line_sweep(result, argument);
    else
        accu_icache_closed_line(result);
}

#define ICL_SCOPE_DATA __attribute__((section(".rodata.accu64.after_scopes.final.103.icache_far_sweep")))
static const char icl_forward[] ICL_SCOPE_DATA = "Far edge sweep";
static const char icl_reverse[] ICL_SCOPE_DATA = "Far edge sweep, reverse first";
static const char icl_train[] ICL_SCOPE_DATA = "Guarded near train";
static const char icl_train_reverse[] ICL_SCOPE_DATA = "Guarded near train, reverse first";
static const struct accu_parameter_range icl_range[] ICL_SCOPE_DATA = {
    {1, 1, 1, icl_forward},
    {2, 2, 1, icl_reverse},
    {3, 3, 1, icl_train},
    {4, 4, 1, icl_train_reverse},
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
