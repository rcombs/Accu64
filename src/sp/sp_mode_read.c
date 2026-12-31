#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "sp_absent_mix_layout.h"
#include "sp_mode_read_layout.h"
#include "test_policy.h"

#include <rdk.h>

enum {
    ID = 2504, MAGIC = 0x4d524431, /* MRD1 */
    TYPE_ADDR = 0xa3f00000, MODE_ADDR = TYPE_ADDR + 12,
    PLAN_ADDR = 0xa4000100, DMEM_CODE = 0xa4000a00, IMEM_CODE = 0xa4001a00,
    MI_REPEAT = 0x80, MI_INIT = 0x100, MI_UPPER = 0x200,
    CLR_REPEAT = 0x80, SET_REPEAT = 0x100, CLR_UPPER = 0x1000, SET_UPPER = 0x2000,
    REFRESH_BANK = 0x10000, REFRESH_ENABLE = 0x20000,
    MODE_MASK = ~(0x00c0c0c0u | 0x10000000u), AUTO_MODE = 0x06000000,
    ISSUERS = 2, VISITS = 4, COMPACT_VISITS = 2, FULL = 1, RETURN_GUARD = 0x4d52,
    LOCAL_WORD = 0x567389ab, BYTE_LEFT = 0xa90b2c3d, BYTE_RIGHT = 0x97355de1,
    /* The SP aperture replaces the addressed word with the shifted byte. */
    BYTE_WORD = 0x006c0000, BYTE_VALUE = 0x6c, WORD_GUARD = 0x7cb02319,
};
enum {
    MODE_NOW, LOCAL_NOW, SHAM_NOW, MODE_GAP, LOCAL_GAP, SHAM_GAP,
    LOCAL_UNGATED, SHAM_UNGATED, BYTE_SAME, BYTE_OTHER, ARMS,
};
enum { BAD_SETUP = 1, BAD_GATE = 2, BAD_DATA = 4, BAD_GUARD = 8, BAD_TIMING = 16 };
enum { OP_SET, OP_CLEAR, OP_LOAD, OP_SB, OP_LBU };

extern const uint32_t accu_sp_mode_read[], accu_sp_mode_read_ops[];
extern const uint32_t accu_sp_mode_read_early[], accu_sp_mode_read_late[];
extern const uint32_t accu_sp_mode_read_load[], accu_sp_mode_read_clear[];
extern const uint32_t accu_sp_mix_gate_launch[];

static volatile uint32_t *const mi = (void *)0xa4300000;
static volatile const uint32_t *const sp = (void *)0xa4040000, *const pc = (void *)0xa4080000;
static volatile const uint32_t *const ri = (void *)0xa4700000, *const dpc = (void *)0xa410000c;
static volatile const uint32_t *const vi = (void *)0xa4400000, *const ai = (void *)0xa4500000;
static volatile const uint32_t *const pi = (void *)0xa4600010, *const si = (void *)0xa4800018;
static uint32_t saved_mi;
static bool owns_mi;

struct timing { uint32_t open, returned, ordered, value, mi, guard; };
struct plan {
    uint32_t target, sham, byte_addr, set, clear, byte_value;
    struct timing t;
    uint32_t lower, local, bytes[2], upper;
};
struct edge { uint32_t lead, lo, hi, bank; };
struct state {
    uint32_t sp, pc, full, busy, dpc, vi, h_start, ai_ctl, ai_len, ai_status;
    uint32_t pi, si, ri_mode, ri_select, refresh, mi;
};
struct visit {
    uint32_t sequence, flags, target, outer_lo, outer_hi;
    struct timing t;
    struct edge edge;
    uint32_t before_mi, local, bytes[2], guard_bits;
};
struct report {
    uint32_t magic, version, profile, count, complete, flags, active_mi, restored_mi;
    uint32_t type_before, mode_before, type_after, mode_after;
    struct state before, after;
    struct visit visits[ISSUERS][VISITS][ARMS];
};
#define PACKET ((struct report *)ACCU_SCRATCH(probe_packet))
static volatile struct plan *const plan = (void *)PLAN_ADDR;
static volatile struct edge *const edge = (void *)(0x20000000u | (MIX_GATE_LAUNCH + MIX_GATE_LAUNCH_BYTES));

_Static_assert(offsetof(struct plan, t.open) == MODE_READ_OPEN &&
               offsetof(struct plan, t.ordered) == MODE_READ_ORDERED &&
               offsetof(struct plan, t.guard) == MODE_READ_GUARD &&
               offsetof(struct edge, bank) == MIX_GATE_BANK, "MODE read assembly layout");
_Static_assert(offsetof(struct report, visits) == 176 && sizeof(struct visit) == 80 &&
               sizeof(*PACKET) <= ACCU_probe_packet_BYTES, "MRD1 wire layout");
_Static_assert(ACCU_SCRATCH_BASE + ACCU_semantic_code_OFFSET == MIX_GATE_LAUNCH &&
               MIX_GATE_LAUNCH_BYTES + sizeof(struct edge) <= ACCU_semantic_code_BYTES &&
               PLAN_ADDR + sizeof(struct plan) < DMEM_CODE - 4 &&
               IMEM_CODE + MODE_READ_CODE_BYTES < 0xa4002000, "Private MODE read images");

static struct state devices(void)
{
    return (struct state){sp[4], *pc, sp[5], sp[6], *dpc, vi[0], vi[9], ai[2], ai[1], ai[3],
                          *pi, *si, ri[0], ri[3], ri[4], mi[0]};
}

static bool quiet(const volatile struct state *s)
{
    return (s->sp & 0xd) == 1 && !s->full && !s->busy && !(s->dpc & 0x742) &&
           !s->vi && !s->h_start && !(s->ai_ctl & 1) && !s->ai_len &&
           !(s->ai_status & 0xc0000000u) && !((s->pi | s->si) & 3) &&
           (s->refresh & REFRESH_ENABLE) && !(s->mi & MI_INIT);
}

static uint32_t restore_mi(void)
{
    if (owns_mi) {
        mi[0] = (saved_mi & 0x7f) | (saved_mi & MI_REPEAT ? SET_REPEAT : CLR_REPEAT) |
                (saved_mi & MI_UPPER ? SET_UPPER : CLR_UPPER);
        const uint32_t live = mi[0];
        if (live == saved_mi)
            owns_mi = false;
        return live;
    }
    return mi[0];
}

static void cleanup(void)
{
    restore_mi();
    accu_probe_restore_sp_video();
}

static unsigned capture(volatile struct visit *r, uintptr_t entry, unsigned arm,
                        uint32_t target, unsigned lead, uint32_t active_mi)
{
    uint32_t image[MODE_READ_CODE_BYTES / 4];
    memcpy(image, accu_sp_mode_read, sizeof image);
    const bool gated = arm <= SHAM_GAP;
    const bool gap = arm >= MODE_GAP;
    const bool byte = arm >= BYTE_SAME;
    const bool load = arm == MODE_NOW || arm == MODE_GAP ||
                      arm == LOCAL_NOW || arm == LOCAL_GAP || arm == LOCAL_UNGATED;

    if (gated || byte) {
        const uint32_t *const opening = gap ? accu_sp_mode_read_early : accu_sp_mode_read_late;
        image[opening - accu_sp_mode_read] = accu_sp_mode_read_ops[byte ? OP_SB : OP_SET];
    }
    if (gated)
        image[accu_sp_mode_read_clear - accu_sp_mode_read] = accu_sp_mode_read_ops[OP_CLEAR];
    if (load || byte)
        image[accu_sp_mode_read_load - accu_sp_mode_read] = accu_sp_mode_read_ops[byte ? OP_LBU : OP_LOAD];

    volatile uint32_t *const code = (void *)entry;
    code[-1] = code[MODE_READ_CODE_BYTES / 4] = WORD_GUARD;
    for (unsigned i = 0; i < MODE_READ_CODE_BYTES / 4; ++i)
        code[i] = image[i];
    plan->lower = plan->upper = WORD_GUARD;
    plan->local = LOCAL_WORD;
    plan->bytes[0] = BYTE_LEFT;
    plan->bytes[1] = BYTE_RIGHT;
    plan->target = target;
    plan->sham = LOCAL_WORD;
    plan->byte_addr = (uintptr_t)&plan->bytes[0] + 1;
    plan->set = active_mi | SET_UPPER;
    plan->clear = active_mi | CLR_UPPER;
    plan->byte_value = BYTE_VALUE;
    plan->t.guard = 0;
    *edge = (struct edge){.lead = lead};
    r->target = target;
    r->before_mi = mi[0];
    r->outer_lo = TICKS_READ();
    typedef void (*launch)(volatile struct plan *, unsigned, uintptr_t, volatile struct edge *);
    ((launch)MIX_GATE_LAUNCH)(plan, 0, entry, edge);
    r->outer_hi = TICKS_READ();
    /* SP memory needs explicit word transactions. */
    r->t.open = plan->t.open;
    r->t.returned = plan->t.returned;
    r->t.ordered = plan->t.ordered;
    r->t.value = plan->t.value;
    r->t.mi = plan->t.mi;
    r->t.guard = plan->t.guard;
    r->edge = *edge;
    r->local = plan->local;
    r->bytes[0] = plan->bytes[0];
    r->bytes[1] = plan->bytes[1];
    r->guard_bits = 0;

    for (unsigned i = 0; i < MODE_READ_CODE_BYTES / 4; ++i)
        if (code[i] != image[i])
            r->guard_bits |= 1;
    if (code[-1] != WORD_GUARD || code[MODE_READ_CODE_BYTES / 4] != WORD_GUARD ||
        plan->lower != WORD_GUARD || plan->upper != WORD_GUARD || r->t.guard != RETURN_GUARD)
        r->guard_bits |= 2;

    unsigned flags = r->guard_bits ? BAD_GUARD : 0;
    if (r->before_mi != active_mi || r->t.mi != active_mi || mi[0] != active_mi)
        flags |= BAD_GATE;
    if (!(r->edge.bank & REFRESH_BANK) || r->edge.hi - r->edge.lo > 64 ||
        r->t.open - r->edge.hi - lead > 512)
        flags |= BAD_SETUP;
    if (r->local != LOCAL_WORD || r->bytes[0] != (byte ? BYTE_WORD : BYTE_LEFT) || r->bytes[1] != BYTE_RIGHT)
        flags |= BAD_DATA;
    const uint32_t outer = r->outer_hi - r->outer_lo;

    if (r->t.open - r->outer_lo > r->t.returned - r->outer_lo ||
        r->t.returned - r->outer_lo > r->t.ordered - r->outer_lo ||
        r->t.ordered - r->outer_lo > outer || r->t.returned == r->t.open ||
        r->t.ordered == r->t.returned || outer > 32000)
        flags |= BAD_TIMING;
    return flags;
}

static bool read_installed(volatile uint32_t *type, volatile uint32_t *mode, uint32_t active_mi)
{
    struct visit v;
    if (capture(&v, DMEM_CODE, MODE_GAP, TYPE_ADDR, 384, active_mi))
        return false;
    *type = v.t.value;
    if (!*type || *type == UINT32_MAX || capture(&v, DMEM_CODE, MODE_GAP, MODE_ADDR, 384, active_mi))
        return false;
    *mode = v.t.value;
    return (*mode & MODE_MASK) == AUTO_MODE;
}

static uint32_t target_for(unsigned arm)
{
    if (arm == MODE_NOW || arm == MODE_GAP)
        return MODE_ADDR;
    if (arm == BYTE_SAME)
        return (uintptr_t)&plan->bytes[0] + 1;
    if (arm == BYTE_OTHER)
        return (uintptr_t)&plan->bytes[1] + 1;
    return (uintptr_t)&plan->local;
}

/* A read of the installed device's mode register also returns data. Validate that
 * value before interpreting timing as the cost of a successful access. */
static bool passed_value(unsigned arm, uint32_t value, uint32_t mode)
{
    if (arm == MODE_NOW || arm == MODE_GAP)
        return (value & ~0x00c0c0c0u) == (mode & ~0x00c0c0c0u);
    if (arm >= BYTE_SAME)
        return value == (arm == BYTE_SAME ? BYTE_VALUE : 0x35);
    return value == LOCAL_WORD;
}

static void score_timing(volatile struct report *p, unsigned visits)
{
    static const int16_t returned_bounds[ARMS][2] = {
        {195, 199}, {194, 196}, {179, 181}, {195, 199}, {192, 195},
        {179, 181}, {192, 195}, {179, 181}, {194, 196}, {194, 196},
    };
    static const struct {
        uint8_t measured, control;
        int8_t lo, hi;
    } pairs[] = {
        {MODE_NOW, LOCAL_NOW, 0, 4}, {MODE_GAP, LOCAL_GAP, 1, 5},
        {MODE_NOW, SHAM_NOW, 15, 19}, {MODE_GAP, SHAM_GAP, 15, 19},
        {SHAM_NOW, SHAM_UNGATED, -1, 1}, {SHAM_GAP, SHAM_UNGATED, -1, 1},
        {LOCAL_NOW, LOCAL_UNGATED, 0, 3}, {LOCAL_GAP, LOCAL_UNGATED, -2, 2},
        {MODE_GAP, MODE_NOW, -2, 2}, {LOCAL_GAP, LOCAL_NOW, -3, 0},
        {BYTE_SAME, BYTE_OTHER, -1, 1},
    };

    for (unsigned issuer = 0; issuer < ISSUERS; ++issuer)
        for (unsigned v = 0; v < visits; ++v) {
            volatile struct visit *const rows = p->visits[issuer][v];
            int64_t returned[ARMS];
            for (unsigned arm = 0; arm < ARMS; ++arm) {
                const struct timing t = rows[arm].t;
                returned[arm] = t.returned - t.open;
                bool valid = accu_timing_in_range(returned[arm], returned_bounds[arm][0],
                                                  returned_bounds[arm][1]);
                valid &= accu_timing_in_range(t.ordered - t.returned, 111, 111);
                if (!valid)
                    rows[arm].flags |= BAD_TIMING;
                p->flags |= rows[arm].flags;
            }
            /* The matched closing interval contributes equally to both
               arms, so elapsed and through-readback contrasts coincide. */
            for (unsigned i = 0; i < sizeof pairs / sizeof *pairs; ++i) {
                const unsigned measured = pairs[i].measured;
                const int64_t contrast = returned[measured] - returned[pairs[i].control];
                if (!accu_timing_in_range(contrast, pairs[i].lo, pairs[i].hi)) {
                    rows[measured].flags |= BAD_TIMING;
                    p->flags |= BAD_TIMING;
                }
            }
        }
}

#include "sp_dram_register_return.inc"
#include "sp_dram_register_pair.inc"
#include "sp_mode_operand.inc"
#include "sp_mode_store_train.inc"
#include "sp_mode_store_drain.inc"
#include "sp_mode_instruction_demand.inc"

static void mode_read(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const unsigned argument = accu_test_argument();
    const bool operand_sweep = argument == MOP_FORWARD || argument == MOP_REVERSE;
    const bool consumer_sweep = argument >= MOP_USER_FORWARD && argument <= MOP_USER_COMPACT;
    const bool train_sweep = argument >= MST_FORWARD && argument <= MST_COMPACT;
    const bool drain_sweep = argument >= MWD_FORWARD && argument <= MWD_COMPACT;
    const bool demand_sweep = argument >= MFD_FORWARD && argument <= MFD_COMPACT;
    if ((operand_sweep || consumer_sweep || train_sweep || drain_sweep || demand_sweep || !argument) &&
        (mi[0] & MI_REPEAT)) {
        accu_skip(result, ACCU_SKIP_BOOT_DEVICE_STATE);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    saved_mi = mi[0];
    owns_mi = false;
    accu_on_cleanup(cleanup);
    accu_probe_clear_buffers(PACKET, sizeof(*PACKET));

    volatile struct report *const p = UncachedAddr(PACKET);
    volatile struct mrg_report *gaps = NULL;
    volatile struct mrg_report *pairs = NULL;
    struct mop_report *operands = NULL;
    struct mop_report *consumers = NULL;
    struct mst_report *trains = NULL;
    struct mwd_report *drain = NULL;
    struct mfd_report *demand = NULL;
    p->magic = MAGIC;
    p->version = 1;
    p->profile = accu_test_argument();
    const bool pair_sweep = p->profile == MRP_FORWARD || p->profile == MRP_REVERSE;
    const bool sweep = operand_sweep || consumer_sweep || train_sweep || drain_sweep || demand_sweep || pair_sweep ||
                       p->profile == MRG_FORWARD || p->profile == MRG_REVERSE;
    const unsigned visits = p->profile == FULL ? VISITS : COMPACT_VISITS;
    p->count = ISSUERS * visits * ARMS;
    if (!accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        goto export;
    }
    p->before = devices();

    if (!quiet(&p->before) || (saved_mi & ~(0x7fu | MI_REPEAT | MI_UPPER))) {
        p->flags = BAD_SETUP;
        goto export;
    }
    const uint32_t active_mi = saved_mi & 0x7f;
    owns_mi = true;
    mi[0] = active_mi | CLR_REPEAT | CLR_UPPER;
    p->active_mi = mi[0];
    if (p->active_mi != active_mi) {
        p->flags = BAD_GATE;
        goto export;
    }
    accu_install_code((void *)MIX_GATE_LAUNCH, accu_sp_mix_gate_launch, MIX_GATE_LAUNCH_BYTES);

    if (!read_installed(&p->type_before, &p->mode_before, active_mi)) {
        p->flags = BAD_SETUP;
        goto export;
    }
    if (sweep)
        goto measure_gaps;

    for (unsigned issuer = 0; issuer < ISSUERS; ++issuer)
        for (unsigned i = 0; i < visits; ++i)
            for (unsigned j = 0; j < ARMS; ++j) {
                const unsigned arm = i & 1 ? ARMS - j - 1 : j;
                volatile struct visit *const r = &p->visits[issuer][i][arm];
                r->sequence = (issuer * visits + i) * ARMS + j + 1;
                r->flags = capture(r, issuer ? IMEM_CODE : DMEM_CODE, arm, target_for(arm),
                                   i < 2 ? 384 : 1792, active_mi);
                if (!passed_value(arm, r->t.value, p->mode_before))
                    r->flags |= BAD_DATA;
                if ((r->edge.bank ^ p->before.refresh) & ~REFRESH_BANK)
                    r->flags |= BAD_SETUP;
                ++p->complete;
                p->flags |= r->flags;
                if (p->flags)
                    goto export;
            }

    if (!read_installed(&p->type_after, &p->mode_after, active_mi) || p->type_before != p->type_after ||
        ((p->mode_before ^ p->mode_after) & ~0x00c0c0c0u))
        p->flags |= BAD_DATA;
measure_gaps:
    if (!p->flags && (!sweep || p->profile == MRG_FORWARD || p->profile == MRG_REVERSE) && p->profile != FULL) {
        gaps = (volatile void *)(p + 1);
        mrg_sweep(gaps, p->profile, active_mi, p->type_before, p->mode_before);
        gaps->before = p->before;
    }
    if (!p->flags && (pair_sweep || (!p->profile && gaps && !gaps->flags))) {
        pairs = pair_sweep ? (volatile void *)(p + 1) :
                             (volatile void *)((volatile char *)gaps + mrg_bytes(gaps));
        mrp_sweep(pairs, p->profile, active_mi, p->type_before, p->mode_before);
        pairs->before = p->before;
    }
    if (!p->flags && (operand_sweep || (!p->profile && pairs && !pairs->flags))) {
        operands = operand_sweep ? (void *)(p + 1) : (void *)((volatile char *)pairs + mrg_bytes(pairs));
        mop_sweep(operands, p->profile, active_mi);
    }
    if (!p->flags && (consumer_sweep || (!argument && operands && !operands->flags))) {
        consumers = consumer_sweep ? (void *)(p + 1) : (void *)((char *)operands + mop_bytes(operands));
        mop_sweep(consumers, consumer_sweep ? argument : MOP_USER_COMPACT, active_mi);
    }
    if (!p->flags && (train_sweep || (!argument && consumers && !consumers->flags))) {
        trains = train_sweep ? (void *)(p + 1) : (void *)((char *)consumers + mop_bytes(consumers));
        if (!train_sweep && (uintptr_t)trains - (uintptr_t)p >
            ACCU_probe_packet_BYTES - sizeof *trains - MST_COMPACT_ROWS * sizeof(struct mst_row)) {
            p->flags |= BAD_SETUP;
            trains = NULL;
        } else
            mst_sweep(trains, train_sweep ? argument : MST_COMPACT, active_mi);
    }
    if (!p->flags && (drain_sweep || (!argument && trains && !trains->flags))) {
        drain = drain_sweep ? (void *)(p + 1) : (void *)((char *)trains + mst_bytes(trains));
        if (!drain_sweep && (uintptr_t)drain - (uintptr_t)p >
            ACCU_probe_packet_BYTES - sizeof *drain - MWD_COMPACT_ROWS * sizeof(struct mwd_row)) {
            p->flags |= BAD_SETUP;
            drain = NULL;
        } else
            mwd_sweep(drain, drain_sweep ? argument : MWD_COMPACT, active_mi);
    }
    if (!p->flags && (demand_sweep || (!argument && drain && !drain->flags))) {
        demand = demand_sweep ? (void *)(p + 1) : (void *)((char *)drain + mwd_bytes(drain));
        if (!demand_sweep && (uintptr_t)demand - (uintptr_t)p >
            ACCU_probe_packet_BYTES - sizeof *demand - MFD_COMPACT_ROWS * sizeof(struct mfd_row)) {
            p->flags |= BAD_SETUP;
            demand = NULL;
        } else
            mfd_sweep(demand, demand_sweep ? argument : MFD_COMPACT, active_mi,
                      demand_sweep ? NULL : &drain->origin);
    }
    if (operands || consumers || trains || drain || demand) {
        if (!read_installed(&p->type_after, &p->mode_after, active_mi) || p->type_before != p->type_after ||
            ((p->mode_before ^ p->mode_after) & ~0x00c0c0c0u))
            p->flags |= BAD_DATA;
    }
export:
    p->restored_mi = restore_mi();
    p->after = devices();
    if (p->restored_mi != saved_mi)
        p->flags |= BAD_GATE;
    if ((p->complete == p->count || gaps || pairs || operands || consumers || trains || drain || demand) &&
        (!quiet(&p->after) || p->before.sp != p->after.sp || p->before.pc != p->after.pc ||
         p->before.ri_mode != p->after.ri_mode || p->before.ri_select != p->after.ri_select ||
         ((p->before.refresh ^ p->after.refresh) & ~REFRESH_BANK)))
        p->flags |= BAD_SETUP;

    if (!p->flags && !sweep && (!gaps || !gaps->flags) && (!pairs || !pairs->flags) &&
        (!operands || !operands->flags) && (!consumers || !consumers->flags) && (!trains || !trains->flags) &&
        (!drain || !drain->flags) && (!demand || !demand->flags))
        score_timing(p, visits);
    if (gaps) {
        gaps->after = p->after;
        gaps->flags |= p->flags & (BAD_SETUP | BAD_GATE);
        if (!gaps->flags)
            mrg_score(gaps);
        p->flags |= gaps->flags;
    }
    if (pairs) {
        pairs->after = p->after;
        pairs->flags |= p->flags & (BAD_SETUP | BAD_GATE);
        if (!pairs->flags)
            mrp_score(pairs);
        p->flags |= pairs->flags;
    }
    if (operands) {
        operands->flags |= p->flags & (BAD_SETUP | BAD_GATE);
        if (!operands->flags)
            mop_score(operands);
        p->flags |= operands->flags;
    }
    if (consumers) {
        consumers->flags |= p->flags & (BAD_SETUP | BAD_GATE);
        if (!consumers->flags)
            mop_score(consumers);
        p->flags |= consumers->flags;
    }
    if (trains) {
        trains->flags |= p->flags & (BAD_SETUP | BAD_GATE);
        if (!trains->flags)
            mst_score(trains);
        p->flags |= trains->flags;
    }
    if (drain) {
        drain->flags |= p->flags & (BAD_SETUP | BAD_GATE);
        if (!drain->flags)
            mwd_score(drain);
        p->flags |= drain->flags;
    }
    if (demand) {
        demand->flags |= p->flags & (BAD_SETUP | BAD_GATE);
        if (!demand->flags)
            mfd_score(demand);
        p->flags |= demand->flags;
    }
    if (demand_sweep && demand) {
        accu_probe_capture(ID, demand, mfd_bytes(demand));
    } else if (drain_sweep && drain) {
        accu_probe_capture(ID, drain, mwd_bytes(drain));
    } else if (train_sweep && trains) {
        accu_probe_capture(ID, trains, mst_bytes(trains));
    } else if (consumer_sweep && consumers) {
        accu_probe_capture(ID, consumers, mop_bytes(consumers));
    } else if (operand_sweep && operands) {
        accu_probe_capture(ID, operands, mop_bytes(operands));
    } else if (pair_sweep && pairs) {
        accu_probe_capture(ID, (const void *)pairs, mrg_bytes(pairs));
    } else if (sweep && gaps) {
        accu_probe_capture(ID, (const void *)gaps, mrg_bytes(gaps));
    } else {
        /* Keep the legacy Default packet shape. Selectors A, D, 10 and 13
           export the compact samples independently. */
        accu_probe_capture(ID, (const void *)p, sizeof *p + (gaps ? mrg_bytes(gaps) : 0) +
                           (pairs ? mrg_bytes(pairs) : 0) + (operands ? mop_bytes(operands) : 0));
    }
    accu_exact_scored(result, p->flags, BAD_TIMING);
}

static const struct accu_parameter_range ranges[] = {
    {FULL, FULL, 1, "Both RI launch offsets"},
    {MRG_FORWARD, MRG_REVERSE, 1, "Register return gaps, forward and reverse"},
    {MRP_FORWARD, MRP_REVERSE, 1, "Paired register return spacing and lanes, forward and reverse"},
    {MOP_FORWARD, MOP_REVERSE, 1, "Posted control and local operand pairs, forward and reverse"},
    {MOP_USER_FORWARD, MOP_USER_REVERSE, 1, "Local load consumer spacing, forward and reverse"},
    {MOP_USER_COMPACT, MOP_USER_COMPACT, 1, "Compact local load consumer spacing"},
    {MST_FORWARD, MST_REVERSE, 1, "MI store trains, forward and reverse"},
    {MST_COMPACT, MST_COMPACT, 1, "Compact MI store train discriminator"},
    {MWD_FORWARD, MWD_REVERSE, 1, "MI write drain boundaries, forward and reverse"},
    {MWD_COMPACT, MWD_COMPACT, 1, "Compact MI write drain boundary"},
    {MFD_FORWARD, MFD_REVERSE, 1, "MI write and instruction demand, forward and reverse"},
    {MFD_COMPACT, MFD_COMPACT, 1, "Compact MI write and instruction demand"},
};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = sizeof ranges / sizeof *ranges};
const struct accu_test_meta accu_meta_2504 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_sp_mode_read_tests) = {
    {ID, "memory.sp-installed-mode-read", mode_read, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI,
     .meta = &accu_meta_2504},
    {0},
};
