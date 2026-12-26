#include "pointer_halfword_layout.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>
#include <string.h>

enum {
    ID = 2876, MAGIC = 0x50484131, /* PHA1 */
    SHAM = 0, WORD, HALF, WORD_MERGES, HALF_MERGES,
    READBACK = 0, FIRST, SECOND, TRAIN, CUTS,
    PLACEMENTS = 2, VICTIMS = 2, PHASES = 6,
    ROWS = PLACEMENTS * VICTIMS * PHASES * 2 * (4 * CUTS + 1) + 2,
    RI_BANK = 0x10000, RI_ENABLE = 0x20000,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_TAG = 4, BAD_DATA = 8, BAD_DEVICE = 16, BAD_TIMING = 32,
    D_VALID = 0xc0, GUARD = 0x1d5c8081,
    DEMAND_PRIME = 0xb601829d, VICTIM_PRIME = 0x7f19cb85,
};

struct trace {
    uint32_t victim, length, phase, origin, dirty, bank, hot;
    uint32_t edge[2], ri, prime[2], open[3], close[3], drain[3], value, target;
    uint32_t node_pre[PHA_LINES], index_pre[PHA_LINES], saved_tag[2];
    uint32_t node_post[PHA_LINES], index_post[PHA_LINES];
};

struct row {
    uint32_t placement, mode, cut, flags, clocks, sync_clocks, ri_after;
    struct trace trace;
    uint32_t last_cached[4], last_before_flush[4], last_after_flush[4], last_victim[4];
};

struct packet {
    uint32_t magic, version, stride, count, elapsed, flags, profile, origin;
    uint32_t code, open, store, follow, nodes, demand, victim[2], expected;
    struct row row[ROWS];
};

#define PACKET (*(volatile struct packet *)UncachedAddr(ACCU_SCRATCH(probe_packet)))

extern const uint32_t pha_image[], pha_open[], pha_store[], pha_follow[], pha_end[];
typedef unsigned pha_worker(volatile struct trace *);

_Static_assert(sizeof(struct trace) == PHA_TRACE_BYTES && offsetof(struct trace, edge) == PHA_EDGE &&
               offsetof(struct trace, open) == PHA_OPEN && offsetof(struct trace, drain) == PHA_DRAIN &&
               offsetof(struct trace, node_pre) == PHA_NODE_PRE &&
               offsetof(struct trace, saved_tag) == PHA_TAG_SAVE &&
               offsetof(struct trace, node_post) == PHA_NODE_POST &&
               offsetof(struct trace, index_post) == PHA_INDEX_POST &&
               offsetof(struct packet, row) == 68 && sizeof PACKET <= ACCU_probe_packet_BYTES,
               "PHA1 wire layout");
_Static_assert((PHA_DEMAND & 0x1fff) == (PHA_VICTIM_NEAR & 0x1fff) &&
               (PHA_DEMAND & 0x1fff) == (PHA_VICTIM_FAR & 0x1fff) &&
               (PHA_NODES & 0x1fff) + PHA_LINES * 16 <= (PHA_DEMAND & 0x1fff) &&
               PHA_NODES - 16 >= ACCU_SCRATCH_BASE &&
               PHA_CODE >= ACCU_SCRATCH_BASE && PHA_CODE + PHA_CODE_BYTES <= PHA_IMAGE_STAGE &&
               (PHA_IMAGE_STAGE & 0x1fff) + PHA_CODE_BYTES <= (PHA_NODES & 0x1fff) &&
               PHA_VICTIM_FAR + PHA_VICTIM_PRIME + 16 < ACCU_SCRATCH_BASE + ACCU_PROBE_PACKET_OFFSET &&
               ((PHA_CODE + PHA_OPEN_OFFSET) & 31) == 0 && PHA_VICTIM_NEAR - PHA_DEMAND == 0x2000 &&
               (PHA_DEMAND >> 21) != (PHA_VICTIM_FAR >> 21),
               "PHA1 orthogonal node and replacement indices");

static volatile const uint32_t *const ri = (void *)0xa4700010;
static const uint32_t victim_addresses[] = {PHA_VICTIM_NEAR, PHA_VICTIM_FAR};

static volatile uint32_t *uncached(uint32_t address)
{
    return (void *)(uintptr_t)(address | 0x20000000);
}

static uint32_t line_word(uint32_t address, unsigned word)
{
    return 0x137b2c5du ^ address ^ (word * 0x23055107u);
}

static uint32_t node_word(unsigned line, unsigned word)
{
    if (word == 0)
        return PHA_NODES + 16 * (line + 1);
    if (word == 2)
        return PHA_DEMAND + 16 * line;
    return line_word(PHA_NODES + 16 * line, word);
}

static void seed(uint32_t victim)
{
    const uint32_t bases[] = {PHA_NODES, PHA_DEMAND, victim};
    for (unsigned region = 0; region < 3; ++region) {
        const uint32_t base = bases[region];
        data_cache_hit_writeback_invalidate((void *)(uintptr_t)(base - 16), (PHA_LINES + 2) * 16);
        __asm__ volatile("sync" ::: "memory");
        volatile uint32_t *const p = uncached(base);
        for (int i = -4; i < (PHA_LINES + 1) * 4; ++i) {
            if (i < 0 || i >= PHA_LINES * 4)
                p[i] = GUARD;
            else if (region == 0)
                p[i] = node_word(i / 4, i % 4);
            else
                p[i] = line_word(base + 16 * (i / 4), i % 4);
        }
    }
    *uncached(PHA_DEMAND_PRIME) = DEMAND_PRIME;
    *uncached(victim + PHA_VICTIM_PRIME) = VICTIM_PRIME;
    __asm__ volatile("sync" ::: "memory");
}

static bool resident(uint32_t tag, uint32_t address)
{
    return (tag & 0x0fffffc0) == (((address & 0x1ffff000) >> 4) | D_VALID);
}

static void install(unsigned mode, unsigned cut)
{
    /* Copy and patch only the four instruction slots named here.
       All variants execute at the same virtual and physical PCs. */
    uint32_t *const image = (void *)PHA_IMAGE_STAGE;
    const size_t bytes = 4 * (pha_end - pha_image);
    memcpy(image, pha_image, bytes);
    uint32_t *const store = image + (pha_store - pha_image);
    if (mode == WORD || mode == WORD_MERGES)
        store[0] = 0xacd30000; /* sw s3,0(a2) */
    if (mode == SHAM)
        store[0] = 0;
    if (mode != WORD_MERGES && mode != HALF_MERGES) {
        store[1] = 0x00a03825; /* or a3,a1,zero */
        store[2] = 0x00803825; /* or a3,a0,zero */
    }
    if (cut == READBACK)
        image[pha_follow - pha_image] = 0x8cd10000; /* lw s1,0(a2) */
    accu_install_code((void *)PHA_CODE, image, bytes);
}

static uint32_t written_word(unsigned mode, uint32_t address, unsigned word)
{
    const uint32_t old = line_word(address, word);
    const bool half = mode == HALF || mode == HALF_MERGES;
    const bool merges = mode == HALF_MERGES || mode == WORD_MERGES;
    if (word == 0 && mode != SHAM) {
        const uint32_t first = half ? ((PHA_STORE_WORD & 0xffffu) << 16) | (old & 0xffff) : PHA_STORE_WORD;
        return merges ? (first & 0xffff0000) | PHA_STORE_PLUS2 : first;
    }
    if (word == 1 && merges)
        return PHA_STORE_PLUS4 << 16 | (old & 0xffff);
    return old;
}

static bool guards_intact(uint32_t base)
{
    volatile const uint32_t *const p = uncached(base);
    for (unsigned i = 0; i < 4; ++i)
        if (p[(int)i - 4] != GUARD || p[4 * PHA_LINES + i] != GUARD)
            return false;
    return true;
}

static unsigned inspect(volatile struct row *row)
{
    volatile const struct trace *const t = &row->trace;
    const bool writes = row->mode != SHAM;
    unsigned flags = 0;
    for (unsigned i = 0; i < PHA_LINES; ++i) {
        const bool visited = i < t->length;
        const unsigned final_mode = visited ? row->mode : SHAM;
        const uint32_t offset = 16 * i, node = PHA_NODES + offset;
        const uint32_t demand = PHA_DEMAND + offset, victim = t->victim + offset;
        const uint32_t old_tag = t->hot ? demand : victim;
        const bool replaced = visited && writes;
        if ((t->hot ? !resident(t->node_pre[i], node) : !!(t->node_pre[i] & D_VALID)) ||
            !resident(t->index_pre[i], old_tag) ||
            ((visited || t->hot) ? !resident(t->node_post[i], node) : !!(t->node_post[i] & D_VALID)) ||
            !resident(t->index_post[i], replaced ? demand : old_tag))
            flags |= BAD_TAG;

        /* Before writeback only an evicted dirty victim may have
           changed. The cached destination must already expose the
           byte mergers and preserve its untouched bytes. */
        for (unsigned j = 0; j < 4; ++j) {
            const uint32_t before = uncached(demand)[j], outgoing = uncached(victim)[j];
            const uint32_t expected_victim = !j && replaced && t->dirty ? PHA_DIRTY_WORD : line_word(victim, j);
            const uint32_t cached = replaced ? ((volatile uint32_t *)(uintptr_t)demand)[j] : before;
            if (before != line_word(demand, j) || outgoing != expected_victim ||
                cached != written_word(final_mode, demand, j) || uncached(node)[j] != node_word(i, j))
                flags |= BAD_DATA;
            if (i + 1 == t->length) {
                row->last_cached[j] = cached;
                row->last_before_flush[j] = before;
                row->last_victim[j] = outgoing;
            }
        }
        data_cache_hit_writeback_invalidate((void *)(uintptr_t)(replaced ? demand : old_tag), 16);
        __asm__ volatile("sync" ::: "memory");
        for (unsigned j = 0; j < 4; ++j) {
            const uint32_t final = uncached(demand)[j];
            if (final != written_word(final_mode, demand, j) ||
                uncached(victim)[j] != (!j && t->dirty ? PHA_DIRTY_WORD : line_word(victim, j)))
                flags |= BAD_DATA;
            if (i + 1 == t->length)
                row->last_after_flush[j] = final;
        }
    }
    if (!guards_intact(PHA_NODES) || !guards_intact(PHA_DEMAND) || !guards_intact(t->victim) ||
        t->target != PHA_DEMAND + 16 * (t->length - 1) ||
        t->value != (row->cut == READBACK ? written_word(row->mode, PHA_DEMAND, 0) : PHA_NODES + 16 * t->length))
        flags |= BAD_DATA;
    return flags;
}

static unsigned half(const volatile uint32_t stamp[3])
{
    return stamp[1] - stamp[0] - 1;
}

static unsigned observe(volatile struct row *row)
{
    volatile const struct trace *const t = &row->trace;
    const unsigned start_half = half(t->open), end_half = half(t->close), drain_half = half(t->drain);
    const unsigned age = t->open[0] - t->edge[1];
    row->ri_after = *ri;
    if (start_half > 1 || end_half > 1 || drain_half > 1 || t->open[2] - t->open[0] != 3 ||
        t->close[2] - t->close[0] != 3 || t->drain[2] - t->drain[0] != 3)
        return BAD_PHASE;
    row->clocks = 2 * (t->close[0] - t->open[2]) + end_half - start_half;
    row->sync_clocks = 2 * (t->drain[0] - t->close[0]) + drain_half - end_half;
    if (2 * ((t->open[0] - t->origin) % 3) + start_half != t->phase ||
        t->edge[1] - t->edge[0] > 96 || age < PHA_EDGE_AGE || age >= 512 ||
        !(t->ri & RI_ENABLE) || !!(t->ri & RI_BANK) != t->bank || row->ri_after != t->ri ||
        t->prime[0] != DEMAND_PRIME || t->prime[1] != VICTIM_PRIME)
        return BAD_PHASE;
    return 0;
}

static void visit(unsigned place, unsigned dirty, unsigned phase, unsigned bank,
                  unsigned mode, unsigned cut, bool hot)
{
    static const uint8_t lengths[] = {1, 1, 2, PHA_LINES};
    volatile struct row *const row = &PACKET.row[PACKET.count++];
    *row = (struct row){
        .placement = place, .mode = mode, .cut = cut,
        .trace = {.victim = victim_addresses[place], .length = lengths[cut], .phase = phase,
                  .origin = PACKET.origin, .dirty = dirty, .bank = bank, .hot = hot},
    };
    install(mode, cut);
    seed(row->trace.victim);
    if (((pha_worker *)PHA_CODE)(&row->trace)) {
        row->flags = BAD_SETUP;
    } else {
        row->flags = observe(row);
        row->flags |= inspect(row);
    }
    PACKET.flags |= row->flags;
}

static void sweep(unsigned profile)
{
    const bool full = profile != 0, reverse = profile == 2;
    const unsigned phases = full ? PHASES : 1, banks = full ? 2 : 1;
    PACKET.expected = PLACEMENTS * VICTIMS * phases * banks * (4 * CUTS + 1) + 2;
    /* The resident sham establishes the instruction-loop floor.
       The resident active arm has the same three store PCs as
       the cold merge run and therefore excludes allocation cost. */
    visit(0, 0, 0, 0, SHAM, TRAIN, true);
    visit(0, 0, 0, 0, HALF_MERGES, TRAIN, true);

    const unsigned cells = PLACEMENTS * VICTIMS * phases * banks;
    for (unsigned index = 0; index < cells; ++index) {
        const unsigned cell = reverse ? cells - 1 - index : index;
        const unsigned phase = cell % phases, bank = cell / phases % banks;
        const unsigned dirty = cell / (phases * banks) % VICTIMS;
        const unsigned placement = cell / (phases * banks * VICTIMS);
        visit(placement, dirty, phase, bank, SHAM, TRAIN, false);
        for (unsigned choice = 0; choice < 4 * CUTS; ++choice) {
            const unsigned arm = reverse ? 4 * CUTS - 1 - choice : choice;
            visit(placement, dirty, phase, bank, WORD + arm / CUTS, arm % CUTS, false);
        }
    }
}

static unsigned expected_clocks(volatile const struct row *row)
{
    volatile const struct trace *const t = &row->trace;
    const unsigned phase = t->phase % 3;
    const bool merges = row->mode == HALF_MERGES || row->mode == WORD_MERGES;
    /* The resident three-store train adds 24 clocks over the
       register-only walk with the same instruction count. */
    if (t->hot)
        return merges ? 106 : 82;
    if (row->mode == SHAM)
        return 357 + (phase == 0);

    /* The first replacement has the same return aperture for clean
       and dirty victims. A later miss exposes the dirty writeback.
       The near and remote placements have distinct recurring costs. */
    const unsigned state = t->dirty ? 1 + row->placement : 0;
    const unsigned merge_clocks = merges ? 3 * (t->dirty ? 1 : t->length) : 0;
    if (row->cut <= FIRST)
        return 99 + (phase != 1) + merge_clocks;

    static const uint16_t base[][2] = {{197, 782}, {215, 908}, {204, 834}};
    const unsigned acquire = state == 2 ? phase != 1 : phase == 0;
    return base[state][row->cut - SECOND] + acquire + merge_clocks;
}

static void score(void)
{
    const bool reverse = PACKET.profile == 2;
    for (unsigned i = 0; i < PACKET.count; ++i) {
        volatile struct row *const r = &PACKET.row[i];
        const unsigned expected = expected_clocks(r);
        bool pass = accu_timing_in_range(r->clocks, expected, expected) &
                    accu_timing_in_range(r->sync_clocks, 8, 8);
        if (!r->trace.hot && (r->mode == HALF || r->mode == HALF_MERGES)) {
            const volatile struct row *const w = &PACKET.row[reverse ? i + CUTS : i - CUTS];
            const volatile struct trace *const a = &r->trace, *const b = &w->trace;
            const unsigned a_lo = a->open[0] - a->edge[1], a_hi = a->open[0] - a->edge[0];
            const unsigned b_lo = b->open[0] - b->edge[1], b_hi = b->open[0] - b->edge[0];
            if (a_hi < b_lo || b_hi < a_lo)
                r->flags |= BAD_PHASE;
            pass &= accu_timing_in_range((int32_t)r->clocks - w->clocks, 0, 0);
        }
        if (!pass)
            r->flags |= BAD_TIMING;
        PACKET.flags |= r->flags;
    }
}

static void pointer_halfword(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t start = TICKS_READ();
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    memset((void *)&PACKET, 0, offsetof(struct packet, row));
    PACKET.magic = MAGIC;
    PACKET.version = 1;
    PACKET.stride = sizeof(struct row);
    PACKET.profile = accu_test_argument();
    PACKET.code = PHA_CODE;
    PACKET.open = PHA_CODE + 4 * (pha_open - pha_image);
    PACKET.store = PHA_CODE + 4 * (pha_store - pha_image);
    PACKET.follow = PHA_CODE + 4 * (pha_follow - pha_image);
    PACKET.nodes = PHA_NODES;
    PACKET.demand = PHA_DEMAND;
    PACKET.victim[0] = PHA_VICTIM_NEAR;
    PACKET.victim[1] = PHA_VICTIM_FAR;
    uint32_t origin;
    if (4 * (pha_end - pha_image) > PHA_CODE_BYTES || accu_refresh_devices_busy() ||
        !accu_probe_quiet_ntsc_video() || !accu_guard_rcp_origin(&origin)) {
        PACKET.flags = BAD_SETUP;
    } else {
        PACKET.origin = origin;
        sweep(PACKET.profile);
    }
    if (accu_refresh_devices_busy())
        PACKET.flags |= BAD_DEVICE;
    if (!PACKET.flags && PACKET.count == PACKET.expected)
        score();
    PACKET.elapsed = TICKS_READ() - start;
    accu_probe_capture(ID, (const void *)&PACKET, offsetof(struct packet, row) + PACKET.count * sizeof(struct row));
    if (PACKET.flags)
        accu_exact_scored(result, PACKET.flags, BAD_TIMING);
    else
        accu_exact(result, PACKET.count, PACKET.expected);
}

static const uint32_t profiles[] = {1, 2};
static const struct accu_parameters parameters = {
    .values = profiles, .value_count = sizeof profiles / sizeof profiles[0],
};
const struct accu_test_meta accu_meta_2876 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_pointer_halfword_tests) = {
    {ID, "cpu.pointer-halfword-allocation (CPU clocks)", pointer_halfword,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_IDLE_AI_ENTRY,
     .meta = &accu_meta_2876},
    {0},
};
