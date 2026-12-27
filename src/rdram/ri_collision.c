#include "cpu/count_phase.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "rdp/rdp_vi.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "refresh_hw.h"
#include "report.h"
#include "ri_collision_layout.h"
#include "ri_strobe_admission_layout.h"
#include "scratch_code.h"
#include "scope_mailbox.h"
#include "test_policy.h"

#include <stddef.h>

enum {
    ID = 2497, MAGIC = 0x52435331, /* RCS1 */
    BANK = 0x10000, ENABLE = 0x20000, RI_REFRESH = 0xa4700010u, RI_SELECT = 0xa470000cu,
};
enum { REFRESH, SELECT, CACHED, NO_SHOT, KINDS };
enum { BAD_SETUP = 1, BAD_TAG = 2, BAD_VALUE = 4, BAD_TRACE = 8, BAD_PHASE = 16 };
#define DATA_WORD UINT32_C(0xb47162c3)
#define HOT_WORD UINT32_C(0x78e2a91d)
#define CODE ACCU_SCRATCH(grant_release_code)
#define PACKET ((struct packet *)ACCU_SCRATCH(probe_packet))
#define ARRAY_COUNT(x) (sizeof(x) / sizeof *(x))

struct read { uint32_t lo, value, hi; };
struct trace {
    struct read pre[RCS_PRE_COUNT], post[RCS_POST_COUNT], shot, refill, confirm[2];
    uint32_t shot_first, refill_first, tag_before, tag_after, stage, shot_gate, refill_gate;
    uint32_t origin, phase, port, bank;
    int32_t offset, delay;
};
struct visit {
    uint32_t kind, cold, errors;
    struct trace trace;
};
struct packet {
    uint32_t magic, version, profile, count, errors, duration, ri, select, ri_after;
    uint32_t control, h_sync, v_sync, leap, h_start, v_start, code, shot_pc, refill_pc;
    struct visit rows[];
};

static const int16_t dense_shots[] = {-21, -19, -17, -16, -15, -13, -11};
static const int16_t compact_shots[] = {-160, -16, -10};
static const int16_t sweep_shots[] = {-160, -30, -24, -20, -18, -16, -14, -12, -10, -6, 4, 144};
extern const uint32_t rcs_sampler[], rcs_shot[], rcs_refill[], rcs_no_shot[], rcs_no_refill[];
extern bool accu_ri_strobe_admission(struct accu_result *, unsigned);
_Static_assert(KINDS == 4 && sizeof(struct trace) == 184 && sizeof(struct visit) == 196 &&
               offsetof(struct trace, post) == RCS_POST && offsetof(struct trace, shot) == RCS_SHOT &&
               offsetof(struct trace, refill) == RCS_REFILL && offsetof(struct trace, confirm) == RCS_CONFIRM &&
               offsetof(struct trace, shot_first) == RCS_SHOT_FIRST &&
               offsetof(struct trace, refill_first) == RCS_REFILL_FIRST &&
               offsetof(struct trace, tag_before) == RCS_TAG_BEFORE &&
               offsetof(struct trace, stage) == RCS_STAGE && offsetof(struct trace, offset) == RCS_OFFSET &&
               offsetof(struct packet, rows) == 72, "RCS1 capture layout");
_Static_assert(RCS_BYTES <= ACCU_grant_release_code_BYTES &&
               !(ACCU_grant_release_code_OFFSET & 31) &&
               (RCS_DATA & 0x1fff) + 16 <= (RCS_HOT & 0x1fff) &&
               RCS_DATA >= ACCU_SCRATCH_BASE && RCS_HOT + 16 <= ACCU_SCRATCH_BASE + ACCU_PROBE_PACKET_OFFSET &&
               sizeof(struct packet) + sizeof(struct visit) * ARRAY_COUNT(dense_shots) * KINDS * 24
                   <= ACCU_probe_packet_BYTES, "RCS1 scratch layout");

static bool ri_metadata(uint32_t a, uint32_t b)
{
    return ((a ^ b) & ~(uint32_t)BANK) == 0;
}

/* Place the CPU access relative to the observed refresh edge. Collisions depend
 * on the issue phase even for identical register addresses. */
static unsigned cpu_phase(uint32_t first, uint32_t second, uint32_t origin)
{
    const uint32_t half = second - first - 1;
    return half < 2 ? 2 * ((first - origin) % 3) + half : 6;
}

static unsigned grade(const volatile struct visit *v, uint32_t initial, uint32_t select)
{
    const volatile struct trace *const s = &v->trace;
    if (!s->stage)
        return BAD_TRACE;
    const uint32_t state = s->tag_after & 0xc0;
    unsigned errors = 0;
    if ((s->tag_before & 0xc0) || state != (v->cold ? 0xc0u : 0) ||
            (v->cold && (s->tag_after & 0x0fffff00) != (RCS_DATA & 0x1ffff000) >> 4))
        errors |= BAD_TAG;

    if ((v->kind == REFRESH && !ri_metadata(s->shot.value, initial)) ||
            (v->kind == SELECT && s->shot.value != select) ||
            (v->kind == CACHED && s->shot.value != HOT_WORD) ||
            (v->kind == NO_SHOT && s->shot.value) ||
            s->refill.value != (v->cold ? DATA_WORD : 0))
        errors |= BAD_VALUE;
    const volatile struct read *const edges[] = {s->pre, s->post};
    const unsigned lengths[] = {RCS_PRE_COUNT, RCS_POST_COUNT};
    for (unsigned group = 0; group < ARRAY_COUNT(edges); ++group)
        for (unsigned i = 0; i < lengths[group]; ++i) {
            const struct read e = edges[group][i];
            if (!ri_metadata(e.value, initial) || !((e.hi - e.lo) > 0 && e.hi - e.lo < 160) ||
                    (i && (e.value ^ edges[group][i - 1].value) != BANK))
                errors |= BAD_TRACE;
        }

    if ((s->pre[0].value & BANK) != s->bank ||
            (s->post[0].value ^ s->confirm[1].value) != BANK)
        errors |= BAD_TRACE;
    for (unsigned i = 0; i < 2; ++i)
        if (!ri_metadata(s->confirm[i].value, initial) ||
                s->confirm[i].lo - s->refill_gate -
                    (RCS_CONFIRM_AGE - s->delay + i * RCS_PERIOD) > 24 ||
                s->confirm[i].hi - s->confirm[i].lo > 32)
            errors |= BAD_TRACE;

    if (s->shot.lo - s->shot_gate + 20 > 40 || s->refill.lo - s->refill_gate > 64 ||
            s->shot.hi - s->shot.lo > 48 || s->refill.hi - s->refill.lo > 96 ||
            cpu_phase(s->shot_first, s->shot.lo, s->origin) != s->phase ||
            cpu_phase(s->refill_first, s->refill.lo, s->origin) >= 6)
        errors |= BAD_PHASE;
    return errors;
}

static void run_visit(volatile struct packet *p, uint32_t origin, unsigned kind, bool cold,
                      unsigned bank, int offset, int delay, unsigned phase)
{
    static const uint32_t ports[] = {RI_REFRESH, RI_SELECT, RCS_HOT, RCS_HOT};
    volatile struct visit *const v = &p->rows[p->count++];
    volatile struct trace *const s = &v->trace;
    v->kind = kind;
    v->cold = cold;
    s->port = ports[kind];
    s->origin = origin;
    s->phase = phase;
    s->bank = bank * BANK;
    s->offset = offset;
    s->delay = delay;

    volatile uint32_t *const code = UncachedAddr(CODE);
    code[rcs_shot - rcs_sampler] = kind == NO_SHOT ? *rcs_no_shot : *rcs_shot;
    code[rcs_refill - rcs_sampler] = cold ? *rcs_refill : *rcs_no_refill;
    __asm__ volatile("sync" ::: "memory");
    inst_cache_hit_invalidate((void *)(p->shot_pc & ~31u), 32);
    inst_cache_hit_invalidate((void *)(p->refill_pc & ~31u), 32);
    ((void (*)(volatile struct trace *, void *))CODE)(s, CODE);
    v->errors = grade(v, p->ri, p->select);
    p->errors |= v->errors;
}

static void score_timing(struct accu_result *result, const volatile struct packet *p)
{
    for (unsigned i = 0; i < p->count; ++i) {
        const volatile struct visit *const v = &p->rows[i];
        const volatile struct trace *const s = &v->trace;
        const uint32_t duration = s->refill.hi - s->refill.lo;
        if (!v->cold)
            accu_timing_check(result, duration, 1, 2);
        else if (s->delay == 144)
            accu_timing_check(result, duration, 17, 21);
        else if ((v->kind == CACHED || v->kind == NO_SHOT) && s->delay == 8 &&
                 s->refill.lo - s->refill_gate <= 6 &&
                 ((s->confirm[0].value ^ s->pre[3].value) & BANK) &&
                 !((s->confirm[1].value ^ s->pre[3].value) & BANK))
            accu_timing_check(result, duration, 39, 50);
    }
}

#include "ri_collision_demand.inc"
#include "ri_bank_hold.inc"
#include "ri_own_strobe.inc"
#include "ri_own_strobe_ram.inc"
#include "ri_paired_allocation.inc"
#include "ri_dirty_group.inc"
#include "refresh_word_handoff.inc"
#include "boot_fetch_phase.inc"
#include "boot_fetch_sp_return.inc"

static void ri_collision(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (accu_refresh_devices_busy()) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }
    const unsigned profile = accu_test_argument();
    if (profile == BCF_FORWARD || profile == BCF_REVERSE) {
        bcf_run(result, profile);
        return;
    }
    if (profile == BSR_FORWARD || profile == BSR_REVERSE) {
        bsr_run(result, profile);
        return;
    }
    if (profile >= RPA_FIRST_PROFILE && profile <= RPA_LAST_PROFILE) {
        rpa_run(result, profile);
        return;
    }
    if (profile == RRG_FORWARD || profile == RRG_REVERSE) {
        rrg_run(result, profile);
        return;
    }
    if (profile == ROS_RAM_FORWARD || profile == ROS_RAM_REVERSE) {
        ros_ram_run(result, profile);
        return;
    }
    if (profile >= ROS_FORWARD) {
        ri_own_strobe(result, profile);
        return;
    }
    if (profile >= RSA_FORWARD) {
        if (is_memory_expanded())
            accu_ri_strobe_admission(result, profile);
        else
            accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }
    if (!profile && is_memory_expanded() && !accu_ri_strobe_admission(result, 0))
        return;
    if (profile == RBH_FORWARD || profile == RBH_REVERSE) {
        ri_bank_hold(result, profile);
        return;
    }
    if (profile >= RCD_SAME_PAGE && profile <= RCD_BRANCH_OTHER_PAGE) {
        ri_collision_demand(result, profile);
        return;
    }
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    const uint32_t start = TICKS_READ();
    const bool dense = profile == 3;
    const int16_t *offsets = dense ? dense_shots : profile ? sweep_shots : compact_shots;
    const unsigned count = dense ? ARRAY_COUNT(dense_shots) :
                           profile ? ARRAY_COUNT(sweep_shots) : ARRAY_COUNT(compact_shots);
    const unsigned repeat = dense ? 6 : profile ? 2 : 1;
    accu_probe_clear_buffers(PACKET, sizeof(*PACKET) + count * KINDS * 4 * repeat * sizeof(struct visit));

    volatile struct packet *const p = UncachedAddr(PACKET);
    p->magic = MAGIC;
    p->version = 1;
    p->profile = profile;
    p->ri = refresh_read(RI_REFRESH);
    p->select = refresh_read(RI_SELECT);
    p->code = (uintptr_t)CODE;
    p->shot_pc = p->code + 4 * (rcs_shot - rcs_sampler);
    p->refill_pc = p->code + 4 * (rcs_refill - rcs_sampler);

    if (!(p->ri & ENABLE) || !accu_probe_quiet_ntsc_video()) {
        p->errors |= BAD_SETUP;
        goto done;
    }
    volatile const uint32_t *const vi = (void *)0xa4400000;
    p->control = vi[0];
    p->h_start = vi[9];
    p->v_start = vi[10];
    p->h_sync = vi[7];
    p->v_sync = vi[6];
    p->leap = vi[8];

    if (p->control || p->h_start || p->v_start != 0x03ff0000 ||
            p->h_sync != 3093 || p->v_sync != 525 || p->leap != 0x0c150c15)
        p->errors |= BAD_SETUP;

    data_cache_hit_writeback_invalidate((void *)RCS_DATA, 48);
    refresh_write((uintptr_t)UncachedAddr((void *)RCS_DATA), DATA_WORD);
    refresh_write((uintptr_t)UncachedAddr((void *)RCS_HOT), HOT_WORD);
    accu_install_code(CODE, rcs_sampler, RCS_BYTES);
    for (unsigned pass = 0; pass < repeat; ++pass)
        for (unsigned i = 0; i < count; ++i) {
            const int offset = offsets[pass & 1 ? count - 1 - i : i];
            const int delay = offset <= -160 || offset >= 144 ? 144 : profile == 2 ? 16 : 8;
            for (unsigned kind = 0; kind < KINDS; ++kind)
                for (unsigned bank = 0; bank < 2; ++bank)
                    for (unsigned c = 0; c < 2; ++c)
                        run_visit(p, start, kind, c ^ (i & 1), bank ^ (kind & 1), offset, delay, dense ? pass : 3 * pass);
        }
done:
    p->ri_after = refresh_read(RI_REFRESH);
    p->duration = TICKS_READ() - start;

    if (!ri_metadata(p->ri_after, p->ri) || p->select != refresh_read(RI_SELECT) ||
            accu_refresh_devices_busy())
        p->errors |= BAD_SETUP;
    accu_probe_capture(ID, (const void *)p, sizeof(*p) + p->count * sizeof(struct visit));
    accu_exact(result, p->errors, 0);
    if (!p->errors)
        score_timing(result, p);
}

static const struct accu_parameter_range ranges[] = {
    {1, 2, 1, "RI shot sweep with +8 or +16 Count refill"},
    {3, 3, 1, "Six CPU phases near the collision"},
    {RCD_SAME_PAGE, RCD_SAME_PAGE, 1, "Cached and uncached BANK sweep with a same-page prime"},
    {RCD_OTHER_PAGE, RCD_OTHER_PAGE, 1, "Cached and uncached BANK sweep with a displaced-page prime"},
    {RCD_BRANCH_SAME_PAGE, RCD_BRANCH_SAME_PAGE, 1, "Quiet branch and delay-slot dependencies with a same-page prime"},
    {RCD_BRANCH_OTHER_PAGE, RCD_BRANCH_OTHER_PAGE, 1, "Quiet branch and delay-slot dependencies with a displaced-page prime"},
    {RBH_FORWARD, RSA_COMPACT, 1, "BANK cutoff and RAM admission"},
    {ROS_FORWARD, ROS_LONG_LINE, 1, "Register return at a BANK opportunity"},
    {ROS_RAM_FORWARD, ROS_RAM_REVERSE, 1, "Cold RAM and register admission"},
    {RPA_FIRST_PROFILE, RPA_LAST_PROFILE, 1, "Paired allocating SWs, reciprocal order and recovery spacing"},
    {RRG_FORWARD, RRG_REVERSE, 1, "Cold RAM release under controlled dirty state"},
    {BCF_FORWARD, BCF_REVERSE, 1, "Pre-field jump, cold fetch and first store"},
    {BSR_FORWARD, BSR_REVERSE, 1, "Cold instruction return during consecutive SP write parcels"},
};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = ARRAY_COUNT(ranges)};
const struct accu_test_meta accu_meta_2497 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_ri_collision_tests) = {
    {ID, "ri.refresh-read-collision-service", ri_collision,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2497},
    {0},
};

#include "ri_missed_bank.inc"
