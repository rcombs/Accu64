/* A single warmed LW measures its own return. The BANK reads surrounding
   that opportunity supply the reference independently of the timed word. */
#include "ri_own_strobe_fit.h"

enum {
    ROS_FORWARD = 13, ROS_REVERSE, ROS_LONG_LINE, ROS_MAGIC = 0x524f5331, /* ROS1 */
};
enum { ROS_REFRESH, ROS_SELECT, ROS_VI, ROS_MI, ROS_RESIDENT, ROS_SHAM, ROS_ARMS,
       ROS_MARKER = ROS_ARMS };
enum {
    ROS_PHASES = 6, ROS_QUIET = -480, ROS_FIRST = -24, ROS_LAST = 16,
    ROS_WIDE_FIRST = -16, ROS_WIDE_LAST = 12,
    ROS_MARKER_FIRST = -24, ROS_MARKER_LAST = 0, ROS_MARKERS = ROS_MARKER_LAST - ROS_MARKER_FIRST + 1,
    ROS_QUIET_ROWS = 2 * ROS_PHASES * ROS_ARMS,
    ROS_ROWS = ROS_QUIET_ROWS + 4 * (ROS_LAST - ROS_FIRST + 1) * ROS_ARMS + 4 * ROS_MARKERS,
    ROS_CONSTRAINTS = ROS_QUIET_ROWS / 2 + 12 * (ROS_LAST - ROS_FIRST + 1) + 4 * ROS_MARKERS,
    ROS_MI_VERSION = 0xa4300004u, ROS_ISSUE = 9, ROS_PRIME_LEAD = 600,
    ROS_BAD_TRAIN = 32, ROS_BAD_HOLDOUT = 64,
};
struct ros_visit {
    struct demand_visit demand;
    uint32_t period, arm, holdout;
};
struct ros_packet {
    uint32_t magic, version, profile, expected, complete, flags, elapsed, origin;
    uint32_t code, slot, ri, ri_after, select, mi, control, horizontal, vertical, leap, h_start, v_start;
    struct ros_visit rows[ROS_ROWS];
};

static const uintptr_t ros_ports[ROS_ARMS] = {
    RI_REFRESH, RI_SELECT, 0xa4400000u, ROS_MI_VERSION, RBH_DATA, RBH_DATA,
};
extern const uint32_t ros_sampler[], ros_load[], ros_no_load[];

_Static_assert(sizeof(struct ros_visit) == 220 &&
               offsetof(struct ros_visit, period) == RCD_SLOT_VALUE &&
               offsetof(struct ros_packet, rows) == 80 &&
               sizeof(struct ros_packet) + ROS_CONSTRAINTS * sizeof(struct ros_constraint)
                   <= ACCU_probe_packet_BYTES, "ROS1 packet and fit workspace");

static bool ros_park_and_stop(unsigned horizontal)
{
    accu_probe_park_ntsc_video();
    rbh_vi[7] = horizontal;
    rbh_vi[8] = horizontal << 16 | horizontal;
    if (!accu_vi_start_scanout(RBH_CONTROL, 0, RBH_EMPTY))
        return false;
    accu_vi_stop_scanout();
    return true;
}

static bool ros_video(volatile struct ros_packet *p, unsigned horizontal)
{
    if (!ros_park_and_stop(horizontal))
        return false;
    p->control = rbh_vi[0];
    p->horizontal = rbh_vi[7];
    p->vertical = rbh_vi[6];
    p->leap = rbh_vi[8];
    p->h_start = rbh_vi[9];
    p->v_start = rbh_vi[10];
    return !p->control && p->horizontal == horizontal && p->vertical == 525 &&
           p->leap == (horizontal << 16 | horizontal) && !p->h_start && p->v_start == RBH_EMPTY;
}

static unsigned ros_grade(volatile struct ros_packet *p, volatile struct ros_visit *v)
{
    const volatile struct demand_trace *const s = &v->demand.trace;
    if (!s->stage)
        return BAD_TRACE;
    const uint32_t tag = ((RBH_DATA & 0x1ffff000u) >> 4) | 0xc0;
    unsigned flags = 0;
    if ((s->tag_before & 0x0fffffc0u) != tag || s->tag_after != s->tag_before)
        flags |= BAD_TAG;
    const uint32_t expected[] = {p->ri, p->select, p->control, p->mi, DATA_WORD, RCD_PRIME_WORD};
    if (v->arm == ROS_REFRESH || v->arm == ROS_MARKER) {
        if (!ri_metadata(s->value, p->ri) ||
            (s->offset == ROS_QUIET && ((s->value ^ s->pre[3].value) & BANK)))
            flags |= BAD_VALUE;
    } else if (s->value != expected[v->arm]) {
        flags |= BAD_VALUE;
    }
    if (s->prime.value != RCD_PRIME_WORD || (s->pre[0].value & BANK) != s->bank ||
        !demand_edge(&v->demand, p->ri, v->period, 2) ||
        s->prime.lo - (s->edge - ROS_PRIME_LEAD) > 12 || s->prime.hi - s->prime.lo > 32 ||
        s->stamp[0] - s->prime.hi < 250 || s->stamp[0] - s->prime.hi > 720)
        flags |= BAD_TRACE;
    for (unsigned i = 0; i < 2; ++i) {
        const volatile struct read *const e = &s->confirm[i];
        if (!ri_metadata(e->value, p->ri) || e->lo - (s->edge + RCS_CONFIRM_AGE + i * v->period) > 16 ||
            !((e->hi - e->lo) > 0 && (e->hi - e->lo) <= 32))
            flags |= BAD_TRACE;
    }

    uint32_t clocks;
    const uint32_t half = s->stamp[1] - s->stamp[0] - 1;
    const uint32_t phase = (2 * ((s->stamp[0] - s->origin) % 3) + half + ROS_ISSUE) % ROS_PHASES;
    const int32_t offset = 2 * (int32_t)(s->stamp[0] - s->edge) + (int32_t)half + ROS_ISSUE;
    if (!accu_count_phase_cycles(s->stamp, &clocks) || clocks > 192 ||
        phase != s->phase || (unsigned)(offset - s->offset) > 5)
        flags |= BAD_PHASE;
    else
        v->demand.clocks = clocks;
    return flags;
}

static void ros_score(struct accu_result *result, volatile struct ros_packet *p)
{
    for (unsigned i = 0; i < p->complete; ++i) {
        const volatile struct ros_visit *const v = &p->rows[i];
        const unsigned phase = v->demand.trace.phase;
        unsigned clocks;
        /* Quiet returns and all three independent controls have exact
           phase costs. Keep the near RI and VI return classes visible
           without requiring a refresh event or a particular outcome. */
        if (v->arm == ROS_SHAM)
            clocks = 3;
        else if (v->arm == ROS_RESIDENT)
            clocks = 4;
        else if (v->arm == ROS_MI)
            clocks = 15 - (phase % 3 == 2);
        else if (v->demand.trace.offset == ROS_QUIET)
            clocks = 25 + (phase % 3 == 1);
        else
            continue;
        accu_timing_check(result, v->demand.clocks, clocks, clocks);
    }
}

static int32_t ros_relative(uint32_t count, uint32_t base, unsigned line, unsigned period)
{
    return 4LL * ((int32_t)(count - base) - (int64_t)line * period);
}

struct ros_edge_bound { uint32_t line; int32_t lo, hi; };
struct ros_clock { uint32_t count, line; };
enum { ROS_NEIGHBORS = RCS_PRE_COUNT + RCS_POST_COUNT };

static const volatile struct read *ros_edge(const volatile struct demand_trace *s, unsigned i)
{
    return i < RCS_PRE_COUNT ? &s->pre[i] : &s->post[i - RCS_PRE_COUNT];
}

/* Unwrap adjacent brackets to label the opportunities. The nominal
   spacing only labels short gaps, so an actual oscillator offset
   cannot accumulate into an ordinal slip across the capture. */
static unsigned ros_label(struct ros_clock *clock, const volatile struct demand_trace *s,
                          unsigned period, unsigned labels[ROS_NEIGHBORS])
{
    unsigned target = 0;
    for (unsigned i = 0; i < ROS_NEIGHBORS; ++i) {
        const uint32_t count = ros_edge(s, i)->hi;
        const uint32_t gap = count - clock->count;
        clock->line += (gap + period / 2) / period;
        clock->count = count;
        if (i == RCS_PRE_COUNT - 1)
            target = clock->line + 1;
        if (labels)
            labels[i] = clock->line;
    }
    return target;
}

static bool ros_reference(volatile struct ros_packet *p, uint32_t base, unsigned period,
                          struct ros_rates *rates)
{
    struct ros_edge_bound edges[ROS_NEIGHBORS];
    struct ros_clock clock = {.count = base};
    unsigned initial[ROS_NEIGHBORS], latest[ROS_NEIGHBORS] = {0};
    const volatile struct demand_trace *const first = &p->rows[0].demand.trace;
    const volatile struct demand_trace *const last = &p->rows[p->complete - 1].demand.trace;
    ros_label(&clock, first, period, initial);
    for (unsigned i = 1; i < p->complete; ++i)
        ros_label(&clock, &p->rows[i].demand.trace, period, latest);
    if (clock.line > UINT16_MAX)
        return false;
    /* The polling observations share an oscillator rate with the timed
       loads. Their sampling epoch is allowed to differ. */
    for (unsigned i = 0; i < ARRAY_COUNT(edges); ++i) {
        const volatile struct read *const edge = i < RCS_PRE_COUNT ? &first->pre[i] :
            &last->post[i - RCS_PRE_COUNT];
        const unsigned line = i < RCS_PRE_COUNT ? initial[i] : latest[i];
        if (line > UINT16_MAX || (i && line <= edges[i - 1].line))
            return false;
        edges[i] = (struct ros_edge_bound){line, ros_relative(edge->lo, base, line, period) - 4,
                                         ros_relative(edge->hi, base, line, period) + 6};
    }
    for (unsigned i = 0; i < ARRAY_COUNT(edges); ++i)
        for (unsigned j = i + 1; j < ARRAY_COUNT(edges); ++j)
            if (!ros_limit(rates, edges[i].lo, edges[i].line, edges[j].hi, edges[j].line, false) ||
                !ros_limit(rates, edges[j].lo, edges[j].line, edges[i].hi, edges[i].line, false))
                return false;
    return true;
}

static bool ros_fit(volatile struct ros_packet *p, bool holdout)
{
    struct ros_constraint *const rows = (void *)((uintptr_t)PACKET + sizeof(struct ros_packet));
    const uint32_t base = p->rows[0].demand.trace.pre[0].lo;
    const unsigned period = p->rows[0].period;
    struct ros_rates rate = {0};
    if (!ros_reference(p, base, period, &rate))
        return false;
    unsigned low = 0, high = ROS_CONSTRAINTS;
    unsigned marker_bits[2] = {0};
    struct ros_clock clock = {.count = base};
    for (unsigned i = 0; i < p->complete; ++i) {
        const volatile struct ros_visit *const v = &p->rows[i];
        const volatile struct demand_trace *const s = &v->demand.trace;
        const unsigned line = ros_label(&clock, s, period, NULL);
        const bool marker = v->arm == ROS_MARKER;
        if ((!holdout && v->holdout) || (v->arm > ROS_VI && !marker))
            continue;
        const unsigned residue = s->phase % 3;
        if (line > UINT16_MAX || low == high)
            return false;
        const unsigned half = s->stamp[1] - s->stamp[0] - 1;
        const int32_t stamp = ros_relative(s->stamp[0], base, line, period) +
            2 * (int32_t)(half + ROS_ISSUE) + (residue == 1) - (residue == 2);
        const int extra = (int)v->demand.clocks - (25 + (residue == 1));
        const bool next = (s->value ^ s->pre[3].value) & BANK;
        if (marker)
            marker_bits[!!s->bank] |= 1u << next;
        struct ros_constraint row = {.stamp = stamp, .line = line};
        row.options = ros_spans(row.span, residue, extra, v->arm == ROS_REFRESH, next, marker);
        if (!row.options)
            return false;
        rows[row.options == 1 ? low++ : --high] = row;
    }
    /* Both sides of the cutoff need independent value witnesses.
       Without them a distant cutoff could explain a flat timing trace. */
    if (marker_bits[0] != 3 || marker_bits[1] != 3)
        return false;
    const unsigned count = low + ROS_CONSTRAINTS - high;
    memmove(rows + low, rows + high, (count - low) * sizeof(*rows));
    return ros_feasible(rows, low, count, rate);
}

/* Place the separate single-read markers throughout the near sweep.
   Visit their offsets in a permutation so old and new witnesses can
   both constrain the cutoff across the whole fitted clock span. */
static unsigned ros_near_cell(unsigned cell, unsigned groups, unsigned markers, unsigned *arm)
{
    unsigned lo = 0, hi = groups;
    while (lo + 1 < hi) {
        const unsigned middle = (lo + hi) / 2;
        if (middle * ROS_ARMS + middle * markers / groups <= cell)
            lo = middle;
        else
            hi = middle;
    }
    const unsigned preceding = lo * markers / groups;
    *arm = cell - lo * ROS_ARMS - preceding;
    return *arm == ROS_MARKER ? preceding : lo;
}

static void ri_own_strobe(struct accu_result *result, unsigned profile)
{
    const uint32_t start = TICKS_READ();
    const bool reverse = profile == ROS_REVERSE, long_line = profile == ROS_LONG_LINE;
    const int first = long_line ? ROS_WIDE_FIRST : ROS_FIRST;
    const int last = long_line ? ROS_WIDE_LAST : ROS_LAST;
    const unsigned repeats = 2;
    const unsigned near = (last - first + 1) * repeats * 2;
    const unsigned markers = 2 * repeats * ROS_MARKERS;
    const unsigned count = ROS_QUIET_ROWS + near * ROS_ARMS + markers;
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_probe_clear_buffers(PACKET, offsetof(struct ros_packet, rows) + count * sizeof(struct ros_visit));
    volatile struct ros_packet *const p = UncachedAddr(PACKET);
    p->magic = ROS_MAGIC;
    p->version = 4;
    p->profile = profile;
    p->expected = count;
    p->ri = refresh_read(RI_REFRESH);
    p->select = refresh_read(RI_SELECT);
    p->mi = refresh_read(ROS_MI_VERSION);
    p->code = (uintptr_t)CODE;
    p->slot = p->code + 4 * (ros_load - ros_sampler);
    uint32_t origin;
    if (!(p->ri & ENABLE) || !accu_probe_quiet_ntsc_video() ||
        !accu_rdp_entry_phase(&origin) || !ros_video(p, long_line ? 3093 : 2047)) {
        p->flags = BAD_SETUP;
        goto done;
    }
    p->origin = origin;
    data_cache_hit_writeback_invalidate((void *)(RBH_DATA & ~15u), 16);
    data_cache_hit_writeback_invalidate(CachedAddr((void *)RBH_PRIME), 16);
    refresh_write(RBH_DATA | 0x20000000, DATA_WORD);
    refresh_write(RBH_PRIME, RCD_PRIME_WORD);
    accu_install_code(CODE, ros_sampler, RCD_BYTES);
    for (unsigned i = 0; i < count; ++i) {
        const unsigned cell = reverse ? count - 1 - i : i;
        const bool quiet = cell < ROS_QUIET_ROWS;
        unsigned arm = cell % ROS_ARMS;
        const unsigned group = quiet ? cell / ROS_ARMS :
            ros_near_cell(cell - ROS_QUIET_ROWS, near, markers, &arm);
        const bool marker = arm == ROS_MARKER;
        const unsigned bank = group & 1;
        const unsigned cut = group / 2;
        const bool holdout = !marker && !quiet && cut % repeats;
        const unsigned age = marker ? 7 * (cut / repeats) % ROS_MARKERS :
            holdout ? (17 * (cut / repeats) + 7) % (last - first + 1) : cut / repeats;
        const int marker_start = ROS_MARKER_FIRST + (long_line ? 4 : 0);
        const int offset = quiet ? ROS_QUIET : (marker ? marker_start : first) + (int)age;
        const unsigned phase = quiet ? cut : (age + 3 * (cut % repeats)) % ROS_PHASES;
        volatile struct ros_visit *const v = &p->rows[p->complete++];
        volatile struct demand_trace *const s = &v->demand.trace;
        prepare_demand(s, origin, RCD_HIT, bank, offset, phase, RBH_PRIME);
        s->port = marker ? RI_REFRESH : ros_ports[arm];
        v->arm = arm;
        v->holdout = holdout;
        v->period = long_line ? RCS_PERIOD : 1972;
        if (!i || arm == ROS_SHAM || p->rows[i - 1].arm == ROS_SHAM)
            accu_install_code((void *)(uintptr_t)p->slot, arm == ROS_SHAM ? ros_no_load : ros_load, 4);
        ((void (*)(volatile struct demand_trace *, void *))CODE)(s, CODE);
        v->demand.errors = ros_grade(p, v);
        p->flags |= v->demand.errors;
        if (!s->stage)
            break;
    }
    if (refresh_read(RBH_DATA | 0x20000000) != DATA_WORD || refresh_read(RBH_PRIME) != RCD_PRIME_WORD)
        p->flags |= BAD_VALUE;
done:
    p->ri_after = refresh_read(RI_REFRESH);
    if (p->complete != p->expected || !ri_metadata(p->ri_after, p->ri) || accu_refresh_devices_busy())
        p->flags |= BAD_SETUP;
    if (!p->flags) {
        ros_score(result, p);
        if (!ros_fit(p, false))
            p->flags |= ROS_BAD_TRAIN;
        else if (!ros_fit(p, true))
            p->flags |= ROS_BAD_HOLDOUT;
    }
    p->elapsed = TICKS_READ() - start;
    accu_exact(result, p->flags, 0);
    accu_probe_capture(ID, (const void *)p, offsetof(struct ros_packet, rows) +
                       p->complete * sizeof(struct ros_visit));
}
