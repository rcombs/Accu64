/* Use the RRA1 pre-field geometry and independent ROS1 register shots
   to time a fixed RAM landing after the last serviced RDRAM read. */
#include "boot_fetch_layout.h"

enum {
    BCF_FORWARD = 28, BCF_REVERSE = 29, BCF_MAGIC = 0x42434631, /* BCF1 */
    BCF_BAD_RESTORE = 32, BCF_BAD_BOOT = 64, BCF_BAD_MARKERS = 128, BCF_BAD_MASK = 256,
    BCF_BAD_CLOCK = 512, BCF_BAD_RECOVERY = 1024,
    BCF_EARLY = -420, BCF_LATE = 220,
    BCF_MARKS = 26 * 3, BCF_QUIET = 2 * 6, BCF_PHASES = 3, BCF_ARMS = 4,
};
static const int16_t bcf_offsets[] = {-128, -96, -64, -40, -24, -12, -4, 4, 16, 32, 64, 108};
enum {
    BCF_BANK_ROWS = BCF_MARKS + (BCF_QUIET + ARRAY_COUNT(bcf_offsets) * BCF_PHASES) * BCF_ARMS,
    BCF_LEGACY_ROWS = BCF_BANK_ROWS - BCF_MARKS,
    BCF_RECOVERY_EARLIEST = -32, BCF_RECOVERY_STEPS = 14,
    BCF_RECOVERY_ROWS = (6 + BCF_RECOVERY_STEPS * BCF_PHASES) * BCF_ARMS,
    BCF_SWEEP_ROWS = BCF_BANK_ROWS + BCF_RECOVERY_ROWS,
    BCF_ROWS = 2 * BCF_SWEEP_ROWS,
};
enum {
#define BOOT_WORD(slot, name, operation, address) bcf_boot_##name = slot,
#include "boot/boot_fields.inc"
#undef BOOT_WORD
};

struct bcf_row {
    struct rra_row measure;
    uint32_t depart, cold, land[3], i_tag[2], pi[2], entry_clocks, store_clocks;
};
struct bcf_packet {
    uint32_t magic, version, profile, expected, count, flags, elapsed, origin;
    uint32_t code, target, ram_depart, sp_depart, ri, ri_after, pi[2];
    uint32_t boot[6], saved[RRA_VIDEO], video[RRA_VIDEO], restored[RRA_VIDEO];
    struct bcf_row rows[BCF_ROWS];
};
#define BCF_PACKET ((struct bcf_packet *)ACCU_SCRATCH(probe_packet))
extern const uint32_t bcf_sampler[], bcf_target[], bcf_recovery_target[], bcf_depart[];

_Static_assert(offsetof(struct bcf_packet, rows) == 184 && sizeof(struct bcf_row) == 280 &&
               offsetof(struct bcf_row, depart) == BCF_DEPART &&
               offsetof(struct bcf_row, cold) == BCF_COLD && offsetof(struct bcf_row, land) == BCF_LAND &&
               offsetof(struct bcf_row, i_tag) == BCF_I_BEFORE &&
               offsetof(struct bcf_row, measure.synced[0]) == BCF_MASK &&
               offsetof(struct bcf_row, measure.synced[1]) == BCF_RECOVERY &&
               BCF_SW_WORD / 8 == (BCF_SW_WORD + BCF_SW_SHIFT) / 8 &&
               sizeof(struct bcf_packet) <= ACCU_probe_packet_BYTES &&
               BCF_BYTES <= ACCU_grant_release_code_BYTES,
               "BCF1 trace and copied sampler layout");
_Static_assert((ACCU_grant_release_code_OFFSET & 0x3fff) + BCF_BYTES <= (BCF_TARGET & 0x3fff) &&
               (BCF_TARGET & 0x3fff) + BCF_TARGET_BYTES <= (BCF_RAM_DEPART & 0x3fff) &&
               (BCF_RAM_DEPART & 0x3fff) + BCF_DEPART_BYTES <= 0x4000 &&
               ((BCF_TARGET ^ RCS_DATA) & 0x1ffff800u) == 0 &&
               ((BCF_TARGET ^ RCD_SAME_PRIME) & 0x1ffff800u) == 0 &&
               RCS_DATA + 32 <= (RCD_SAME_PRIME & ~0x20000000u) &&
               (RCD_SAME_PRIME & ~0x20000000u) + 4 <= BCF_TARGET,
               "BCF1 disjoint I-cache spans and same 2 KiB RDRAM page");

static void bcf_capture(struct accu_result *result)
{
    volatile struct bcf_packet *const p = UncachedAddr(BCF_PACKET);
    p->ri_after = refresh_read(RI_REFRESH);
    p->pi[1] = refresh_read(0xa4600010u);
    rra_video_snapshot(p->restored);
    for (unsigned i = 0; i < RRA_VIDEO; ++i)
        if (p->restored[i] != p->saved[i])
            p->flags |= BCF_BAD_RESTORE;
    if (!ri_metadata(p->ri_after, p->ri) || (p->pi[1] & 3) || accu_refresh_devices_busy())
        p->flags |= BCF_BAD_RESTORE;
    if (p->flags && result->kind != ACCU_FAULT)
        accu_exact(result, p->flags, 0);
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(ID, (const void *)p, offsetof(struct bcf_packet, rows) + p->count * sizeof(struct bcf_row));
}

static bool bcf_i_tag(uint32_t tag, bool valid)
{
    return (tag & 0xc0) == (valid ? 0x80u : 0u) &&
           (!valid || (tag & 0x0fffff00u) == (BCF_TARGET & 0x1ffff000u) >> 4);
}

static unsigned bcf_check(volatile struct bcf_row *row, uint32_t ri, unsigned phase)
{
    volatile struct demand_visit *const v = &row->measure.visit;
    const volatile struct demand_trace *const s = &v->trace;
    if (!s->stage)
        return BAD_TRACE;
    /* Retain RRA1's common row/edge guards. Its single-LW duration
       limit does not apply to the two redirects and allocating SW. */
    unsigned flags = rra_check_visit(&row->measure, ri, phase, false) & ~BAD_PHASE;
    if (!bcf_i_tag(row->i_tag[0], !row->cold) || !bcf_i_tag(row->i_tag[1], true))
        flags |= BAD_TAG;
    if ((row->pi[0] | row->pi[1]) & 3)
        flags |= BAD_SETUP;
    if (row->measure.synced[1] && (row->measure.synced[0] & RRG_BITS))
        flags |= BCF_BAD_MASK;

    /* The launch gate names JALR in the warmed caller. The landing
       triplet starts at the target's first opcode. The early SW issues
       one instruction after its third stamp. The close is inside the
       same body, before return, SYNC, tags, logging or further MMIO. */
    const unsigned half = s->stamp[1] - s->stamp[0] - 1;
    const unsigned land_half = row->land[1] - row->land[0] - 1;
    const unsigned close_half = s->stamp[4] - s->stamp[3] - 1;
    const int issue = 2 * (int32_t)(s->stamp[0] - s->edge) + (int)half + ROS_ISSUE;
    uint32_t clocks;
    if (!accu_count_phase_cycles(s->stamp, &clocks) || clocks > 768 ||
        s->phase != phase || (2 * ((s->stamp[0] - s->origin) % 3) + half + ROS_ISSUE) % 6 != phase ||
        (unsigned)(issue - s->offset) > 5 || land_half > 1 || row->land[2] - row->land[0] != 4 ||
        row->land[0] - s->stamp[2] > 256 || s->stamp[3] - row->land[2] > 256) {
        flags |= BAD_PHASE;
    } else {
        v->clocks = clocks;
        row->entry_clocks = 2 * (row->land[0] - s->stamp[2]) + land_half - half;
        row->store_clocks = 2 * (s->stamp[3] - row->land[2]) + close_half - land_half;
        if (row->entry_clocks + 8 + row->store_clocks != clocks)
            flags |= BAD_PHASE;
    }
    return flags;
}

static bool bcf_markers(const volatile struct bcf_packet *p)
{
    unsigned seen[2] = {0};
    for (unsigned i = 0; i < p->count; ++i) {
        const volatile struct rra_row *const r = &p->rows[i].measure;
        const volatile struct demand_trace *const s = &r->visit.trace;
        if (r->arm == RRA_MARKER && ((s->confirm[0].value ^ s->pre[3].value) & BANK))
            seen[!!s->bank] |= 1u << !!((s->value ^ s->pre[3].value) & BANK);
    }
    return seen[0] == 3 && seen[1] == 3;
}

static void bcf_score(struct accu_result *result, const volatile struct bcf_packet *p)
{
    /* Independent refresh fits place the far controls hundreds of
       clocks outside service. Use the exact phase costs from those
       controls. Near the edge either stage can absorb the wait. */
    static const uint8_t entry[BCF_ARMS][3] = {{5, 5, 5}, {48, 49, 48}, {63, 62, 61}, {107, 106, 105}};
    static const uint8_t store[BCF_ARMS][3] = {{40, 39, 39}, {39, 40, 40}, {39, 39, 39}, {40, 40, 40}};
    for (unsigned i = 0; i < p->count; ++i) {
        const volatile struct bcf_row *const r = &p->rows[i];
        const volatile struct demand_trace *const s = &r->measure.visit.trace;
        const unsigned phase = s->phase % 3;
        if (r->measure.arm == RRA_MARKER) {
            if (s->offset == -480 || s->offset == BCF_LATE) {
                const unsigned clocks = 25 + (phase == 1);
                accu_timing_check(result, r->measure.visit.clocks, clocks, clocks);
            }
            continue;
        }
        const unsigned arm = 2 * (r->depart == BCF_SP_DEPART) + r->cold;
        const unsigned padding = r->measure.synced[1] ? BCF_SW_SHIFT : 0;
        const bool far = s->offset == BCF_EARLY || s->offset == BCF_LATE;
        if (!arm || far)
            accu_timing_check(result, r->entry_clocks, entry[arm][phase], entry[arm][phase]);
        if (far)
            accu_timing_check(result, r->store_clocks, store[arm][phase] + padding, store[arm][phase] + padding);
    }
}

#include "boot_fetch_recovery.inc"

static void bcf_install_target(volatile struct bcf_packet *p, unsigned image)
{
    const uint32_t *const source = image ? bcf_recovery_target : bcf_target;
    accu_install_code((void *)BCF_TARGET, source, BCF_TARGET_BYTES);
    volatile uint32_t *const target = UncachedAddr((void *)BCF_TARGET);
    if (image > 1) {
        target[BCF_SW_WORD] = 0;
        target[BCF_SW_WORD + BCF_SW_SHIFT] = source[BCF_SW_WORD];
        __asm__ volatile("sync" ::: "memory");
    }
    for (unsigned i = 0; i < BCF_TARGET_BYTES / 4; ++i) {
        uint32_t word = source[i];
        if (image > 1 && i == BCF_SW_WORD)
            word = 0;
        if (image > 1 && i == BCF_SW_WORD + BCF_SW_SHIFT)
            word = source[BCF_SW_WORD];
        if (target[i] != word)
            p->flags |= BAD_VALUE;
    }
}

static void bcf_visit(volatile struct bcf_packet *p, unsigned bank, int offset, unsigned phase,
                      unsigned arm, bool marker, unsigned image, bool *marker_image, unsigned *target_image)
{
    if (marker != *marker_image || !p->count) {
        accu_install_code(CODE, marker ? ros_ram_sampler : bcf_sampler, marker ? RCD_BYTES : BCF_BYTES);
        *marker_image = marker;
    }
    if (!marker && image != *target_image) {
        bcf_install_target(p, image);
        *target_image = image;
    }
    volatile struct bcf_row *const row = &p->rows[p->count++];
    volatile struct demand_trace *const s = &row->measure.visit.trace;
    prepare_demand(s, p->origin, marker ? RCD_HIT : RCD_LINE, bank, offset, phase, RCD_SAME_PRIME);
    s->port = marker ? RI_REFRESH : RCS_DATA;
    row->measure.arm = marker ? RRA_MARKER : RRA_STORE;
    row->measure.period = RRA_PERIOD;
    row->depart = marker ? 0 : (arm & 2 ? BCF_SP_DEPART : BCF_RAM_DEPART);
    row->cold = !marker && (arm & 1);
    row->measure.synced[1] = image;
    volatile uint32_t *const ram = UncachedAddr((void *)RCS_DATA);
    data_cache_hit_writeback_invalidate((void *)RCS_DATA, 16);
    ram[0] = rra_word(0);
    row->pi[0] = refresh_read(0xa4600010u);
    ((void (*)(volatile struct demand_trace *, void *))CODE)(s, CODE);
    row->pi[1] = refresh_read(0xa4600010u);
    unsigned flags = marker ? rra_check(&row->measure, p->ri, phase) : bcf_check(row, p->ri, phase);
    row->measure.before = ram[0];
    if (!marker && s->stage) {
        if (*(volatile const uint32_t *)RCS_DATA != RCD_PRIME_WORD)
            flags |= BAD_VALUE;
        data_cache_hit_writeback_invalidate((void *)RCS_DATA, 16);
    }
    row->measure.after = ram[0];
    if (row->measure.before != rra_word(0) || row->measure.after != (marker ? rra_word(0) : RCD_PRIME_WORD))
        flags |= BAD_VALUE;
    for (int i = -4; i < 8; ++i)
        if (i && ram[i] != rra_word(i))
            flags |= BAD_VALUE;
    row->measure.visit.errors = flags;
    p->flags |= flags;
}

static void bcf_cell(volatile struct bcf_packet *p, unsigned cell, bool *marker_image, unsigned *target_image)
{
    const unsigned group = p->expected / 2;
    const unsigned bank = cell / group;
    const unsigned slot = cell % group;
    const unsigned marks = slot * BCF_MARKS / group;
    const unsigned memory = slot - marks;
    if ((slot + 1) * BCF_MARKS / group != marks) {
        const unsigned step = marks / 3;
        const int age = step == 0 ? -480 : step == 1 ? BCF_LATE : (int)(13 * (step - 2) % 47) - 34;
        bcf_visit(p, bank, age, marks % 3 + 3 * (step & 1), 0, true, 0, marker_image, target_image);
    } else if (memory < BCF_LEGACY_ROWS) {
        const unsigned plan = memory / BCF_ARMS;
        const unsigned near = plan < BCF_QUIET ? 0 : plan - BCF_QUIET;
        const unsigned phase = plan < BCF_QUIET ? plan % 6 : near % 3 + 3 * ((near / 3 + bank) & 1);
        const int age = plan < 6 ? BCF_EARLY : plan < BCF_QUIET ? BCF_LATE : bcf_offsets[near / 3];
        bcf_visit(p, bank, age, phase, memory % BCF_ARMS, false, 0, marker_image, target_image);
    } else {
        const unsigned visit = memory - BCF_LEGACY_ROWS;
        const unsigned plan = visit / BCF_ARMS;
        const unsigned near = plan < 6 ? 0 : plan - 6;
        const unsigned phase = plan < 6 ? plan : near % 3 + 3 * ((near / 3 + bank) & 1);
        const int age = plan < 6 ? BCF_EARLY : BCF_RECOVERY_EARLIEST + 3 * (int)(near / 3);
        /* Both stores use the same four warm instruction slots, Count
           taps and RAM departure. Exchange the SW with one NOP. */
        bcf_visit(p, bank, age, phase, (visit / 2) % 2, false, 1 + visit % 2, marker_image, target_image);
    }
}

static void bcf_run(struct accu_result *result, unsigned profile)
{
    struct accu_scope_selection selection;
    if (!accu_scope_read_selection(&selection) || selection.version != ACCU_SCOPE_CONFIG_VERSION ||
        selection.id != ID || selection.parameter != profile || sys_reset_type() != RESET_COLD) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    accu_probe_clear_buffers(BCF_PACKET, sizeof *BCF_PACKET);
    volatile struct bcf_packet *const p = UncachedAddr(BCF_PACKET);
    /* The recovery sweep scrubs eight physical banks and is qualified
       on an Expansion Pak. Keep the original scope in 4 MiB. */
    const bool recovery = is_memory_expanded();
    p->magic = BCF_MAGIC;
    p->version = recovery ? 2 : 1;
    p->profile = profile;
    const unsigned visits = recovery ? BCF_ROWS : 2 * BCF_BANK_ROWS;
    p->expected = visits;
    p->elapsed = TICKS_READ();
    p->code = (uintptr_t)CODE;
    p->target = BCF_TARGET;
    p->ram_depart = BCF_RAM_DEPART;
    p->sp_depart = BCF_SP_DEPART;
    p->ri = refresh_read(RI_REFRESH);
    p->pi[0] = refresh_read(0xa4600010u);
    const volatile uint32_t *const boot = UncachedAddr(accu_boot_entry_words);
    p->boot[0] = boot[ACCU_BOOT_ENTRY_WORDS];
    p->boot[1] = boot[bcf_boot_vi_h_sync];
    p->boot[2] = boot[bcf_boot_vi_v_sync];
    p->boot[3] = boot[bcf_boot_vi_leap];
    p->boot[4] = boot[bcf_boot_count_begin];
    p->boot[5] = boot[bcf_boot_pi_status];
    rra_video_snapshot(p->saved);
    accu_after_cleanup(bcf_capture);
    if (p->boot[0] != ACCU_BOOT_ENTRY_STAMP || p->boot[1] != RRA_BOOT_HORIZONTAL ||
        p->boot[2] != RRA_BOOT_VERTICAL || p->saved[RRA_CONTROL] != RRA_BOOT_CONTROL ||
        p->saved[RRA_H_SYNC] != p->boot[1] || p->saved[RRA_V_SYNC] != p->boot[2] ||
        p->saved[RRA_LEAP] != p->boot[3] || p->saved[RRA_CURRENT] || !(p->ri & ENABLE) || (p->pi[0] & 3)) {
        p->flags = BCF_BAD_BOOT;
    } else if (accu_probe_claim_rdp_sp_video(result)) {
        C0_WRITE_STATUS(C0_STATUS() & ~1u);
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
        } else {
            p->origin = origin;
            volatile uint32_t *const ram = UncachedAddr((void *)RCS_DATA);
            data_cache_hit_writeback_invalidate((void *)(RCS_DATA - 16), 48);
            for (int i = -4; i < 8; ++i)
                ram[i] = rra_word(i);
            refresh_write(RCD_SAME_PRIME, RCD_PRIME_WORD);
            accu_install_code((void *)BCF_RAM_DEPART, bcf_depart, BCF_DEPART_BYTES);
            volatile uint32_t *const sp = (void *)BCF_SP_DEPART;
            for (unsigned i = 0; i < BCF_DEPART_BYTES / 4; ++i)
                sp[i] = bcf_depart[i];
            __asm__ volatile("sync" ::: "memory");
            bool marker_image = false;
            unsigned target_image = UINT32_MAX;
            for (unsigned i = 0; i < visits; ++i)
                bcf_cell(p, profile == BCF_REVERSE ? visits - 1 - i : i, &marker_image, &target_image);
            const volatile uint32_t *const ram_depart = UncachedAddr((void *)BCF_RAM_DEPART);
            for (unsigned i = 0; i < BCF_DEPART_BYTES / 4; ++i)
                if (ram_depart[i] != bcf_depart[i] || sp[i] != bcf_depart[i])
                    p->flags |= BAD_VALUE;
        }
    } else {
        p->flags = BAD_SETUP;
    }
    if (!p->flags && !bcf_markers(p))
        p->flags = BCF_BAD_MARKERS;
    if (!p->flags && recovery)
        bcf_score_recovery(p);
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        bcf_score(result, p);
}
