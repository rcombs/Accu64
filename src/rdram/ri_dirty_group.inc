/* RRA1's single-word sampler, with a scrub between its last pre-edge
   store and the timed primer. See NEC µPD488170L §§8.2.1–2 for the
   distinct dirty-row and burst-refresh command timings. */
enum {
    RRG_FORWARD = 0x1a, RRG_REVERSE, RRG_MAGIC = 0x52524731, /* RRG1 */
    RRG_BITS = 0xff00, RRG_BAD_MASK = 512, RRG_BAD_APERTURE = 1024,
    RRG_LIVE_ORIGINAL = 0xa029f000u, RRG_LIVE_MOVED = 0xa01a6800u,
};
static const uint16_t rrg_masks[] = {
    0, RRG_TARGET_BIT, RRG_EVEN_BIT, RRG_TARGET_BIT | RRG_EVEN_BIT,
    RRG_PEER_BIT, RRG_TARGET_BIT | RRG_PEER_BIT, RRG_LEGACY,
};
static const int16_t rrg_ages[] = {
    -420, -420, -420, -420, -420, -420, -18, -14, -10, -6, -2, 2, 6, 10,
    62, 64, 66, 68, 70, 72, 74, 76, 78, 80, 82, 84, 90, 110, 220,
};
enum {
    RRG_RAM_VISITS = ARRAY_COUNT(rrg_masks) * ARRAY_COUNT(rrg_ages),
    RRG_HOT_VISITS = ARRAY_COUNT(rrg_masks) * 2,
    RRG_CROSS_VISITS = 4 * 2 * 2 * 2,
    RRG_BANK_VISITS = RRA_MARKERS + RRG_RAM_VISITS + RRG_HOT_VISITS + RRG_CROSS_VISITS,
    RRG_VISITS = 2 * RRG_BANK_VISITS,
};

struct rrg_row {
    struct rra_row ram;
    uint32_t config;
    struct read status_before, status_after;
    uint32_t live;
};
struct rrg_packet {
    uint32_t magic, version, profile, expected, count, flags, elapsed, origin;
    uint32_t code, slot, ri, ri_after;
    uint32_t boot[4], saved[RRA_VIDEO], video[RRA_VIDEO], restored[RRA_VIDEO];
    uint32_t donors[3], live[2], status;
    struct rrg_row rows[RRG_VISITS];
};
struct rrg_plan {
    unsigned arm, phase, bank, config, placement;
    int offset;
};

#define RRG_PACKET ((volatile struct rrg_packet *)UncachedAddr(ACCU_SCRATCH(probe_packet)))
extern const uint32_t rrg_sampler[], rrg_load[];

_Static_assert(sizeof(struct rrg_row) == 268 && offsetof(struct rrg_packet, rows) == 184 &&
               offsetof(struct rrg_row, config) == RRG_CONFIG &&
               offsetof(struct rrg_row, status_before) == RRG_PRE_STATUS &&
               offsetof(struct rrg_row, status_after) == RRG_POST_STATUS &&
               offsetof(struct rrg_row, live) == RRG_LIVE_ADDRESS &&
               RRG_CODE_BYTES <= ACCU_grant_release_code_BYTES &&
               ACCU_SCRATCH_BASE + ACCU_probe_packet_OFFSET + sizeof(struct rrg_packet) <=
                   (RRG_LIVE_ORIGINAL & ~0x20000000u) &&
               RRG_LIVE_MOVED + sizeof(struct rrg_row) < (RCS_DATA | 0x20000000u),
               "RRG1 disjoint live, packet, sampler and donor layouts");

static struct rrg_plan rrg_plan_at(unsigned i, bool reverse)
{
    const unsigned cell = reverse ? RRG_VISITS - 1 - i : i;
    const unsigned bank = cell % 2;
    const unsigned slot = cell / 2;
    const unsigned mark = slot * RRA_MARKERS / RRG_BANK_VISITS;
    const unsigned placement = (slot + bank + reverse) & 1;
    if ((slot + 1) * RRA_MARKERS / RRG_BANK_VISITS != mark) {
        const unsigned step = mark / 3;
        const int age = step == 0 ? -480 : step == 1 ? RRA_LATE : (int)(13 * (step - 2) % 47) - 34;
        return (struct rrg_plan){RRA_MARKER, mark % 3 + 3 * (step & 1), bank, 0, placement, age};
    }
    const unsigned shot = slot - mark;
    if (shot < RRG_RAM_VISITS) {
        const unsigned k = shot / ARRAY_COUNT(rrg_masks);
        return (struct rrg_plan){RRA_UNCACHED, k % 6, bank, rrg_masks[shot % ARRAY_COUNT(rrg_masks)],
                                 placement, rrg_ages[k]};
    }
    unsigned extra = shot - RRG_RAM_VISITS;
    if (extra < RRG_HOT_VISITS)
        return (struct rrg_plan){RRA_HOT, extra / 2 % 6, bank, rrg_masks[extra / 2],
                                 placement, extra & 1 ? 74 : -12};
    extra -= RRG_HOT_VISITS;
    const unsigned cross_masks[] = {0, RRG_TARGET_BIT | RRG_EVEN_BIT, RRG_PEER_BIT, RRG_LEGACY};
    return (struct rrg_plan){RRA_UNCACHED, extra & 4 ? 4 : 1, bank,
                             cross_masks[extra / 8] | (extra & 2 ? RRG_BLIND : 0),
                             extra & 1, extra & 4 ? 76 : -9};
}

static void rrg_restore(void)
{
    const volatile struct rrg_packet *const p = RRG_PACKET;
    for (unsigned i = RRA_H_START; i <= RRA_INTR; ++i)
        if (refresh_read(rra_video_regs[i]) != p->saved[i])
            refresh_write(rra_video_regs[i], p->saved[i]);
}

static void rrg_capture(struct accu_result *result)
{
    volatile struct rrg_packet *const p = RRG_PACKET;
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
    accu_probe_capture(ID, (const void *)p, offsetof(struct rrg_packet, rows) + p->count * sizeof p->rows[0]);
}

static unsigned rrg_check(volatile struct rrg_row *row, uint32_t ri, struct rrg_plan arm)
{
    unsigned flags = rra_check_visit(&row->ram, ri, arm.phase, false);
    const volatile struct demand_trace *const s = &row->ram.visit.trace;
    if (arm.config & RRG_BLIND) {
        if (row->status_before.value != UINT32_MAX || row->status_before.lo || row->status_before.hi ||
            row->status_after.lo || row->status_after.hi || row->status_after.value)
            flags |= RRG_BAD_MASK;
    } else {
        const unsigned before = row->status_before.value & RRG_BITS;
        const unsigned after = row->status_after.value & RRG_BITS;
        if ((!(arm.config & RRG_LEGACY) && before != (arm.config & RRG_BITS)) || (after & ~before))
            flags |= RRG_BAD_MASK;
        if (row->status_before.lo - s->prime.hi > 20 || row->status_before.hi - row->status_before.lo > 64 ||
            s->stamp[0] - row->status_before.hi < 64 || row->status_after.lo - s->confirm[0].hi > 40 ||
            row->status_after.hi - row->status_after.lo > 64)
            flags |= RRG_BAD_APERTURE;
    }
    return flags;
}

static void rrg_visit(volatile struct rrg_packet *p, struct rrg_plan arm)
{
    volatile struct rrg_row *const work = (void *)(uintptr_t)p->live[arm.placement];
    memset((void *)work, 0, sizeof *work);
    volatile struct demand_trace *const s = &work->ram.visit.trace;
    const unsigned kind = arm.arm == RRA_UNCACHED ? RCD_LINE : RCD_HIT;
    prepare_demand(s, p->origin, kind, arm.bank, arm.offset, arm.phase, RCD_SAME_PRIME);
    s->port = arm.arm == RRA_MARKER ? RI_REFRESH : arm.arm == RRA_HOT ? RCS_DATA : RCS_DATA | 0x20000000u;
    work->ram.arm = arm.arm;
    work->ram.period = RRA_PERIOD;
    work->config = arm.config;
    work->live = p->live[arm.placement];
    ((void (*)(volatile struct demand_trace *, void *))CODE)(s, CODE);
    volatile struct rrg_row *const row = &p->rows[p->count++];
    *row = *work;
    row->ram.visit.errors = rrg_check(row, p->ri, arm);
    p->flags |= row->ram.visit.errors;
}

static void rrg_run(struct accu_result *result, unsigned profile)
{
    struct accu_scope_selection selection;
    if (!accu_scope_read_selection(&selection) || selection.version != ACCU_SCOPE_CONFIG_VERSION ||
        selection.id != ID || selection.parameter != profile || sys_reset_type() != RESET_COLD) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    if (!is_memory_expanded()) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }

    volatile struct rrg_packet *const p = RRG_PACKET;
    memset((void *)p, 0, offsetof(struct rrg_packet, rows));
    p->magic = RRG_MAGIC;
    p->version = 1;
    p->profile = profile;
    p->expected = RRG_VISITS;
    p->elapsed = TICKS_READ();
    p->ri = refresh_read(RI_REFRESH);
    p->code = (uintptr_t)CODE;
    p->slot = p->code + 4 * (rrg_load - rrg_sampler);
    p->donors[0] = RRG_TARGET_WORD;
    p->donors[1] = RRG_EVEN_WORD;
    p->donors[2] = RRG_PEER_WORD;
    p->live[0] = RRG_LIVE_ORIGINAL;
    p->live[1] = RRG_LIVE_MOVED;
    p->status = RRG_STATUS;
    const volatile uint32_t *const boot = UncachedAddr(accu_boot_entry_words);
    p->boot[0] = boot[ACCU_BOOT_ENTRY_WORDS];
    p->boot[1] = boot[rra_boot_vi_h_sync];
    p->boot[2] = boot[rra_boot_vi_v_sync];
    p->boot[3] = boot[rra_boot_vi_leap];
    rra_video_snapshot(p->saved);
    accu_after_cleanup(rrg_capture);
    if (p->boot[0] != ACCU_BOOT_ENTRY_STAMP || p->boot[1] != RRA_BOOT_HORIZONTAL ||
        p->boot[2] != RRA_BOOT_VERTICAL || p->saved[RRA_CONTROL] || p->saved[RRA_CURRENT] ||
        p->saved[RRA_H_SYNC] != p->boot[1] || p->saved[RRA_V_SYNC] != p->boot[2] ||
        p->saved[RRA_LEAP] != p->boot[3] || !(p->ri & ENABLE)) {
        p->flags = RRA_BAD_BOOT;
        return;
    }

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_on_cleanup(rrg_restore);
    refresh_write(rra_video_regs[RRA_H_START], 0);
    refresh_write(rra_video_regs[RRA_V_START], 0x03ff0000);
    refresh_write(rra_video_regs[RRA_INTR], 1023);
    rra_video_snapshot(p->video);
    uint32_t origin;
    if (!accu_rdp_entry_phase(&origin)) {
        p->flags = BAD_SETUP;
        return;
    }
    p->origin = origin;
    volatile uint32_t *const ram = UncachedAddr((void *)RCS_DATA);
    data_cache_hit_writeback_invalidate((void *)(RCS_DATA - 16), 48);
    for (int i = -4; i < 8; ++i)
        ram[i] = rra_word(i);
    refresh_write(RCD_SAME_PRIME, RCD_PRIME_WORD);
    for (unsigned i = 1; i < ARRAY_COUNT(p->donors); ++i) {
        data_cache_hit_writeback_invalidate(CachedAddr((void *)(uintptr_t)p->donors[i]), 16);
        refresh_write(p->donors[i], rra_word(i + 16));
        refresh_write(p->donors[i] + 4, rra_word(i + 32));
    }
    accu_install_code(CODE, rrg_sampler, RRG_CODE_BYTES);
    for (unsigned i = 0; i < RRG_VISITS; ++i)
        rrg_visit(p, rrg_plan_at(i, profile == RRG_REVERSE));
    for (int i = -4; i < 8; ++i)
        if (ram[i] != rra_word(i))
            p->flags |= BAD_VALUE;
    for (unsigned i = 1; i < ARRAY_COUNT(p->donors); ++i)
        if (refresh_read(p->donors[i]) != rra_word(i + 16) || refresh_read(p->donors[i] + 4) != rra_word(i + 32))
            p->flags |= BAD_VALUE;

    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;
    for (unsigned i = 0; i < p->count; ++i) {
        const volatile struct rra_row *const row = &p->rows[i].ram;
        const unsigned residue = row->visit.trace.phase % 3;
        const int age = row->visit.trace.offset;
        if (row->arm == RRA_HOT || age == -420 || age == -480 || age == RRA_LATE) {
            const unsigned clocks = row->arm == RRA_HOT ? 4 : row->arm == RRA_MARKER ?
                                    25 + (residue == 1) : 36 - (residue == 2);
            accu_timing_check(result, row->visit.clocks, clocks, clocks);
        }
    }
}
