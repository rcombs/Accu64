#include "accu64.h"
#include "cpu/count_phase.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_vi.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "refresh_hw.h"
#include "ri_first_blank_layout.h"
#include "ri_bank_train.h"
#include "ri_vi_blank_layout.h"
#include "ri_vi_blank_setup.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <stddef.h>

enum {
    ID = 4169, MAGIC = 0x52465031, /* RFP1 */
    RI = 0xa4700010u, BANK = 0x10000, ENABLE = 0x20000,
    CUT = 32, CUTS = 2 * CUT + 3, MODES = 5, PREFIXES = 2, ARMS = 5,
    COMPACT = MODES * PREFIXES * ARMS, SCOPED = CUTS * ARMS * 2,
    BAD_SETUP = 1, BAD_DATA = 2, BAD_GATE = 4, BAD_BANK = 8, BAD_TRAIN = 16, BAD_RELATION = 32,
};
enum { NONE, VI_SINGLE, RI_SINGLE, VI_TRAIN, RI_TRAIN };

struct tap { uint32_t lo, value, hi; };
struct edge { struct tap before, after; };
struct trace {
    struct edge pre[3], post[2];
    struct tap before, after, mid, blank, beam, beam_after, prefix[2], bridge[3], shot[3];
    uint32_t stamp[6], target, gate, complete, mode, control;
    int32_t cut;
    uint32_t bank, origin, with_prefix, arm;
};
struct row { uint32_t flags, clocks, category; int32_t open_cpu; struct trace t; };
struct packet {
    uint32_t magic, version, stride, profile, count, errors, elapsed, origin, initial, final;
    uint32_t control, h_start, v_start, h_sync, v_sync, leap;
    struct row rows[SCOPED];
};
#define CODE ACCU_SCRATCH(grant_release_code)
#define WORK ((struct trace *)ACCU_SCRATCH(cache_pressure_live))
#define REPORT ((struct packet *)UncachedAddr(ACCU_SCRATCH(probe_packet)))

extern const uint32_t rfp_image[], rfp_probe1[], rfp_probe2[], rfp_probe3[];
extern const uint32_t rfp_prefix[], rfp_prefix_ri[], rfp_prefix_vi[], rfp_ops[];

_Static_assert(offsetof(struct trace, pre) == RFP_PRE && offsetof(struct trace, post) == RFP_POST &&
               offsetof(struct trace, before) == RFP_BEFORE && offsetof(struct trace, mid) == RFP_MID &&
               offsetof(struct trace, blank) == RFP_BLANK && offsetof(struct trace, beam) == RFP_BEAM &&
               offsetof(struct trace, bridge) == RFP_BRIDGE && offsetof(struct trace, shot) == RFP_SHOTS &&
               offsetof(struct trace, stamp) == RFP_STAMPS && offsetof(struct trace, complete) == RFP_COMPLETE &&
               offsetof(struct trace, arm) == RFP_ARM && sizeof(struct row) == 368 &&
               offsetof(struct packet, rows) == 64 && sizeof(struct packet) <= ACCU_probe_packet_BYTES &&
               sizeof(struct trace) <= RFP_STACK && RFP_STACK + 80 <= ACCU_cache_pressure_live_BYTES &&
               RFP_CODE_BYTES <= ACCU_grant_release_code_BYTES, "RFP1 trace, worker and packet placement");

static bool timed(struct tap tap, unsigned limit)
{
    return tap.hi - tap.lo > 0 && tap.hi - tap.lo <= limit;
}

static bool valid_ri(struct tap tap, uint32_t initial)
{
    return timed(tap, 48) && !((tap.value ^ initial) & ~(uint32_t)BANK);
}

static bool valid_edge(struct edge e, uint32_t initial)
{
    return valid_ri(e.before, initial) && valid_ri(e.after, initial) &&
           (e.before.value ^ e.after.value) == BANK &&
           e.after.hi - e.before.lo <= 180 && e.after.lo - e.before.hi < 180;
}

/* The Count at the next opening is read one CPU clock after the
   preceding closing stamp. That difference gives the closing half
   for each poll even inside the tightly spaced train. */
static unsigned poll_cycles(const struct trace *t, unsigned cycles, unsigned half, unsigned *slow)
{
    const unsigned phase = accu_count_phase_elapsed(t->stamp[2], t->origin, half);
    if (t->shot[0].lo - t->stamp[2] != half)
        return BAD_GATE;
    unsigned elapsed = 1, lo_half = 1 - half;
    *slow = 0;
    for (unsigned i = 0; i < 3; ++i) {
        const struct tap s = t->shot[i];
        const uint32_t next = i < 2 ? t->shot[i + 1].lo : t->stamp[3];
        const uint32_t hi_half = next - s.hi;
        if (hi_half > 1)
            return BAD_GATE;
        const unsigned duration = 2 * (s.hi - s.lo) + hi_half - lo_half;
        const bool active = t->arm >= VI_TRAIN || (i == 1 && t->arm);
        if (active) {
            const unsigned residue = (phase + elapsed) % 3;
            const unsigned quiet = residue == 0 ? 26 : 25;
            const unsigned alternate = residue == 1 ? 26 : 27;
            if (duration == quiet + 3 || duration == alternate + 3)
                *slow |= 1u << i;
            else if (duration != quiet && duration != alternate)
                return BAD_DATA;
        } else if (duration != 3) {
            return BAD_DATA;
        }
        elapsed += duration + 1;
        lo_half = 1 - hi_half;
    }
    return elapsed == cycles ? 0 : BAD_GATE;
}

static struct observation window(struct tap before, struct tap after, int slot, uint32_t base)
{
    return (struct observation){slot, (int32_t)(before.lo - base), (int32_t)(after.hi - base)};
}

static bool train(const struct trace *t, struct observation subject)
{
    const int first = t->mode == RFP_STOPPED ? -6 : -3;
    const uint32_t base = t->target;
    const struct observation edges[] = {
        window(t->pre[0].before, t->pre[0].after, first, base),
        window(t->pre[1].before, t->pre[1].after, first + 1, base),
        window(t->pre[2].before, t->pre[2].after, first + 2, base),
        subject,
        window(t->post[0].before, t->post[0].after, 1, base),
        window(t->post[1].before, t->post[1].after, 2, base),
    };
    struct period_fit period = {{RFP_PERIOD - 2, 1}, {RFP_PERIOD + 2, 1}};
    return fit(&period, edges, sizeof edges / sizeof *edges);
}

static unsigned grade_relation(struct row *r, unsigned slow)
{
    const struct trace *const t = &r->t;
    const bool ri = t->arm == RI_SINGLE || t->arm == RI_TRAIN;
    struct observation edge = window(t->before, t->after, 0, t->target);
    unsigned held_old = 0;
    bool seen_new = false;
    if (ri)
        for (unsigned i = 0; i < 3; ++i) {
            if (t->arm == RI_SINGLE && i != 1)
                continue;
            const struct tap s = t->shot[i];
            if (s.value == t->before.value) {
                if (seen_new)
                    return BAD_RELATION;
                const int32_t lo = s.lo - t->target;
                if (lo > edge.lo)
                    edge.lo = lo;
                held_old |= slow & (1u << i);
            } else {
                seen_new = true;
                const int32_t hi = s.hi - t->target;
                if (hi < edge.hi)
                    edge.hi = hi;
            }
        }

    /* An interlocked RI poll that returns the old bit suppresses the
       selected toggle. A slow read that returns the new bit can have
       overlapped service of an already accepted refresh opportunity.
       In both cases the subsequent slots keep the original period. */
    if (held_old) {
        if (seen_new || t->after.value != t->before.value || t->mid.value != t->before.value)
            return BAD_RELATION;
        for (unsigned i = 0; i < 3; ++i)
            if (held_old & (1u << i)) {
                const struct observation candidate = window(t->shot[i], t->shot[i], 0, t->target);
                if (train(t, candidate))
                    return 0;
            }
        return BAD_TRAIN;
    }
    if ((t->after.value ^ t->before.value) != BANK || t->mid.value != t->after.value)
        return BAD_RELATION;
    return train(t, edge) ? 0 : BAD_TRAIN;
}

static unsigned grade(struct row *r, uint32_t initial)
{
    const struct trace *const t = &r->t;
    if (!t->complete)
        return BAD_SETUP;
    unsigned error = 0;
    if (!accu_count_phase_cycles(t->stamp, &r->clocks))
        return BAD_GATE;
    const unsigned half = t->stamp[1] - t->stamp[0] - 1;
    r->open_cpu = 2 * (int32_t)(t->stamp[2] - t->target) + (int32_t)half;

    const unsigned beam_before = t->beam.value & 0x3fe;
    const unsigned beam_after = t->beam_after.value & 0x3fe;
    if (!timed(t->beam, 100) || !timed(t->beam_after, 48) ||
        beam_before < 16 || beam_before > 466 ||
        (t->control ? beam_after <= beam_before || beam_after >= 525 : beam_after != 0) ||
        !timed(t->blank, 54) || t->blank.value != t->control ||
        t->blank.lo - t->gate > 16 || t->before.lo - t->blank.hi >= 8 * RFP_PERIOD ||
        t->stamp[0] - t->before.hi >= t->after.lo - t->before.hi ||
        t->stamp[5] - t->before.hi >= t->after.lo - t->before.hi ||
        r->open_cpu != t->cut + 3)
        error |= BAD_GATE;
    for (unsigned i = 0; i < 2; ++i) {
        const struct tap p = t->prefix[i];
        if (!timed(p, 64) || (t->with_prefix ? (p.value ^ initial) & ~(uint32_t)BANK
                                           : (p.value & ~1u) > RVB_V_SYNC))
            error |= BAD_DATA;
    }
    if (t->prefix[1].hi - t->prefix[0].lo > 420 ||
        t->blank.lo - t->prefix[1].hi >= 700)
        error |= BAD_GATE;

    for (unsigned i = 0; i < 3; ++i) {
        const struct tap s = t->shot[i];
        const bool active = t->arm >= VI_TRAIN || (i == 1 && t->arm);
        const bool ri = t->arm == RI_SINGLE || t->arm == RI_TRAIN;
        if (!timed(s, 48) || (active ? (ri ? (s.value ^ initial) & ~(uint32_t)BANK
                                           : (s.value & ~1u) > RVB_V_SYNC) : s.value != 0))
            error |= BAD_DATA;
        if (!valid_edge(t->pre[i], initial) ||
            (i && t->pre[i].before.value != t->pre[i - 1].after.value))
            error |= BAD_BANK;
    }
    if ((t->pre[0].after.value & BANK) != t->bank ||
        !valid_ri(t->before, initial) || !valid_ri(t->after, initial) || !valid_ri(t->mid, initial) ||
        t->before.lo - (t->target - 256) > 16 || t->after.lo - (t->target + 256) > 16 ||
        t->mid.lo - (t->target + RFP_PERIOD / 2) > 16)
        error |= BAD_BANK;
    uint32_t previous = t->pre[2].after.value;
    if (t->mode == RFP_STOPPED)
        for (unsigned i = 0; i < 3; ++i) {
            if (!valid_ri(t->bridge[i], initial) || (previous ^ t->bridge[i].value) != BANK)
                error |= BAD_BANK;
            previous = t->bridge[i].value;
        }
    if (t->before.value != previous)
        error |= BAD_BANK;
    previous = t->mid.value;
    for (unsigned i = 0; i < 2; ++i) {
        const struct edge e = t->post[i];
        if (!valid_edge(e, initial) || e.before.value != previous)
            error |= BAD_BANK;
        previous = e.after.value;
    }
    r->category = t->before.value != t->after.value ? 0 : t->after.value != t->mid.value ? 1 : 2;
    unsigned slow;
    error |= poll_cycles(t, r->clocks, half, &slow);
    if (!error)
        error |= grade_relation(r, slow);
    return error;
}

static void measure(struct packet *p, unsigned mode, unsigned prefix, unsigned arm, unsigned bank, int cut)
{
    const uint32_t *const slots[] = {rfp_probe1, rfp_probe2, rfp_probe3};
    volatile uint32_t *const code = UncachedAddr(CODE);
    const bool ri = arm == RI_SINGLE || arm == RI_TRAIN;
    for (unsigned i = 0; i < 3; ++i)
        code[slots[i] - rfp_image] = arm >= VI_TRAIN || (i == 1 && arm) ? rfp_ops[2 * i + !ri] : 0;
    code[rfp_prefix - rfp_image] = prefix ? *rfp_prefix_ri : *rfp_prefix_vi;
    __asm__ volatile("sync" ::: "memory");
    inst_cache_hit_invalidate(CODE, RFP_CODE_BYTES);
    *WORK = (struct trace){.mode = mode, .control = mode < 2 ? RVB_ACTIVE : 0, .cut = cut,
                           .bank = bank * BANK, .origin = p->origin, .with_prefix = prefix, .arm = arm};
    ((void (*)(struct trace *, void *))CODE)(WORK, CODE);
    struct row *const r = &p->rows[p->count++];
    *r = (struct row){.t = *WORK};
    r->flags = grade(r, p->initial);
    p->errors |= r->flags;
}

static void first_blank(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    uint32_t origin;
    if (accu_refresh_devices_busy() || !accu_guard_rcp_origin(&origin)) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);

    struct packet *const p = REPORT;
    const unsigned profile = accu_test_argument();
    const uint32_t start = TICKS_READ();
    *p = (struct packet){.magic = MAGIC, .version = 1, .stride = sizeof(struct row), .profile = profile,
                         .origin = origin, .initial = refresh_read(RI)};
    volatile uint32_t *const vi = (void *)0xa4400000u;
    rvb_configure_video(vi);
    if (!(p->initial & ENABLE) || !accu_vi_start_scanout(RVB_ACTIVE, 0, RVB_V_EMPTY)) {
        p->errors = BAD_SETUP;
    } else {
        accu_install_code(CODE, rfp_image, RFP_CODE_BYTES);
        const unsigned count = profile ? SCOPED : COMPACT;
        const unsigned scenario = profile ? (profile - 1) / 2 : 0;
        for (unsigned i = 0; i < count; ++i) {
            const unsigned j = profile && !(profile & 1) ? count - 1 - i : i;
            const unsigned arm = j % ARMS;
            const unsigned mode = profile ? scenario / PREFIXES : j / (ARMS * PREFIXES);
            const unsigned prefix = profile ? scenario % PREFIXES : j / ARMS % PREFIXES;
            const unsigned slot = j / (ARMS * 2);
            const int cut = !profile ? 0 : !slot ? -RFP_FAR : slot == CUTS - 1 ? RFP_FAR : (int)slot - CUT - 1;
            const unsigned bank = profile ? j / ARMS % 2 : (mode + prefix + arm) & 1;
            measure(p, mode, prefix, arm, bank, cut);
            if (p->errors & BAD_SETUP)
                break;
        }
    }
    p->control = vi[0];
    p->h_start = vi[9];
    p->v_start = vi[10];
    p->h_sync = vi[7];
    p->v_sync = vi[6];
    p->leap = vi[8];
    p->final = refresh_read(RI);
    if (p->control != RVB_ACTIVE || p->h_start || p->v_start != RVB_V_EMPTY ||
        p->h_sync != RVB_H_SYNC || p->v_sync != RVB_V_SYNC || p->leap != RVB_LEAP ||
        ((p->initial ^ p->final) & ~(uint32_t)BANK) || accu_refresh_devices_busy())
        p->errors |= BAD_SETUP;
    p->elapsed = TICKS_READ() - start;
    accu_probe_capture(ID, p, offsetof(struct packet, rows) + p->count * sizeof(struct row));
    accu_exact(result, p->errors, 0);
}

static const struct accu_parameter_range ranges[] = {{1, 20, 1, "First-edge, running and later scopes with rival prefixes"}};
static const struct accu_parameters params = {.ranges = ranges, .range_count = 1};
const struct accu_test_meta accu_meta_4169 = {.parameters = &params};

ACCU_TEST_TABLE(accu_ri_first_blank_tests) = {
    {ID, "ri.first-blank-observer", first_blank,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4169},
    {0},
};
