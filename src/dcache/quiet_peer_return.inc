#include "quiet_peer_return_layout.h"

#define QPR_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.366.quiet_peer_return")))
#define QPR_DATA __attribute__((section(".rodata.accu64.after_scopes.final.366.quiet_peer_return")))

enum {
    QPR_MAGIC = 0x51505231, /* QPR1 */
    QPR_FIRST_GAP = 11, QPR_FINE_LAST = 42,
    QPR_LATE_GAPS = 6, QPR_SWEEP_GAPS = QPR_FINE_LAST - QPR_FIRST_GAP + 1 + QPR_LATE_GAPS,
    QPR_MAX_CUTS = 208, QPR_MAX_ROWS = 4 * QPR_MAX_CUTS,
    QPR_BAD_REFRESH = 128,
};

enum {
    QPR_PREFIX, QPR_SAME, QPR_OTHER, QPR_RESIDENT, QPR_ROW, QPR_INDEX_MATCH,
    QPR_SIBLING_DEMAND, QPR_SIBLING_PEER, QPR_SIBLING_EXACT,
};
struct qpr_cut { unsigned geometry, gap; };
struct qpr_plan {
    struct vdr_plan vdr;
    uint32_t victim;
};
struct qpr_live {
    struct vdr_sample vdr;
    uint32_t before_lo, before_hi, after_lo, after_hi;
};
struct qpr_row {
    uint32_t geometry, age, line, dirty, gap, phase, flags, victim, peer, victim_word;
    uint32_t lead_clocks, peer_clocks, peer_phase;
    struct qpr_live live;
};
struct qpr_report {
    uint32_t magic, version, profile, count, expected, flags, stride, origin;
    uint32_t code, demand_pc, peer_pc, demand, prime, refresh, video[4];
    uint32_t bank_count, bank_lo[3], bank_hi[3], bank_word[3];
    struct qpr_row rows[QPR_MAX_ROWS];
};

_Static_assert(sizeof(struct qpr_live) == QPR_SAMPLE_BYTES &&
               offsetof(struct qpr_live, before_lo) == QPR_BEFORE_LO &&
               offsetof(struct qpr_live, after_lo) == QPR_AFTER_LO &&
               offsetof(struct qpr_plan, victim) == QPR_PLAN_VICTIM &&
               offsetof(struct qpr_report, rows) == 112 &&
               sizeof(struct qpr_row) == 184 &&
               sizeof(struct qpr_report) <= ACCU_probe_packet_BYTES,
               "QPR1 sample layout and scratch capacity");

extern const uint32_t qpr_image[], qpr_end[], qpr_load[], qpr_pad[], qpr_peer[], qpr_close[];
typedef unsigned qpr_worker(struct qpr_live *, const struct qpr_plan *, unsigned, unsigned);

static const uint32_t qpr_peers[] QPR_DATA = {
    [QPR_PREFIX] = VDR_SAME_BANK_PEER, [QPR_SAME] = VDR_SAME_BANK_PEER,
    [QPR_OTHER] = VDR_OTHER_BANK_PEER, [QPR_RESIDENT] = VDR_SAME_BANK_PEER,
    [QPR_ROW] = QPR_VICTIM_ROW, [QPR_INDEX_MATCH] = QPR_OTHER_ROW,
    [QPR_SIBLING_DEMAND] = VDR_SAME_BANK_PEER,
    [QPR_SIBLING_PEER] = VDR_OTHER_BANK_PEER, [QPR_SIBLING_EXACT] = QPR_SIBLING_ROW,
};
static const unsigned qpr_late[] QPR_DATA = {48, 49, 50, 63, 64, 65};
static const unsigned qpr_cross[] QPR_DATA = {
    11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26,
    35, 36, 37, 63, 64, 65,
};
static const struct qpr_cut qpr_controls[] QPR_DATA = {
    {QPR_PREFIX, 0}, {QPR_RESIDENT, 11}, {QPR_RESIDENT, 12},
    {QPR_RESIDENT, 36}, {QPR_RESIDENT, 64},
};
static const struct qpr_cut qpr_compact[] QPR_DATA = {
    {QPR_PREFIX, 0}, {QPR_SAME, 12}, {QPR_SAME, 36}, {QPR_SAME, 64},
    {QPR_OTHER, 12}, {QPR_OTHER, 36}, {QPR_OTHER, 64}, {QPR_RESIDENT, 12},
    {QPR_ROW, 12}, {QPR_INDEX_MATCH, 12}, {QPR_SIBLING_DEMAND, 12},
    {QPR_SIBLING_PEER, 12}, {QPR_SIBLING_EXACT, 12},
};
enum {
    QPR_CONTROL_CUTS = sizeof qpr_controls / sizeof *qpr_controls,
    QPR_CROSS_GAPS = sizeof qpr_cross / sizeof *qpr_cross,
    QPR_CUTS = QPR_CONTROL_CUTS + 3 * QPR_SWEEP_GAPS + 4 * QPR_CROSS_GAPS,
    QPR_COMPACT_CUTS = sizeof qpr_compact / sizeof *qpr_compact,
};
_Static_assert((unsigned)QPR_CUTS <= QPR_MAX_CUTS &&
               (QPR_SIBLING_VICTIM - VDR_DEMAND) % CACHE_BYTES == 0 &&
               (QPR_VICTIM_ROW - QPR_OTHER_ROW) % CACHE_BYTES == 0 &&
               (QPR_VICTIM_ROW - QPR_SIBLING_ROW) % CACHE_BYTES == 0,
               "QPR1 physical crossover indices");

static uint32_t qpr_pc(const uint32_t *label)
{
    return VDR_CODE + 4 * (label - qpr_image);
}

static QPR_CODE struct qpr_cut qpr_cut_at(unsigned i, bool compact)
{
    if (compact)
        return qpr_compact[i];
    if (i < QPR_CONTROL_CUTS)
        return qpr_controls[i];
    i -= QPR_CONTROL_CUTS;
    if (i < 3 * QPR_SWEEP_GAPS) {
        const unsigned slot = i % QPR_SWEEP_GAPS;
        const unsigned gap = QPR_FIRST_GAP + slot;
        const unsigned group = i / QPR_SWEEP_GAPS;
        return (struct qpr_cut){group == 2 ? QPR_ROW : QPR_SAME + group,
            gap <= QPR_FINE_LAST ? gap : qpr_late[gap - QPR_FINE_LAST - 1]};
    }
    i -= 3 * QPR_SWEEP_GAPS;
    return (struct qpr_cut){QPR_INDEX_MATCH + i / QPR_CROSS_GAPS, qpr_cross[i % QPR_CROSS_GAPS]};
}

static QPR_CODE bool qpr_bank_period(struct qpr_report *p)
{
    /* This independent, idle observation establishes that two BANK
       transitions cannot fit between the much closer per-visit reads. */
    const uint32_t start = TICKS_READ();
    uint32_t previous = *vdr_ri, last = start;
    do {
        const uint32_t lo = TICKS_READ();
        if (lo - last < 48)
            continue;
        const uint32_t raw = *vdr_ri;
        const uint32_t hi = TICKS_READ();
        if ((previous ^ raw) & VDR_REFRESH_BANK) {
            const unsigned i = p->bank_count++;
            p->bank_lo[i] = last;
            p->bank_hi[i] = hi;
            p->bank_word[i] = raw;
        }
        previous = raw;
        last = lo;
    } while (p->bank_count < 3 && TICKS_READ() - start < 24000);
    if (p->bank_count != 3)
        return false;
    for (unsigned i = 1; i < 3; ++i)
        if (p->bank_lo[i] - p->bank_hi[i - 1] < 2000 ||
            p->bank_hi[i] - p->bank_lo[i - 1] > 4000)
            return false;
    return true;
}

static QPR_CODE void qpr_check(struct qpr_row *r, uint32_t origin, uint32_t refresh)
{
    const struct qpr_live *const live = &r->live;
    const struct vdr_sample *const s = &live->vdr;
    const bool prefix = r->geometry == QPR_PREFIX, resident = r->geometry == QPR_RESIDENT;
    if (!vdr_tag(s->pre_tag, r->victim) || !vdr_tag(s->post_tag, VDR_DEMAND) ||
        (resident ? !vdr_tag(s->peer_pre_tag, r->peer) : (s->peer_pre_tag & 0xc0) != 0) ||
        (prefix ? (s->peer_post_tag & 0xc0) != 0 : !vdr_tag(s->peer_post_tag, r->peer)))
        r->flags |= VDR_BAD_TAG;

    r->victim_word = *(volatile const uint32_t *)UncachedAddr((void *)(uintptr_t)r->victim);
    const uint32_t expected = r->dirty ? VDR_WORD_DIRTY : vdr_word(r->victim, 0);
    if (s->word != vdr_word(VDR_DEMAND, 0) || s->prime_word != vdr_word(VDR_PRIMER, 0) ||
        (!prefix && s->peer_word != vdr_word(r->peer, 0)) ||
        !vdr_check_words(r->victim, expected) || !vdr_check_words(r->peer, vdr_word(r->peer, 0)))
        r->flags |= BAD_DATA;
    for (unsigned i = 0; i < 3; ++i)
        if (s->demand_tail[i] != vdr_word(VDR_DEMAND, i + 1))
            r->flags |= BAD_DATA;

    const unsigned half = s->open[1] - s->open[0] - 1;
    const uint32_t age = s->open[2] - s->edge_hi;
    const unsigned phase = (2 * ((s->open[2] - origin) % 3) + half) % 6;
    uint32_t total, peer;
    if (half > 1 || phase != r->phase ||
        !vdr_cycles(s->open, s->close, &total) || total < 3 || total > 300 ||
        age < r->age - 10 || age > r->age + 10 || s->edge_hi - s->edge_lo > 8 ||
        (s->clear_cause & 0x400) || !(s->rise_cause & 0x400) ||
        (s->beam & 0x3fe) != r->line || (s->beam_after & 0x3fe) != r->line ||
        s->open[2] - s->prime_close > 100 || s->prime_close - s->prime_open > 80) {
        r->flags |= VDR_BAD_PHASE;
        return;
    }

    /* With the independently bracketed minimum BANK period, equal
       endpoint bits exclude a refresh edge over this guarded interval. */
    if (((s->refresh_before ^ refresh) & ~VDR_REFRESH_BANK) ||
        s->refresh_before != s->refresh_after ||
        s->open[2] - live->before_hi < 96 || live->after_lo - s->close[2] < 64 ||
        live->after_hi - live->before_lo >= 512)
        r->flags |= QPR_BAD_REFRESH;
    if (prefix) {
        r->lead_clocks = total - 3;
        return;
    }
    const unsigned peer_half = s->peer_open[1] - s->peer_open[0] - 1;
    if (peer_half > 1 || !vdr_cycles(s->peer_open, s->close, &peer) ||
        peer < 3 || total <= peer + r->gap) {
        r->flags |= VDR_BAD_PHASE;
        return;
    }
    r->lead_clocks = total - peer - r->gap;
    r->peer_clocks = peer - 1;
    r->peer_phase = (2 * ((s->peer_open[2] - origin) % 3) + peer_half + 1) % 6;
    if (r->peer_phase != (phase + 1 + r->lead_clocks + r->gap) % 6)
        r->flags |= VDR_BAD_PHASE;
}

static QPR_CODE void qpr_measure(struct qpr_row *r, uint32_t origin, uint32_t refresh)
{
    struct qpr_live *const live = (void *)(VDR_CODE + 0x1000);
    const bool prefix = r->geometry == QPR_PREFIX;
    /* Gap 65 also uses the original NOP at the end of the lead's JR
       delay slot as the first ordinary instruction in the runway. */
    const uint32_t runway = qpr_pc(qpr_pad) - 4;
    const uint32_t jump = prefix ? qpr_pc(qpr_close)
        : runway + 4 * (1 + VDR_PAD_CLOCKS + VDR_GAP_OVERHEAD - r->gap);
    const struct qpr_plan plan = {
        {r->peer, jump, r->age, origin, r->dirty, r->geometry == QPR_RESIDENT},
        r->victim,
    };
    memset(live, 0, sizeof *live);
    vdr_seed(r->victim);
    vdr_seed(VDR_DEMAND);
    vdr_seed(VDR_PRIMER & ~0x20000000u);
    vdr_seed(r->peer);
    fence();
    vi[3] = r->line;
    vi[4] = 0;
    fence();
    const bool complete = ((qpr_worker *)(uintptr_t)VDR_CODE)(live, &plan, 0, r->phase);
    r->live = *live;
    if (prefix) {
        memset(r->live.vdr.peer_open, 0, sizeof r->live.vdr.peer_open);
        r->live.vdr.peer_word = 0;
    }
    if (complete)
        qpr_check(r, origin, refresh);
    else
        r->flags |= BAD_EDGE;
}

enum { QPR_FAST, QPR_SWITCH, QPR_AFTER_VICTIM };

/* The second LW can reach an idle path only after the victim traffic.
   At short gaps the same observable completion stays fixed and one
   extra CPU clock of spacing removes one clock from the measured LW.
   Once settled, the exact victim row and its neighbor take different
   paths even at the same cache index. These intervals measure CPU
   returns (VR4300 UM §§4.9 and 11.3.2). */
static const struct {
    unsigned idle_column, dirty_column, floor;
} qpr_service[] QPR_DATA = {
    [QPR_SAME] = {QPR_SWITCH, QPR_AFTER_VICTIM, 70},
    [QPR_OTHER] = {QPR_FAST, QPR_FAST, 60},
    [QPR_ROW] = {QPR_SWITCH, QPR_FAST, 60},
    [QPR_INDEX_MATCH] = {QPR_SWITCH, QPR_AFTER_VICTIM, 70},
    [QPR_SIBLING_DEMAND] = {QPR_SWITCH, QPR_SWITCH, 60},
    [QPR_SIBLING_PEER] = {QPR_SWITCH, QPR_AFTER_VICTIM, 63},
    [QPR_SIBLING_EXACT] = {QPR_FAST, QPR_FAST, 52},
};
static const unsigned qpr_idle[3][3] QPR_DATA = {
    [QPR_FAST] = {36, 37, 36},
    [QPR_SWITCH] = {44, 44, 43},
    [QPR_AFTER_VICTIM] = {47, 47, 46},
};

static QPR_CODE void qpr_score(struct accu_result *result, const struct qpr_report *p)
{
    for (unsigned i = 0; i < p->count; ++i) {
        const struct qpr_row *const r = &p->rows[i];
        /* The separate prefix confirms the same first dependent-use
           response as the inferred lead time of every paired visit. */
        accu_timing_check(result, r->lead_clocks, 36, 36);
        if (r->geometry == QPR_PREFIX)
            continue;
        unsigned expected = 3;
        if (r->geometry != QPR_RESIDENT) {
            const unsigned column = r->dirty ? qpr_service[r->geometry].dirty_column
                                             : qpr_service[r->geometry].idle_column;
            expected = qpr_idle[column][r->peer_phase % 3];
            const unsigned floor = qpr_service[r->geometry].floor;
            if (r->dirty && expected + r->gap < floor)
                expected = floor - r->gap;
        }
        accu_timing_check(result, r->peer_clocks, expected, expected);
    }
}

static QPR_CODE void qpr_scope(struct accu_result *result, unsigned profile)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_ai_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    vdr_saved_mask = *vdr_mi_mask;
    accu_on_cleanup(vdr_restore);

    struct qpr_report *const p = (void *)ACCU_SCRATCH(probe_packet);
    memset(p, 0, offsetof(struct qpr_report, rows));
    p->magic = QPR_MAGIC;
    p->version = 1;
    p->stride = sizeof(struct qpr_row);
    p->profile = profile;
    p->code = VDR_CODE;
    p->demand = VDR_DEMAND;
    p->prime = VDR_PRIMER;
    p->demand_pc = qpr_pc(qpr_load);
    p->peer_pc = qpr_pc(qpr_peer);
    p->refresh = *vdr_ri;
    const bool compact = profile == QPR_COMPACT, reverse = profile == QPR_REVERSE;
    const unsigned cuts = compact ? QPR_COMPACT_CUTS : QPR_CUTS;
    p->expected = 4 * cuts;

    uint32_t original_vi[VI_REGS];
    const size_t bytes = 4 * (qpr_end - qpr_image);
    uint32_t *const screen = (void *)(0x80000000u | VDR_SCAN);
    if (!accu_guard_rcp_origin(&p->origin) || bytes > 0x1000 ||
        !(p->refresh & VDR_REFRESH_ENABLE) || !drain_empty_ai()) {
        p->flags |= BAD_DEVICE;
        goto finish;
    }
    dws_fill_scanout(screen);
    if (!configure_vi_at(original_vi, VDR_SCAN) || !wait_line(522)) {
        p->flags |= BAD_VIDEO;
        goto finish;
    }
    /* Keep VI compare available and admit no horizontal or vertical fetch. */
    vi[9] = gate[0];
    vi[10] = DSV_EMPTY;
    fence();
    if (!wait_line(0) || !wait_line(522) || !wait_line(0) ||
        vi[9] != gate[0] || vi[10] != DSV_EMPTY) {
        p->flags |= BAD_VIDEO;
        goto finish;
    }
    p->video[0] = vi[0];
    p->video[1] = vi[9];
    p->video[2] = vi[10];
    p->video[3] = vi[7];
    struct devices before, after;
    sample_devices(&before);
    if (!quiet(&before) || ai[2] || !qpr_bank_period(p)) {
        p->flags |= BAD_DEVICE;
        goto finish;
    }

    *vdr_mi_mask = VDR_MI_VI_ONLY;
    fence();
    accu_install_code((void *)(uintptr_t)VDR_CODE, qpr_image, bytes);
    for (unsigned visit = 0; visit < p->expected; ++visit) {
        const unsigned cell = reverse ? p->expected - 1 - visit : visit;
        const unsigned pair = cell / 2;
        const struct qpr_cut cut = qpr_cut_at(pair % cuts, compact);
        const unsigned age = pair < cuts ? VDR_EARLY : VDR_BUSY_TAIL;
        struct qpr_row *const r = &p->rows[p->count++];
        *r = (struct qpr_row){
            .geometry = cut.geometry, .phase = reverse ? 4 : 1, .age = age,
            .line = vdr_line(pair), .dirty = cell & 1, .gap = cut.gap,
            .victim = cut.geometry >= QPR_SIBLING_DEMAND ? QPR_SIBLING_VICTIM : VDR_VICTIM,
            .peer = qpr_peers[cut.geometry],
        };
        qpr_measure(r, p->origin, p->refresh);
        p->flags |= r->flags;
    }
    sample_devices(&after);
    if (!quiet(&after) || ai[2] || before.start != after.start || before.end != after.end ||
        before.current != after.current || vi[9] != p->video[1] || vi[10] != p->video[2])
        p->flags |= BAD_DEVICE;

finish:
    const size_t captured = offsetof(struct qpr_report, rows) + p->count * sizeof(struct qpr_row);
    data_cache_hit_writeback(p, captured);
    accu_probe_capture(VDR_ID, p, captured);
    accu_exact(result, p->flags, 0);
    if (!p->flags && p->count == p->expected)
        qpr_score(result, p);
}
