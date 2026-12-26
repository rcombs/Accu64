#include "visible_dirty_read_layout.h"
#include "cpu/count_phase.h"

enum {
    VDR_ID = 4001, VDR_MAGIC = 0x56445232, VDR_EDGE_MAGIC = 0x56445233, VDR_RELEASE_MAGIC = 0x56445234,
    VDR_SCAN = 0x618000, VDR_FIRST_LINE = 64, VDR_LINE_STRIDE = 32, VDR_LINE_SLOTS = 13,
    VDR_EARLY = 240, VDR_BEFORE_BURST = 952, VDR_BUSY_TAIL = 984, VDR_BUSY_LEAD = 1016,
    VDR_SHORT_GAP = 12, VDR_MIDDLE_GAP = 36, VDR_LONG_GAP = 64,
    VDR_BAD_PHASE = 32, VDR_BAD_TAG = 64,
    VDR_REFRESH_BANK = 0x10000, VDR_REFRESH_ENABLE = 0x20000, VDR_MI_VI_ONLY = 0x595,
    VDR_EDGE_BEFORE = 1000, VDR_EDGE_AFTER = 1024, VDR_EDGE_LINE = 96, VDR_ADJACENT_LINE = 98,
    VDR_RELEASE_FORWARD = 5, VDR_RELEASE_REVERSE = 6,
    VDR_BAD_FINE = 128,
};
enum { VDR_PREFIX, VDR_SAME_BANK, VDR_OTHER_BANK, VDR_RESIDENT };
static const unsigned vdr_ages[] = {VDR_EARLY, VDR_BEFORE_BURST, 968, 976, VDR_BUSY_TAIL, 992, 1000, VDR_BUSY_LEAD};
static const unsigned vdr_gaps[] = {VDR_SHORT_GAP, VDR_MIDDLE_GAP, VDR_LONG_GAP};
static const unsigned vdr_edge_ages[] = {
    VDR_EDGE_BEFORE, 1004, 1008, 1010, 1012, 1014, VDR_BUSY_LEAD, 1020, VDR_EDGE_AFTER, 1032, 1040,
};
static const unsigned vdr_edge_compact_ages[] __attribute__((section(".rodata.vdr_edge_compact_ages"))) = {
    VDR_EDGE_BEFORE, VDR_EDGE_AFTER,
};
static const unsigned vdr_edge_phases[] = {0, 1, 2, 3, 4, 5};
static const unsigned vdr_edge_compact_phases[] __attribute__((section(".rodata.vdr_edge_compact_phases"))) = {1, 4};
/* Release profiles use CPU clocks from the first high Cause sample. */
static const uint16_t vdr_release_ages[] = {
    2000, 2026, 2027, 2028, 2029, 2030, 2031, 2032, 2033, 2034, 2035, 2036, 2037, 2038, 2039, 2040,
    2044, 2048, 2052, 2056, 2057, 2058, 2059, 2060, 2061, 2062, 2063, 2064, 2065, 2066, 2067,
    2068, 2069, 2070, 2071, 2072, 2073, 2074, 2075, 2076, 2077, 2078, 2079, 2080, 2100,
};
static const uint16_t vdr_adjacent_ages[] = {
    2000, 2048, 2060, 2061, 2062, 2063, 2064, 2065, 2066, 2067, 2068, 2069, 2070, 2074, 2080, 2100,
};
static const uint16_t vdr_release_compact[] __attribute__((section(".rodata.vdr_release_compact"))) = {
    2000, 2048, 2064, 2100,
};
enum {
    VDR_AGES = sizeof vdr_ages / sizeof *vdr_ages,
    VDR_GAPS = sizeof vdr_gaps / sizeof *vdr_gaps,
    VDR_CUTS = 1 + VDR_RESIDENT * VDR_GAPS,
    VDR_LEGACY_ROWS = 4 * VDR_AGES * VDR_CUTS,
    VDR_EDGE_AGES = sizeof vdr_edge_ages / sizeof *vdr_edge_ages,
    VDR_EDGE_PHASES = sizeof vdr_edge_phases / sizeof *vdr_edge_phases,
    VDR_EDGE_COMPACT_AGES = sizeof vdr_edge_compact_ages / sizeof *vdr_edge_compact_ages,
    VDR_EDGE_COMPACT_PHASES = sizeof vdr_edge_compact_phases / sizeof *vdr_edge_compact_phases,
    VDR_RELEASE_AGES = sizeof vdr_release_ages / sizeof *vdr_release_ages,
    VDR_ADJACENT_AGES = sizeof vdr_adjacent_ages / sizeof *vdr_adjacent_ages,
    VDR_RELEASE_COMPACT = sizeof vdr_release_compact / sizeof *vdr_release_compact,
    VDR_RELEASE_ROWS = 8 * (VDR_RELEASE_AGES + VDR_ADJACENT_AGES),
};
_Static_assert(4 * VDR_EDGE_AGES * VDR_EDGE_PHASES <= VDR_LEGACY_ROWS &&
               VDR_LEGACY_ROWS <= VDR_RELEASE_ROWS,
               "Visible admission sweep fits in the original packet");

static const struct vdr_cut { unsigned route, gap; } vdr_compact[] = {
    {VDR_PREFIX, 0},
    {VDR_SAME_BANK, VDR_SHORT_GAP},
    {VDR_SAME_BANK, VDR_MIDDLE_GAP},
    {VDR_SAME_BANK, VDR_LONG_GAP},
    {VDR_OTHER_BANK, VDR_MIDDLE_GAP},
    {VDR_RESIDENT, VDR_SHORT_GAP},
};
enum { VDR_COMPACT_CUTS = sizeof vdr_compact / sizeof *vdr_compact };

struct vdr_plan {
    uint32_t peer, jump, age, origin, dirty, resident;
};
struct vdr_sample {
    uint32_t pre_tag, peer_pre_tag, edge_lo, edge_hi, beam, refresh_before, prime_open, prime_close;
    uint32_t open[3], peer_open[3], close[3];
    uint32_t word, peer_word, prime_word, post_tag, peer_post_tag, beam_after, refresh_after;
    uint32_t clear_cause, rise_cause, demand_tail[3];
};
struct vdr_row {
    uint32_t visible, age, line, dirty, route, gap, phase, flags;
    uint32_t first_or_pair, peer_clocks, prefix_to_peer, victim_word;
    struct vdr_sample sample;
};
struct vdr_fine {
    uint32_t prior[4], stamps[6], first, target, half, cause[VDR_FINE_SAMPLES];
};
struct vdr_report {
    uint32_t magic, complete, expected, flags, stride, argument, origin, scan, scan_hash;
    uint32_t code, demand_pc, peer_pc, refresh, phase, elapsed, vi[VI_REGS];
    struct devices before, after;
    uint32_t ai_control[2];
    struct vdr_row rows[VDR_RELEASE_ROWS];
    struct vdr_fine fine[VDR_RELEASE_ROWS];
};

_Static_assert(VDR_CODE == ACCU_SCRATCH_BASE + ACCU_cache_probe_arena_OFFSET &&
               sizeof(struct vdr_report) <= ACCU_probe_packet_BYTES &&
               offsetof(struct vdr_report, rows) == 228 && sizeof(struct vdr_row) == 164 &&
               VDR_SCAN + 320 * 240 * 2 <= ACCU_EXPANSION_FIXTURE_END,
               "Dirty-read code, packet and scanout placement");
_Static_assert(sizeof(struct vdr_sample) == VDR_SAMPLE_BYTES &&
               offsetof(struct vdr_sample, demand_tail) == VDR_DEMAND_TAIL &&
               offsetof(struct vdr_plan, resident) == VDR_PLAN_RESIDENT &&
               (VDR_DEMAND - VDR_VICTIM) % CACHE_BYTES == 0 &&
               (VDR_SAME_BANK_PEER - VDR_OTHER_BANK_PEER) % CACHE_BYTES == 0 &&
               (VDR_DEMAND - VDR_SAME_BANK_PEER) % CACHE_BYTES != 0 &&
               (0x1000 % CACHE_BYTES) != (VDR_DEMAND % CACHE_BYTES),
               "Dirty-read runner layout and cache indices");
_Static_assert(sizeof(struct vdr_fine) == VDR_FINE_BYTES &&
               offsetof(struct vdr_fine, prior) == VDR_FINE_PRIOR &&
               offsetof(struct vdr_fine, stamps) == VDR_FINE_STAMPS &&
               offsetof(struct vdr_fine, first) == VDR_FINE_FIRST &&
               offsetof(struct vdr_fine, target) == VDR_FINE_TARGET &&
               offsetof(struct vdr_fine, half) == VDR_FINE_HALF &&
               offsetof(struct vdr_fine, cause) == VDR_FINE_CAUSE &&
               VDR_FINE_OFFSET >= 0x1000 + VDR_SAMPLE_BYTES &&
               VDR_FINE_OFFSET + VDR_FINE_BYTES < CACHE_BYTES,
               "Dirty-read Cause witness stays at a separate cached index");

static volatile uint32_t *const vdr_mi_mask = (void *)0xa430000cu;
static volatile const uint32_t *const vdr_ri = (void *)0xa4700010u;
static uint32_t vdr_saved_mask;
extern const uint32_t vdr_image[], vdr_end[], vdr_pad[], vdr_close[], vdr_load[], vdr_peer[];
extern const uint32_t vdr_warm_bound[], vdr_edge_gate[], vdr_launch_gate[], vdr_fine_end[], vdr_fine_patches[];
typedef unsigned vdr_worker(struct vdr_sample *, const struct vdr_plan *, unsigned, unsigned);

static void vdr_restore(void)
{
    vi[4] = 0;
    uint32_t mask = 0;
    for (unsigned i = 0; i < 6; ++i)
        mask |= (vdr_saved_mask & (1u << i) ? 2u : 1u) << (2 * i);
    *vdr_mi_mask = mask;
    accu_overlap_ai_restore();
    accu_probe_restore_video();
}

static inline uint32_t vdr_pc(const uint32_t *slot)
{
    return VDR_CODE + 4 * (slot - vdr_image);
}

static inline uint32_t vdr_word(uint32_t address, unsigned word)
{
    return 0x5263ca91u ^ PhysicalAddr((void *)address) ^ (0x1276c87fu * word);
}

static void vdr_seed(uint32_t address)
{
    data_cache_hit_writeback_invalidate((void *)address, 16);
    volatile uint32_t *const ram = UncachedAddr((void *)address);
    for (unsigned i = 0; i < 4; ++i)
        ram[i] = vdr_word(address, i);
}

static bool vdr_check_words(uint32_t address, uint32_t first)
{
    const volatile uint32_t *const ram = UncachedAddr((void *)address);
    if (ram[0] != first)
        return false;
    for (unsigned i = 1; i < 4; ++i)
        if (ram[i] != vdr_word(address, i))
            return false;
    return true;
}

static inline bool vdr_tag(uint32_t raw, uint32_t address)
{
    return (raw & 0x0fffffc0u) == (((address & 0x1ffff000u) >> 4) | 0xc0u);
}

static bool vdr_cycles(const uint32_t open[3], const uint32_t close[3], uint32_t *clocks)
{
    const uint32_t counts[] = {open[0], open[1], open[2], close[0], close[1], close[2]};
    return accu_count_phase_cycles(counts, clocks);
}

static void vdr_inspect(const struct vdr_report *p, struct vdr_row *r, uint32_t peer,
                        bool admission, bool fine)
{
    const struct vdr_sample *const s = &r->sample;
    const bool prefix = r->route == VDR_PREFIX;
    const bool resident = r->route == VDR_RESIDENT;
    if (!vdr_tag(s->pre_tag, VDR_VICTIM) || !vdr_tag(s->post_tag, VDR_DEMAND) ||
        (resident ? !vdr_tag(s->peer_pre_tag, peer) : (s->peer_pre_tag & 0xc0) != 0) ||
        (prefix ? (s->peer_post_tag & 0xc0) != 0 : !vdr_tag(s->peer_post_tag, peer)))
        r->flags |= VDR_BAD_TAG;

    const volatile uint32_t *const victim = UncachedAddr((void *)VDR_VICTIM);
    const uint32_t expected = r->dirty ? VDR_WORD_DIRTY : vdr_word(VDR_VICTIM, 0);
    r->victim_word = victim[0];
    if (s->word != vdr_word(VDR_DEMAND, 0) || s->prime_word != vdr_word(VDR_PRIMER, 0) ||
        (!prefix && s->peer_word != vdr_word(peer, 0)) ||
        !vdr_check_words(VDR_VICTIM, expected) ||
        !vdr_check_words(VDR_DEMAND, vdr_word(VDR_DEMAND, 0)) ||
        !vdr_check_words(peer, vdr_word(peer, 0)))
        r->flags |= BAD_DATA;

    for (unsigned i = 0; i < 3; ++i)
        if (s->demand_tail[i] != vdr_word(VDR_DEMAND, i + 1))
            r->flags |= BAD_DATA;

    uint32_t clocks, peer_clocks;
    const uint32_t half = s->open[1] - s->open[0] - 1;
    const unsigned opening = (2 * ((s->open[2] - p->origin) % 3) + half) % 6;
    const uint32_t age = s->open[2] - s->edge_hi;
    /* Count is sampled every two ticks in the last spin. The warmed
       gate then has only its fixed path and up to five CPU clocks of
       padding. Apply the narrower opening check to the admission arms. */
    const unsigned early = admission ? 2 : 10, late = admission ? 4 : 10;
    if (!vdr_cycles(s->open, s->close, &clocks) || clocks < 3 || clocks > 500 ||
        opening != r->phase || (!fine && (age < r->age - early || age > r->age + late)) ||
        s->edge_hi - s->edge_lo > 8 || (s->clear_cause & 0x400) || !(s->rise_cause & 0x400) ||
        (s->beam & 0x3fe) != r->line || (s->beam_after & 0x3fe) != r->line ||
        ((s->refresh_before ^ p->refresh) & ~(uint32_t)VDR_REFRESH_BANK) ||
        ((s->refresh_after ^ p->refresh) & ~(uint32_t)VDR_REFRESH_BANK) ||
        s->open[2] - s->prime_close > 100 || s->prime_close - s->prime_open > 80) {
        r->flags |= VDR_BAD_PHASE;
        return;
    }
    r->first_or_pair = clocks - 1;
    if (prefix)
        return;
    if (!vdr_cycles(s->peer_open, s->close, &peer_clocks) || peer_clocks < 3 ||
        peer_clocks >= clocks) {
        r->flags |= VDR_BAD_PHASE;
        return;
    }
    r->peer_clocks = peer_clocks - 1;
    r->prefix_to_peer = clocks - peer_clocks;
    if (r->prefix_to_peer <= r->gap)
        r->flags |= VDR_BAD_PHASE;
}

static bool vdr_inspect_fine(const struct vdr_row *r, const struct vdr_fine *f)
{
    const struct vdr_sample *const s = &r->sample;
    uint32_t span;
    if (!accu_count_phase_cycles(f->stamps, &span) || span != 2 * VDR_FINE_SAMPLES + 2 ||
        f->first == 0 || f->first >= VDR_FINE_SAMPLES || f->half > 1 ||
        f->prior[1] - f->prior[0] - 1 >= 8 || f->prior[3] - f->prior[2] - 1 >= 8)
        return false;
    const unsigned half = f->stamps[1] - f->stamps[0] - 1;
    const uint32_t high = f->stamps[2] + f->first + 1;
    const unsigned target = r->age + half;
    const uint32_t period = f->prior[3] - f->prior[1];
    const uint32_t next = high - f->prior[3];
    if (next - period + 16 > 32 || s->edge_hi != high || s->edge_lo != high - 1 ||
        f->target != high + target / 2 || f->half != (target & 1) ||
        s->open[2] != f->target || s->open[1] - s->open[0] != 1 + f->half)
        return false;
    for (unsigned i = 0; i < VDR_FINE_SAMPLES; ++i)
        if (((f->cause[i] & 0x400) != 0) != (i >= f->first))
            return false;
    return true;
}

static void vdr_measure(struct vdr_report *p, struct vdr_row *r, bool admission, struct vdr_fine *fine)
{
    struct vdr_sample *const live = (void *)(VDR_CODE + 0x1000);
    struct vdr_fine *const witness = (void *)(VDR_CODE + VDR_FINE_OFFSET);
    const uint32_t peer = r->route == VDR_OTHER_BANK ? VDR_OTHER_BANK_PEER : VDR_SAME_BANK_PEER;
    const uint32_t jump = r->route == VDR_PREFIX ? vdr_pc(vdr_close)
        : vdr_pc(vdr_pad) + 4 * (VDR_PAD_CLOCKS + VDR_GAP_OVERHEAD - r->gap);
    const struct vdr_plan plan = {peer, jump, r->age, p->origin, r->dirty, r->route == VDR_RESIDENT};

    memset(live, 0, sizeof *live);
    if (fine)
        memset(witness, 0, sizeof *witness);
    vdr_seed(VDR_VICTIM);
    vdr_seed(VDR_DEMAND);
    vdr_seed(VDR_PRIMER & ~0x20000000u);
    vdr_seed(peer);
    fence();
    vi[3] = r->line - (fine ? 4 : 0);
    vi[4] = 0;
    fence();
    const bool completed = ((vdr_worker *)(uintptr_t)VDR_CODE)(live, &plan, 0, r->phase);
    r->sample = *live;
    if (r->route == VDR_PREFIX) {
        memset(r->sample.peer_open, 0, sizeof r->sample.peer_open);
        r->sample.peer_word = 0;
    }
    if (fine) {
        *fine = *witness;
        r->phase = (2 * ((fine->target - p->origin) % 3) + fine->half) % 6;
        if (!vdr_inspect_fine(r, fine))
            r->flags |= VDR_BAD_FINE;
    }
    if (completed)
        vdr_inspect(p, r, peer, admission, fine != NULL);
    else
        r->flags |= BAD_EDGE;
}

static bool vdr_overlap(const struct vdr_row *a, const struct vdr_row *b)
{
    const struct vdr_sample *const s = &a->sample, *const t = &b->sample;
    /* The low stamp follows the last low Cause read by at most one Count. */
    return s->open[2] - s->edge_hi <= t->open[2] - t->edge_lo + 1 &&
           t->open[2] - t->edge_hi <= s->open[2] - s->edge_lo + 1;
}

static unsigned vdr_compare_coordinates(const struct vdr_row *rows, unsigned count, unsigned cuts)
{
    const unsigned window_rows = count / 2;
    for (unsigned i = 0; i < window_rows; ++i) {
        const unsigned group_offset = i % (2 * cuts);
        const unsigned other_victim = group_offset < cuts ? i + cuts : i - cuts;
        if (!vdr_overlap(&rows[i], &rows[window_rows + i]) ||
            !vdr_overlap(&rows[i], &rows[other_victim]) ||
            !vdr_overlap(&rows[window_rows + i], &rows[window_rows + other_victim]))
            return VDR_BAD_PHASE;
    }
    return 0;
}

static int vdr_lead_response(const struct vdr_row *r)
{
    return r->route == VDR_PREFIX ? r->first_or_pair - 2 : r->prefix_to_peer - r->gap;
}

static int vdr_quiet_peer(const struct vdr_row *r)
{
    if (r->route == VDR_OTHER_BANK)
        return r->dirty && r->gap == VDR_SHORT_GAP ? 48 : 36;
    if (r->dirty)
        return r->gap == VDR_SHORT_GAP ? 58 : r->gap == VDR_MIDDLE_GAP ? 46 : 47;
    return r->gap == VDR_LONG_GAP ? 44 : 43;
}

static void vdr_score(struct accu_result *result, const struct vdr_report *p, unsigned count)
{
    const unsigned window_rows = count / 2;
    const int cuts = p->argument ? VDR_CUTS : VDR_COMPACT_CUTS;
    const bool reverse = p->argument == 2;
    for (unsigned i = 0; i < window_rows; ++i) {
        const struct vdr_row *const closed = &p->rows[(reverse ? window_rows : 0) + i];
        const struct vdr_row *const visible = &p->rows[(reverse ? 0 : window_rows) + i];
        const bool busy_lead = visible->age == VDR_BUSY_LEAD;
        const int closed_lead = vdr_lead_response(closed);
        const int lead_shift = vdr_lead_response(visible) - closed_lead;
        accu_timing_check(result, closed_lead, 34, 38);
        accu_timing_check(result, lead_shift, -2, busy_lead ? 76 : 2);

        if (closed->route == VDR_PREFIX)
            continue;
        if (closed->route == VDR_RESIDENT) {
            accu_timing_check(result, closed->peer_clocks, 3, 3);
            accu_timing_check(result, visible->peer_clocks, 3, 3);
            continue;
        }

        const int baseline = vdr_quiet_peer(closed);
        const int peer_shift = (int)visible->peer_clocks - (int)closed->peer_clocks;
        accu_timing_check(result, closed->peer_clocks, baseline - 2, baseline + 2);
        int min = -4, max = 80;
        if (visible->age <= VDR_BEFORE_BURST) {
            min = -2;
            max = 2;
        } else if (visible->age == VDR_BUSY_TAIL) {
            /* The middle gap lands in the burst in both banks. The
               short gap straddles admission at this age: overlapping
               beam brackets admit both quiet and delayed returns. */
            if (visible->gap == VDR_MIDDLE_GAP) {
                min = 18;
                max = 60;
            } else if (visible->gap == VDR_LONG_GAP) {
                max = 16;
            }
        }
        accu_timing_check(result, peer_shift, min, max);

        /* Early offers keep the quiet dirty-minus-clean recovery at
           each gap, including the zero long-gap change in the other bank. */
        if (visible->age == VDR_EARLY && !visible->dirty) {
            const struct vdr_row *const dirty = visible + (reverse ? -cuts : cuts);
            const int expected = vdr_quiet_peer(dirty) - baseline;
            accu_timing_check(result, (int)dirty->peer_clocks - (int)visible->peer_clocks,
                              expected - 2, expected + 2);
        }
    }
}

static unsigned vdr_line(unsigned row)
{
    return VDR_FIRST_LINE + VDR_LINE_STRIDE * (row % VDR_LINE_SLOTS);
}

static bool vdr_edge_window(unsigned visible)
{
    const uint32_t vertical = visible ? DSV_PASS : DSV_EMPTY;
    if (!wait_line(522))
        return false;
    vi[9] = gate[1];
    vi[10] = vertical;
    fence();
    if (!wait_line(0))
        return false;
    /* Allow a whole empty field to clear fetch state from the visible arm. */
    if (!visible && (!wait_line(522) || !wait_line(0)))
        return false;
    return vi[9] == gate[1] && vi[10] == vertical;
}

static void vdr_run_edge(struct vdr_report *p, bool compact, bool reverse)
{
    const unsigned *const ages = compact ? vdr_edge_compact_ages : vdr_edge_ages;
    const unsigned *const phases = compact ? vdr_edge_compact_phases : vdr_edge_phases;
    const unsigned age_count = compact ? VDR_EDGE_COMPACT_AGES : VDR_EDGE_AGES;
    const unsigned phase_count = compact ? VDR_EDGE_COMPACT_PHASES : VDR_EDGE_PHASES;
    for (unsigned mode = 0; mode < 2; ++mode) {
        const unsigned visible = mode ^ reverse;
        if (!vdr_edge_window(visible)) {
            p->flags |= BAD_VIDEO;
            return;
        }
        const unsigned first = p->complete;
        for (unsigned slot = 0; slot < age_count; ++slot) {
            const unsigned age = ages[reverse ? age_count - 1 - slot : slot];
            for (unsigned arm = 0; arm < 2; ++arm) {
                for (unsigned residue = 0; residue < phase_count; ++residue) {
                    const unsigned row = p->complete++;
                    /* Rotate the reverse residue order by one slot so a
                       phase need not always open on the same field parity. */
                    const unsigned phase = reverse ? (phase_count - residue) % phase_count : residue;
                    struct vdr_row *const r = &p->rows[row];
                    *r = (struct vdr_row){
                        .visible = visible, .age = age,
                        .line = compact ? vdr_line(row - first) : VDR_EDGE_LINE,
                        .dirty = arm ^ reverse, .route = VDR_PREFIX,
                        .phase = phases[phase],
                    };
                    vdr_measure(p, r, true, NULL);
                    p->flags |= r->flags;
                }
            }
        }
    }
}

static void vdr_score_edge(struct accu_result *result, const struct vdr_row *rows, unsigned count,
                           bool reverse)
{
    const unsigned window_rows = count / 2;
    for (unsigned i = 0; i < window_rows; ++i) {
        const struct vdr_row *const closed = &rows[(reverse ? window_rows : 0) + i];
        const struct vdr_row *const visible = &rows[(reverse ? 0 : window_rows) + i];
        const int quiet = vdr_lead_response(closed);
        const int response = vdr_lead_response(visible);
        const int baseline = 36 + (closed->phase % 3 == 0);
        accu_timing_check(result, quiet, baseline, baseline);
        if (visible->age == VDR_EDGE_BEFORE)
            accu_timing_check(result, response, baseline, baseline);
        /* +1024 opens in the burst. The same phase and victim state
           can take either path closer to its onset, including at +1016. */
        if (visible->age == VDR_EDGE_AFTER)
            accu_timing_check(result, response, 52, 76);
    }
}

static bool vdr_install_release(void)
{
    const size_t bytes = 4 * (vdr_fine_end - vdr_image);
    if (bytes > 0x1000)
        return false;
    accu_install_code((void *)(uintptr_t)VDR_CODE, vdr_image, bytes);
    accu_install_code((void *)(uintptr_t)vdr_pc(vdr_warm_bound), vdr_fine_patches, 4);
    accu_install_code((void *)(uintptr_t)vdr_pc(vdr_edge_gate), vdr_fine_patches + 1, 8);
    accu_install_code((void *)(uintptr_t)vdr_pc(vdr_launch_gate), vdr_fine_patches + 3, 8);
    return true;
}

static bool vdr_release_line(struct vdr_report *p, unsigned start, bool visible, bool reverse,
                             unsigned line, const uint16_t ages[], unsigned count)
{
    uint32_t prior = 0;
    for (unsigned i = 0; i < 4 * count; ++i) {
        const unsigned cell = reverse ? 4 * count - 1 - i : i;
        const unsigned index = p->complete++;
        struct vdr_row *const row = &p->rows[index];
        struct vdr_fine *const fine = &p->fine[index - start];
        *row = (struct vdr_row){.visible = visible, .age = ages[cell / 4], .line = line,
                                .dirty = cell / 2 % 2, .route = VDR_PREFIX};
        vdr_measure(p, row, true, fine);
        if (i && !row->flags) {
            /* Local line spacing distinguishes one field from a skipped
               field without specifying the console's video frequency. */
            const uint32_t period = fine->prior[3] - fine->prior[1];
            const uint32_t field = row->sample.edge_hi - prior;
            if (field < 260 * period || field > 265 * period)
                row->flags |= VDR_BAD_FINE;
        }
        prior = row->sample.edge_hi;
        p->flags |= row->flags;
        if (row->flags & (BAD_EDGE | VDR_BAD_FINE))
            return false;
    }
    return true;
}

static void vdr_run_release(struct vdr_report *p, bool reverse, bool compact)
{
    if (!vdr_install_release()) {
        p->flags |= BAD_DEVICE;
        return;
    }
    const unsigned start = p->complete;
    for (unsigned window = 0; window < 2; ++window) {
        const bool visible = window ^ reverse;
        if (!vdr_edge_window(visible)) {
            p->flags |= BAD_VIDEO;
            return;
        }
        const uint16_t *const ages = compact ? vdr_release_compact : vdr_release_ages;
        const unsigned count = compact ? (visible ? VDR_RELEASE_COMPACT : 1) : VDR_RELEASE_AGES;
        if (!vdr_release_line(p, start, visible, reverse, VDR_EDGE_LINE, ages, count))
            return;
        if (!compact && !vdr_release_line(p, start, visible, reverse, VDR_ADJACENT_LINE,
                                         vdr_adjacent_ages, VDR_ADJACENT_AGES))
            return;
    }
}

static void vdr_expect_nearest(int response, int candidate, int *best)
{
    if (abs(response - candidate) < abs(response - *best))
        *best = candidate;
}

static unsigned vdr_rcp_slot(unsigned phase, unsigned time)
{
    /* Phase zero is the lattice origin for the candidate service slots. */
    return time + (6 - phase - time % 3) % 3;
}

static int vdr_release_response(const struct vdr_row *r)
{
    const int quiet = 36 + (r->phase % 3 == 0);
    if (!r->visible)
        return quiet;
    const int observed = vdr_lead_response(r);
    /* The adjacent scanline releases five RCP clocks earlier with the
       same load and primer. Keep its trailing controls separate. */
    const unsigned earlier_line = r->line == VDR_ADJACENT_LINE ? 15 : 0;
    int best = 512;
    /* The last-low/first-high Cause samples are two clocks apart. Test
       both possible edge clocks against the issuing RCP slot. Timing
       is never used to choose or narrow the independent edge bracket. */
    for (unsigned candidate = 0; candidate < 2; ++candidate) {
        const unsigned age = r->age + candidate;
        const unsigned edge_phase = (r->phase + 3 - age % 3) % 3;
        const unsigned offer = vdr_rcp_slot(edge_phase, age + 1);
        if (offer <= 2034 || offer + earlier_line >= 2072)
            vdr_expect_nearest(observed, quiet, &best);
        if (offer < 2032 || offer + earlier_line > 2081)
            continue;
        /* Two clocks of possible VI-to-RCP alignment lead to one or
           two three-clock release slots, with the response at +1/+2.
           In the trailing transition an earlier slot is also legal.
           This grades service classes without assuming every offer
           at that transition must choose the same class. */
        for (unsigned align = 2112; align <= 2113; ++align) {
            const int release = vdr_rcp_slot(edge_phase, align - earlier_line) - age;
            vdr_expect_nearest(observed, release + 1, &best);
            vdr_expect_nearest(observed, release + 2, &best);
            if (!earlier_line && offer >= 2062 && offer <= 2074) {
                vdr_expect_nearest(observed, release - 5, &best);
                vdr_expect_nearest(observed, release - 4, &best);
            }
        }
    }
    return best;
}

static void vdr_score_release(struct accu_result *result, const struct vdr_report *p, unsigned start)
{
    for (unsigned i = start; i < p->complete; ++i) {
        const struct vdr_row *const r = &p->rows[i];
        const int expected = vdr_release_response(r);
        accu_timing_check(result, vdr_lead_response(r), expected, expected);
    }
}

#include "quiet_peer_return.inc"

static void vdr_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const unsigned profile = accu_test_argument();
    if (profile >= QPR_FORWARD && profile <= QPR_COMPACT) {
        qpr_scope(result, profile);
        return;
    }
    if (!accu_probe_claim_ai_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    vdr_saved_mask = *vdr_mi_mask;
    accu_on_cleanup(vdr_restore);

    const uint32_t start = TICKS_READ();
    struct vdr_report *const p = (void *)ACCU_SCRATCH(probe_packet);
    memset(p, 0, offsetof(struct vdr_report, rows));
    p->stride = sizeof(struct vdr_row);
    p->argument = accu_test_argument();
    const bool compact = p->argument == 0, release = p->argument >= VDR_RELEASE_FORWARD;
    const bool edge = p->argument >= 3 && !release;
    const bool reverse = p->argument == 2, edge_reverse = p->argument == 4;
    p->magic = release || compact ? VDR_RELEASE_MAGIC : edge ? VDR_EDGE_MAGIC : VDR_MAGIC;
    p->phase = edge || release ? UINT32_MAX : reverse ? 4 : 1;
    static const unsigned compact_ages[] __attribute__((section(".rodata.vdr_compact_ages"))) = {0, 4};
    const unsigned ages = compact ? sizeof compact_ages / sizeof *compact_ages : VDR_AGES;
    const unsigned cuts = compact ? VDR_COMPACT_CUTS : VDR_CUTS;
    const unsigned legacy_rows = edge || release ? 0 : 4 * ages * cuts;
    const unsigned edge_phases = compact ? VDR_EDGE_COMPACT_PHASES : VDR_EDGE_PHASES;
    const unsigned edge_ages = compact ? VDR_EDGE_COMPACT_AGES : VDR_EDGE_AGES;
    const unsigned edge_rows = compact || edge ? 4 * edge_ages * edge_phases : 0;
    const unsigned fine_rows = release ? VDR_RELEASE_ROWS : compact ? 4 * (VDR_RELEASE_COMPACT + 1) : 0;
    const unsigned fine_start = legacy_rows + edge_rows;
    p->expected = fine_start + fine_rows;
    p->code = VDR_CODE;
    p->demand_pc = vdr_pc(vdr_load);
    p->peer_pc = vdr_pc(vdr_peer);
    p->scan = VDR_SCAN;
    p->refresh = *vdr_ri;
    const size_t bytes = 4 * (vdr_end - vdr_image);
    uint32_t *const screen = (void *)(0x80000000u | VDR_SCAN);
    if (!accu_guard_rcp_origin(&p->origin) || bytes > 0x1000 ||
        !(p->refresh & VDR_REFRESH_ENABLE) || !drain_empty_ai()) {
        p->flags |= BAD_DEVICE;
        goto finish;
    }

    p->scan_hash = dws_fill_scanout(screen);
    if (!configure_vi_at(p->vi, p->scan)) {
        p->flags |= BAD_VIDEO;
        goto finish;
    }
    sample_devices(&p->before);
    p->ai_control[0] = ai[2];
    if (!quiet(&p->before) || p->ai_control[0]) {
        p->flags |= BAD_DEVICE;
        goto finish;
    }
    *vdr_mi_mask = VDR_MI_VI_ONLY;
    fence();
    accu_install_code((void *)(uintptr_t)VDR_CODE, vdr_image, bytes);
    for (unsigned mode = 0; legacy_rows && mode < 2; ++mode) {
        const unsigned visible = mode ^ reverse;
        if (!dws_window(visible) || vi[9] != gate[visible]) {
            p->flags |= BAD_VIDEO;
            goto finish;
        }
        for (unsigned slot = 0; slot < ages; ++slot) {
            const unsigned age = reverse ? ages - slot - 1 : slot;
            for (unsigned arm = 0; arm < 2; ++arm) {
                for (unsigned cut = 0; cut < cuts; ++cut) {
                    const unsigned row = p->complete++;
                    const struct vdr_cut plan = compact ? vdr_compact[cut] : (struct vdr_cut){
                        cut ? VDR_SAME_BANK + (cut - 1) / VDR_GAPS : VDR_PREFIX,
                        cut ? vdr_gaps[(cut - 1) % VDR_GAPS] : 0,
                    };
                    struct vdr_row *const r = &p->rows[row];
                    *r = (struct vdr_row){
                        .visible = visible, .age = vdr_ages[compact ? compact_ages[age] : age],
                        .line = vdr_line(row),
                        .dirty = arm ^ reverse, .route = plan.route, .gap = plan.gap, .phase = p->phase,
                    };
                    vdr_measure(p, r, false, NULL);
                    p->flags |= r->flags;
                }
            }
        }
    }
    if (edge_rows)
        vdr_run_edge(p, compact, edge_reverse);
    if (fine_rows)
        vdr_run_release(p, p->argument == VDR_RELEASE_REVERSE, compact);
    sample_devices(&p->after);
    p->ai_control[1] = ai[2];
    if (!quiet(&p->after) || p->ai_control[1] || p->before.start != p->after.start ||
        p->before.end != p->after.end || p->before.current != p->after.current)
        p->flags |= BAD_DEVICE;
    if (dws_scanout_hash(screen) != p->scan_hash)
        p->flags |= BAD_DATA;

finish:
    if (p->complete != p->expected)
        p->flags |= BAD_EDGE;
    if (!p->flags) {
        if (legacy_rows)
            p->flags |= vdr_compare_coordinates(p->rows, legacy_rows, cuts);
        if (edge_rows)
            p->flags |= vdr_compare_coordinates(p->rows + legacy_rows, edge_rows, edge_phases);
    }
    p->elapsed = TICKS_READ() - start;
    size_t captured = offsetof(struct vdr_report, rows) + p->complete * sizeof(struct vdr_row);
    if (fine_rows && p->complete > fine_start) {
        const size_t fine_bytes = (p->complete - fine_start) * sizeof(struct vdr_fine);
        memmove((uint8_t *)p + captured, p->fine, fine_bytes);
        captured += fine_bytes;
    }
    data_cache_hit_writeback(p, captured);
    accu_probe_capture(VDR_ID, p, captured);
    accu_exact(result, p->flags, 0);
    if (!p->flags) {
        if (legacy_rows)
            vdr_score(result, p, legacy_rows);
        if (edge_rows)
            vdr_score_edge(result, p->rows + legacy_rows, edge_rows, edge_reverse);
        if (fine_rows)
            vdr_score_release(result, p, fine_start);
    }
}

static const struct accu_parameter_range vdr_ranges[] = {
    {1, 1, 1, "Beam sweep"},
    {2, 2, 1, "Reverse beam"},
    {3, 3, 1, "Admission"},
    {4, 4, 1, "Reverse admission"},
    {VDR_RELEASE_FORWARD, VDR_RELEASE_REVERSE, 1, "VI release"},
    {QPR_FORWARD, QPR_COMPACT, 1, "Quiet peer"},
};
static const struct accu_parameters vdr_parameters = {
    .ranges = vdr_ranges, .range_count = sizeof vdr_ranges / sizeof *vdr_ranges,
};
const struct accu_test_meta accu_meta_4001 = {.parameters = &vdr_parameters};
