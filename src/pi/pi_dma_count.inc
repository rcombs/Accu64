#include "pi_dma_count_layout.h"
#include "cpu/count_phase.h"

enum { PCD_ID = 4073, PCD_MAGIC = 0x50434431, /* PCD1 */
       PCD_LANES = 4, PCD_ORDERS = 2, PCD_TIMER_MARGIN = 120000,
       PCD_CLOCK_MASK = 0xffffff, PCD_IP2 = 0x0400, PCD_TIMER = 0x8000 };
enum { PCD_CURSOR, PCD_LAST, PCD_BUSY, PCD_MI };
enum { PCD_SETUP = 1, PCD_CLOCK = 2, PCD_EPOCH = 4, PCD_TAP = 8,
       PCD_IRQ = 16, PCD_DATA = 32, PCD_RESTORE = 64, PCD_PAIR = 128 };

struct pcd_cut { uint16_t turns, age; uint8_t observer, value; };
static const struct pcd_cut pcd_cuts[] = {
    {557, 1564, PCD_CURSOR, 128}, {568, 1586, PCD_CURSOR, 130},
    {570, 1590, PCD_LAST, 0}, {650, 1750, PCD_LAST, 1},
    {570, 1590, PCD_BUSY, PI_DMA_ACTIVE}, {650, 1750, PCD_BUSY, PI_IRQ},
    {570, 1590, PCD_MI, 0}, {650, 1750, PCD_MI, MI_PI},
    {0, 1762, PCD_MI, MI_PI}, /* Finished DMA, then the same Count write. */
    {8, 466, PCD_CURSOR, 34}, {590, 1630, PCD_CURSOR, 134},
    {600, 1650, PCD_CURSOR, 136}, {600, 1650, PCD_LAST, 0},
    {9, 468, PCD_CURSOR, 36}, /* Later NOP control for the first-buffer edge. */
};
enum { PCD_COMPACT_CUTS = 9, PCD_CUTS = sizeof pcd_cuts / sizeof *pcd_cuts,
       PCD_ROWS = PCD_CUTS * PCD_ORDERS * PCD_LANES };
static const int32_t pcd_seeds[PCD_LANES] = {0, -96, 97, 98};

struct pcd_live {
    uint32_t origin, phase, delta, turns, target, completed, primer;
    uint32_t bank_lo, bank_hi, bank, start_clock, start_count, offer[3], launch_clock;
    uint32_t change_clock, change_after_clock, before_count, seed, after_count;
    uint32_t cut_clock, open[3], close[3], value, cut_after_clock;
    uint32_t irq_clock, irq_cause, irq_polls, final_clock, final_count, done;
};
struct pcd_row {
    uint32_t order, cell, flags, before, mi_before, compare[2], cause[2];
    uint32_t status, mi, cart, dram, ack_status, ack_mi, guards, ri_after, beam;
    struct pcd_live clock;
    uint32_t words[WORDS];
};
struct pcd_packet {
    uint32_t magic, version, profile, expected, count, flags, stride, calibrated;
    uint32_t asset, cart, dest, code, offer_pc, write_pc, read_pc, ri_initial, ri_restored;
    struct accu_cart_identity identity;
    struct state saved, restored;
    struct pcd_row rows[PCD_ROWS];
};

#define PCD_LIVE (*(struct pcd_live *)ACCU_SCRATCH(paced_wrap_work))
#define PCD_PACKET (*(struct pcd_packet *)ACCU_SCRATCH(probe_packet))
extern const uint32_t pcd_image[], pcd_end[], pcd_offer[], pcd_write[], pcd_read[];

_Static_assert(sizeof PCD_LIVE == PCD_BYTES && sizeof PCD_LIVE <= ACCU_paced_wrap_work_BYTES &&
               offsetof(struct pcd_live, offer) == PCD_OFFER && offsetof(struct pcd_live, open) == PCD_OPEN &&
               offsetof(struct pcd_live, change_clock) == PCD_CHANGE_CLOCK &&
               offsetof(struct pcd_live, done) == PCD_DONE && sizeof(struct pcd_row) == 352 &&
               offsetof(struct pcd_packet, rows) == 176 && sizeof PCD_PACKET <= ACCU_probe_packet_BYTES,
               "PCD1 worker ledger and packet layout");

static uint32_t pcd_ticks(uint32_t later, uint32_t earlier)
{
    return (later - earlier) & PCD_CLOCK_MASK;
}

static bool pcd_idle(void)
{
    for (unsigned i = 0; i < 8192; ++i)
        if (!(pi[REG_STATUS] & (PI_DMA_ACTIVE | IO_BUSY)))
            return true;
    return false;
}

static bool pcd_timer_gap(void)
{
    const uint32_t compare = C0_COMPARE(), now = C0_COUNT();
    if (compare - now >= PCD_TIMER_MARGIN && now - compare >= 1024)
        return true;
    /* Let a nearby Compare match happen naturally before preparation. */
    for (unsigned i = 0; i < PCD_TIMER_MARGIN; ++i)
        if ((int32_t)(C0_COUNT() - (compare + 1024)) >= 0)
            return true;
    return false;
}

static void pcd_restore(void)
{
    struct pcd_packet *const p = &PCD_PACKET;
    const struct state *const saved = &p->saved;
    if (pcd_idle()) {
        if ((pi[REG_STATUS] & (PI_ERROR | PI_IRQ)) || (mi[2] & MI_PI))
            acknowledge(pi[REG_STATUS]);
        for (unsigned i = 0; i < 4; ++i)
            pi[REG_LAT + i] = saved->domain[i];
        pi[REG_DRAM] = saved->dram;
        pi[REG_CART] = saved->cart;
    } else {
        p->flags |= PCD_RESTORE;
    }
    unsigned mask = 0;
    for (unsigned i = 0; i < 6; ++i)
        mask |= (saved->mask & (1u << i) ? 2u : 1u) << (2 * i);
    mi[3] = mask;
    accu_probe_restore_video();
    dma_barrier();
    p->restored = state();
    p->ri_restored = ri[0];
    if (memcmp(saved, &p->restored, sizeof *saved) || ((p->ri_initial ^ p->ri_restored) & ~RI_BANK) || (mi[2] & MI_PI))
        p->flags |= PCD_RESTORE;
}

static unsigned pcd_check(const struct pcd_packet *p, const struct pcd_row *r)
{
    const struct pcd_live *const c = &r->clock;
    const struct pcd_cut q = pcd_cuts[r->cell];
    const uint32_t stamps[] = {c->open[0], c->open[1], c->open[2], c->close[0], c->close[1], c->close[2]};
    uint32_t cycles;
    const uint32_t phase = 2 * ((c->offer[2] - c->origin) % 3) + half(c->offer);
    const uint32_t change = pcd_ticks(c->change_clock, c->launch_clock);
    const uint32_t cut = pcd_ticks(c->cut_clock, c->launch_clock);
    const uint32_t irq = pcd_ticks(c->irq_clock, c->launch_clock);
    const uint32_t span = c->final_count - c->start_count;
    const uint32_t physical = 3 * pcd_ticks(c->final_clock, c->start_clock) / 4;
    unsigned flags = 0;
    if (!c->done || !triplet(c->offer) || phase != c->phase ||
        !accu_count_phase_cycles(stamps, &cycles) || cycles > 256 ||
        c->bank_hi - c->bank_lo > 96 || (c->bank & (RI_BANK | RI_ENABLE)) != (RI_BANK | RI_ENABLE) ||
        ((c->bank ^ r->ri_after) & ~RI_BANK) || c->offer[2] - c->bank_hi < PBC_LEAD ||
        c->offer[2] - c->bank_hi > PBC_LEAD + 128 || r->beam ||
        (c->completed ? change < irq : change < 300 || change > 600) ||
        cut <= change || cut > 3000 || pcd_ticks(c->cut_after_clock, c->cut_clock) > 192)
        flags |= PCD_CLOCK;
    const uint32_t from_seed = c->after_count - c->seed;
    if (c->seed != c->before_count + c->delta || (c->delta ? from_seed != 1 : from_seed < 4 || from_seed > 5) ||
        !pcd_ticks(c->change_after_clock, c->change_clock) || pcd_ticks(c->change_after_clock, c->change_clock) > 96 ||
        span + 40 < physical || span > physical + 40 || r->compare[0] != r->compare[1] ||
        ((r->cause[0] ^ r->cause[1]) & PCD_TIMER))
        flags |= PCD_EPOCH;

    const uint32_t last = pattern(p->cart + PBC_BYTES - 4, p->asset);
    if ((q.observer == PCD_CURSOR && (c->value - p->cart > PBC_BYTES || (c->value & 1))) ||
        (q.observer == PCD_LAST && c->value != OLD && c->value != last) ||
        (q.observer == PCD_BUSY && (c->value & ~(PI_DMA_ACTIVE | PI_IRQ))) ||
        (c->completed && !(c->value & MI_PI)))
        flags |= PCD_TAP;
    if ((r->before & 15) || (r->mi_before & MI_PI) || c->irq_cause != PCD_IP2 ||
        !c->irq_polls || (r->status & 15) != PI_IRQ || !(r->mi & MI_PI) ||
        r->cart != p->cart + PBC_BYTES || r->dram != p->dest + PBC_BYTES ||
        (r->ack_status & 15) || (r->ack_mi & MI_PI))
        flags |= PCD_IRQ;
    if (r->guards)
        flags |= PCD_DATA;
    for (unsigned i = 0; i < WORDS; ++i)
        if (r->words[i] != pattern(p->cart + 4 * i, p->asset))
            flags |= PCD_DATA;
    return flags;
}

static uint32_t pcd_value(const struct pcd_row *r)
{
    return pcd_cuts[r->cell].observer == PCD_MI ? r->clock.value & MI_PI : r->clock.value;
}

static unsigned pcd_calibrated_tap(const struct pcd_packet *p, const struct pcd_row *r)
{
    const struct pcd_live *const c = &r->clock;
    const struct pcd_cut q = pcd_cuts[r->cell];
    const uint32_t age = pcd_ticks(c->cut_clock, c->launch_clock);
    const uint32_t after = pcd_ticks(c->cut_after_clock, c->cut_clock);
    const uint32_t change = pcd_ticks(c->change_clock, c->launch_clock);
    const uint32_t irq = pcd_ticks(c->irq_clock, c->launch_clock);
    static const uint8_t brackets[] = {42, 49, 42, 35};
    /* MTC0 adds one DPC tick to the active path. Keep its physical
       offset while grading three distinct software Count residues. */
    if (age != q.age + (!c->completed && c->delta) || after != brackets[q.observer] ||
        change != (c->completed ? 1718u : 407u) || irq < 1690 || irq > 1840)
        return PCD_CLOCK;

    uint32_t expected = q.value;
    if (q.observer == PCD_CURSOR) {
        /* The narrow first-buffer cut crosses one halfword when
           the interlock shifts the physical DPC cut from 466 to 467. */
        expected += p->cart + (q.age == 466 && age == 467 ? 2u : 0u);
    } else if (q.observer == PCD_LAST) {
        expected = q.value ? pattern(p->cart + PBC_BYTES - 4, p->asset) : OLD;
    }
    return pcd_value(r) == expected ? 0 : PCD_TAP;
}

static void pcd_score(struct pcd_packet *p)
{
    if (p->count != p->expected) {
        p->flags |= PCD_SETUP;
        return;
    }
    for (unsigned i = 0; i < p->count; i += PCD_LANES) {
        struct pcd_row *const first = &p->rows[i];
        const struct pcd_row *reference = NULL;
        for (unsigned j = 0; j < PCD_LANES; ++j) {
            struct pcd_row *const r = first + j;
            if (p->calibrated)
                r->flags |= pcd_calibrated_tap(p, r);
            if (r->clock.delta) {
                if (!reference)
                    reference = r;
                else {
                    const struct pcd_live *const a = &reference->clock, *const b = &r->clock;
                    const bool same_aperture = pcd_ticks(a->cut_clock, a->launch_clock) ==
                                               pcd_ticks(b->cut_clock, b->launch_clock) &&
                                               pcd_ticks(a->cut_after_clock, a->cut_clock) ==
                                               pcd_ticks(b->cut_after_clock, b->cut_clock);
                    if ((p->calibrated && !same_aperture) ||
                        (same_aperture && pcd_value(reference) != pcd_value(r)))
                        r->flags |= PCD_PAIR;
                }
            }
            p->flags |= r->flags;
        }
    }
}

static void pcd_capture(struct accu_result *result)
{
    struct pcd_packet *const p = &PCD_PACKET;
    if (result->kind != ACCU_FAULT) {
        if (!p->flags)
            pcd_score(p);
        accu_exact(result, p->flags, 0);
    }
    accu_probe_capture(PCD_ID, p, offsetof(struct pcd_packet, rows) + p->count * sizeof *p->rows);
}

static bool pcd_visit(struct pcd_packet *p, struct pcd_row *r, unsigned cell, unsigned lane)
{
    static const uintptr_t targets[] = {0xa4600004u, 0xa0000000u | (DEST + PBC_BYTES - 4),
                                        0xa4600010u, 0xa4300008u};
    const struct pcd_cut q = pcd_cuts[cell];
    uint32_t origin;
    if (!pcd_timer_gap() || !accu_rdp_entry_phase(&origin))
        return false;
    volatile uint32_t *const buffer = uncached(DEST - 16);
    volatile uint32_t *const dest = buffer + 4;
    for (unsigned i = 0; i < WORDS + 8; ++i)
        buffer[i] = i < 4 || i >= WORDS + 4 ? GUARD : OLD;
    pi[REG_DRAM] = p->dest;
    pi[REG_CART] = p->cart;
    dma_barrier();
    const uint32_t nop = 0;
    accu_install_code((void *)(uintptr_t)p->write_pc, lane ? pcd_write : &nop, 4);
    PCD_LIVE = (struct pcd_live){.origin = origin, .phase = r->order * 3, .delta = pcd_seeds[lane],
                                 .turns = q.turns, .target = targets[q.observer], .completed = !q.turns,
                                 .primer = (uintptr_t)dest - 4};
    r->before = pi[REG_STATUS];
    r->mi_before = mi[2];
    r->compare[0] = C0_COMPARE();
    r->cause[0] = C0_CAUSE();
    ((void (*)(struct pcd_live *))CODE)(&PCD_LIVE);
    r->clock = PCD_LIVE;
    r->compare[1] = C0_COMPARE();
    r->cause[1] = C0_CAUSE();
    if (!pcd_idle()) {
        r->flags |= PCD_IRQ;
        return false;
    }
    r->status = pi[REG_STATUS];
    r->mi = mi[2];
    r->cart = pi[REG_CART];
    r->dram = pi[REG_DRAM];
    r->ri_after = ri[0];
    r->beam = vi[4];
    acknowledge(r->status);
    r->ack_status = pi[REG_STATUS];
    r->ack_mi = mi[2];
    for (int i = 0; i < WORDS; ++i)
        r->words[i] = dest[i];
    for (unsigned i = 0; i < 4; ++i)
        r->guards += (buffer[i] != GUARD) + (dest[i + WORDS] != GUARD);
    r->flags = pcd_check(p, r);
    return true;
}

static void pi_dma_count(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!pcd_idle() || (pi[REG_STATUS] & (PI_ERROR | PI_IRQ)) || (mi[2] & MI_PI)) {
        accu_skip(result, ACCU_SKIP_BOOT_DEVICE_STATE);
        return;
    }
    struct pcd_packet *const p = &PCD_PACKET;
    memset(p, 0, offsetof(struct pcd_packet, rows));
    p->magic = PCD_MAGIC;
    p->version = 1;
    p->profile = accu_test_argument();
    p->stride = sizeof(struct pcd_row);
    p->code = (uintptr_t)CODE;
    p->offer_pc = p->code + 4 * (pcd_offer - pcd_image);
    p->write_pc = p->code + 4 * (pcd_write - pcd_image);
    p->read_pc = p->code + 4 * (pcd_read - pcd_image);
    p->dest = DEST;
    p->ri_initial = ri[0];
    p->identity = *accu_boot_cart_identity();
    p->calibrated = p->identity.signature == 0x53437632 && p->identity.firmware_version == 0x00020014 &&
                    p->identity.firmware_revision == 2;
    p->saved = state();
    accu_probe_save_video();
    accu_on_cleanup(pcd_restore);
    accu_after_cleanup(pcd_capture);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (accu_refresh_devices_busy() || !(p->ri_initial & RI_ENABLE) || !accu_probe_quiet_ntsc_video() || vi[0] ||
        (pcd_end - pcd_image) * 4 > ACCU_paced_wrap_code_BYTES ||
        dfs_init(DFS_DEFAULT_LOCATION) != DFS_ESUCCESS || dfs_rom_size("/payload.bin") != ASSET_BYTES || !pcd_idle()) {
        p->flags |= PCD_SETUP;
        return;
    }
    p->asset = dfs_rom_addr("/payload.bin") & 0x1fffffffu;
    if (p->asset < 0x10000000u || (p->asset & 1)) {
        p->flags |= PCD_SETUP;
        return;
    }
    p->cart = ((p->asset + PAGE - 1) & ~(PAGE - 1)) + PAGE / 2;
    mi[3] = 0x655;
    for (unsigned i = 0; i < 4; ++i)
        pi[REG_LAT + i] = domain[i];
    dma_barrier();
    if (read_domain() != DENSE_DOMAIN) {
        p->flags |= PCD_SETUP;
        return;
    }
    data_cache_hit_writeback_invalidate((void *)(0x80000000u | (DEST - 16)), ACCU_pbc_payload_BYTES);
    accu_install_code(CODE, pcd_image, 4 * (pcd_end - pcd_image));

    const bool expanded = p->profile == ACCU_RECIPROCAL_FORWARD || p->profile == ACCU_RECIPROCAL_REVERSE;
    const unsigned cells = (expanded ? PCD_CUTS : PCD_COMPACT_CUTS) * PCD_LANES;
    p->expected = cells * PCD_ORDERS;
    for (unsigned order = 0; order < PCD_ORDERS; ++order) {
        const bool reverse = (order != 0) != (p->profile == ACCU_RECIPROCAL_REVERSE);
        for (unsigned j = 0; j < cells; ++j) {
            const unsigned i = reverse ? cells - 1 - j : j;
            struct pcd_row *const r = &p->rows[p->count++];
            *r = (struct pcd_row){.order = order, .cell = i / PCD_LANES};
            if (!pcd_visit(p, r, r->cell, i % PCD_LANES)) {
                p->flags |= r->flags | PCD_SETUP;
                return;
            }
            p->flags |= r->flags;
        }
    }
}
