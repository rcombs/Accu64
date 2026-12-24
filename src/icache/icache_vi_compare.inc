#include "icache_vi_compare_layout.h"
#include "vi/vi_ri_cutoff_layout.h"

#define IVC_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.106.icache_vi_compare")))

enum {
    IVC_MAGIC = 0x49564331, /* IVC1 */
    IVC_FIRST = -96, IVC_LAST = 160, IVC_FLANK = 256, IVC_OBSERVER_HALF = 36,
    IVC_HOT_STEP = 8, IVC_ARMS = 4,
    IVC_FIELDS = IVC_LAST - IVC_FIRST + 1 + (IVC_LAST - IVC_FIRST) / IVC_HOT_STEP + 1 +
                 2 * (2 * IVC_OBSERVER_HALF + 1) + 2 * IVC_ARMS,
    IVC_ROWS = VISITS * ICL_MODES * IVC_FIELDS,
    IVC_MI_VI = 8, IVC_IP2 = 0x400, IVC_IRQ_MASK = 0xff01, IVC_BAD_IRQ = 32,
    IVC_FIELD_PERIOD = 783527, IVC_GRID = 256, IVC_FIT_MARGIN = 2,
    IVD_MAGIC = 0x44564331, /* DVC1 */
    IVD_ARMS = 5, IVD_REPRIMED_FLANK = 768, IVD_EARLY_FIRST = -40, IVD_EARLY_LAST = 8,
    IVD_LATE_FIRST = 44, IVD_LATE_LAST = 128, IVD_CURRENT_HALF = 24, IVD_CURRENT_STEP = 4,
    IVD_DEMAND_FIELDS = 3 + (IVD_EARLY_LAST - IVD_EARLY_FIRST + 1) +
                       (IVD_LATE_LAST - IVD_LATE_FIRST + 1) + 15,
    IVD_FIELDS = 2 * IVD_DEMAND_FIELDS + (IVC_LAST - IVC_FIRST) / IVC_HOT_STEP + 4 +
                 (2 * IVC_OBSERVER_HALF + 4) + (2 * IVD_CURRENT_HALF / IVD_CURRENT_STEP + 4),
};
#define IVD_WORD_VALUE UINT32_C(0xb47162c3)
#define IVD_PRIME_VALUE UINT32_C(0xeb130c6d)

struct ivc_trace {
    struct icl_edge anchor, follow;
    uint32_t ri_before, ri_after, pre_open, open, close, post_close, gate, value;
    /* DVC records the single D tag in slot 0, the prime value in
       before[1], and the prime interval in ret_a and ret_b. */
    uint32_t before[2], after[2], ret_a, ret_b, arm, complete;
};

struct ivc_row {
    uint32_t visit, mode, field, arm;
    int32_t offset;
    uint32_t flags, mi_before, cause_before, mi_after, cause_after, ack, ack_cause;
    struct ivc_trace trace;
};

struct ivc_report {
    uint32_t magic, version, count, flags, stride, parameter, origin, elapsed;
    uint32_t runner, open, pair, close, read, scan, a_pc, cold_b, hot_b;
    uint32_t ri_initial, ri_final, live_status, mi_saved, mi_restored;
    struct devices state[VISITS][ICL_MODES][2];
    struct ivc_row rows[IVC_ROWS];
};

#define IVC_LIVE (*(struct ivc_trace *)(ACCU_SCRATCH(probe_packet) + ACCU_probe_packet_BYTES - IVC_STACK_TOP))
#define IVC_REPORT (*(struct ivc_report *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof(struct ivc_trace) == IVC_TRACE_BYTES &&
               offsetof(struct ivc_trace, follow) == IVC_FOLLOW &&
               offsetof(struct ivc_trace, ri_before) == IVC_RI_BEFORE &&
               offsetof(struct ivc_trace, pre_open) == IVC_PRE_OPEN &&
               offsetof(struct ivc_trace, before) == IVC_TAG_BEFORE &&
               offsetof(struct ivc_trace, complete) == IVC_COMPLETE &&
               sizeof(struct ivc_trace) <= IVC_STACK_TOP - 80 &&
               sizeof(struct ivc_row) == 144 && offsetof(struct ivc_report, rows) == 728 &&
               sizeof(struct ivc_report) <= ACCU_probe_packet_BYTES - IVC_STACK_TOP,
               "Compare sampler, fixed stack and packet ABI");
_Static_assert(IVC_TRACE_BYTES % 16 == 0 && ACCU_probe_packet_BYTES % 0x2000 == 0 &&
               ACCU_probe_packet_OFFSET % 0x2000 == 0 && IVC_STACK_TOP <= 0x2000,
               "The warmed 16-byte trace lines and fixed stack occupy disjoint D-cache indices");
_Static_assert(IVD_FIELDS <= IVC_FIELDS && (IVD_DATA & ~0x7ffu) == ((IVD_PRIME & 0x9fffffffu) & ~0x7ffu) &&
               (IVD_DATA & 0x1fff) + 16 <= 0x2000 - IVC_STACK_TOP &&
               IVC_TRACE_BYTES <= IVC_STACK_TOP - 96, "Data probe, live trace, and saved stack stay disjoint");
_Static_assert(IC_INDEX(idr_runner) + IVC_CODE_HOLE == IC_INDEX(idr_a) &&
               IVC_CODE_RESUME - IVC_CODE_HOLE == IDR_HELPER_BYTES &&
               IC_INDEX(idr_runner) + IVC_CODE_BYTES == IC_INDEX(idr_far_warm) &&
               ACCU_idr_runner_OFFSET + IVC_CODE_BYTES <= ACCU_idr_near_OFFSET,
               "Both far helper lines are disjoint from the executed code");

extern const uint32_t ivc_image[], ivc_open[], ivc_pair[], ivc_close[], ivc_read[], ivc_read_ops[];
extern const uint32_t ivd_image[], ivd_read[], ivd_read_ops[];
typedef void ivc_run(struct ivc_trace *, int32_t, uintptr_t, uintptr_t);

static volatile uint32_t *const ivc_mask = (void *)0xa430000cu;
static volatile const uint32_t *const ivc_pending = (void *)0xa4300008u;
static volatile const uint32_t *const ivc_ri = (void *)0xa4700010u;

static inline uint32_t ivc_cause(void)
{
    uint32_t value;
    __asm__ volatile("mfc0 %0,$13" : "=r"(value) :: "memory");
    return value;
}

static IVC_CODE void ivc_ack(void)
{
    vi[4] = 0;
    __asm__ volatile("sync" ::: "memory");
}

static IVC_CODE void ivc_restore(void)
{
    struct ivc_report *const p = &IVC_REPORT;
    *ivc_mask = 0x555;
    ivc_ack();
    accu_probe_restore_video();
    uint32_t command = 0;
    for (unsigned bit = 0; bit < 6; ++bit)
        command |= (p->mi_saved & (1u << bit) ? 2u : 1u) << (2 * bit);
    *ivc_mask = command;
    __asm__ volatile("sync" ::: "memory");
    p->mi_restored = *ivc_mask;
    p->ri_final = *ivc_ri;
}

static inline bool ivc_edge_ok(const struct icl_edge *e, uint32_t line)
{
    return e->previous == line - 2 && e->line == line && e->hi - e->lo < 80;
}

static IVC_CODE unsigned ivc_inspect(const struct ivc_report *p, const struct ivc_row *r, uintptr_t b, bool data)
{
    const struct ivc_trace *const t = &r->trace;
    if (!t->complete || !ivc_edge_ok(&t->anchor, IVC_COMPARE_LINE - 2) ||
        !ivc_edge_ok(&t->follow, IVC_COMPARE_LINE + 2))
        return BAD_PHASE;
    const uint32_t center = t->anchor.lo + (t->anchor.hi - t->anchor.lo) / 2 + BSC_LINE_PERIOD;
    const uint32_t half = 2 - (t->open - t->pre_open);
    const uint32_t end = t->post_close - t->close - 1;
    unsigned flags = 0;
    if (t->open != t->gate || half > 1 || end > 1 ||
        2 * (t->open - center) + half != (uint32_t)r->offset ||
        t->close - t->open >= 384)
        flags |= BAD_PHASE;
    if (r->mi_before || (r->cause_before & IVC_IP2) || r->mi_after != IVC_MI_VI ||
        !(r->cause_after & IVC_IP2) || r->ack || (r->ack_cause & IVC_IP2))
        flags |= IVC_BAD_IRQ;
    if (((t->ri_before ^ p->ri_initial) | (t->ri_after ^ p->ri_initial)) & ~ICL_RI_BANK)
        flags |= BAD_DEVICE;
    if (r->arm == IVC_CURRENT && t->value != IVC_COMPARE_LINE - 2 && t->value != IVC_COMPARE_LINE)
        flags |= BAD_PHASE;

    if (data) {
        const uint32_t tag_mask = 0x0fffffc0;
        const uint32_t clean = ((IVD_DATA & 0x1ffff000) >> 4) | 0xc0;
        const bool hot = r->arm == IVC_HOT, line = hot || r->arm == IVC_REFILL;
        if ((hot ? (t->before[0] & tag_mask) != clean : (t->before[0] & 0xc0) != 0) ||
            (line ? (t->after[0] & tag_mask) != clean : t->after[0] != t->before[0]))
            flags |= ICL_BAD_TAG;
        if ((r->arm != IVC_CAUSE && r->arm != IVC_CURRENT && t->value != IVD_WORD_VALUE) ||
            t->before[1] != IVD_PRIME_VALUE)
            flags |= BAD_RETURN;
        if (t->ret_a - (t->gate - IVD_PRIME_LEAD) > 12 || t->ret_b - t->ret_a > 128 ||
            t->open - t->ret_b > IVD_PRIME_LEAD || t->open - t->ret_b < 128)
            flags |= BAD_PHASE;
        return flags;
    }
    const uint32_t a_tag = icl_valid_tag(p->a_pc);
    const uint32_t b_tag = icl_valid_tag(b);
    const bool miss = r->arm == IVC_REFILL;
    if ((t->before[0] & 0xffffff80u) != a_tag ||
        (t->before[1] & 0xffffff80u) != (miss ? a_tag : b_tag) ||
        (t->after[0] & 0xffffff80u) != (miss ? b_tag : a_tag) ||
        (t->after[1] & 0xffffff80u) != b_tag)
        flags |= ICL_BAD_TAG;
    if (r->arm < IVC_CAUSE && (t->ret_a != 1 || t->ret_b != 1))
        flags |= BAD_RETURN;
    return flags;
}

static inline bool ivc_flank(int32_t offset)
{
    return offset == -IVC_FLANK || offset == IVC_FLANK;
}

static inline unsigned ivc_half(const struct ivc_trace *t)
{
    return 2 - (t->open - t->pre_open);
}

static inline unsigned ivc_clocks(const struct ivc_trace *t)
{
    return 2 * (t->close - t->open) + (t->post_close - t->close - 1) - ivc_half(t);
}

static inline unsigned ivd_quiet(unsigned arm, unsigned phase)
{
    return arm == IVD_WORD ? 35 + (phase % 3 != 1) : 37 + (phase % 3 == 0);
}

struct ivc_band { int32_t lo, hi; };

static inline void ivc_intersect(struct ivc_band *b, int32_t lo, int32_t hi)
{
    if (lo > b->lo)
        b->lo = lo;
    if (hi < b->hi)
        b->hi = hi;
}

static inline int32_t ivc_field_round(unsigned field, int32_t fraction)
{
    return (2 * (int32_t)field * fraction + IVC_GRID / 2) >> 8;
}

/* Project independent Cause reads and refill openings onto the same
   BSC1 field clock. Keep the full uncertainty across feasible periods.
   Only score the sustained hold when the whole opening band is inside
   it. The two transition edges remain observations. */
static IVC_CODE bool ivc_grade_hold(struct accu_result *result, const struct ivc_row *rows, unsigned fields, bool data)
{
    const struct ivc_trace *const first = &rows[0].trace;
    const struct ivc_trace *const last = &rows[fields - 1].trace;
    const uint32_t nominal = (fields - 1) * IVC_FIELD_PERIOD;
    const int32_t lo = (int32_t)(last->anchor.lo - first->anchor.hi - nominal) - IVC_FIT_MARGIN;
    const int32_t hi = (int32_t)(last->anchor.hi - first->anchor.lo - nominal) + IVC_FIT_MARGIN;
    const int32_t begin = lo * IVC_GRID / (int32_t)(fields - 1) - 1;
    const int32_t end = hi * IVC_GRID / (int32_t)(fields - 1) + 1;
    struct ivc_band openings[IVC_FIELDS];
    for (unsigned i = 0; i < fields; ++i)
        openings[i] = (struct ivc_band){INT32_MAX, INT32_MIN};
    for (int32_t fraction = begin; fraction <= end; ++fraction) {
        struct ivc_band anchor = {INT32_MIN, INT32_MAX}, cause_cut = anchor;
        for (unsigned i = 0; i < fields; ++i) {
            const struct ivc_row *const r = &rows[i];
            const struct ivc_trace *const t = &r->trace;
            const uint32_t base = first->anchor.lo + i * IVC_FIELD_PERIOD;
            const int32_t drift = ivc_field_round(i, fraction);
            ivc_intersect(&anchor,
                          2 * (int32_t)(t->anchor.lo - base) - drift - IVC_FIT_MARGIN,
                          2 * (int32_t)(t->anchor.hi - base) - drift + IVC_FIT_MARGIN);
            ivc_intersect(&anchor,
                          2 * (int32_t)(t->follow.lo - base) - drift - 4 * BSC_LINE_PERIOD - 2 * IVC_FIT_MARGIN,
                          2 * (int32_t)(t->follow.hi - base) - drift - 4 * BSC_LINE_PERIOD + 2 * IVC_FIT_MARGIN);
            if (r->arm == IVC_CAUSE) {
                const int32_t read = 2 * (int32_t)(t->open - base) + (int32_t)ivc_half(t) - drift + 1;
                if (t->value & IVC_IP2)
                    ivc_intersect(&cause_cut, INT32_MIN, read + IVC_FIT_MARGIN);
                else
                    ivc_intersect(&cause_cut, read - IVC_FIT_MARGIN, INT32_MAX);
            }
            if (anchor.lo > anchor.hi || cause_cut.lo > cause_cut.hi)
                break;
        }
        if (anchor.lo > anchor.hi || cause_cut.lo > cause_cut.hi ||
            cause_cut.lo == INT32_MIN || cause_cut.hi == INT32_MAX)
            continue;
        for (unsigned i = 0; i < fields; ++i) {
            const struct ivc_row *const r = &rows[i];
            if (r->arm != IVC_REFILL && r->arm != IVD_WORD)
                continue;
            const uint32_t base = first->anchor.lo + i * IVC_FIELD_PERIOD;
            const int32_t open = 2 * (int32_t)(r->trace.open - base) + (int32_t)ivc_half(&r->trace) -
                                 ivc_field_round(i, fraction);
            const int32_t begin_open = open - cause_cut.hi - IVC_FIT_MARGIN;
            const int32_t end_open = open - cause_cut.lo + IVC_FIT_MARGIN;
            if (begin_open < openings[i].lo)
                openings[i].lo = begin_open;
            if (end_open > openings[i].hi)
                openings[i].hi = end_open;
        }
    }
    unsigned observed = 0;
    const int32_t limit = rows[0].mode ? 52 : 34;
    const int32_t minimum = rows[0].mode ? 120 : 100;
    for (unsigned i = 0; i < fields; ++i) {
        const struct ivc_band b = openings[i];
        if (b.lo <= b.hi && b.lo >= 0 && b.hi <= limit) {
            if (data) {
                /* Grade the delay only when every feasible opening
                   lies inside the sustained-hold window. */
                const unsigned extra = rows[i].mode ? 56 : 32;
                const unsigned quiet = rows[i].arm == IVD_WORD ? 35 : 37;
                accu_timing_check(result, ivc_clocks(&rows[i].trace), quiet + extra, INT32_MAX);
            } else {
                accu_timing_check(result, ivc_clocks(&rows[i].trace), minimum, INT32_MAX);
            }
            observed |= 1u << rows[i].arm;
        }
    }
    const unsigned required = (1u << IVC_REFILL) | (data ? 1u << IVD_WORD : 0);
    return (observed & required) == required;
}

static IVC_CODE void ivc_finish(struct accu_result *result)
{
    struct ivc_report *const p = &IVC_REPORT;
    const bool data = p->magic == IVD_MAGIC;
    const unsigned fields = data ? IVD_FIELDS : IVC_FIELDS;
    if (p->count != VISITS * ICL_MODES * fields || p->mi_saved != p->mi_restored ||
        ((p->ri_initial ^ p->ri_final) & ~ICL_RI_BANK))
        p->flags |= BAD_DEVICE;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->flags, 0);
        if (!p->flags) {
            for (unsigned i = 0; i < p->count; ++i) {
                const struct ivc_row *const r = &p->rows[i];
                const struct ivc_trace *const t = &r->trace;
                const unsigned phase = (2 * ((t->open - p->origin) % 3) + ivc_half(t)) % 6;
                const unsigned clocks = ivc_clocks(t);
                const unsigned idle_refill = 57 + (phase % 3 == 2);
                if (r->arm == IVC_HOT)
                    accu_timing_check(result, clocks, data ? 4 : 14, data ? 4 : 14);
                else if (data && (r->arm == IVC_REFILL || r->arm == IVD_WORD)) {
                    const unsigned quiet = ivd_quiet(r->arm, phase);
                    const unsigned upper = r->offset == -IVC_FLANK || r->offset == IVD_REPRIMED_FLANK ? quiet :
                                           r->offset == IVC_FLANK ? quiet + 8 : INT32_MAX;
                    accu_timing_check(result, clocks, quiet, upper);
                }
                else if (r->arm == IVC_REFILL && ivc_flank(r->offset))
                    accu_timing_check(result, clocks, idle_refill, idle_refill);
                else if (r->arm == IVC_REFILL)
                    accu_timing_check(result, clocks, idle_refill, INT32_MAX);
                else if (r->arm == IVC_CAUSE) {
                    accu_timing_check(result, clocks, 4, 4);
                    if (ivc_flank(r->offset) || r->offset == IVD_REPRIMED_FLANK) {
                        const int after = r->offset > 0;
                        accu_timing_check(result, !!(t->value & IVC_IP2), after, after);
                    }
                } else {
                    accu_timing_check(result, clocks, 23, 31);
                    if (ivc_flank(r->offset) || r->offset == IVD_REPRIMED_FLANK) {
                        const int line = r->offset > 0 ? IVC_COMPARE_LINE : IVC_COMPARE_LINE - 2;
                        accu_timing_check(result, t->value, line, line);
                    }
                }
            }
            for (unsigned i = 0; i < p->count; i += fields)
                if (!ivc_grade_hold(result, &p->rows[i], fields, data))
                    p->flags |= BAD_PHASE;
            if (p->flags)
                accu_exact(result, p->flags, 0);
        }
    }
    const size_t bytes = offsetof(struct ivc_report, rows) + p->count * sizeof(p->rows[0]);
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(ACCU_ICACHE_CLOSED_LINE, p, bytes);
}

static IVC_CODE void ivc_visit(struct ivc_report *p, struct ivc_row *r, ivc_run *run, bool data)
{
    const uintptr_t b = r->arm == IVC_REFILL ? p->cold_b : p->hot_b;
    ivc_ack();
    r->mi_before = *ivc_pending;
    r->cause_before = ivc_cause();
    IVC_LIVE.arm = r->arm;
    IVC_LIVE.complete = 0;
    const uintptr_t port = data && r->arm == IVD_WORD ? p->hot_b : p->a_pc;
    run(&IVC_LIVE, r->offset, port, data ? p->cold_b : b);
    r->trace = IVC_LIVE;
    r->mi_after = *ivc_pending;
    r->cause_after = ivc_cause();
    ivc_ack();
    r->ack = *ivc_pending;
    r->ack_cause = ivc_cause();
    r->flags = ivc_inspect(p, r, b, data);
}

static inline bool ivc_scheduled(unsigned arm, int32_t offset, bool data)
{
    if (ivc_flank(offset) || offset == IVD_REPRIMED_FLANK)
        return true;
    if (arm == IVC_REFILL || arm == IVD_WORD)
        return !data || offset % IVC_HOT_STEP == 0 ||
               (offset >= IVD_EARLY_FIRST && offset <= IVD_EARLY_LAST) ||
               (offset >= IVD_LATE_FIRST && offset <= IVD_LATE_LAST);
    if (arm == IVC_HOT)
        return (offset - IVC_FIRST) % IVC_HOT_STEP == 0;
    if (data && arm == IVC_CURRENT)
        return offset >= -IVD_CURRENT_HALF && offset <= IVD_CURRENT_HALF && offset % IVD_CURRENT_STEP == 0;
    return offset >= -IVC_OBSERVER_HALF && offset <= IVC_OBSERVER_HALF;
}

/* A compare interrupt supplies the reference on its own field. The
   refill and hot controls share its beam poll and adjustable launch. */
void IVC_CODE accu_icache_vi_compare(struct accu_result *result, unsigned argument)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    struct ivc_report *const p = &IVC_REPORT;
    const bool data = argument == IVD_FORWARD_ARGUMENT || argument == IVD_REVERSE_ARGUMENT;
    const uint32_t *const image = data ? ivd_image : ivc_image;
    const uint32_t *const read_ops = data ? ivd_read_ops : ivc_read_ops;
    void *const code = ACCU_SCRATCH(idr_runner);
    void *const plane = ACCU_SCRATCH(timed_scanout);
    memset(p, 0, offsetof(struct ivc_report, rows));
    p->magic = data ? IVD_MAGIC : IVC_MAGIC;
    p->version = 1;
    p->stride = sizeof(struct ivc_row);
    p->parameter = argument;
    p->runner = (uintptr_t)code;
    p->read = p->runner + ((uintptr_t)(data ? ivd_read : ivc_read) - (uintptr_t)image);
    p->open = data ? p->read - 4 : p->runner + ((uintptr_t)ivc_open - (uintptr_t)image);
    p->pair = data ? p->read : p->runner + ((uintptr_t)ivc_pair - (uintptr_t)image);
    p->close = data ? p->read + 8 : p->runner + ((uintptr_t)ivc_close - (uintptr_t)image);
    p->scan = PhysicalAddr(plane);
    p->a_pc = data ? IVD_DATA : (uintptr_t)ACCU_SCRATCH(idr_a);
    p->cold_b = data ? IVD_PRIME : (uintptr_t)ACCU_SCRATCH(idr_far);
    p->hot_b = data ? (uintptr_t)UncachedAddr((void *)IVD_DATA) : (uintptr_t)ACCU_SCRATCH(idr_far_warm);
    p->mi_saved = *ivc_mask;
    p->ri_initial = *ivc_ri;
    accu_probe_save_video();
    accu_on_cleanup(ivc_restore);
    accu_after_cleanup(ivc_finish);
    C0_WRITE_STATUS(C0_STATUS() & ~IVC_IRQ_MASK);
    p->live_status = C0_STATUS();
    *ivc_mask = 0x555;
    const uint32_t start = TICKS_READ();
    if ((p->live_status & IVC_IRQ_MASK) || !(p->ri_initial & ICL_RI_ENABLE) ||
        !video(false, p->scan) || !accu_rdp_entry_phase(&p->origin)) {
        p->flags |= BAD_DEVICE;
        goto done;
    }

    accu_install_code(code, image, IVC_CODE_BYTES);
    if (data) {
        data_cache_hit_writeback_invalidate((void *)IVD_DATA, 16);
        *(volatile uint32_t *)p->hot_b = IVD_WORD_VALUE;
        *(volatile uint32_t *)p->cold_b = IVD_PRIME_VALUE;
    } else {
        icl_helpers(0, true, &p->flags);
    }
    data_cache_hit_writeback_invalidate(plane, ACCU_timed_scanout_BYTES);
    volatile uint32_t *const pixels = UncachedAddr(plane);
    for (unsigned i = 0; i < ACCU_timed_scanout_BYTES / sizeof *pixels; ++i)
        pixels[i] = SCAN_WORD;
    vi[3] = IVC_COMPARE_LINE;
    vi[0] = VISIBLE;
    __asm__ volatile("sync" ::: "memory");
    *ivc_mask = 0x80;

    unsigned opcode = 0;
    const unsigned arms = data ? IVD_ARMS : IVC_ARMS;
    for (unsigned order = 0; order < VISITS; ++order) {
        const unsigned visit = order ^ (argument == IVC_REVERSE_ARGUMENT || argument == IVD_REVERSE_ARGUMENT);
        for (unsigned pass = 0; pass < ICL_MODES; ++pass) {
            const unsigned mode = pass ^ visit;
            const uint32_t vertical = mode ? WINDOW_V : EMPTY_V;
            if (*ivc_mask != IVC_MI_VI || !icl_select_vertical(vertical) ||
                !icl_wait_line(522) || !icl_wait_line(0)) {
                p->flags |= BAD_DEVICE;
                goto done;
            }
            struct devices *const state = p->state[visit][mode];
            snapshot(&state[0]);
            unsigned field = 0;
            for (int32_t step = IVC_FIRST - 1; step <= IVC_LAST + 1 + data; ++step) {
                const int32_t cut = visit ? IVC_FIRST + IVC_LAST + data - step : step;
                const int32_t offset = cut == IVC_LAST + 2 ? IVD_REPRIMED_FLANK :
                                       cut < IVC_FIRST ? -IVC_FLANK : cut > IVC_LAST ? IVC_FLANK : cut;
                for (unsigned slot = 0; slot < arms; ++slot) {
                    const unsigned arm = visit ? arms - 1 - slot : slot;
                    if (!ivc_scheduled(arm, offset, data))
                        continue;
                    const unsigned read_op = arm == IVC_CAUSE ? 0 : arm == IVC_CURRENT ? 1 : 2;
                    if ((data || arm >= IVC_CAUSE) && opcode != read_op) {
                        opcode = read_op;
                        accu_install_code((void *)(uintptr_t)p->read, &read_ops[opcode], 4);
                    }
                    struct ivc_row *const r = &p->rows[p->count++];
                    *r = (struct ivc_row){.visit = visit, .mode = mode, .field = field++, .arm = arm,
                                          .offset = offset};
                    ivc_visit(p, r, (ivc_run *)code, data);
                    if (r->field &&
                        r->trace.anchor.hi - (r - 1)->trace.anchor.hi - IVC_FIELD_PERIOD + 128 >= 256)
                        r->flags |= BAD_PHASE;
                    p->flags |= r->flags;
                    if (!r->trace.complete)
                        goto done;
                }
            }
            snapshot(&state[1]);
            for (unsigned i = 0; i < 2; ++i) {
                struct devices d = state[i];
                if (d.h_start)
                    p->flags |= BAD_DEVICE;
                d.h_start = WINDOW_H;
                if (!device_window_ok(&d, true, p->scan, vertical))
                    p->flags |= BAD_DEVICE;
            }
        }
    }
    if (opcode)
        accu_install_code((void *)(uintptr_t)p->read, &read_ops[0], 4);
    if (!code_intact(code, image, IVC_CODE_BYTES))
        p->flags |= BAD_CODE;
    if (!data)
        icl_helpers(0, false, &p->flags);
    for (unsigned i = 0; i < ACCU_timed_scanout_BYTES / sizeof *pixels; ++i) {
        if (pixels[i] != SCAN_WORD) {
            p->flags |= BAD_CODE;
            break;
        }
    }
done:
    p->elapsed = TICKS_READ() - start;
}

#undef IVC_CODE
