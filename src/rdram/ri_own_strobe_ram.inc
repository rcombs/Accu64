enum {
    ROS_RAM_FORWARD = 16, ROS_RAM_REVERSE, ROS_RAM_MAGIC = 0x52524131, /* RRA1 */
};
enum {
    RRA_MARKER, RRA_STORE, RRA_LOAD, RRA_HOT, RRA_UNCACHED,
    RRA_CROSS_STORE, RRA_CROSS_LOAD, RRA_CROSS_UNCACHED, RRA_ARMS,
    RRA_EARLY = -420, RRA_LATE = 220, RRA_QUIET = (RRA_ARMS - 1) * 6 * 2,
    RRA_MARKERS = 49 * 3, RRA_PERIOD = 1972,
    RRA_BOOT_CONTROL = 0, RRA_BOOT_HORIZONTAL = 2047, RRA_BOOT_VERTICAL = 0,
    RRA_BAD_BOOT = 64, RRA_BAD_RESTORE = 128, RRA_BAD_FIT = 256,
};
static const int16_t rra_wide_ages[] = {-48, -36, -26, -18, -12, 12, 25, 39, 54, 64, 92, 103, 116};
static const int16_t rra_cross_ages[] = {-36, -18, -6, 6, 18, 42, 54, 66, 78, 94};
enum {
    RRA_DENSE_STEPS = 5 * 6,
    RRA_NEAR = (ARRAY_COUNT(rra_wide_ages) + 2 * RRA_DENSE_STEPS) * 4,
    RRA_BANK_VISITS = RRA_MARKERS + RRA_QUIET + RRA_NEAR + 3 * ARRAY_COUNT(rra_cross_ages),
    RRA_VISITS = 2 * RRA_BANK_VISITS,
};
enum { RRA_CONTROL, RRA_H_SYNC, RRA_V_SYNC, RRA_LEAP, RRA_H_START, RRA_V_START, RRA_INTR, RRA_CURRENT, RRA_VIDEO };
enum {
#define BOOT_WORD(slot, name, operation, address) rra_boot_##name = slot,
#include "boot/boot_fields.inc"
#undef BOOT_WORD
};
static const uintptr_t rra_video_regs[RRA_VIDEO] = {
    0xa4400000u, 0xa440001cu, 0xa4400018u, 0xa4400020u,
    0xa4400024u, 0xa4400028u, 0xa440000cu, 0xa4400010u,
};
struct rra_row {
    struct demand_visit visit;
    uint32_t period, arm, synced[3], before, after;
};
struct rra_packet {
    uint32_t magic, version, profile, expected, count, flags, elapsed, origin;
    uint32_t code, slot, ri, ri_after;
    uint32_t boot[4], saved[RRA_VIDEO], video[RRA_VIDEO], restored[RRA_VIDEO];
    struct rra_row rows[RRA_VISITS];
};

#define RRA_PACKET ((struct rra_packet *)ACCU_SCRATCH(probe_packet))
extern volatile uint32_t accu_boot_entry_words[];
extern const uint32_t ros_ram_sampler[], ros_ram_op[], ros_ram_store[];

_Static_assert(offsetof(struct rra_row, period) == RCD_SLOT_VALUE &&
               offsetof(struct rra_row, synced) == ROS_RAM_SYNC &&
               sizeof(struct rra_row) == 236 && offsetof(struct rra_packet, rows) == 160 &&
               sizeof(struct rra_packet) <= ACCU_probe_packet_BYTES, "RRA1 sampler and capture layout");
_Static_assert(((RCS_DATA ^ RCD_SAME_PRIME) & 0x1ffff800u) == 0 &&
               (RCD_OTHER_PRIME & ~0x7ffu) == (RCD_SAME_PRIME & ~0x7ffu) + 0x800u,
               "RRA1 same-page and adjacent-page primes");

static void rra_video_snapshot(volatile uint32_t *values)
{
    for (unsigned i = 0; i < RRA_VIDEO; ++i)
        values[i] = refresh_read(rra_video_regs[i]);
}

static uint32_t rra_word(int index)
{
    return UINT32_C(0x5dc17afd) ^ ((RCS_DATA & 0x1fffffffu) + 4 * (uint32_t)index);
}

static void rra_restore(void)
{
    const volatile struct rra_packet *const p = UncachedAddr(RRA_PACKET);
    for (unsigned i = RRA_H_START; i <= RRA_INTR; ++i)
        if (refresh_read(rra_video_regs[i]) != p->saved[i])
            refresh_write(rra_video_regs[i], p->saved[i]);
}

static void rra_capture(struct accu_result *result)
{
    volatile struct rra_packet *const p = UncachedAddr(RRA_PACKET);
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
    accu_probe_capture(ID, (const void *)p, offsetof(struct rra_packet, rows) + p->count * sizeof(struct rra_row));
}

static bool rra_store(unsigned arm)
{
    return arm == RRA_STORE || arm == RRA_CROSS_STORE;
}

static bool rra_uncached(unsigned arm)
{
    return arm == RRA_UNCACHED || arm == RRA_CROSS_UNCACHED;
}

static unsigned rra_check_visit(volatile struct rra_row *row, uint32_t ri, unsigned phase, bool sync_stamps)
{
    volatile struct demand_visit *const v = &row->visit;
    const volatile struct demand_trace *const s = &v->trace;
    const unsigned arm = row->arm;
    unsigned flags = 0;
    if (!s->stage)
        return BAD_TRACE;
    const uint32_t tag = ((RCS_DATA & 0x1ffff000u) >> 4) | 0xc0;
    const bool hot = arm == RRA_HOT || arm == RRA_MARKER;
    if ((hot ? (s->tag_before & 0x0fffffc0u) != tag : (s->tag_before & 0xc0) != 0) ||
        (rra_uncached(arm) ? (s->tag_after & 0xc0) != 0 : (s->tag_after & 0x0fffffc0u) != tag))
        flags |= BAD_TAG;
    if (s->prime.value != RCD_PRIME_WORD || (s->pre[0].value & BANK) != s->bank ||
        s->prime.lo - (s->edge - ROS_PRIME_LEAD) > 12 || s->prime.hi - s->prime.lo > 32 ||
        s->stamp[0] - s->prime.hi < 250 || s->stamp[0] - s->prime.hi > 720)
        flags |= BAD_TRACE;
    const volatile struct read *const chains[] = {s->pre, s->post, s->confirm};
    const unsigned counts[] = {RCS_PRE_COUNT, RCS_POST_COUNT, 2};
    for (unsigned group = 0; group < ARRAY_COUNT(chains); ++group)
        for (unsigned i = 0; i < counts[group]; ++i) {
            const volatile struct read *const e = &chains[group][i];
            if (!ri_metadata(e->value, ri) || !((e->hi - e->lo) > 0 && e->hi - e->lo < 160) ||
                (group < 2 && i && (e->value ^ chains[group][i - 1].value) != BANK))
                flags |= BAD_TRACE;
        }
    const uint32_t half = s->stamp[1] - s->stamp[0] - 1;
    const int32_t issue = 2 * (int32_t)(s->stamp[0] - s->edge) + (int32_t)half + ROS_ISSUE;
    uint32_t clocks;
    if (!accu_count_phase_cycles(s->stamp, &clocks) || clocks > 256 ||
        (2 * ((s->stamp[0] - s->origin) % 3) + half + ROS_ISSUE) % 6 != phase ||
        (unsigned)(issue - s->offset) > 5)
        flags |= BAD_PHASE;
    else
        v->clocks = clocks;
    if (sync_stamps && (row->synced[1] - row->synced[0] - 1 > 1 || row->synced[2] - row->synced[0] != 3 ||
                        row->synced[0] - s->stamp[5] > 96))
        flags |= BAD_TRACE;
    if (arm == RRA_MARKER ? !ri_metadata(s->value, ri) :
        s->value != (rra_store(arm) ? RCD_PRIME_WORD : rra_word(0)))
        flags |= BAD_VALUE;
    return flags;
}

static unsigned rra_check(volatile struct rra_row *row, uint32_t ri, unsigned phase)
{
    return rra_check_visit(row, ri, phase, true);
}

static void rra_visit(volatile struct rra_packet *p, unsigned arm, unsigned bank, int offset, unsigned phase)
{
    volatile struct rra_row *const row = &p->rows[p->count++];
    volatile struct demand_trace *const s = &row->visit.trace;
    const bool store = rra_store(arm);
    const unsigned kind = arm == RRA_HOT || arm == RRA_MARKER ? RCD_HIT : RCD_LINE;
    const uintptr_t prime = arm >= RRA_CROSS_STORE ? RCD_OTHER_PRIME : RCD_SAME_PRIME;
    prepare_demand(s, p->origin, kind, bank, offset, phase, prime);
    s->port = arm == RRA_MARKER ? RI_REFRESH : rra_uncached(arm) ? RCS_DATA | 0x20000000u : RCS_DATA;
    row->arm = arm;
    row->period = RRA_PERIOD;

    volatile uint32_t *const ram = UncachedAddr((void *)RCS_DATA);
    data_cache_hit_writeback_invalidate((void *)RCS_DATA, 16);
    for (int i = 0; i < 4; ++i)
        ram[i] = rra_word(i);
    accu_install_code((void *)(uintptr_t)p->slot, store ? ros_ram_store : ros_ram_op, 4);
    ((void (*)(volatile struct demand_trace *, void *))CODE)(s, CODE);
    unsigned flags = rra_check(row, p->ri, phase);

    row->before = ram[0];
    if (store && s->stage) {
        const volatile uint32_t *const cached = (void *)RCS_DATA;
        if (*cached != RCD_PRIME_WORD)
            flags |= BAD_VALUE;
        data_cache_hit_writeback_invalidate((void *)RCS_DATA, 16);
    }
    row->after = ram[0];
    if (row->before != rra_word(0) || row->after != (store ? RCD_PRIME_WORD : rra_word(0)))
        flags |= BAD_VALUE;
    for (int i = -4; i < 8; ++i)
        if (i && ram[i] != rra_word(i))
            flags |= BAD_VALUE;
    row->visit.errors = flags;
    p->flags |= flags;
}

static void rra_cell(volatile struct rra_packet *p, unsigned cell)
{
    const unsigned bank = cell / RRA_BANK_VISITS;
    const unsigned slot = cell % RRA_BANK_VISITS;
    const unsigned markers = slot * RRA_MARKERS / RRA_BANK_VISITS;
    if ((slot + 1) * RRA_MARKERS / RRA_BANK_VISITS != markers) {
        const unsigned step = markers / 3;
        const int offset = step == 0 ? -480 : step == 1 ? RRA_LATE : (int)(13 * (step - 2) % 47) - 34;
        rra_visit(p, RRA_MARKER, bank, offset, markers % 3 + 3 * (step & 1));
        return;
    }
    unsigned shot = slot - markers;
    if (shot < RRA_QUIET) {
        const unsigned plan = shot / (RRA_ARMS - 1);
        rra_visit(p, RRA_STORE + shot % (RRA_ARMS - 1), bank, plan < 6 ? RRA_EARLY : RRA_LATE, plan % 6);
        return;
    }
    shot -= RRA_QUIET;
    if (shot < RRA_NEAR) {
        const unsigned step = shot / 4;
        const unsigned arm = RRA_STORE + shot % 4;
        if (step < ARRAY_COUNT(rra_wide_ages)) {
            rra_visit(p, arm, bank, rra_wide_ages[step], (step + 3 * bank) % 6);
        } else {
            const unsigned cell = step - ARRAY_COUNT(rra_wide_ages);
            const bool release = cell >= RRA_DENSE_STEPS;
            const int start = release ? 69 : -11 - 4 * (int)bank;
            rra_visit(p, arm, bank, start + 2 * (int)(cell % RRA_DENSE_STEPS / 6), cell % 6);
        }
        return;
    }
    shot -= RRA_NEAR;
    rra_visit(p, RRA_CROSS_STORE + shot % 3, bank, rra_cross_ages[shot / 3], (shot / 3 + 3 * bank) % 6);
}

static void rra_score(struct accu_result *result, const volatile struct rra_packet *p)
{
    static const uint8_t quiet[RRA_ARMS][3] = {
        [RRA_MARKER] = {25, 26, 25}, [RRA_STORE] = {40, 41, 40}, [RRA_LOAD] = {37, 38, 37},
        [RRA_HOT] = {4, 4, 4}, [RRA_UNCACHED] = {36, 36, 35},
        [RRA_CROSS_STORE] = {48, 48, 47}, [RRA_CROSS_LOAD] = {45, 45, 44},
        [RRA_CROSS_UNCACHED] = {43, 44, 43},
    };
    for (unsigned i = 0; i < p->count; ++i) {
        const volatile struct rra_row *const row = &p->rows[i];
        const volatile struct demand_trace *const s = &row->visit.trace;
        if (row->arm != RRA_HOT && s->offset != RRA_EARLY && s->offset != RRA_LATE && s->offset != -480)
            continue;
        const unsigned clocks = quiet[row->arm][s->phase % 3];
        accu_timing_check(result, row->visit.clocks, clocks, clocks);
        const unsigned drain = 2 * (row->synced[0] - s->stamp[5]) +
            (row->synced[1] - row->synced[0]) - (s->stamp[4] - s->stamp[3]);
        accu_timing_check(result, drain, 2, 2);
    }
}

/* Run after the sweep, with both BANK directions sharing the same rate
   and cutoff. A missing toggle contributes no marker constraint. */
static bool rra_marker_fit(const volatile struct rra_packet *p)
{
    struct ros_constraint rows[2 * RRA_MARKERS];
    struct ros_rates rates = {0};
    const uint32_t base = p->rows[0].visit.trace.pre[0].lo;
    struct ros_clock clock = {.count = base};
    unsigned count = 0, seen[2] = {0};
    for (unsigned i = 0; i < p->count; ++i) {
        const volatile struct rra_row *const row = &p->rows[i];
        const volatile struct demand_trace *const s = &row->visit.trace;
        const unsigned line = ros_label(&clock, s, RRA_PERIOD, NULL);
        if (row->arm != RRA_MARKER || !((s->confirm[0].value ^ s->pre[3].value) & BANK))
            continue;
        if (line > UINT16_MAX || count == ARRAY_COUNT(rows))
            return false;
        const unsigned residue = s->phase % 3;
        const unsigned half = s->stamp[1] - s->stamp[0] - 1;
        const bool next = (s->value ^ s->pre[3].value) & BANK;
        seen[!!s->bank] |= 1u << next;
        const int extra = (int)row->visit.clocks - (25 + (residue == 1));
        struct ros_constraint current = {
            .line = line,
            .stamp = ros_relative(s->stamp[0], base, line, RRA_PERIOD) +
                2 * (int)(half + ROS_ISSUE) + (residue == 1) - (residue == 2),
        };
        if (ros_spans(current.span, residue, extra, true, next, false) != 1 ||
            !ros_add_constraint(&rates, rows, count, &current))
            return false;
        rows[count++] = current;
    }
    return seen[0] == 3 && seen[1] == 3 && rates.low.denominator && rates.high.denominator;
}

static void ros_ram_run(struct accu_result *result, unsigned profile)
{
    struct accu_scope_selection selection;
    if (!accu_scope_read_selection(&selection) || selection.version != ACCU_SCOPE_CONFIG_VERSION ||
        selection.id != ID || selection.parameter != profile || sys_reset_type() != RESET_COLD) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    accu_probe_clear_buffers(RRA_PACKET, sizeof *RRA_PACKET);
    volatile struct rra_packet *const p = UncachedAddr(RRA_PACKET);
    p->magic = ROS_RAM_MAGIC;
    p->version = 2;
    p->profile = profile;
    p->expected = RRA_VISITS;
    p->elapsed = TICKS_READ();
    p->ri = refresh_read(RI_REFRESH);
    p->code = (uintptr_t)CODE;
    p->slot = p->code + 4 * (ros_ram_op - ros_ram_sampler);
    const volatile uint32_t *const boot = UncachedAddr(accu_boot_entry_words);
    p->boot[0] = boot[ACCU_BOOT_ENTRY_WORDS];
    p->boot[1] = boot[rra_boot_vi_h_sync];
    p->boot[2] = boot[rra_boot_vi_v_sync];
    p->boot[3] = boot[rra_boot_vi_leap];
    rra_video_snapshot(p->saved);
    accu_after_cleanup(rra_capture);
    if (p->boot[0] != ACCU_BOOT_ENTRY_STAMP || p->boot[1] != RRA_BOOT_HORIZONTAL ||
        p->boot[2] != RRA_BOOT_VERTICAL || p->saved[RRA_CONTROL] != RRA_BOOT_CONTROL ||
        p->saved[RRA_H_SYNC] != p->boot[1] || p->saved[RRA_V_SYNC] != p->boot[2] ||
        p->saved[RRA_LEAP] != p->boot[3] || p->saved[RRA_CURRENT] || !(p->ri & ENABLE)) {
        p->flags = RRA_BAD_BOOT;
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_on_cleanup(rra_restore);
    refresh_write(rra_video_regs[RRA_H_START], 0);
    refresh_write(rra_video_regs[RRA_V_START], 0x03ff0000);
    refresh_write(rra_video_regs[RRA_INTR], 1023);
    rra_video_snapshot(p->video);
    uint32_t origin;
    if (p->video[RRA_CONTROL] || p->video[RRA_H_SYNC] != RRA_BOOT_HORIZONTAL ||
        p->video[RRA_V_SYNC] || p->video[RRA_LEAP] != p->boot[3] || p->video[RRA_CURRENT] ||
        p->video[RRA_H_START] || p->video[RRA_V_START] != 0x03ff0000 ||
        p->video[RRA_INTR] != 1023 || !accu_rdp_entry_phase(&origin)) {
        p->flags = BAD_SETUP;
        return;
    }
    p->origin = origin;
    volatile uint32_t *const ram = UncachedAddr((void *)RCS_DATA);
    data_cache_hit_writeback_invalidate((void *)(RCS_DATA - 16), 48);
    for (int i = -4; i < 8; ++i)
        ram[i] = rra_word(i);
    refresh_write(RCD_SAME_PRIME, RCD_PRIME_WORD);
    refresh_write(RCD_OTHER_PRIME, RCD_PRIME_WORD);
    accu_install_code(CODE, ros_ram_sampler, RCD_BYTES);
    for (unsigned i = 0; i < RRA_VISITS && !p->flags; ++i)
        rra_cell(p, profile == ROS_RAM_REVERSE ? RRA_VISITS - 1 - i : i);
    if (!p->flags && !rra_marker_fit(p))
        p->flags = RRA_BAD_FIT;
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        rra_score(result, p);
}
