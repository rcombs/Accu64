#include "boot_fetch_sp_return_layout.h"

/* The three long arms differ only in target residency or the launch
   instruction. The short pair holds the launch and target pages fixed. */
enum {
    BSR_FORWARD = 30, BSR_REVERSE = 31, BSR_MAGIC = 0x42535231, /* BSR1 */
};
static const unsigned bsr_sizes[] = {320, 320, 0, 176, 176};
static const bool bsr_cold[] = {false, true, true, false, true};

/* Sled lengths around the long/short departure, the short return to
   idle cost, the second long edge and the long return to idle cost. */
static const uint8_t bsr_slots[] = {
    15, 16, 17, 18, 19, 20, 21, 22, 23,
    39, 40, 41, 42, 43, 44, 45, 46, 47,
    48, 49, 50, 51, 52, 53, 69, 70, 71, 72, 73, 74,
};
enum {
    BSR_LONG_BYTES = 320, BSR_LAUNCH_PHASE = 2,
    BSR_LOCAL = 0x200, BSR_VISITS = ARRAY_COUNT(bsr_slots) * ARRAY_COUNT(bsr_sizes),
    BSR_BAD_DEVICE = 32, BSR_BAD_DMA = 64, BSR_BAD_JOINT = 128,
};

struct bsr_row {
    uint32_t slots, cold, bytes, phase, arm, flags;
    uint32_t edge[2], ri_before, ri_after, tag_before, tag_after;
    uint32_t launch[3], jump[3], land[3];
    struct read first_busy, cursor;
    uint32_t last_busy[2], idle[2], end_count, prime[2], entry, end_cursor;
    uint32_t adjacent_before, adjacent_after, start_cursor, start_mem, entry_age;
};
struct bsr_packet {
    uint32_t magic, version, profile, count, flags, origin, target, destination;
    uint32_t ri, code, settled, saved[RRA_VIDEO], quiet[RRA_VIDEO], restored[RRA_VIDEO];
    uint32_t dpc_before, dpc_after;
    struct bsr_row rows[BSR_VISITS];
};

#define BSR_PACKET ((struct bsr_packet *)ACCU_SCRATCH(probe_packet))
extern const uint32_t bsr_sampler[], bsr_sampler_end[], bsr_launch_store[];
extern const uint32_t bsr_target[], bsr_target_end[];

_Static_assert(sizeof(struct bsr_row) == BSR_STRIDE &&
               offsetof(struct bsr_row, edge) == BSR_EDGE && offsetof(struct bsr_row, launch) == BSR_LAUNCH &&
               offsetof(struct bsr_row, first_busy) == BSR_FIRST_BUSY &&
               offsetof(struct bsr_row, prime) == BSR_PRIME && offsetof(struct bsr_row, entry) == BSR_ENTRY &&
               offsetof(struct bsr_row, adjacent_before) == BSR_NEIGHBOR_BEFORE &&
               offsetof(struct bsr_row, adjacent_after) == BSR_NEIGHBOR_AFTER &&
               sizeof(struct bsr_packet) <= ACCU_probe_packet_BYTES,
               "BSR1 packet and straight-line sweep");
_Static_assert((ACCU_grant_release_code_OFFSET & 0x3fff) + ACCU_grant_release_code_BYTES <= (BSR_TARGET & 0x3fff) &&
               (BSR_TARGET & 31) == 0 && (BSR_DEST & 127) == 0 &&
               ((BSR_TARGET ^ BSR_DEST) & 0x7ff800) == 0x100000 &&
               (BSR_TARGET & 0x7fffff) >= ACCU_EXPANSION_FIXTURE_BASE &&
               (BSR_DEST & 0x7fffff) + BSR_LONG_BYTES + 4 <= ACCU_EXPANSION_FIXTURE_END,
               "BSR1 nonconflicting I-cache and two banks in one Expansion Pak device");

static uint32_t bsr_payload(int word)
{
    return 0xa34c205bu + (uint32_t)word * 0x50971803u;
}

static bool bsr_tag(uint32_t tag, bool valid)
{
    return (tag & 0xc0) == (valid ? 0x80u : 0u) &&
           (!valid || (tag & 0x0fffff00u) == (BSR_TARGET & 0x1ffff000u) >> 4);
}

static unsigned bsr_half(const volatile uint32_t stamp[3])
{
    return stamp[1] - stamp[0] - 1;
}

static unsigned bsr_clocks(const volatile uint32_t from[3], const volatile uint32_t to[3])
{
    return 2 * (to[0] - from[0]) + bsr_half(to) - bsr_half(from);
}

static void bsr_capture(struct accu_result *result)
{
    volatile struct bsr_packet *const p = UncachedAddr(BSR_PACKET);
    rra_video_snapshot(p->restored);
    for (unsigned i = 0; i < RRA_VIDEO; ++i)
        if (i != RRA_CURRENT && p->restored[i] != p->saved[i])
            p->flags |= BSR_BAD_DEVICE;
    if (accu_refresh_devices_busy() || !ri_metadata(refresh_read(RI_REFRESH), p->ri))
        p->flags |= BSR_BAD_DEVICE;
    if (p->flags && result->kind != ACCU_FAULT)
        accu_exact(result, p->flags, 0);
    accu_probe_capture(ID, (const void *)p, offsetof(struct bsr_packet, rows) + p->count * sizeof(struct bsr_row));
}

/* Calibrated against both orders on the original console. The absolute
   landing clocks are measured from the WR_LEN instruction's issue slot.
   Quiet cold latency takes 46, 47, 46 clocks over the three jump phases. */
static unsigned bsr_landing_age(const volatile struct bsr_row *r)
{
    const unsigned slot = r->slots;
    if (!r->cold)
        return slot + 14;
    const unsigned quiet = slot + 57 + (slot % 3 == 1);
    if (!r->bytes)
        return quiet;
    if (slot <= 17)
        return 87;
    if (r->bytes == 176)
        return slot < 42 ? 99 : quiet;
    if (slot < 45)
        return 114;
    return slot < 72 ? 129 : quiet;
}

static bool bsr_completion(const volatile struct bsr_row *r)
{
    const volatile struct read *const first = &r->first_busy;
    const bool busy = r->bytes && (r->cold ? r->bytes == 320 && r->slots <= 17
                                          : r->slots <= (r->bytes == 320 ? 50 : 20));
    if (first->value != busy || first->lo - r->land[2] - 1 > 1 || first->hi - first->lo - 12 > 1)
        return false;
    if (!busy)
        return !r->last_busy[0] && !r->last_busy[1] && r->idle[0] == first->lo && r->idle[1] == first->hi;

    /* The earliest warm long cells observe one further busy response.
       The two adjacent Count values cover the CPU half of the poll. */
    if (!r->cold && r->bytes == 320 && r->slots <= 16)
        return r->last_busy[0] - first->lo - 17 <= 1 && r->last_busy[1] - first->hi == 17 &&
               r->idle[0] - r->last_busy[1] == 3 && r->idle[1] - r->last_busy[1] == 16;
    return r->last_busy[0] == first->lo && r->last_busy[1] == first->hi &&
           r->idle[0] - first->hi - 4 <= 1 && r->idle[1] - first->hi - 17 <= 1;
}

static unsigned bsr_check(volatile struct bsr_row *r, uint32_t origin, uint32_t ri)
{
    if (!r->end_count || !r->idle[1])
        return BAD_TRACE;
    unsigned flags = 0;
    if (!bsr_tag(r->tag_before, !r->cold) || !bsr_tag(r->tag_after, true) ||
        !bsr_tag(r->adjacent_before, true) || r->adjacent_before != r->adjacent_after)
        flags |= BAD_TAG;
    if (r->prime[0] != ~bsr_payload(0) || r->prime[1] != bsr_target[0])
        flags |= BAD_VALUE;
    if (r->edge[1] - r->edge[0] > 96 ||
        !(r->ri_before & BANK) || r->ri_before != r->ri_after || !ri_metadata(r->ri_before, ri) ||
        r->launch[0] - r->edge[1] - BSR_BANK_LEAD > 64 || r->end_count - r->edge[0] > 1200)
        flags |= BAD_PHASE;
    if (bsr_half(r->launch) > 1 || bsr_half(r->jump) > 1 || bsr_half(r->land) > 1 ||
        r->launch[2] - r->launch[0] != 4 || r->jump[2] - r->jump[0] != 4 || r->land[2] - r->land[0] != 4 ||
        (2 * ((r->launch[0] - origin) % 3) + bsr_half(r->launch)) != r->phase ||
        bsr_clocks(r->launch, r->jump) != BSR_LAUNCH_SW + 3 + r->slots ||
        r->land[0] - r->jump[2] > 192)
        flags |= BAD_PHASE;
    r->entry = bsr_clocks(r->jump, r->land) - BSR_JUMP_ISSUE;
    r->entry_age = bsr_clocks(r->launch, r->land) - BSR_LAUNCH_SW;
    const unsigned dest = PhysicalAddr((void *)BSR_DEST);
    const unsigned cursor_base = r->bytes ? dest : r->start_cursor;
    if (r->cursor.lo - r->idle[1] > 8 ||
        r->cursor.hi - r->cursor.lo > 24 || r->end_count - r->cursor.hi > 4 ||
        r->cursor.value != cursor_base + r->bytes || r->end_cursor != r->cursor.value)
        flags |= BSR_BAD_DMA;
    if (r->entry_age != bsr_landing_age(r) || !bsr_completion(r))
        flags |= BSR_BAD_JOINT;
    return flags;
}

static void bsr_visit(volatile struct bsr_packet *p, unsigned slot, unsigned arm, bool *previous_dma)
{
    volatile uint32_t *const sp = (void *)0xa4040000u;
    volatile uint32_t *const local = (void *)(0xa4000000u + BSR_LOCAL);
    volatile uint32_t *const ram = UncachedAddr((void *)BSR_DEST);
    volatile struct bsr_row *const r = &p->rows[p->count++];
    r->slots = slot;
    r->bytes = bsr_sizes[arm];
    r->cold = bsr_cold[arm];
    r->phase = BSR_LAUNCH_PHASE;
    r->arm = arm;
    const size_t code_bytes = (bsr_sampler_end - bsr_sampler) * sizeof(uint32_t);
    const bool dma = r->bytes != 0;
    if (p->count == 1 || dma != *previous_dma) {
        accu_install_code(CODE, bsr_sampler, code_bytes);
        if (!dma) {
            volatile uint32_t *const code = UncachedAddr(CODE);
            code[bsr_launch_store - bsr_sampler] = 0;
        }
        *previous_dma = dma;
    }
    for (int i = -1; i <= BSR_LONG_BYTES / 4; ++i) {
        local[i] = bsr_payload(i);
        ram[i] = ~bsr_payload(i);
    }
    sp[0] = BSR_LOCAL;
    sp[1] = PhysicalAddr((void *)BSR_DEST);
    __asm__ volatile("sync" ::: "memory");
    r->start_mem = sp[0];
    r->start_cursor = sp[1];
    ((void (*)(volatile struct bsr_row *, void *, uint32_t))CODE)(r, CODE, p->origin);
    r->end_cursor = sp[1];
    r->flags = bsr_check(r, p->origin, p->ri);
    if (sp[5] || sp[6] || sp[0] != (dma ? BSR_LOCAL + r->bytes : r->start_mem)) {
        r->flags |= BSR_BAD_DMA;
    } else {
        for (int i = -1; i <= BSR_LONG_BYTES / 4; ++i) {
            const uint32_t word = bsr_payload(i);
            const bool written = i >= 0 && (unsigned)i < r->bytes / 4;
            if (local[i] != word || ram[i] != (written ? word : ~word))
                r->flags |= BAD_VALUE;
        }
    }
    p->flags |= r->flags;
}

static void bsr_run(struct accu_result *result, unsigned profile)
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
    accu_probe_clear_buffers(BSR_PACKET, sizeof *BSR_PACKET);
    volatile struct bsr_packet *const p = UncachedAddr(BSR_PACKET);
    p->magic = BSR_MAGIC;
    p->version = 1;
    p->profile = profile;
    p->target = BSR_TARGET;
    p->destination = BSR_DEST;
    p->code = (uintptr_t)CODE;
    p->ri = refresh_read(RI_REFRESH);
    rra_video_snapshot(p->saved);
    accu_after_cleanup(bsr_capture);
    uint32_t origin;
    if (!(p->ri & ENABLE) || !accu_probe_claim_rdp_sp_video(result) ||
        !accu_probe_quiet_ntsc_video() || !accu_rdp_entry_phase(&origin) || accu_refresh_devices_busy() ||
        (bsr_sampler_end - bsr_sampler) * sizeof(uint32_t) > ACCU_grant_release_code_BYTES ||
        (bsr_target_end - bsr_target) * sizeof(uint32_t) != BCF_TARGET_BYTES) {
        p->flags |= BAD_SETUP;
    } else {
        C0_WRITE_STATUS(C0_STATUS() & ~1u);
        accu_vi_stop_scanout();
        p->origin = origin;
        rra_video_snapshot(p->quiet);
        if (p->quiet[RRA_CONTROL] || p->quiet[RRA_H_START] || p->quiet[RRA_V_START] != 0x03ff0000)
            p->flags |= BAD_SETUP;
        else {
            data_cache_hit_writeback_invalidate((void *)(BSR_DEST - 16), BSR_LONG_BYTES + 32);
            accu_install_code((void *)BSR_TARGET, bsr_target, BCF_TARGET_BYTES);
            p->dpc_before = refresh_read(0xa4100008u);
            bool previous_dma = false;
            for (unsigned i = 0; i < BSR_VISITS; ++i) {
                const unsigned cell = profile == BSR_REVERSE ? BSR_VISITS - 1 - i : i;
                bsr_visit(p, bsr_slots[cell / ARRAY_COUNT(bsr_sizes)], cell % ARRAY_COUNT(bsr_sizes), &previous_dma);
                if (!p->rows[i].idle[1] || accu_refresh_devices_busy())
                    break;
            }
            p->dpc_after = refresh_read(0xa4100008u);
            p->settled = !accu_refresh_devices_busy();
            if (p->count != BSR_VISITS || !p->settled || p->dpc_before != p->dpc_after)
                p->flags |= BSR_BAD_DEVICE;
        }
    }
    accu_exact(result, p->flags, 0);
}
