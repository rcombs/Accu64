#include "fault.h"
#include "ri_pending_boundary_layout.h"

/* RPN1. Project one stock BANK fall from three idle edge observations.
   The projected edge, CPU use and both SP word observations remain
   separate. The BANK cadence gives a reference for the quiet CPU
   latency window. It does not timestamp external refresh service. */
enum {
    RPN_ID = 4031, RPN_MAGIC = 0x52504e31,
    RPN_REVERSE = 2,
    RPN_OWNER_RAM = 0x422800, RPN_OWNER_CROSS = 0x422000, RPN_CPU_RAM = 0x422f00,
    RPN_SP_SAME = 0x422f40, RPN_SP_CROSS = 0x422740, RPN_PRIME_RAM = 0x422fc0,
    RPN_RI_BANK = 0x10000, RPN_SP_MI = 1,
    RPN_OLD = 0x69d75eb8, RPN_CPU_TAG = 0x175c8e41, RPN_SP_TAG = 0x85ac7d33,
    RPN_OWNER_TAG = 0x714b9300, RPN_PRIME_TAG = 0x41a987e2,
    RPN_EMPTY = 0, RPN_OWNER_ONLY, RPN_QUEUED, RPN_ARRIVAL,
    RPN_EDGE = 0, RPN_CPU, RPN_PARKED_SHAM, RPN_JOINT, RPN_SHAM, RPN_OBSERVE, RPN_DONOR,
    RPN_HEAD = 0, RPN_TAIL, RPN_FULL, RPN_OFFER_MARKER, RPN_TAP_MARKER, RPN_WORD_BEFORE, RPN_WORD_AFTER,
    RPN_BAD_SETUP = 1, RPN_BAD_PHASE = 2, RPN_BAD_CPU = 4, RPN_BAD_SP = 8,
    RPN_BAD_GUARD = 16, RPN_BAD_RI = 32, RPN_BAD_CONTROL = 64,
    RPN_FIRST_TAP = 4,
    RPN_CAPACITY = 640,
};
enum { RPN_EDGE_BEFORE = -192, RPN_EDGE_AFTER = 192 };

static const int16_t rpn_ages[] = {-88, -64, -40, -24, -16, -12, -8, -4, 0, 4, 8, 12, 16, 24, 40, 64, 88};
static const uint16_t rpn_taps[] = {RPN_FIRST_TAP, 20, 48, 76, 112, 184, 256};
static const int16_t rpn_edge_ages[] = {RPN_EDGE_BEFORE, -64, -32, -16, 0, 16, 32, 64, RPN_EDGE_AFTER};
#define RPN_COUNT(a) (sizeof(a) / sizeof((a)[0]))

struct rpn_edge { uint32_t lo, hi, ri; };
struct rpn_trace {
    struct rpn_edge reference[3];
    uint32_t epoch, prime[3], owner[4], release[4], open[3], close[3], value;
    uint32_t irq[2];
    struct rpn_edge witness;
    uint32_t cause, rejects, have_irq_lo;
};
struct rpn_live {
    uint32_t target, prime, origin, phase;
    int32_t age;
    uint32_t path;
    struct rpn_trace trace;
    _Alignas(16) uint64_t saved[8];
};
struct rpn_plan {
    int16_t age;
    uint16_t offer, tap;
    uint8_t mode, geometry, phase, role, observer;
};
struct rpn_row {
    int32_t age;
    uint32_t mode, geometry, phase, role, observer, offer, tap, flags, source;
    uint32_t ri_before, ri_after, bank_before, bank_after;
    uint32_t sp_status, sp_pc, sp_mem, sp_dram, pending, ack, observed, data[2], tail, guard_errors;
    struct rpn_trace trace;
};
struct rpn_packet {
    uint32_t magic, version, stride, expected, count, flags, profile, elapsed, origin, code;
    uint32_t owner_pc, release_pc, demand_pc, live, rsp_offer, rsp_tap, rsp_break;
    uint32_t owner, cpu, prime, source[2], beam, control, h_start, v_start, h_sync, leap, ri, ri_mode, ri_select, ri_config, owner_cross;
    struct rpn_row rows[RPN_CAPACITY];
};

#define RPN_REPORT (*(struct rpn_packet *)ACCU_SCRATCH(probe_packet))
#define RPN_LIVE (*(struct rpn_live *)ACCU_SCRATCH(cache_pressure_live))

extern const uint32_t rpn_image[], rpn_end[], rpn_start_owner[], rpn_release[], rpn_load[];
extern const uint32_t rpn_anchor_start[], rpn_external_epoch[];
extern const uint32_t rpn_rsp[], rpn_rsp_end[], rpn_rsp_offer_entry[], rpn_rsp_tap_entry[];
extern const uint32_t rpn_rsp_offer[], rpn_rsp_tap[], rpn_rsp_break[];

_Static_assert(sizeof RPN_REPORT <= ACCU_probe_packet_BYTES && sizeof RPN_LIVE <= ACCU_cache_pressure_live_BYTES &&
    offsetof(struct rpn_live, trace.reference) == RPN_EDGES && offsetof(struct rpn_live, trace.epoch) == RPN_EPOCH &&
    offsetof(struct rpn_live, trace.open) == RPN_OPEN && offsetof(struct rpn_live, trace.close) == RPN_CLOSE &&
    offsetof(struct rpn_live, trace.witness) == RPN_WITNESS &&
    offsetof(struct rpn_live, trace.have_irq_lo) == RPN_HAVE_IRQ_LO &&
    offsetof(struct rpn_live, saved) == RPN_SAVE &&
    !(RPN_SAVE % 16) &&
    (RPN_SP_SAME ^ RPN_SP_CROSS) == 0x800 && RPN_OWNER_RAM + RPN_OWNER_BYTES < RPN_CPU_RAM &&
    (RPN_OWNER_RAM ^ RPN_OWNER_CROSS) == 0x800 && RPN_OWNER_CROSS + RPN_OWNER_BYTES < RPN_SP_CROSS &&
    RPN_SP_SAME + 8 < RPN_PRIME_RAM && RPN_PRIME_RAM < ACCU_EXPANSION_FIXTURE_END &&
    RPN_RSP_OWNER + RPN_OWNER_BYTES < RPN_RSP_FOLLOW &&
    sizeof(struct rpn_row) == 244 && offsetof(struct rpn_packet, rows) == 132,
    "RPN1 scratch placement, trace layout and private rows");
_Static_assert(RPN_COUNT(rpn_edge_ages) + 26 * RPN_COUNT(rpn_ages) +
               24 * RPN_COUNT(rpn_taps) <= RPN_CAPACITY, "RPN1 plan fits the packet");

static volatile uint32_t *const rpn_sp = (void *)0xa4040000u;
static volatile uint32_t *const rpn_pc = (void *)0xa4080000u;
static volatile uint32_t *const rpn_dmem = (void *)0xa4000000u;
static volatile uint32_t *const rpn_imem = (void *)0xa4001000u;
static volatile uint32_t *const rpn_mi = (void *)0xa4300000u;
static volatile const uint32_t *const rpn_ri = (void *)0xa4700000u;
static volatile const uint32_t *const rpn_vi = (void *)0xa4400000u;

static volatile uint32_t *rpn_ram(unsigned address)
{
    return (void *)(uintptr_t)(0xa0000000u | address);
}

static uint32_t rpn_pc_cpu(const uint32_t *label)
{
    return RPN_CODE + 4 * (label - rpn_image);
}

static unsigned rpn_pc_rsp(const uint32_t *label)
{
    return RPN_RSP_START + 4 * (label - rpn_rsp);
}

static bool rpn_sp_active(const struct rpn_row *r)
{
    return r->role >= RPN_JOINT;
}

static bool rpn_sp_only(const struct rpn_row *r)
{
    return r->role == RPN_DONOR || r->role == RPN_OBSERVE;
}

static bool rpn_owner_active(const struct rpn_row *r)
{
    return rpn_sp_active(r) && r->mode != RPN_EMPTY;
}

static bool rpn_follower_active(const struct rpn_row *r)
{
    return rpn_sp_active(r) && r->observer != RPN_OFFER_MARKER && r->mode != RPN_OWNER_ONLY;
}

static unsigned rpn_owner_address(const struct rpn_row *r)
{
    return r->geometry ? RPN_OWNER_CROSS : RPN_OWNER_RAM;
}

static void rpn_seed(void)
{
    const unsigned owners[] = {RPN_OWNER_RAM, RPN_OWNER_CROSS};
    for (unsigned side = 0; side < RPN_COUNT(owners); ++side) {
        volatile uint32_t *const data = rpn_ram(owners[side]);
        data[-1] = data[RPN_OWNER_BYTES / 4] = RPN_OLD;
        for (unsigned i = 0; i < RPN_OWNER_BYTES / 4; ++i)
            data[i] = RPN_OWNER_TAG ^ i;
    }
    for (unsigned i = 0; i < RPN_COUNT(RPN_REPORT.source); ++i) {
        volatile uint32_t *const p = rpn_ram(RPN_REPORT.source[i]);
        p[-1] = p[2] = RPN_OLD;
        p[0] = RPN_SP_TAG;
        p[1] = ~RPN_SP_TAG;
    }
    *rpn_ram(RPN_CPU_RAM) = RPN_CPU_TAG;
    *rpn_ram(RPN_PRIME_RAM) = RPN_PRIME_TAG;
    dma_barrier();
}

static void rpn_patch(const uint32_t *label, uint32_t instruction)
{
    accu_install_code((void *)(uintptr_t)rpn_pc_cpu(label), &instruction, sizeof instruction);
}

static void rpn_stage(const struct rpn_row *r)
{
    const bool donor = r->role == RPN_DONOR;
    const bool cpu_load = r->role == RPN_CPU || r->role == RPN_JOINT;
    rpn_patch(rpn_start_owner, rpn_owner_active(r) ? *rpn_start_owner : 0);
    rpn_patch(rpn_release, rpn_sp_active(r) ? *rpn_release : 0);
    rpn_patch(rpn_load, cpu_load ? *rpn_load : 0x00001825u); /* OR v1,zero,zero. */

    unsigned offer = *rpn_rsp_offer;
    if (!rpn_follower_active(r))
        offer = donor && r->observer == RPN_OFFER_MARKER ? 0x40862000u : 0; /* MTC0 r6,STATUS. */
    rpn_imem[rpn_pc_rsp(rpn_rsp_offer) / 4] = offer;
    unsigned tap = 0x00002825u;         /* OR r5,zero,zero. */
    if (r->observer == RPN_HEAD)
        tap = 0x8c050000u | RPN_RSP_FOLLOW;
    if (r->observer == RPN_TAIL)
        tap = 0x8c050000u | (RPN_RSP_OWNER + RPN_OWNER_BYTES - 4);
    if (r->observer == RPN_WORD_BEFORE)
        tap = 0x8c050000u | (RPN_RSP_OWNER + 1020);
    if (r->observer == RPN_WORD_AFTER)
        tap = 0x8c050000u | (RPN_RSP_OWNER + 1024);
    if (r->observer == RPN_FULL)
        tap = 0x40052800u;              /* MFC0 r5,DMA_FULL. */
    rpn_imem[rpn_pc_rsp(rpn_rsp_tap) / 4] = tap;
    rpn_dmem[RPN_RSP_SOURCE / 4] = r->source;
    rpn_dmem[RPN_RSP_ENTER / 4] = rpn_pc_rsp(rpn_rsp_offer_entry) - 4 * r->offer;
    rpn_dmem[RPN_RSP_OBSERVE / 4] = rpn_pc_rsp(rpn_rsp_tap_entry) - 4 * r->tap;
    rpn_dmem[RPN_RSP_WORD / 4] = RPN_OLD;
    for (unsigned i = 0; i <= RPN_OWNER_BYTES / 4 + 1; ++i)
        rpn_dmem[RPN_RSP_OWNER / 4 - 1 + i] = RPN_OLD;
    for (unsigned i = 0; i < 4; ++i)
        rpn_dmem[RPN_RSP_FOLLOW / 4 - 1 + i] = RPN_OLD;

    /* The CPU owner and RSP follower share the normal SP DMA registers. */
    rpn_sp[0] = RPN_RSP_OWNER;
    rpn_sp[1] = rpn_owner_address(r);
    rpn_sp[4] = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR_BREAK |
                SP_WSTATUS_CLEAR_SSTEP;
    *rpn_pc = RPN_RSP_START;
    dma_barrier();
}

static uint32_t rpn_half(const uint32_t stamp[3])
{
    return stamp[1] - stamp[0] - 1;
}

static bool rpn_stamp(const uint32_t stamp[3], unsigned phase)
{
    const uint32_t half = rpn_half(stamp);
    return half <= 1 && stamp[2] - stamp[0] == 4 &&
        2 * ((stamp[0] - RPN_REPORT.origin) % 3) + half == phase;
}

static uint32_t rpn_midpoint(struct rpn_edge edge)
{
    return edge.lo + (edge.hi - edge.lo) / 2;
}

static unsigned rpn_active_phase(const struct rpn_row *r)
{
    const struct rpn_trace *const t = &r->trace;
    if (t->prime[1] != RPN_PRIME_TAG || t->prime[2] - t->prime[0] > 44 ||
        !rpn_stamp(t->owner, r->phase) || !rpn_stamp(t->release, r->phase) ||
        t->release[0] - t->owner[0] < 25 || t->release[0] - t->owner[0] > 64)
        return RPN_BAD_PHASE;
    if (!rpn_sp_only(r) &&
        (!rpn_stamp(t->open, r->phase) || rpn_half(t->close) > 1 || t->close[2] - t->close[0] != 4 ||
         (int32_t)(t->open[0] - t->epoch) - r->age < -7 ||
         (int32_t)(t->open[0] - t->epoch) - r->age > 14))
        return RPN_BAD_PHASE;
    if (rpn_sp_only(r) && (!t->have_irq_lo || t->irq[1] - t->irq[0] > 12))
        return RPN_BAD_PHASE;
    return 0;
}

static unsigned rpn_phase(const struct rpn_row *r)
{
    const struct rpn_trace *const t = &r->trace;
    for (unsigned i = 0; i < RPN_COUNT(t->reference); ++i) {
        const struct rpn_edge e = t->reference[i];
        if (e.hi - e.lo > 92 || (e.ri & ~RPN_RI_BANK) != RPN_REPORT.ri ||
            !!(e.ri & RPN_RI_BANK) != !(i & 1))
            return RPN_BAD_PHASE;
        if (i) {
            const uint32_t delta = rpn_midpoint(e) - rpn_midpoint(t->reference[i - 1]);
            if (delta < 2900 || delta > 3050)
                return RPN_BAD_PHASE;
        }
    }
    if (r->role == RPN_EDGE) {
        const struct rpn_edge w = t->witness;
        const int32_t age = w.lo - t->epoch;
        if ((r->age == RPN_EDGE_BEFORE && !(w.ri & RPN_RI_BANK)) ||
            (r->age == RPN_EDGE_AFTER && (w.ri & RPN_RI_BANK)))
            return RPN_BAD_CONTROL;
        return ((w.ri & ~RPN_RI_BANK) != RPN_REPORT.ri || w.hi - w.lo > 92 ||
                age < r->age || age > r->age + 12) ? RPN_BAD_PHASE : 0;
    }
    return rpn_active_phase(r);
}

static unsigned rpn_check_sp(const struct rpn_row *r)
{
    const bool owner = rpn_owner_active(r);
    const bool follower = rpn_follower_active(r);
    const bool active = rpn_sp_active(r);
    const unsigned end = rpn_owner_address(r) + (owner ? RPN_OWNER_BYTES : 0);
    const unsigned local = owner ? RPN_RSP_OWNER + RPN_OWNER_BYTES : RPN_RSP_OWNER;
    if ((r->sp_status & 15) != (active ? 3 : 1) ||
        r->sp_pc != (active ? RPN_REPORT.rsp_break + 4 : RPN_RSP_START) ||
        (follower ? r->sp_dram != r->source + 8 || r->sp_mem != RPN_RSP_FOLLOW + 8 :
         owner && (r->sp_dram != end || r->sp_mem != local)) ||
        !!(r->pending & RPN_SP_MI) != active || r->ack & RPN_SP_MI ||
        (active && !(r->trace.cause & 0x400)))
        return RPN_BAD_SP;
    if (r->data[0] != (follower ? RPN_SP_TAG : RPN_OLD) ||
        r->data[1] != (follower ? ~RPN_SP_TAG : RPN_OLD))
        return RPN_BAD_SP;
    if (active && r->observer == RPN_HEAD && r->observed != RPN_OLD &&
        !(follower && r->observed == RPN_SP_TAG))
        return RPN_BAD_SP;
    if (active && r->observer == RPN_TAIL && r->observed != RPN_OLD &&
        !(owner && r->observed == r->tail))
        return RPN_BAD_SP;
    if (active && r->observer == RPN_FULL && r->observed > (owner && follower))
        return RPN_BAD_SP;
    if (active && (r->observer == RPN_WORD_BEFORE || r->observer == RPN_WORD_AFTER)) {
        const unsigned i = r->observer == RPN_WORD_BEFORE ? 255 : 256;
        if (r->observed != RPN_OLD && r->observed != (RPN_OWNER_TAG ^ i))
            return RPN_BAD_SP;
    }
    /* Establish the pending-follower starting state independently of
       the cuts near the projected boundary, which remain observational. */
    if (r->role == RPN_OBSERVE && r->mode == RPN_QUEUED && r->tap == RPN_FIRST_TAP &&
        ((r->observer == RPN_FULL && r->observed != 1) ||
         ((r->observer == RPN_HEAD || r->observer == RPN_TAIL) && r->observed != RPN_OLD)))
        return RPN_BAD_CONTROL;
    return 0;
}

static bool rpn_prepare_visit(struct rpn_row *r)
{
    const bool active = rpn_sp_active(r);
    if ((rpn_sp[4] & (SP_STATUS_HALTED | SP_STATUS_DMA_FULL | SP_STATUS_DMA_BUSY)) != SP_STATUS_HALTED ||
        rpn_mi[2] & RPN_SP_MI) {
        r->flags = RPN_BAD_SETUP;
        return false;
    }
    rpn_stage(r);
    RPN_LIVE = (struct rpn_live){.target = 0xa0000000u | RPN_CPU_RAM,
        .prime = 0xa0000000u | RPN_PRIME_RAM, .origin = RPN_REPORT.origin,
        .phase = (r->phase + 2) % 6, .age = r->age, /* The shared gate selects the last Count stamp. */
        .path = r->role == RPN_EDGE ? RPN_PATH_EDGE : rpn_sp_only(r) ? RPN_PATH_SP_ONLY :
                active ? RPN_PATH_LIVE : RPN_PATH_PARKED};
    r->ri_before = rpn_ri[4];
    r->bank_before = rpn_ri[7];
    return true;
}

static unsigned rpn_launch(void)
{
    typedef unsigned (*rpn_runner)(struct rpn_live *);
    return ((rpn_runner)(uintptr_t)RPN_CODE)(&RPN_LIVE);
}

static void rpn_readback(struct rpn_row *r, bool wait)
{
    /* Terminal DMA and halt checks follow the live sampler and its
       independent word/IRQ have already been recorded. No RI polls. */
    const uint32_t start = TICKS_READ();
    const unsigned mask = SP_STATUS_HALTED | SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL;
    while (wait && (rpn_sp[4] & mask) != SP_STATUS_HALTED && TICKS_READ() - start < 1024) {}
    r->sp_status = rpn_sp[4];
    r->sp_pc = *rpn_pc;
    r->sp_mem = rpn_sp[0];
    r->sp_dram = rpn_sp[1];
    r->pending = rpn_mi[2];
    r->observed = rpn_dmem[RPN_RSP_WORD / 4];
    r->data[0] = rpn_dmem[RPN_RSP_FOLLOW / 4];
    r->data[1] = rpn_dmem[RPN_RSP_FOLLOW / 4 + 1];
    r->tail = rpn_dmem[(RPN_RSP_OWNER + RPN_OWNER_BYTES) / 4 - 1];
}

static void rpn_finish_visit(struct rpn_row *r, unsigned phase_flags)
{
    const bool owner = rpn_owner_active(r);
    r->ri_after = rpn_ri[4];
    r->bank_after = rpn_ri[7];
    rpn_sp[4] = SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_BROKE;
    dma_barrier();
    r->ack = rpn_mi[2];
    r->flags |= phase_flags | rpn_check_sp(r);

    if (r->role != RPN_EDGE && !rpn_sp_only(r)) {
        const uint32_t word = r->role == RPN_CPU || r->role == RPN_JOINT ? RPN_CPU_TAG : 0;
        if (r->trace.value != word || r->trace.close[0] - r->trace.open[0] > 768)
            r->flags |= RPN_BAD_CPU;
    }
    if (((r->ri_before ^ RPN_REPORT.ri) | (r->ri_after ^ RPN_REPORT.ri)) & ~RPN_RI_BANK)
        r->flags |= RPN_BAD_RI;
    if (rpn_dmem[RPN_RSP_OWNER / 4 - 1] != RPN_OLD ||
        rpn_dmem[(RPN_RSP_OWNER + RPN_OWNER_BYTES) / 4] != RPN_OLD ||
        rpn_dmem[RPN_RSP_FOLLOW / 4 - 1] != RPN_OLD || rpn_dmem[RPN_RSP_FOLLOW / 4 + 2] != RPN_OLD ||
        rpn_ram(r->source)[-1] != RPN_OLD || rpn_ram(r->source)[2] != RPN_OLD ||
        rpn_ram(rpn_owner_address(r))[-1] != RPN_OLD ||
        rpn_ram(rpn_owner_address(r))[RPN_OWNER_BYTES / 4] != RPN_OLD)
        r->guard_errors |= 1;
    for (unsigned i = 0; i < RPN_OWNER_BYTES / 4; ++i)
        if (rpn_dmem[RPN_RSP_OWNER / 4 + i] != (owner ? RPN_OWNER_TAG ^ i : RPN_OLD))
            r->guard_errors |= 2;
    if (r->guard_errors)
        r->flags |= RPN_BAD_GUARD;
}

static void rpn_visit(struct rpn_row *r)
{
    if (!rpn_prepare_visit(r))
        return;
    const unsigned error = rpn_launch();
    r->trace = RPN_LIVE.trace;
    if (error) {
        r->flags = RPN_BAD_SETUP;
        return;
    }
    rpn_readback(r, true);
    rpn_finish_visit(r, rpn_phase(r));
}

static unsigned rpn_offer_delay(unsigned mode, int age)
{
    /* RSP slots are 3/4 Count before SP stalls. Time is measured by a
       matched marker; the programming conversion is only a sweep grid. */
    return mode == RPN_EMPTY || mode == RPN_ARRIVAL ? 4 * (age + 108) / 3 : 52;
}

static void rpn_add(struct rpn_plan *plan, unsigned *n, unsigned role, unsigned mode, unsigned geometry,
                    unsigned phase, int age, unsigned offer, unsigned tap, unsigned observer)
{
    plan[(*n)++] = (struct rpn_plan){age, offer, tap, mode, geometry, phase, role, observer};
}

static unsigned rpn_plan(struct rpn_plan *plan, bool compact)
{
    unsigned n = 0;
    for (unsigned i = 0; i < RPN_COUNT(rpn_edge_ages); ++i) {
        const int age = rpn_edge_ages[i];
        if (!compact || age == RPN_EDGE_BEFORE || age == RPN_EDGE_AFTER)
            rpn_add(plan, &n, RPN_EDGE, RPN_EMPTY, 0, 0, age, 0, 0, RPN_HEAD);
    }

    for (unsigned i = 0; i < RPN_COUNT(rpn_ages); ++i) {
        const int age = rpn_ages[i];
        if (compact && age != -88 && age != 0 && age != 88)
            continue;
        const unsigned phase = !age ? 2 : 2 * (i & 1);
        rpn_add(plan, &n, RPN_CPU, RPN_EMPTY, 0, phase, age, 0, 0, RPN_HEAD);
        rpn_add(plan, &n, RPN_PARKED_SHAM, RPN_EMPTY, 0, phase, age, 0, 0, RPN_HEAD);
        for (unsigned geometry = 0; geometry < (compact ? 1u : 2u); ++geometry)
            for (unsigned mode = 0; mode <= RPN_ARRIVAL; ++mode) {
                const unsigned offer = rpn_offer_delay(mode, age);
                const unsigned observer = mode == RPN_OWNER_ONLY ? RPN_TAIL : RPN_HEAD;
                rpn_add(plan, &n, RPN_JOINT, mode, geometry, phase, age, offer, 80, observer);
                rpn_add(plan, &n, RPN_SHAM, mode, geometry, phase, age, offer, 80, observer);
                if (!compact && (i & 1) == 0)
                    rpn_add(plan, &n, RPN_DONOR, mode, geometry, phase, age, offer, 80, RPN_OFFER_MARKER);
            }
    }
    /* Independent local observations on either side of the projected
       fall. The owner-only path uses the same offer slot with RD_LEN annulled. */
    for (unsigned geometry = 0; geometry < (compact ? 1u : 2u); ++geometry)
        for (unsigned i = 0; i < RPN_COUNT(rpn_taps); ++i) {
            if (compact && i != 0 && i != RPN_COUNT(rpn_taps) - 1)
                continue;
            const unsigned tap = rpn_taps[i];
            rpn_add(plan, &n, RPN_OBSERVE, RPN_OWNER_ONLY, geometry, 0, 0, 52, tap, RPN_TAIL);
            rpn_add(plan, &n, RPN_OBSERVE, RPN_QUEUED, geometry, 0, 0, 52, tap, RPN_FULL);
            rpn_add(plan, &n, RPN_OBSERVE, RPN_QUEUED, geometry, 0, 0, 52, tap, RPN_TAIL);
            rpn_add(plan, &n, RPN_OBSERVE, RPN_QUEUED, geometry, 0, 0, 52, tap, RPN_HEAD);
            rpn_add(plan, &n, RPN_OBSERVE, RPN_EMPTY, geometry, 0, 0, 52, tap, RPN_HEAD);
            rpn_add(plan, &n, RPN_DONOR, RPN_QUEUED, geometry, 0, 0, 52, tap, RPN_TAP_MARKER);
            if (!compact) {
                rpn_add(plan, &n, RPN_DONOR, RPN_OWNER_ONLY, geometry, 0, 0, 52, tap, RPN_TAP_MARKER);
                rpn_add(plan, &n, RPN_DONOR, RPN_EMPTY, geometry, 0, 0, 52, tap, RPN_TAP_MARKER);
                rpn_add(plan, &n, RPN_OBSERVE, RPN_OWNER_ONLY, geometry, 0, 0, 52, tap, RPN_WORD_BEFORE);
                rpn_add(plan, &n, RPN_OBSERVE, RPN_OWNER_ONLY, geometry, 0, 0, 52, tap, RPN_WORD_AFTER);
                rpn_add(plan, &n, RPN_OBSERVE, RPN_QUEUED, geometry, 0, 0, 52, tap, RPN_WORD_BEFORE);
                rpn_add(plan, &n, RPN_OBSERVE, RPN_QUEUED, geometry, 0, 0, 52, tap, RPN_WORD_AFTER);
            }
        }
    return n;
}

static void rpn_capture(struct accu_result *result)
{
    RPN_REPORT.elapsed = TICKS_READ() - RPN_REPORT.elapsed;
    if ((rpn_ri[4] & ~RPN_RI_BANK) != RPN_REPORT.ri ||
        rpn_ri[0] != RPN_REPORT.ri_mode || rpn_ri[3] != RPN_REPORT.ri_select ||
        rpn_ri[1] != RPN_REPORT.ri_config) {
        RPN_REPORT.flags |= RPN_BAD_RI;
        accu_exact(result, RPN_REPORT.flags, 0);
    }
    accu_probe_capture(RPN_ID, &RPN_REPORT, offsetof(struct rpn_packet, rows) +
                       RPN_REPORT.count * sizeof(struct rpn_row));
}

#include "ri_pending_refresh.inc"

static void rpn_run(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    const unsigned profile = accu_test_argument();
    if (profile == RPR_FORWARD || profile == RPR_REVERSE) {
        rpr_run(result, profile);
        return;
    }
    const uint32_t entry = TICKS_READ();
    struct rpn_plan plan[RPN_CAPACITY];
    const unsigned n = rpn_plan(plan, !profile);
    RPN_REPORT = (struct rpn_packet){.magic = RPN_MAGIC, .version = 4, .profile = profile,
        .stride = sizeof(struct rpn_row), .expected = n, .elapsed = entry, .code = RPN_CODE,
        .owner_pc = rpn_pc_cpu(rpn_start_owner), .release_pc = rpn_pc_cpu(rpn_release),
        .demand_pc = rpn_pc_cpu(rpn_load), .live = (uintptr_t)&RPN_LIVE,
        .rsp_offer = rpn_pc_rsp(rpn_rsp_offer), .rsp_tap = rpn_pc_rsp(rpn_rsp_tap),
        .rsp_break = rpn_pc_rsp(rpn_rsp_break), .owner = RPN_OWNER_RAM, .cpu = RPN_CPU_RAM,
        .prime = RPN_PRIME_RAM, .source = {RPN_SP_SAME, RPN_SP_CROSS},
        .ri = rpn_ri[4] & ~RPN_RI_BANK, .ri_mode = rpn_ri[0], .ri_select = rpn_ri[3],
        .ri_config = rpn_ri[1], .owner_cross = RPN_OWNER_CROSS};
    accu_after_cleanup(rpn_capture);
    const unsigned bytes = 4 * (rpn_end - rpn_image);
    if (n > RPN_CAPACITY || bytes > ACCU_cache_pressure_code_BYTES || rpn_pc_rsp(rpn_rsp_end) > 4096 ||
        RPN_REPORT.ri != BASE || (RPN_REPORT.ri_mode & 3) != MODE_NORMAL || accu_refresh_devices_busy() ||
        !accu_guard_rcp_origin(&RPN_REPORT.origin)) {
        RPN_REPORT.flags = RPN_BAD_SETUP;
        goto done;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    if (!accu_probe_quiet_ntsc_video()) {
        RPN_REPORT.flags = RPN_BAD_SETUP;
        goto done;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    rpn_mi[3] = 0x556;
    RPN_REPORT.beam = rpn_vi[4];
    RPN_REPORT.control = rpn_vi[0];
    RPN_REPORT.h_start = rpn_vi[9];
    RPN_REPORT.v_start = rpn_vi[10];
    RPN_REPORT.h_sync = rpn_vi[7];
    RPN_REPORT.leap = rpn_vi[8];
    if ((RPN_REPORT.control & 3) || RPN_REPORT.h_start || RPN_REPORT.v_start != 0x03ff0000) {
        RPN_REPORT.flags = RPN_BAD_SETUP;
        goto done;
    }
    rpn_seed();
    accu_install_code((void *)(uintptr_t)RPN_CODE, rpn_image, bytes);
    for (unsigned i = 0; i < (unsigned)(rpn_rsp_end - rpn_rsp); ++i)
        rpn_imem[RPN_RSP_START / 4 + i] = rpn_rsp[i];
    dma_barrier();

    for (unsigned i = 0; i < n; ++i) {
        const struct rpn_plan *const p = &plan[profile == RPN_REVERSE ? n - 1 - i : i];
        struct rpn_row *const r = &RPN_REPORT.rows[RPN_REPORT.count++];
        *r = (struct rpn_row){.age = p->age, .mode = p->mode, .geometry = p->geometry, .phase = p->phase,
            .role = p->role, .observer = p->observer, .offer = p->offer, .tap = p->tap,
            .source = RPN_REPORT.source[p->geometry]};
        rpn_visit(r);
        RPN_REPORT.flags |= r->flags;
        if (r->flags & RPN_BAD_SETUP)
            break;
    }

done:
    if (RPN_REPORT.count != RPN_REPORT.expected && !RPN_REPORT.flags)
        RPN_REPORT.flags = RPN_BAD_SETUP;
    accu_exact(result, RPN_REPORT.flags, 0);
}
