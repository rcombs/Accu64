/* #1211 uses the legacy KSEG1 ring and RRA1's separate register clocks.
   Each prefix is a fresh launch with the same first LW and phase gate. */
#include "refresh_word_layout.h"

enum {
    RWR_MARKER, RWR_FIRST, RWR_PAIR, RWR_TRIPLE, RWR_EIGHT,
    RWR_GAP1, RWR_GAP3, RWR_GAP6, RWR_PAIR_RI, RWR_PAIR_SHAM,
    RWR_EIGHT_RI, RWR_EIGHT_SHAM, RWR_SWEEP_ARMS,
    RWR_LOW = RWR_SWEEP_ARMS, RWR_RRA, RWR_RRA_FAR, RWR_ARMS,
};
struct rwr_arm { uint8_t words, gap; uint32_t observer, ring, prime; };
static const struct rwr_arm rwr_arms[] = {
    [RWR_FIRST] = {.words = 1}, [RWR_PAIR] = {.words = 2},
    [RWR_TRIPLE] = {.words = 3}, [RWR_EIGHT] = {.words = 8},
    [RWR_GAP1] = {.words = 2, .gap = 1}, [RWR_GAP3] = {.words = 2, .gap = 3},
    [RWR_GAP6] = {.words = 2, .gap = 6},
    [RWR_PAIR_RI] = {.words = 2, .observer = RI_REFRESH}, [RWR_PAIR_SHAM] = {.words = 2, .observer = RWR_SHAM},
    [RWR_EIGHT_RI] = {.words = 8, .observer = RI_REFRESH}, [RWR_EIGHT_SHAM] = {.words = 8, .observer = RWR_SHAM},
    [RWR_LOW] = {.words = 1, .ring = RWR_LOW_RING, .prime = RWR_LOW_PRIME},
    [RWR_RRA] = {.words = 1, .ring = RWR_RRA_RING, .prime = RCD_SAME_PRIME},
    [RWR_RRA_FAR] = {.words = 1, .ring = RWR_RRA_RING, .prime = RWR_RRA_FAR_PRIME},
};
static const uint8_t rwr_fine[] = {RWR_FIRST, RWR_PAIR, RWR_GAP1, RWR_GAP3, RWR_GAP6};
static const uint8_t rwr_deep[] = {RWR_EIGHT, RWR_EIGHT_RI, RWR_EIGHT_SHAM};
static const uint8_t rwr_controls[] = {RWR_FIRST, RWR_LOW, RWR_RRA, RWR_RRA_FAR, RWR_PAIR, RWR_EIGHT};
enum {
    RWR_MAGIC = 0x52575231, RWR_MARKS = 60, RWR_NODES = 64, RWR_STRIDE = 16, RWR_LATE = 144,
    RWR_QUIET = 2 * 6 * (RWR_SWEEP_ARMS - 1), RWR_WIDE = 18 * (RWR_SWEEP_ARMS - 1),
    RWR_FINE = 16 * ARRAY_COUNT(rwr_fine), RWR_DEEP = 15 * ARRAY_COUNT(rwr_deep),
    RWR_BANK_ROWS = RWR_MARKS + RWR_QUIET + RWR_WIDE + RWR_FINE + RWR_DEEP,
    RWR_ROWS = 2 * RWR_BANK_ROWS,
    RWR_CONTROL_QUIET = 12 * ARRAY_COUNT(rwr_controls),
    RWR_LOCATION_ARMS = 4, RWR_LOCATION_ROWS = 2 * 24 * RWR_LOCATION_ARMS,
    RWR_END_PAIR = 14 * 2, RWR_END_EIGHT = 20 * 2,
    RWR_CONTROL_ROWS = 2 * (RWR_MARKS + RWR_CONTROL_QUIET + RWR_LOCATION_ROWS + RWR_END_PAIR + RWR_END_EIGHT),
};
#define RWR_HOT_WORD UINT32_C(0x734f2b91)
#define RWR_UNCACHED (RWR_RING | 0x20000000u)

struct rwr_row {
    struct rra_row measure;
    uint32_t observer, returned, pre_tags, post_tags;
};
struct rwr_packet {
    uint32_t magic, version, profile, expected, count, flags, elapsed, origin;
    uint32_t code, first, ri, ri_after;
    uint32_t boot[4], saved[RRA_VIDEO], video[RRA_VIDEO], restored[RRA_VIDEO];
    uint32_t ring, primer, sham, marker_pc;
    struct rwr_row rows[RWR_ROWS];
};

/* The usual capture staging address covers the legacy ring. Export
   from the same lower scratch area used by the #4002 ring fixture. */
enum {
    ACCU_rwr_packet_OFFSET = ACCU_probe_packet_OFFSET - ACCU_probe_packet_BYTES,
    ACCU_rwr_packet_BYTES = sizeof(struct rwr_packet),
};
#define RWR_PACKET ((struct rwr_packet *)ACCU_SCRATCH(rwr_packet))
ACCU_SCRATCH_CHECK(rwr_packet, sizeof(struct rwr_packet), 16);
ACCU_SCRATCH_BEFORE(grant_release_code, rwr_packet);
ACCU_SCRATCH_BEFORE(rwr_packet, probe_packet);
_Static_assert(RWR_RING == ACCU_SCRATCH_BASE + ACCU_refresh_memory_OFFSET &&
               ((RWR_RING ^ RWR_PRIME) & 0x1ffff800u) == 0 &&
               ((RWR_RING ^ RWR_SHAM) & 0x1ffff800u) == 0 &&
               RWR_CODE_BYTES <= ACCU_grant_release_code_BYTES &&
               offsetof(struct rwr_row, observer) == RWR_OBSERVER &&
               offsetof(struct rwr_row, returned) == RWR_RETURNED &&
               offsetof(struct rwr_row, pre_tags) == RWR_PRE_TAGS &&
               offsetof(struct rwr_row, post_tags) == RWR_POST_TAGS &&
               sizeof(struct rwr_row) == 252 && offsetof(struct rwr_packet, rows) == 176,
               "RWR1 fixed ring, sampler and capture layout");

extern const uint32_t rwr_sampler[], rwr_first[], rwr_runway[], rwr_close[], rwr_instructions[];

static uint32_t rwr_ring_word(unsigned i)
{
    if (i % 4 == 0)
        return RWR_UNCACHED + ((i / 4 + 1) % RWR_NODES) * RWR_STRIDE;
    return UINT32_C(0xc247285e) ^ i;
}

static void rwr_restore(void)
{
    const volatile struct rwr_packet *const p = UncachedAddr(RWR_PACKET);
    for (unsigned i = RRA_H_START; i <= RRA_INTR; ++i)
        if (refresh_read(rra_video_regs[i]) != p->saved[i])
            refresh_write(rra_video_regs[i], p->saved[i]);
}

static void rwr_capture(struct accu_result *result)
{
    volatile struct rwr_packet *const p = UncachedAddr(RWR_PACKET);
    p->ri_after = refresh_read(RI_REFRESH);
    rra_video_snapshot(p->restored);
    for (unsigned i = 0; i < RRA_VIDEO; ++i)
        if (p->restored[i] != p->saved[i])
            p->flags |= RRA_BAD_RESTORE;
    if (!ri_metadata(p->ri_after, p->ri) || accu_refresh_devices_busy())
        p->flags |= RRA_BAD_RESTORE;
    if (p->flags && result->kind != ACCU_FAULT)
        accu_exact(result, p->flags, 0);
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(RWR_ID, (const void *)p, offsetof(struct rwr_packet, rows) + p->count * sizeof(struct rwr_row));
}

static void rwr_install(const struct rwr_arm *arm)
{
    uint32_t code[RWR_RUNWAY] = {0};
    unsigned end = arm->gap;
    for (unsigned n = 1; n < arm->words; ++n)
        code[end++] = rwr_instructions[0];
    code[end++] = rwr_instructions[1];
    if (arm->observer) {
        code[end++] = rwr_instructions[2];
        code[end++] = rwr_instructions[3];
    }
    /* The cold worker patches the unused suffix to a PC-relative
       branch. All words up to and including the close are preloaded. */
    code[end] = 0x10000000u | (uint16_t)(rwr_close - rwr_runway - end - 1);
    accu_install_code((uint32_t *)CODE + (rwr_runway - rwr_sampler), code, sizeof code);
}

static unsigned rwr_check(volatile struct rwr_row *row, uint32_t ri, unsigned phase)
{
    volatile struct demand_visit *const v = &row->measure.visit;
    const volatile struct demand_trace *const s = &v->trace;
    if (!s->stage)
        return BAD_TRACE;

    const struct rwr_arm *const arm = &rwr_arms[row->measure.arm];
    unsigned flags = 0;
    if (row->pre_tags || row->post_tags)
        flags |= BAD_TAG;
    if (s->value != s->port + arm->words * RWR_STRIDE ||
        (arm->observer == RI_REFRESH && !ri_metadata(row->returned, ri)) ||
        (arm->observer == RWR_SHAM && row->returned != RWR_HOT_WORD))
        flags |= BAD_VALUE;
    const uint32_t half = s->stamp[1] - s->stamp[0] - 1;
    const int issue = 2 * (int32_t)(s->stamp[0] - s->edge) + (int)half + ROS_ISSUE;
    uint32_t clocks;
    if (!accu_count_phase_cycles(s->stamp, &clocks) || clocks > 480 ||
        (2 * ((s->stamp[0] - s->origin) % 3) + half + ROS_ISSUE) % 6 != phase ||
        (unsigned)(issue - s->offset) > 5)
        flags |= BAD_PHASE;
    else
        v->clocks = clocks;
    if (row->measure.synced[1] - row->measure.synced[0] - 1 > 1 ||
        row->measure.synced[2] - row->measure.synced[0] != 3 ||
        row->measure.synced[0] - s->stamp[5] > 96 || s->prime.value != RCD_PRIME_WORD ||
        (s->pre[0].value & BANK) != s->bank ||
        s->prime.lo - (s->edge - ROS_PRIME_LEAD) > 12 || s->prime.hi - s->prime.lo > 32 ||
        s->stamp[0] - s->prime.hi < 250 || s->stamp[0] - s->prime.hi > 720)
        flags |= BAD_TRACE;
    const volatile struct read *const chains[] = {s->pre, s->post, s->confirm};
    const unsigned counts[] = {RCS_PRE_COUNT, RCS_POST_COUNT, 2};
    for (unsigned group = 0; group < ARRAY_COUNT(chains); ++group)
        for (unsigned i = 0; i < counts[group]; ++i) {
            const volatile struct read *const r = &chains[group][i];
            if (!ri_metadata(r->value, ri) || r->hi == r->lo || r->hi - r->lo >= 160 ||
                (group < 2 && i && (r->value ^ chains[group][i - 1].value) != BANK))
                flags |= BAD_TRACE;
        }
    for (unsigned i = 0; i < 2; ++i)
        if (s->confirm[i].lo - (s->edge + RWR_CONFIRM_AGE + i * RRA_PERIOD) > 24)
            flags |= BAD_TRACE;
    return flags;
}

static void rwr_visit(volatile struct rwr_packet *p, unsigned arm, unsigned bank, int offset,
                      unsigned phase, bool heldout, bool *marker_image)
{
    const bool marker = arm == RWR_MARKER;
    if (marker != *marker_image || !p->count) {
        accu_install_code(CODE, marker ? ros_ram_sampler : rwr_sampler, marker ? RCD_BYTES : RWR_CODE_BYTES);
        *marker_image = marker;
    }
    volatile struct rwr_row *const row = &p->rows[p->count++];
    volatile struct demand_trace *const s = &row->measure.visit.trace;
    const struct rwr_arm *const treatment = &rwr_arms[arm];
    prepare_demand(s, p->origin, RCD_HIT, bank, offset, phase,
                   marker ? RCD_SAME_PRIME : treatment->prime ? treatment->prime : RWR_PRIME);
    s->port = marker ? RI_REFRESH : treatment->ring ? treatment->ring : RWR_UNCACHED;
    row->measure.period = RRA_PERIOD;
    row->measure.arm = arm;
    row->observer = marker ? heldout : treatment->observer;
    if (!marker)
        rwr_install(treatment);
    ((void (*)(volatile struct demand_trace *, void *))CODE)(s, CODE);
    row->measure.visit.errors = marker ? rra_check(&row->measure, p->ri, phase) : rwr_check(row, p->ri, phase);
    p->flags |= row->measure.visit.errors;
}

static void rwr_cell(volatile struct rwr_packet *p, unsigned cell, bool *marker_image)
{
    const unsigned bank_rows = p->expected / 2;
    const unsigned bank = cell / bank_rows;
    const unsigned slot = cell % bank_rows;
    const unsigned mark = slot * RWR_MARKS / bank_rows;
    if ((slot + 1) * RWR_MARKS / bank_rows != mark) {
        const unsigned step = mark / 3;
        const int age = step == 0 ? -480 : step == 1 ? RRA_LATE : (int)(7 * (step - 2) % 31) - 22;
        rwr_visit(p, RWR_MARKER, bank, age, mark % 3 + 3 * (step & 1), mark % 5 == 4, marker_image);
        return;
    }
    unsigned shot = slot - mark;
    if (p->profile >= RWR_CONTROL_FORWARD) {
        if (shot < RWR_CONTROL_QUIET) {
            const unsigned plan = shot / ARRAY_COUNT(rwr_controls);
            rwr_visit(p, rwr_controls[shot % ARRAY_COUNT(rwr_controls)], bank,
                      plan < 6 ? RRA_EARLY : RWR_LATE, plan % 6, false, marker_image);
        } else if ((shot -= RWR_CONTROL_QUIET) < RWR_LOCATION_ROWS) {
            const unsigned plan = shot / RWR_LOCATION_ARMS;
            rwr_visit(p, rwr_controls[shot % RWR_LOCATION_ARMS], bank, -28 + 2 * (int)(plan / 2),
                      plan & 1 ? 4 : 1, false, marker_image);
        } else if ((shot -= RWR_LOCATION_ROWS) < RWR_END_PAIR) {
            rwr_visit(p, RWR_PAIR, bank, -52 + 2 * (int)(shot / 2), shot & 1 ? 4 : 1, false, marker_image);
        } else {
            shot -= RWR_END_PAIR;
            rwr_visit(p, RWR_EIGHT, bank, -254 + 2 * (int)(shot / 2), shot & 1 ? 4 : 1, false, marker_image);
        }
        return;
    }
    if (shot < RWR_QUIET) {
        const unsigned plan = shot / (RWR_SWEEP_ARMS - 1);
        rwr_visit(p, RWR_FIRST + shot % (RWR_SWEEP_ARMS - 1), bank, plan < 6 ? RRA_EARLY : RWR_LATE,
                  plan % 6, false, marker_image);
    } else if ((shot -= RWR_QUIET) < RWR_WIDE) {
        rwr_visit(p, RWR_FIRST + shot % (RWR_SWEEP_ARMS - 1), bank, -90 + 6 * (int)(shot / (RWR_SWEEP_ARMS - 1)),
                  1, false, marker_image);
    } else if ((shot -= RWR_WIDE) < RWR_FINE) {
        rwr_visit(p, rwr_fine[shot % ARRAY_COUNT(rwr_fine)], bank,
                  -22 + 2 * (int)(shot / ARRAY_COUNT(rwr_fine)), 4, false, marker_image);
    } else {
        shot -= RWR_FINE;
        rwr_visit(p, rwr_deep[shot % ARRAY_COUNT(rwr_deep)], bank,
                  -270 + 12 * (int)(shot / ARRAY_COUNT(rwr_deep)), 1, false, marker_image);
    }
}

struct rwr_reference {
    struct ros_constraint marker[2 * RWR_MARKS];
    struct ros_rates rates;
    unsigned count;
};

static int32_t rwr_stamp(const volatile struct demand_trace *s, uint32_t base, unsigned line)
{
    const unsigned residue = s->phase % 3;
    const unsigned half = s->stamp[1] - s->stamp[0] - 1;
    return ros_relative(s->stamp[0], base, line, RRA_PERIOD) +
        2 * (int)(half + ROS_ISSUE) + (residue == 1) - (residue == 2);
}

static bool rwr_fit(const volatile struct rwr_packet *p, bool include_holdout, struct rwr_reference *ref)
{
    ref->rates = (struct ros_rates){0};
    ref->count = 0;
    struct ros_clock clock = {.count = p->rows[0].measure.visit.trace.pre[0].lo};
    const uint32_t base = clock.count;
    unsigned held = 0, outcomes[2] = {0};
    for (unsigned i = 0; i < p->count; ++i) {
        const volatile struct rwr_row *const row = &p->rows[i];
        const volatile struct demand_trace *const s = &row->measure.visit.trace;
        const unsigned line = ros_label(&clock, s, RRA_PERIOD, NULL);
        if (row->measure.arm != RWR_MARKER || !((s->confirm[0].value ^ s->pre[3].value) & BANK) ||
            (!include_holdout && row->observer))
            continue;
        if (line > UINT16_MAX || ref->count == ARRAY_COUNT(ref->marker))
            return false;
        const unsigned residue = s->phase % 3;
        const bool next = (s->value ^ s->pre[3].value) & BANK;
        outcomes[!!s->bank] |= 1u << next;
        held += row->observer;
        const int extra = (int)row->measure.visit.clocks - (25 + (residue == 1));
        struct ros_constraint witness = {.line = line, .stamp = rwr_stamp(s, base, line)};
        if (ros_spans(witness.span, residue, extra, true, next, false) != 1 ||
            !ros_add_constraint(&ref->rates, ref->marker, ref->count, &witness))
            return false;
        ref->marker[ref->count++] = witness;
    }
    return outcomes[0] == 3 && outcomes[1] == 3 && ref->rates.low.denominator &&
           ref->rates.high.denominator && (!include_holdout || held);
}

static int rwr_project(int span, struct ros_fraction rate, bool upper)
{
    const int64_t advance = (int64_t)span * rate.numerator;
    const int64_t remainder = advance % rate.denominator;
    return advance / rate.denominator + (upper ? remainder > 0 : -(remainder < 0));
}

static int rwr_slot(int age)
{
    return age / 3 - (age % 3 < 0);
}

/* Slot positions are relative to the first issue. A single refresh
   waits for the current word through slot 12. An adjacent dependent
   word after the delayed victim rounds the stall up to two RCP slots. */
static unsigned rwr_extra(unsigned arm, int edge, int hold)
{
    enum { WORD_SLOTS = 22, RELEASE_SLOT = 12 };
    const struct rwr_arm *const a = &rwr_arms[arm];
    const int gap = a->gap / 3 * 2;
    int due = 0, release = edge;
    for (unsigned i = 0; i < a->words; ++i) {
        if (edge <= due) {
            const int start = edge > release ? edge : release;
            const int delay = hold + start - due;
            if (delay <= 0)
                return 0;
            const bool adjacent = i + 1 < a->words && (i || !gap);
            return adjacent ? 3 * ((delay + 1) / 2) : (3 * delay + 1) / 2;
        }
        release = due + RELEASE_SLOT;
        due += WORD_SLOTS + (i ? 0 : gap);
    }
    return 0;
}

static bool rwr_compatible(const struct rwr_reference *ref, unsigned line, int stamp,
                           unsigned arm, int hold, int excess)
{
    int lo = INT32_MIN, hi = INT32_MAX;
    for (unsigned j = 0; j < ref->count; ++j) {
        const struct ros_constraint *const mark = &ref->marker[j];
        const int span = (int)line - mark->line;
        if (mark->span[0].hi != ROS_FUTURE) {
            const int lower = mark->stamp - mark->span[0].hi +
                rwr_project(span, span < 0 ? ref->rates.high : ref->rates.low, false);
            if (lower > lo)
                lo = lower;
        }
        if (mark->span[0].lo != ROS_PAST) {
            const int upper = mark->stamp - mark->span[0].lo +
                rwr_project(span, span < 0 ? ref->rates.low : ref->rates.high, true);
            if (upper < hi)
                hi = upper;
        }
    }
    const int last = rwr_slot(stamp - lo - 1);
    for (int slot = rwr_slot(stamp - hi); slot <= last; ++slot)
        if ((int)rwr_extra(arm, -slot, hold) == excess)
            return true;
    return false;
}

static void rwr_score(struct accu_result *result, const volatile struct rwr_packet *p, const struct rwr_reference *ref)
{
    static const uint16_t quiet[RWR_ARMS][3] = {
        [RWR_MARKER] = {25, 26, 25}, [RWR_FIRST] = {38, 38, 37}, [RWR_PAIR] = {72, 71, 70},
        [RWR_TRIPLE] = {105, 104, 103}, [RWR_EIGHT] = {270, 269, 268},
        [RWR_GAP1] = {72, 71, 70}, [RWR_GAP3] = {74, 74, 73}, [RWR_GAP6] = {77, 77, 76},
        [RWR_PAIR_RI] = {96, 95, 94}, [RWR_PAIR_SHAM] = {75, 74, 73},
        [RWR_EIGHT_RI] = {294, 293, 292}, [RWR_EIGHT_SHAM] = {273, 272, 271},
        [RWR_LOW] = {38, 38, 37}, [RWR_RRA] = {38, 38, 37}, [RWR_RRA_FAR] = {38, 38, 37},
    };
    struct ros_clock clock = {.count = p->rows[0].measure.visit.trace.pre[0].lo};
    const uint32_t base = clock.count;
    for (unsigned i = 0; i < p->count; ++i) {
        const volatile struct rwr_row *const row = &p->rows[i];
        const volatile struct demand_trace *const s = &row->measure.visit.trace;
        const unsigned line = ros_label(&clock, s, RRA_PERIOD, NULL);
        const unsigned arm = row->measure.arm;
        const unsigned baseline = quiet[arm][s->phase % 3];
        if (arm == RWR_MARKER ? (s->offset == -480 || s->offset == RRA_LATE) :
                               (s->offset == RRA_EARLY || s->offset == RWR_LATE)) {
            accu_timing_check(result, row->measure.visit.clocks, baseline, baseline);
        } else if (arm && !rwr_arms[arm].observer && s->phase % 3 == 1) {
            const int excess = (int)row->measure.visit.clocks - (int)baseline;
            const uint32_t old = s->pre[3].value;
            const bool alternated = ((old ^ s->confirm[0].value) & BANK) && !((old ^ s->confirm[1].value) & BANK);
            const int hold = 54 + 2 * (arm >= RWR_LOW && (s->confirm[0].value & BANK));
            if (alternated && !rwr_compatible(ref, line, rwr_stamp(s, base, line), arm, hold, excess)) {
                accu_exact(result, i + 1, 0);
                return;
            }
        }
    }
}

void accu_refresh_word_handoff(struct accu_result *result, unsigned profile)
{
    struct accu_scope_selection selection;
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000 ||
        profile < RWR_FORWARD || profile > RWR_CONTROL_REVERSE ||
        !accu_scope_read_selection(&selection) || selection.version != ACCU_SCOPE_CONFIG_VERSION ||
        selection.id != RWR_ID || selection.parameter != profile || sys_reset_type() != RESET_COLD) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }

    accu_probe_clear_buffers(RWR_PACKET, sizeof *RWR_PACKET);
    volatile struct rwr_packet *const p = UncachedAddr(RWR_PACKET);
    p->magic = RWR_MAGIC;
    p->version = 2;
    p->profile = profile;
    p->expected = profile >= RWR_CONTROL_FORWARD ? RWR_CONTROL_ROWS : RWR_ROWS;
    p->elapsed = TICKS_READ();
    p->ri = refresh_read(RI_REFRESH);
    p->code = (uintptr_t)CODE;
    p->first = p->code + 4 * (rwr_first - rwr_sampler);
    p->marker_pc = p->code + 4 * (ros_ram_op - ros_ram_sampler);
    p->ring = RWR_UNCACHED;
    p->primer = RWR_PRIME;
    p->sham = RWR_SHAM;
    const volatile uint32_t *const boot = UncachedAddr(accu_boot_entry_words);
    p->boot[0] = boot[ACCU_BOOT_ENTRY_WORDS];
    p->boot[1] = boot[rra_boot_vi_h_sync];
    p->boot[2] = boot[rra_boot_vi_v_sync];
    p->boot[3] = boot[rra_boot_vi_leap];
    rra_video_snapshot(p->saved);
    accu_after_cleanup(rwr_capture);
    if (p->boot[0] != ACCU_BOOT_ENTRY_STAMP || p->boot[1] != RRA_BOOT_HORIZONTAL ||
        p->boot[2] != RRA_BOOT_VERTICAL || p->saved[RRA_CONTROL] != RRA_BOOT_CONTROL ||
        p->saved[RRA_H_SYNC] != p->boot[1] || p->saved[RRA_V_SYNC] != p->boot[2] ||
        p->saved[RRA_LEAP] != p->boot[3] || p->saved[RRA_CURRENT] ||
        !(p->ri & ENABLE) || accu_refresh_devices_busy()) {
        p->flags = RRA_BAD_BOOT;
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_on_cleanup(rwr_restore);
    refresh_write(rra_video_regs[RRA_H_START], 0);
    refresh_write(rra_video_regs[RRA_V_START], 0x03ff0000);
    refresh_write(rra_video_regs[RRA_INTR], 1023);
    rra_video_snapshot(p->video);
    uint32_t origin;
    if (p->video[RRA_CONTROL] || p->video[RRA_H_SYNC] != RRA_BOOT_HORIZONTAL ||
        p->video[RRA_V_SYNC] != RRA_BOOT_VERTICAL || p->video[RRA_LEAP] != p->boot[3] ||
        p->video[RRA_CURRENT] || p->video[RRA_H_START] || p->video[RRA_V_START] != 0x03ff0000 ||
        p->video[RRA_INTR] != 1023 || !accu_rdp_entry_phase(&origin)) {
        p->flags = BAD_SETUP;
        return;
    }
    p->origin = origin;

    volatile uint32_t *const ring = (void *)RWR_UNCACHED;
    data_cache_hit_writeback_invalidate((void *)RWR_RING, RWR_NODES * RWR_STRIDE + 32);
    data_cache_hit_writeback_invalidate((void *)RCS_DATA, 16);
    for (unsigned i = 0; i < RWR_NODES * RWR_STRIDE / sizeof *ring; ++i)
        ring[i] = rwr_ring_word(i);
    refresh_write(RWR_PRIME, RCD_PRIME_WORD);
    refresh_write(RWR_SHAM | 0x20000000u, RWR_HOT_WORD);
    refresh_write(RCD_SAME_PRIME, RCD_PRIME_WORD);
    refresh_write(RCS_DATA | 0x20000000u, rra_word(0));
    if (profile >= RWR_CONTROL_FORWARD) {
        data_cache_hit_writeback_invalidate((void *)(RWR_LOW_RING ^ 0x20000000u), 16);
        refresh_write(RWR_LOW_RING, RWR_LOW_RING + RWR_STRIDE);
        refresh_write(RWR_LOW_PRIME, RCD_PRIME_WORD);
        refresh_write(RWR_RRA_RING, RWR_RRA_RING + RWR_STRIDE);
        refresh_write(RWR_RRA_FAR_PRIME, RCD_PRIME_WORD);
    }
    bool marker_image = false;
    for (unsigned i = 0; i < p->expected && !p->flags; ++i)
        rwr_cell(p, !(profile & 1) ? p->expected - 1 - i : i, &marker_image);
    for (unsigned i = 0; i < RWR_NODES * RWR_STRIDE / sizeof *ring; ++i)
        if (ring[i] != rwr_ring_word(i))
            p->flags |= BAD_VALUE;
    struct rwr_reference reference;
    if (!p->flags && (!rwr_fit(p, false, &reference) || !rwr_fit(p, true, &reference)))
        p->flags |= RRA_BAD_FIT;
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        rwr_score(result, p, &reference);
}
