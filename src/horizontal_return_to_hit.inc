#include "horizontal_return_to_hit_layout.h"
#include "rdp_vi.h"

enum {
    RHT_ID = 1593, RHT_FULL_ID = 1594, RHT_MAGIC = 0x52485431, /* RHT1 */
    RHT_REPEATS = 2, RHT_PHASES = 2, RHT_STATES = 2, RHT_LINE_BASE = 60, RHT_LINES_PER_FIELD = 76,
    RHT_CTL = 0x13016, RHT_H_WINDOW = 0x006c02ec, RHT_V_WINDOW = 0x002501ff,
    RHT_V_EMPTY = 0x03ff0000, RHT_WIDTH = 320, RHT_COLOR = 0x294b294b,
};
enum { RHT_EMPTY, RHT_CLOSED, RHT_VISIBLE, RHT_MODES };
enum { RHT_ALU, RHT_READ, RHT_COP1, RHT_STORE, RHT_FIRST_ONLY };
enum {
    RHT_GAPS = 5, RHT_GROUP = RHT_PHASES * RHT_STATES,
    RHT_ALU_COP1 = RHT_FIRST_ONLY * RHT_GAPS,
    RHT_LWC1_COP1 = RHT_ALU_COP1 + RHT_GAPS,
    RHT_LW_CUT = RHT_LWC1_COP1 + RHT_GAPS,
    RHT_COP1_CUT = RHT_LW_CUT + 1,
    RHT_ALT_ALU = RHT_COP1_CUT + 1,
    RHT_ALT_LW = RHT_ALT_ALU + 2,
    RHT_ALT_CUT = RHT_ALT_LW + 2,
    RHT_FORMS = RHT_ALT_CUT + 1,
    RHT_CELLS = RHT_FORMS * RHT_GROUP,
};
enum {
    RHT_ROWS = RHT_MODES * RHT_REPEATS * RHT_CELLS,
    RHT_EXTRA_ROWS = 192,
    RHT_EXTRA_ATTEMPTS = 3,
};

struct rht_sample {
    uint32_t stamp[6], first[3], ordered, edge[2], beam[3], prime[3], values[4];
    uint32_t d_pre[2], d_post[2], i_pre[LRS_I_LINES], i_post[LRS_I_LINES];
};
struct rht_live {
    struct rht_sample s;
    uint32_t line, seed, saved_tag[2];
    uint64_t saved_regs[9];
};
struct rht_row {
    uint32_t mode, visit, ordinal, line, demand, lead, op, gap, cold, phase;
    uint32_t flags, clocks, first_clocks, ri[2], backing;
    struct rht_sample s;
};
struct rht_packet {
    uint32_t magic, version, stride, count, complete, flags, elapsed;
    uint32_t worker, body, close, hit, primer, scan, line_base, age, before, after;
    uint32_t video[RHT_MODES][14];
    struct rht_row rows[RHT_ROWS + RHT_EXTRA_ROWS];
};

#define RHT_WORK (*(struct rht_live *)ACCU_SCRATCH(load_store_live))
#define RHT_REPORT (*(struct rht_packet *)ACCU_SCRATCH(probe_packet))
#define RHT_FB (ACCU_SCRATCH_BASE + ACCU_timed_scanout_OFFSET)
#define RHT_SCAN_WORDS (ACCU_timed_scanout_BYTES / sizeof(uint32_t))

_Static_assert(sizeof RHT_WORK == RHT_LIVE_BYTES && RHT_LIVE_BYTES <= ACCU_load_store_live_BYTES &&
               offsetof(struct rht_sample, first) == RHT_FIRST &&
               offsetof(struct rht_sample, prime) == RHT_PRIME &&
               offsetof(struct rht_sample, i_post) == RHT_IPOST &&
               offsetof(struct rht_live, line) == RHT_LINE &&
               offsetof(struct rht_live, saved_regs) == RHT_SAVE_REGS &&
               (RHT_ALT & D_INDEX) != (RHT_HIT & D_INDEX) &&
               (RHT_ALT & D_INDEX) < (LRS_LIVE & D_INDEX) &&
               RHT_ALT + LRS_ALIAS + 16 <= DATA_END && DATA_END <= RHT_FB &&
               sizeof(struct rht_row) == 208 && offsetof(struct rht_packet, rows) == 236 &&
               sizeof RHT_REPORT + 64 <= ACCU_probe_packet_BYTES,
               "RHT1 packet, sampler workspace and operand addresses");
ACCU_SCRATCH_BEFORE(timed_scanout, probe_packet);

extern const uint32_t rht_image[], rht_end[];
extern const uint32_t rht_epoch_image[], rht_epoch_end[];
static volatile uint32_t *const rht_vi = (void *)0xa4400000u;
static volatile const uint32_t *const rht_ri = (void *)0xa4700010u;

static void rht_select(struct rht_row *r, unsigned mode, unsigned visit, unsigned index)
{
    const unsigned cell = visit ? RHT_CELLS - index - 1 : index;
    const unsigned form = cell / RHT_GROUP;
    r->mode = mode;
    r->visit = visit;
    r->ordinal = cell;
    r->line = RHT_LINE_BASE + 4 * (index % RHT_LINES_PER_FIELD);
    r->phase = cell % RHT_PHASES;
    r->cold = cell / RHT_PHASES % RHT_STATES;
    r->demand = LRS_DEMAND;
    r->lead = 0;
    r->gap = form % RHT_GAPS;
    if (form < RHT_ALU_COP1) {
        r->op = form / RHT_GAPS;
    } else if (form < RHT_LW_CUT) {
        r->lead = 1;
        r->op = form < RHT_LWC1_COP1 ? RHT_ALU : RHT_COP1;
    } else if (form < RHT_ALT_ALU) {
        r->lead = form == RHT_COP1_CUT;
        r->op = RHT_FIRST_ONLY;
        r->gap = 0;
    } else {
        r->demand = RHT_ALT;
        r->op = form < RHT_ALT_LW ? RHT_ALU : form < RHT_ALT_CUT ? RHT_READ : RHT_FIRST_ONLY;
        r->gap = form % 2 ? 3 : 0;
    }
    r->flags = r->clocks = r->first_clocks = 0;
}

static void rht_install_slots(const struct rht_row *r)
{
    static const uint32_t successor[] = {
        0x00604825u, /* OR t1,v1,zero */
        0x8cc90000u, /* LW t1,0(a2) */
        0xc4c60000u, /* LWC1 f6,0(a2) */
        0xacc20000u, /* SW v0,0(a2) */
    };
    volatile uint32_t *const body = UncachedAddr((void *)(LRS_CODE + LRS_BODY_OFF));
    body[0] = r->lead ? 0xc4840000u : 0x8c880000u;
    for (unsigned i = 1; i < LRS_BODY_CLOCKS; ++i)
        body[i] = 0;
    if (r->op == RHT_FIRST_ONLY) {
        body[1] = 0x40104800u; /* MFC0 s0,Count */
        body[4] = 0x40114800u;
        body[7] = 0x40124800u;
    } else {
        body[1 + r->gap] = successor[r->op];
    }
    __asm__ volatile("sync" ::: "memory");
    inst_cache_hit_invalidate((void *)(LRS_CODE + LRS_BODY_OFF), LRS_BODY_CLOCKS * 4);
}

static uint32_t rht_seed(unsigned line, unsigned word)
{
    uint32_t value = (line == RHT_HIT ? LRS_RESIDENT : seed(0, 0)) ^ (0x07030101u * word);
    return (line == LRS_DEMAND + LRS_ALIAS || line == RHT_ALT + LRS_ALIAS) ? ~value : value;
}

static void rht_prepare(uintptr_t framebuffer)
{
    const unsigned lines[] = {LRS_DEMAND, RHT_HIT, RHT_ALT, LRS_DEMAND + LRS_ALIAS, RHT_ALT + LRS_ALIAS};
    for (unsigned i = 0; i < sizeof lines / sizeof *lines; ++i) {
        const unsigned line = lines[i];
        data_cache_hit_writeback_invalidate((void *)line, 16);
        volatile uint32_t *const ram = UncachedAddr((void *)line);
        for (unsigned n = 0; n < 4; ++n)
            ram[n] = rht_seed(line, n);
    }
    void *const primer = (void *)(LRS_DEMAND + LRS_PRIME);
    data_cache_hit_writeback_invalidate(primer, 16);
    *(volatile uint32_t *)UncachedAddr(primer) = LRS_PRIME_WORD;
    data_cache_hit_writeback_invalidate((void *)framebuffer, ACCU_timed_scanout_BYTES);
    volatile uint32_t *const scan = UncachedAddr((void *)framebuffer);
    for (unsigned i = 0; i < RHT_SCAN_WORDS; ++i)
        scan[i] = RHT_COLOR;
    __asm__ volatile("sync" ::: "memory");
}

static bool rht_wait_line(unsigned line)
{
    const uint32_t start = TICKS_READ();
    do {
        if ((rht_vi[4] & 0x3feu) == line)
            return true;
    } while (TICKS_READ() - start < TICKS_FROM_MS(40));
    return false;
}

static bool rht_configure(uintptr_t framebuffer)
{
    static const uint32_t setup[] = {
        0, 0, RHT_WIDTH, 1023, 0, 0x03e52239, 525, 3093,
        0x0c150c15, 0, RHT_V_EMPTY, 0x000e0204, 512, 1024,
    };
    accu_vi_stop_scanout();
    rht_vi[1] = framebuffer & 0x1fffffffu;
    for (unsigned i = 2; i < sizeof setup / sizeof *setup; ++i)
        if (i != 4)
            rht_vi[i] = setup[i];
    return accu_vi_start_scanout(RHT_CTL, 0, RHT_V_EMPTY);
}

static bool rht_video(unsigned mode, uint32_t video[14])
{
    if (!rht_wait_line(0))
        return false;
    const uint32_t horizontal = mode == RHT_VISIBLE ? RHT_H_WINDOW : 0;
    const uint32_t vertical = mode == RHT_EMPTY ? RHT_V_EMPTY : RHT_V_WINDOW;
    rht_vi[9] = horizontal;
    rht_vi[10] = vertical;
    __asm__ volatile("sync" ::: "memory");
    for (unsigned i = 0; i < 14; ++i)
        video[i] = rht_vi[i];
    return video[0] == RHT_CTL && video[2] == RHT_WIDTH &&
           video[9] == horizontal && video[10] == vertical;
}

static unsigned rht_backing(struct rht_row *r)
{
    const unsigned lines[] = {r->demand, RHT_HIT, r->demand + LRS_ALIAS};
    unsigned flags = 0;
    data_cache_hit_writeback_invalidate((void *)RHT_HIT, 16);
    __asm__ volatile("sync" ::: "memory");
    for (unsigned i = 0; i < sizeof lines / sizeof *lines; ++i) {
        volatile uint32_t *const ram = UncachedAddr((void *)lines[i]);
        for (unsigned word = 0; word < 4; ++word) {
            const bool written = i == 1 && word == 0 && r->op == RHT_STORE;
            const uint32_t expected = written ? LRS_STORE_WORD : rht_seed(lines[i], word);
            const uint32_t value = ram[word];
            if (i == 1 && word == 0)
                r->backing = value;
            if (value != expected)
                flags |= BAD_DATA;
        }
    }
    if (r->op == RHT_STORE) {
        *(volatile uint32_t *)UncachedAddr((void *)RHT_HIT) = LRS_RESIDENT;
        __asm__ volatile("sync" ::: "memory");
    }
    return flags;
}

static unsigned rht_inspect(struct rht_row *r, uint32_t phase_origin)
{
    const struct rht_sample *const s = &r->s;
    unsigned flags = 0;
    const uint32_t address[] = {r->demand, RHT_HIT};
    if (!tag_is(s->d_pre[0], address[0] + (r->cold ? LRS_ALIAS : 0), 0xc0) ||
        !tag_is(s->d_post[0], address[0], 0xc0) ||
        !tag_is(s->d_pre[1], address[1], 0xc0) || !tag_is(s->d_post[1], address[1], 0xc0))
        flags |= BAD_TAG;
    for (unsigned i = 0; i < LRS_I_LINES; ++i) {
        const uintptr_t pc = LRS_CODE + LRS_FIRST_I_LINE + 32 * i;
        if (!tag_is(s->i_pre[i], pc, 0x80) || !tag_is(s->i_post[i], pc, 0x80))
            flags |= BAD_TAG;
    }
    const uint32_t lead = rht_seed(r->demand, 0);
    const bool int_successor = r->op == RHT_ALU || r->op == RHT_READ;
    if (s->values[0] != (r->lead ? RHT_SENTINEL : lead) ||
        s->values[2] != (r->lead ? lead : RHT_SENTINEL) ||
        s->values[1] != (int_successor ? LRS_RESIDENT : RHT_SENTINEL) ||
        s->values[3] != (r->op == RHT_COP1 ? LRS_RESIDENT : RHT_SENTINEL) ||
        s->prime[2] != LRS_PRIME_WORD)
        flags |= BAD_DATA;
    const uint32_t half = s->stamp[1] - s->stamp[0] - 1;
    const unsigned phase = accu_count_phase_unwrap(2 * (s->stamp[2] % 3) + half, s->stamp[2], phase_origin);
    if (!accu_count_phase_cycles(s->stamp, &r->clocks) ||
        phase % 6 != r->phase ||
        s->ordered - s->stamp[5] > 64)
        flags |= BAD_CLOCK;
    if (r->op == RHT_FIRST_ONLY) {
        const uint32_t first[] = {s->stamp[0], s->stamp[1], s->stamp[2], s->first[0], s->first[1], s->first[2]};
        if (!accu_count_phase_cycles(first, &r->first_clocks))
            flags |= BAD_CLOCK;
    }
    if ((s->beam[0] & 0x3feu) != r->line - 2 || (s->beam[1] & 0x3feu) != r->line ||
        (s->beam[2] & 0x3feu) != r->line || s->edge[1] - s->edge[0] > 150 ||
        s->prime[0] - (s->edge[1] + RHT_EDGE_AGE - RHT_PRIME_LEAD) > 32 ||
        s->stamp[2] - (s->edge[1] + RHT_EDGE_AGE) > 70 ||
        s->prime[1] - s->prime[0] > 100 ||
        s->stamp[2] - s->prime[1] > RHT_PRIME_LEAD + 70)
        flags |= BAD_EDGE;
    if (!(r->ri[0] & 0x20000u) || ((r->ri[0] ^ r->ri[1]) & ~0x10000u))
        flags |= BAD_DEVICE;
    return flags | rht_backing(r);
}

static const struct rht_row *rht_at(const struct rht_row *r, unsigned repeats,
                                    unsigned mode, unsigned form, unsigned cold)
{
    const unsigned cell = form * RHT_GROUP + cold * RHT_PHASES + r->phase;
    const unsigned ordinal = r->visit ? RHT_CELLS - cell - 1 : cell;
    return &RHT_REPORT.rows[(mode * repeats + r->visit) * RHT_CELLS + ordinal];
}

static bool rht_common_opening(const struct rht_row *const group[4])
{
    uint32_t lo = 0, hi = UINT32_MAX;
    for (unsigned i = 0; i < 4; ++i) {
        const struct rht_sample *const s = &group[i]->s;
        const uint32_t open_earliest = s->stamp[2] - s->edge[1];
        const uint32_t open_latest = s->stamp[2] - s->edge[0];
        if (open_earliest > lo)
            lo = open_earliest;
        if (open_latest < hi)
            hi = open_latest;
    }
    return lo <= hi;
}

static bool rht_late_service(const struct rht_row *r)
{
    /* Visible scanout can extend service in either CPU phase.
       Identify extended service without using the successor's
       expected recovery cost. The extended interval depends on
       launch history, so retain its absolute stamps as evidence. */
    return r->mode == RHT_VISIBLE && r->cold && r->clocks >= 80;
}

static void rht_score_row(struct accu_result *result, const struct rht_row *r)
{
    const bool slow = r->mode == RHT_VISIBLE || r->demand == RHT_ALT;
    if (rht_late_service(r)) {
        if (r->op == RHT_FIRST_ONLY)
            accu_timing_check(result, (int32_t)r->clocks - (int32_t)r->first_clocks, 13, 13);
        return;
    }
    const bool hit = r->op != RHT_ALU && r->op != RHT_FIRST_ONLY;
    const int32_t extra = hit && r->gap < 3 ? 3 - r->gap : 0;
    const struct band lead = slow ? (struct band){56, 57} : (struct band){49, 50};
    const int32_t minimum = r->cold ? lead.min + extra : LRS_BODY_CLOCKS + 2;
    const int32_t maximum = r->cold ? lead.max + extra : LRS_BODY_CLOCKS + 2;
    accu_timing_check(result, r->clocks, minimum, maximum);
    if (r->op == RHT_FIRST_ONLY)
        accu_timing_check(result, r->first_clocks, minimum - 13, maximum - 13);
}

static bool rht_needs_pair(const struct rht_row *r)
{
    return r->op != RHT_ALU && (r->op != RHT_FIRST_ONLY || r->mode != RHT_EMPTY);
}

static void rht_group(const struct rht_row *r, unsigned repeats, const struct rht_row *group[4])
{
    const unsigned form = r->ordinal / RHT_GROUP;
    const bool first = r->op == RHT_FIRST_ONLY;
    const unsigned control = first ? form : r->demand == RHT_ALT ? RHT_ALT_ALU + (r->gap != 0) :
                             (r->lead ? RHT_ALU_COP1 : 0) + r->gap;
    const unsigned mode = first ? RHT_EMPTY : r->mode;
    group[0] = r;
    group[1] = rht_at(r, repeats, r->mode, form, false);
    group[2] = rht_at(r, repeats, mode, control, true);
    group[3] = rht_at(r, repeats, mode, control, false);
}

static bool rht_score_pair(struct accu_result *result, const struct rht_row *const group[4])
{
    const struct rht_row *const r = group[0];
    const bool first = r->op == RHT_FIRST_ONLY;
    if (rht_late_service(r) || (!first && rht_late_service(group[2])) || !rht_common_opening(group))
        return false;
    if (first) {
        const bool visible_primary = r->mode == RHT_VISIBLE && r->demand != RHT_ALT;
        const int32_t delta = (int32_t)r->first_clocks - (int32_t)group[2]->first_clocks;
        accu_timing_check(result, delta, visible_primary ? 7 : 0, visible_primary ? 8 : 0);
    } else {
        const int32_t extra = r->gap < 3 ? 3 - r->gap : 0;
        const int32_t delta = (int32_t)r->clocks - (int32_t)group[1]->clocks -
                              (int32_t)group[2]->clocks + (int32_t)group[3]->clocks;
        accu_timing_check(result, delta, extra, extra);
    }
    return true;
}

static bool rht_measure(struct rht_row *r, uint32_t phase_origin)
{
    RHT_WORK.line = r->line;
    RHT_WORK.seed = r->demand + (r->cold ? LRS_ALIAS : 0);
    /* 2 * 2^32 is two modulo six. Gate relative to one Count
       origin so the same raw phase does not select a different RCP
       residue on the far side of a wrap. */
    RHT_WORK.s.prime[2] = phase_origin;
    const unsigned phase = accu_count_phase_relative(r->phase, phase_origin);
    r->ri[0] = *rht_ri;
    const unsigned completed = ((unsigned (*)(const void *, struct rht_live *, const void *, unsigned))LRS_CODE)
        ((const void *)r->demand, &RHT_WORK, (const void *)RHT_HIT, phase);
    r->ri[1] = *rht_ri;
    if (completed) {
        r->s = RHT_WORK.s;
        r->flags = rht_inspect(r, phase_origin);
    } else {
        memset(&r->s, 0, sizeof r->s);
        r->s.edge[1] = RHT_WORK.s.edge[1];
        r->s.beam[2] = RHT_WORK.s.beam[2];
        r->flags = BAD_EDGE;
    }
    RHT_REPORT.flags |= r->flags;
    return completed;
}

static const struct rht_row *rht_recover_row(const struct rht_row *original, uint32_t phase_origin)
{
    const unsigned index = RHT_REPORT.complete - RHT_ROWS;
    if (index == RHT_EXTRA_ROWS || (!(index % RHT_LINES_PER_FIELD) && !rht_wait_line(0))) {
        RHT_REPORT.flags |= BAD_EDGE;
        return NULL;
    }
    struct rht_row *const r = &RHT_REPORT.rows[RHT_REPORT.complete++];
    RHT_REPORT.version = 2;
    *r = *original;
    r->line = RHT_LINE_BASE + 4 * (index % RHT_LINES_PER_FIELD);
    r->clocks = r->first_clocks = 0;
    rht_install_slots(r);
    return rht_measure(r, phase_origin) && !r->flags ? r : NULL;
}

static bool rht_recover_pair(struct accu_result *result, const struct rht_row *r, unsigned repeats,
                             uint32_t phase_origin)
{
    if (repeats != RHT_REPEATS || r->mode != RHT_VISIBLE)
        return false;

    /* Try fresh lines in the same reciprocal order. The original group
       can contain real extended service in both phases. Keep every
       extra observation and require a genuinely nominal matched group. */
    for (unsigned attempt = 0; attempt < RHT_EXTRA_ATTEMPTS; ++attempt)
        for (unsigned n = 0; n < RHT_PHASES; ++n) {
            const unsigned phase = r->visit ? RHT_PHASES - n - 1 : n;
            const struct rht_row *const target = &RHT_REPORT.rows[(r->mode * repeats + r->visit) * RHT_CELLS];
            const unsigned form = r->ordinal / RHT_GROUP;
            const unsigned cell = form * RHT_GROUP + RHT_PHASES + phase;
            const unsigned ordinal = r->visit ? RHT_CELLS - cell - 1 : cell;
            const struct rht_row *group[4];
            rht_group(&target[ordinal], repeats, group);
            const unsigned size = r->op == RHT_FIRST_ONLY ? 2 : 4;
            for (unsigned i = 0; i < size; ++i) {
                const unsigned member = r->visit ? i : size - i - 1;
                const struct rht_row *const sample = rht_recover_row(group[member], phase_origin);
                if (!sample)
                    return false;
                group[member] = sample;
                rht_score_row(result, sample);
            }
            if (rht_score_pair(result, group))
                return true;
        }
    return false;
}

static void rht_score(struct accu_result *result, unsigned repeats, uint32_t phase_origin)
{
    bool matched[RHT_MODES][RHT_REPEATS][RHT_FORMS] = {0};
    /* VR4300 §3.2.1 and §4.6 separate a structural cache interlock
       from a pipeline stall. Compare recovery within nominal service. */
    for (unsigned i = 0; i < RHT_REPORT.count; ++i) {
        const struct rht_row *const r = &RHT_REPORT.rows[i];
        rht_score_row(result, r);
        if (!r->cold || !rht_needs_pair(r))
            continue;
        const struct rht_row *group[4];
        rht_group(r, repeats, group);
        matched[r->mode][r->visit][r->ordinal / RHT_GROUP] |= rht_score_pair(result, group);
    }
    for (unsigned mode = 0; mode < RHT_MODES; ++mode)
        for (unsigned visit = 0; visit < repeats; ++visit)
            for (unsigned form = 0; form < RHT_FORMS; ++form) {
                const struct rht_row *const r = &RHT_REPORT.rows[(mode * repeats + visit) * RHT_CELLS];
                const struct rht_row *const arm = rht_at(r, repeats, mode, form, false);
                if (rht_needs_pair(arm) && !matched[mode][visit][form] &&
                    !rht_recover_pair(result, arm, repeats, phase_origin)) {
                    RHT_REPORT.flags |= BAD_EDGE;
                    accu_exact(result, RHT_REPORT.flags, 0);
                    return;
                }
            }
}
static void rht_capture(struct accu_result *result)
{
    (void)result;
    RHT_REPORT.elapsed = TICKS_READ() - RHT_REPORT.elapsed;
    const unsigned id = RHT_REPORT.count == RHT_ROWS ? RHT_FULL_ID : RHT_ID;
    accu_probe_capture(id, &RHT_REPORT, offsetof(struct rht_packet, rows) +
                       RHT_REPORT.complete * sizeof(struct rht_row));
}

static void rht_run(struct accu_result *result, unsigned repeats)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t start = TICKS_READ();
    memset(&RHT_REPORT, 0, offsetof(struct rht_packet, rows));
    RHT_REPORT.magic = RHT_MAGIC;
    RHT_REPORT.version = 1;
    RHT_REPORT.stride = sizeof(struct rht_row);
    RHT_REPORT.count = RHT_MODES * repeats * RHT_CELLS;
    RHT_REPORT.elapsed = start;
    RHT_REPORT.worker = LRS_CODE;
    RHT_REPORT.body = LRS_CODE + LRS_BODY_OFF;
    RHT_REPORT.close = LRS_CODE + RHT_CLOSE;
    RHT_REPORT.hit = RHT_HIT;
    RHT_REPORT.primer = LRS_DEMAND + LRS_PRIME;
    RHT_REPORT.scan = RHT_FB;
    RHT_REPORT.line_base = RHT_LINE_BASE;
    RHT_REPORT.age = RHT_EDGE_AGE;
    C0_WRITE_STATUS((C0_STATUS() | 0x24000000u) & ~1u);
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    accu_after_cleanup(rht_capture);
    RHT_REPORT.before = accu_refresh_devices_busy();
    if (RHT_REPORT.before || 4 * (rht_epoch_end - rht_epoch_image) != LRS_CODE_BYTES || !rht_configure(RHT_FB)) {
        RHT_REPORT.flags = BAD_SETUP;
        goto done;
    }

    rht_prepare(RHT_FB);
    accu_install_code((void *)LRS_CODE, rht_epoch_image, LRS_CODE_BYTES);
    for (unsigned mode = 0; mode < RHT_MODES; ++mode) {
        if (!rht_video(mode, RHT_REPORT.video[mode])) {
            RHT_REPORT.flags |= BAD_SETUP;
            goto done;
        }
        for (unsigned visit = 0; visit < repeats; ++visit) {
            if (visit && !rht_wait_line(0)) {
                RHT_REPORT.flags |= BAD_EDGE;
                goto done;
            }
            for (unsigned i = 0; i < RHT_CELLS; ++i) {
                if (i == RHT_LINES_PER_FIELD && !rht_wait_line(0)) {
                    RHT_REPORT.flags |= BAD_EDGE;
                    goto done;
                }
                struct rht_row *const r = &RHT_REPORT.rows[RHT_REPORT.complete++];
                rht_select(r, mode, visit, i);
                if (!(i % RHT_GROUP))
                    rht_install_slots(r);
                if (!rht_measure(r, start))
                    goto done;
            }
        }
    }
    const volatile uint32_t *const scan = UncachedAddr((void *)RHT_FB);
    if (scan[0] != RHT_COLOR || scan[RHT_SCAN_WORDS - 1] != RHT_COLOR)
        RHT_REPORT.flags |= BAD_DATA;
done:
    RHT_REPORT.after = accu_refresh_devices_busy();
    if (RHT_REPORT.after)
        RHT_REPORT.flags |= BAD_DEVICE;
    accu_exact(result, RHT_REPORT.flags, 0);
    if (!RHT_REPORT.flags && RHT_REPORT.complete == RHT_REPORT.count) {
        rht_score(result, repeats, start);
        if (RHT_REPORT.version == 2 && (RHT_REPORT.after = accu_refresh_devices_busy())) {
            RHT_REPORT.flags |= BAD_DEVICE;
            accu_exact(result, RHT_REPORT.flags, 0);
        }
    }
}

static void rht_test(struct accu_result *result) { rht_run(result, 1); }

#include "vi_primer_bank_selection.inc"

static void rht_full(struct accu_result *result)
{
    if (accu_test_argument() == RPB_PROFILE)
        rpb_run(result);
    else
        rht_run(result, RHT_REPEATS);
}
