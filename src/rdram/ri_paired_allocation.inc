/* Cold RRA1 extension. The single-register markers use the untouched
   sampler. The projected RAM issue in a stopped prefix is one timed
   store slot plus the trailing OR before the first closing stamp. */
enum {
    RPA_FIRST_PROFILE = 18, RPA_DIRTY_PROFILE = 24, RPA_LAST_PROFILE = 25,
    RPA_MAGIC = 0x52504131, /* RPA1 */
    RPA_MARKER = 0, RPA_PREFIX, RPA_PAIR, RPA_HOT, RPA_LONE, RPA_ARMS,
};
enum {
    RPA_FIRST_AGE = -72, RPA_LAST_AGE = 12, RPA_STEP = 2,
    RPA_DENSE = 1 + (RPA_LAST_AGE - RPA_FIRST_AGE) / RPA_STEP,
    RPA_MARKERS = 20 * 3, RPA_QUIET_VISITS = 2 * 6 * (RPA_ARMS - 1),
};
static const int16_t rpa_late_ages[] = {20, 34, 54, 112};
enum {
    RPA_BANK_VISITS = RPA_MARKERS + RPA_QUIET_VISITS + 2 * (RPA_ARMS - 1) *
                      (RPA_DENSE + ARRAY_COUNT(rpa_late_ages)),
    RPA_VISITS = 2 * RPA_BANK_VISITS,
};
struct rpa_row {
    struct rra_row original;
    uint32_t entry, setup, tag_second_before, tag_second_after;
    uint32_t target_after[2], victim_before_flush[2];
};
struct rpa_packet {
    uint32_t magic, version, profile, expected, count, flags, elapsed, origin;
    uint32_t code, first, ri, ri_after;
    uint32_t boot[4], saved[RRA_VIDEO], video[RRA_VIDEO], restored[RRA_VIDEO];
    uint32_t second, target, victim, nominal_gap, marker_pc;
    struct rpa_row rows[RPA_VISITS];
};

#define RPA_PACKET ((struct rpa_packet *)ACCU_SCRATCH(probe_packet))
extern const uint32_t rpa_sampler[], rpa_first[], rpa_second[], rpa_sham[];
_Static_assert(RPA_CODE_BYTES <= ACCU_grant_release_code_BYTES &&
               offsetof(struct rpa_row, entry) == RPA_ENTRY && offsetof(struct rpa_row, setup) == RPA_SETUP &&
               offsetof(struct rpa_row, tag_second_before) == RPA_TAG2_BEFORE &&
               offsetof(struct rpa_row, tag_second_after) == RPA_TAG2_AFTER &&
               sizeof(struct rpa_row) == 268 && offsetof(struct rpa_packet, rows) == 180 &&
               sizeof(struct rpa_packet) <= ACCU_probe_packet_BYTES &&
               (RCS_DATA ^ RPA_VICTIM) == 0x2000 && !(RCS_DATA & 15) &&
               RPA_VICTIM - 16 >= ACCU_SCRATCH_BASE,
               "RPA1 paired lines, code workspace and packet ABI");

static void rpa_restore(void)
{
    const volatile struct rpa_packet *const p = UncachedAddr(RPA_PACKET);
    for (unsigned i = RRA_H_START; i <= RRA_INTR; ++i)
        if (refresh_read(rra_video_regs[i]) != p->saved[i])
            refresh_write(rra_video_regs[i], p->saved[i]);
}

static void rpa_capture(struct accu_result *result)
{
    volatile struct rpa_packet *const p = UncachedAddr(RPA_PACKET);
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
    accu_probe_capture(ID, (const void *)p, offsetof(struct rpa_packet, rows) + p->count * sizeof(struct rpa_row));
}

static uint32_t rpa_word(int index, bool victim)
{
    return rra_word(index) ^ (victim ? 0x00400204u : 0);
}

static void rpa_seed(uintptr_t address, bool victim)
{
    data_cache_hit_writeback_invalidate((void *)(address - 16), 64);
    volatile uint32_t *const ram = UncachedAddr((void *)address);
    for (int i = -4; i < 12; ++i)
        ram[i] = rpa_word(i, victim);
}

static uint32_t rpa_tag(uintptr_t address)
{
    return ((address & 0x1ffff000u) >> 4) | 0xc0;
}

static unsigned rpa_check(volatile struct rpa_row *row, uint32_t ri, unsigned phase)
{
    volatile struct demand_visit *const v = &row->original.visit;
    const volatile struct demand_trace *const s = &v->trace;
    if (!s->stage)
        return BAD_TRACE;

    const unsigned arm = row->original.arm;
    const bool cold = row->setup & RPA_COLD;
    const bool second = arm != RPA_PREFIX;
    const unsigned mask = 0x0fffffc0;
    unsigned error = 0;
    if ((s->tag_before & mask) != rpa_tag(cold ? RPA_VICTIM : RCS_DATA) ||
        (s->tag_after & mask) != rpa_tag(RCS_DATA) ||
        (row->tag_second_before & mask) != rpa_tag(RPA_VICTIM + 16) ||
        (row->tag_second_after & mask) != rpa_tag((second ? RCS_DATA : RPA_VICTIM) + 16))
        error |= BAD_TAG;

    const uint32_t half = s->stamp[1] - s->stamp[0] - 1;
    const int issue = 2 * (int32_t)(s->stamp[0] - s->edge) + (int)half + ROS_ISSUE;
    uint32_t clocks;
    if (!accu_count_phase_cycles(s->stamp, &clocks) || clocks > 352 ||
        (2 * ((s->stamp[0] - s->origin) % 3) + half + ROS_ISSUE) % 6 != phase ||
        (unsigned)(issue - s->offset) > 5)
        error |= BAD_PHASE;
    else
        v->clocks = clocks;
    if (row->original.synced[1] - row->original.synced[0] - 1 > 1 ||
        row->original.synced[2] - row->original.synced[0] != 3 ||
        row->original.synced[0] - s->stamp[5] > 96 || s->prime.value != RCD_PRIME_WORD ||
        s->value != RCD_PRIME_WORD || (s->pre[0].value & BANK) != s->bank ||
        s->prime.lo - (s->edge - ROS_PRIME_LEAD) > 12 || s->prime.hi - s->prime.lo > 32 ||
        s->stamp[0] - s->prime.hi < 250 || s->stamp[0] - s->prime.hi > 720)
        error |= BAD_TRACE;
    const volatile struct read *const chains[] = {s->pre, s->post, s->confirm};
    const unsigned counts[] = {RCS_PRE_COUNT, RCS_POST_COUNT, 2};
    for (unsigned group = 0; group < ARRAY_COUNT(chains); ++group)
        for (unsigned i = 0; i < counts[group]; ++i) {
            const volatile struct read *const r = &chains[group][i];
            if (!ri_metadata(r->value, ri) || r->hi == r->lo || r->hi - r->lo >= 160 ||
                (group < 2 && i && (r->value ^ chains[group][i - 1].value) != BANK))
                error |= BAD_TRACE;
        }
    for (unsigned i = 0; i < 2; ++i)
        if (s->confirm[i].lo - (s->edge + RCS_CONFIRM_AGE + i * RRA_PERIOD) > 24)
            error |= BAD_TRACE;
    return error;
}

static unsigned rpa_data(volatile struct rpa_row *row)
{
    const unsigned arm = row->original.arm;
    const bool dirty = row->setup & RPA_DIRTY;
    const uint32_t expected0 = arm == RPA_LONE ? rpa_word(0, false) : RCD_PRIME_WORD;
    const uint32_t expected1 = arm == RPA_PREFIX ? rpa_word(4, false) : RCD_PRIME_WORD;
    const volatile uint32_t *const target = UncachedAddr((void *)RCS_DATA);
    const volatile uint32_t *const victim = UncachedAddr((void *)RPA_VICTIM);
    row->original.before = target[0];
    row->original.after = target[4];
    row->victim_before_flush[0] = victim[3];
    row->victim_before_flush[1] = victim[7];
    data_cache_hit_writeback_invalidate((void *)RCS_DATA, 32);
    data_cache_hit_writeback_invalidate((void *)RPA_VICTIM, 32);
    row->target_after[0] = target[0];
    row->target_after[1] = target[4];
    if (row->original.before != rpa_word(0, false) || row->original.after != rpa_word(4, false))
        return BAD_VALUE;
    if (row->victim_before_flush[0] != (dirty && (row->setup & RPA_COLD) ?
                                       RPA_VICTIM_DIRTY_WORD : rpa_word(3, true)) ||
        row->victim_before_flush[1] != (dirty && arm != RPA_PREFIX ?
                                       RPA_VICTIM_DIRTY_WORD : rpa_word(7, true)))
        return BAD_VALUE;
    for (int i = -4; i < 12; ++i) {
        const uint32_t data = i == 0 ? expected0 : i == 4 ? expected1 : rpa_word(i, false);
        const uint32_t backing = dirty && (i == 7 || (i == 3 && (row->setup & RPA_COLD))) ?
                                 RPA_VICTIM_DIRTY_WORD : rpa_word(i, true);
        if (target[i] != data || victim[i] != backing)
            return BAD_VALUE;
    }
    return 0;
}

static void rpa_visit(volatile struct rpa_packet *p, unsigned arm, unsigned bank, int offset,
                      unsigned phase, bool held_out, bool *marker_image)
{
    const bool marker = arm == RPA_MARKER;
    if (marker != *marker_image || !p->count) {
        accu_install_code(CODE, marker ? ros_ram_sampler : rpa_sampler,
                          marker ? RCD_BYTES : RPA_CODE_BYTES);
        *marker_image = marker;
    }
    volatile struct rpa_row *const row = &p->rows[p->count++];
    volatile struct demand_trace *const s = &row->original.visit.trace;
    prepare_demand(s, p->origin, RCD_HIT, bank, offset, phase, RCD_SAME_PRIME);
    s->port = marker ? RI_REFRESH : RCS_DATA;
    row->original.period = RRA_PERIOD;
    row->original.arm = arm;
    if (marker) {
        row->setup = held_out;
        ((void (*)(volatile struct demand_trace *, void *))CODE)(s, CODE);
        row->original.visit.errors = rra_check(&row->original, p->ri, phase);
    } else {
        rpa_seed(RCS_DATA, false);
        rpa_seed(RPA_VICTIM, true);
        row->entry = p->second - 4 * (p->nominal_gap - 4);
        row->setup = (arm == RPA_PREFIX || arm == RPA_PAIR ? RPA_COLD : 0) |
                     (p->profile >= RPA_DIRTY_PROFILE ? RPA_DIRTY : 0);
        accu_install_code((void *)(uintptr_t)p->first, arm == RPA_LONE ? rpa_sham : rpa_first, 4);
        accu_install_code((void *)(uintptr_t)p->second, arm == RPA_PREFIX ? rpa_sham : rpa_second, 4);
        ((void (*)(volatile struct demand_trace *, void *))CODE)(s, CODE);
        row->original.visit.errors = rpa_check(row, p->ri, phase);
        row->original.visit.errors |= rpa_data(row);
    }
    p->flags |= row->original.visit.errors;
}

static void rpa_cell(volatile struct rpa_packet *p, unsigned cell, bool *marker_image)
{
    const unsigned bank = cell / RPA_BANK_VISITS;
    const unsigned slot = cell % RPA_BANK_VISITS;
    const unsigned mark = slot * RPA_MARKERS / RPA_BANK_VISITS;
    if ((slot + 1) * RPA_MARKERS / RPA_BANK_VISITS != mark) {
        const unsigned step = mark / 3;
        const int offset = step == 0 ? -480 : step == 1 ? RRA_LATE : (int)(7 * (step - 2) % 31) - 22;
        rpa_visit(p, RPA_MARKER, bank, offset, mark % 3 + 3 * (step & 1), mark % 5 == 4, marker_image);
        return;
    }
    const unsigned shot = slot - mark;
    const unsigned arm = RPA_PREFIX + shot % (RPA_ARMS - 1);
    if (shot < RPA_QUIET_VISITS) {
        const unsigned plan = shot / (RPA_ARMS - 1);
        rpa_visit(p, arm, bank, plan < 6 ? RRA_EARLY : RRA_LATE, plan % 6, false, marker_image);
        return;
    }
    const unsigned plan = (shot - RPA_QUIET_VISITS) / (RPA_ARMS - 1);
    const unsigned step = plan / 2;
    const int offset = step < RPA_DENSE ? RPA_FIRST_AGE + (int)step * RPA_STEP :
                       rpa_late_ages[step - RPA_DENSE];
    rpa_visit(p, arm, bank, offset, plan & 1 ? 4 : 1, false, marker_image);
}

/* A single affine cutoff for both directions. Fit training markers
   first, then test the full set with the withheld contacts included. */
static bool rpa_fit(const volatile struct rpa_packet *p, bool include_holdout)
{
    struct ros_constraint constraints[2 * RPA_MARKERS];
    struct ros_rates rates = {0};
    const uint32_t base = p->rows[0].original.visit.trace.pre[0].lo;
    struct ros_clock clock = {.count = base};
    unsigned count = 0, held = 0, outcomes[2] = {0};
    for (unsigned i = 0; i < p->count; ++i) {
        const volatile struct rpa_row *const row = &p->rows[i];
        const volatile struct demand_trace *const s = &row->original.visit.trace;
        const unsigned line = ros_label(&clock, s, RRA_PERIOD, NULL);
        if (row->original.arm != RPA_MARKER || !((s->confirm[0].value ^ s->pre[3].value) & BANK) ||
            (!include_holdout && row->setup))
            continue;
        if (line > UINT16_MAX || count == ARRAY_COUNT(constraints))
            return false;
        const unsigned residue = s->phase % 3;
        const unsigned half = s->stamp[1] - s->stamp[0] - 1;
        const bool next = (s->value ^ s->pre[3].value) & BANK;
        outcomes[!!s->bank] |= 1u << next;
        held += row->setup;
        const int extra = (int)row->original.visit.clocks - (25 + (residue == 1));
        struct ros_constraint witness = {
            .line = line,
            .stamp = ros_relative(s->stamp[0], base, line, RRA_PERIOD) +
                2 * (int)(half + ROS_ISSUE) + (residue == 1) - (residue == 2),
        };
        if (ros_spans(witness.span, residue, extra, true, next, false) != 1 ||
            !ros_add_constraint(&rates, constraints, count, &witness))
            return false;
        constraints[count++] = witness;
    }
    return outcomes[0] == 3 && outcomes[1] == 3 && rates.low.denominator && rates.high.denominator &&
           (!include_holdout || held);
}

static void rpa_score(struct accu_result *result, const volatile struct rpa_packet *p)
{
    static const uint8_t single[3] = {40, 41, 40};
    static const uint8_t pair[3] = {78, 78, 77};
    const unsigned writeback = p->profile >= RPA_DIRTY_PROFILE ? 15 : 0;
    for (unsigned i = 0; i < p->count; ++i) {
        const volatile struct rpa_row *const row = &p->rows[i];
        const volatile struct demand_trace *const s = &row->original.visit.trace;
        if (s->offset != RRA_EARLY && s->offset != RRA_LATE && s->offset != -480)
            continue;
        const unsigned residue = s->phase % 3;
        unsigned clocks;
        if (row->original.arm == RPA_MARKER)
            clocks = 25 + (residue == 1);
        else if (row->original.arm == RPA_PAIR)
            clocks = pair[residue] + p->nominal_gap + writeback;
        else
            clocks = single[residue] + p->nominal_gap;
        accu_timing_check(result, row->original.visit.clocks, clocks, clocks);
    }
}

static void rpa_run(struct accu_result *result, unsigned profile)
{
    static const unsigned dwell[] = {0, 6, RPA_MAX_DWELL, 0};
    struct accu_scope_selection selection;
    if (!accu_scope_read_selection(&selection) || selection.version != ACCU_SCOPE_CONFIG_VERSION ||
        selection.id != ID || selection.parameter != profile || sys_reset_type() != RESET_COLD) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }

    accu_probe_clear_buffers(RPA_PACKET, sizeof *RPA_PACKET);
    volatile struct rpa_packet *const p = UncachedAddr(RPA_PACKET);
    p->magic = RPA_MAGIC;
    p->version = 1;
    p->profile = profile;
    p->expected = RPA_VISITS;
    p->elapsed = TICKS_READ();
    p->ri = refresh_read(RI_REFRESH);
    p->code = (uintptr_t)CODE;
    p->first = p->code + 4 * (rpa_first - rpa_sampler);
    p->second = p->code + 4 * (rpa_second - rpa_sampler);
    p->marker_pc = p->code + 4 * (ros_ram_op - ros_ram_sampler);
    p->target = RCS_DATA;
    p->victim = RPA_VICTIM;
    p->nominal_gap = RPA_DSR_SLOTS + dwell[(profile - RPA_FIRST_PROFILE) / 2];
    const volatile uint32_t *const boot = UncachedAddr(accu_boot_entry_words);
    p->boot[0] = boot[ACCU_BOOT_ENTRY_WORDS];
    p->boot[1] = boot[rra_boot_vi_h_sync];
    p->boot[2] = boot[rra_boot_vi_v_sync];
    p->boot[3] = boot[rra_boot_vi_leap];
    rra_video_snapshot(p->saved);
    accu_after_cleanup(rpa_capture);
    if (p->boot[0] != ACCU_BOOT_ENTRY_STAMP || p->boot[1] != RRA_BOOT_HORIZONTAL ||
        p->boot[2] != RRA_BOOT_VERTICAL || p->saved[RRA_CONTROL] != RRA_BOOT_CONTROL ||
        p->saved[RRA_H_SYNC] != p->boot[1] || p->saved[RRA_V_SYNC] != p->boot[2] ||
        p->saved[RRA_LEAP] != p->boot[3] || p->saved[RRA_CURRENT] || !(p->ri & ENABLE)) {
        p->flags = RRA_BAD_BOOT;
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_on_cleanup(rpa_restore);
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
    rpa_seed(RCS_DATA, false);
    rpa_seed(RPA_VICTIM, true);
    refresh_write(RCD_SAME_PRIME, RCD_PRIME_WORD);
    bool marker_image = false;
    for (unsigned i = 0; i < RPA_VISITS && !p->flags; ++i)
        rpa_cell(p, profile & 1 ? RPA_VISITS - 1 - i : i, &marker_image);
    if (!p->flags && (!rpa_fit(p, false) || !rpa_fit(p, true)))
        p->flags |= RRA_BAD_FIT;
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        rpa_score(result, p);
}
