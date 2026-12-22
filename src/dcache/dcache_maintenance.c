#include "cpu/count_phase.h"
#include "dcache_maintenance_layout.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_vi.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "scratch_code.h"

#include <rdk.h>

enum {
    DMT_ID = 2423, DMT_MAGIC = 0x444d5431, /* DMT1 */
    DMT_VIDEOS = 2, DMT_VISITS = 2, DMT_PHASES = 3, DMT_STATES = 3,
    DMT_CLOSED_CONTROL = 0x13016, DMT_EMPTY_V = 0x03ff0000, DMT_SCAN_V = 0x002501ff,
    DMT_TAG_MASK = 0xffffffc0, DMT_VALID_CLEAN = 0xc0, DMT_REF_ENABLE = 0x20000,
};
enum { MATCHING, INVALID, DIFFERENT };
enum { HIT, INDEX };
enum { PLAIN, DELAY_SLOT, STORE_BURST };
enum { BAD_VIDEO = 1, BAD_BUS = 2, BAD_TAG = 4, BAD_PHASE = 8, BAD_VALUE = 16 };
enum { PATCH_HIT, PATCH_TAG, PATCH_STORE, PATCH_MFC0, PATCH_USE, PATCH_BRANCH };

struct shape { unsigned op, lines, setup, gap; };
static const struct shape shapes[] = {
    {HIT, DMT_LINES, PLAIN, 0},
    {INDEX, DMT_LINES, PLAIN, 0},
    {HIT, 1, PLAIN, 0},
    {HIT, 1, DELAY_SLOT, 0},
    {HIT, 1, STORE_BURST, 0},
    {INDEX, 1, PLAIN, 0},
    {INDEX, 1, PLAIN, 1},
    {INDEX, 1, PLAIN, 2},
    {INDEX, 1, PLAIN, 4},
};
enum { DMT_SHAPES = sizeof shapes / sizeof *shapes, DMT_CELLS = 2 * DMT_PHASES * DMT_STATES * DMT_SHAPES,
       DMT_ROWS = DMT_VISITS * DMT_VIDEOS * DMT_CELLS };

struct dmt_sample {
    uint32_t length, stamp[6], consumed, pre[DMT_LINES], post[DMT_LINES];
};
struct dmt_row {
    uint32_t visit, video, state, phase, shape, enabled, clocks, flags;
    struct dmt_sample sample;
};
struct dmt_bus {
    uint32_t vi_control, vi_h, vi_v, ri, busy;
};
struct dmt_packet {
    uint32_t magic, version, stride, expected, complete, flags, elapsed;
    uint32_t open, body, close, primary, alternate, burst;
    uint32_t saved_lo, saved_hi;
    struct dmt_bus bus[DMT_VISITS][DMT_VIDEOS][2];
    struct dmt_row rows[DMT_ROWS];
};

enum {
    ACCU_dmt_code_OFFSET = DMT_CODE_OFFSET, ACCU_dmt_code_BYTES = DMT_CODE_BYTES,
    ACCU_dmt_live_OFFSET = DMT_LIVE_OFFSET, ACCU_dmt_live_BYTES = sizeof(struct dmt_sample),
    ACCU_dmt_burst_OFFSET = DMT_BURST_OFFSET, ACCU_dmt_burst_BYTES = 16,
    ACCU_dmt_primary_OFFSET = DMT_PRIMARY_OFFSET, ACCU_dmt_primary_BYTES = DMT_LINES * 16,
    ACCU_dmt_alternate_OFFSET = DMT_ALTERNATE_OFFSET, ACCU_dmt_alternate_BYTES = DMT_LINES * 16,
};

ACCU_SCRATCH_CHECK(dmt_code, DMT_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(dmt_live, DMT_SAMPLE_BYTES, 16);
ACCU_SCRATCH_CHECK(dmt_burst, 16, 16);
ACCU_SCRATCH_CHECK(dmt_primary, DMT_LINES * 16, 16);
ACCU_SCRATCH_CHECK(dmt_alternate, DMT_LINES * 16, 16);
ACCU_SCRATCH_BEFORE(dmt_primary, dmt_alternate);
ACCU_SCRATCH_BEFORE(dmt_code, dmt_live);
ACCU_SCRATCH_BEFORE(dmt_live, dmt_burst);
_Static_assert(DMT_ALTERNATE_OFFSET - DMT_PRIMARY_OFFSET == 0x2000 &&
               (DMT_PRIMARY_OFFSET & 0x1fff) + DMT_LINES * 16 <= (DMT_LIVE_OFFSET & 0x1fff) &&
               sizeof(struct dmt_row) == 192 && offsetof(struct dmt_packet, rows) == 220 &&
               sizeof(struct dmt_packet) + 64 <= ACCU_probe_packet_BYTES &&
               offsetof(struct dmt_sample, stamp) == DMT_STAMPS &&
               offsetof(struct dmt_sample, consumed) == DMT_CONSUMED &&
               offsetof(struct dmt_sample, pre) == DMT_PRE && offsetof(struct dmt_sample, post) == DMT_POST,
               "DMT1 cache indices and sample layout");

#define DMT_PACKET (*(struct dmt_packet *)ACCU_SCRATCH(probe_packet))
#define DMT_LIVE (*(struct dmt_sample *)ACCU_SCRATCH(dmt_live))

extern const uint32_t dmt_image[], dmt_patch_words[];
static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const ri_refresh = (void *)0xa4700010u;

static uint32_t backing_word(unsigned operand, unsigned word)
{
    return 0xc32d8597u ^ (operand * 0x03874b23u) ^ (word * 0x00010205u);
}

static void fill(uint32_t *cached, unsigned operand, unsigned words)
{
    data_cache_hit_writeback_invalidate(cached, words * sizeof *cached);
    volatile uint32_t *const backing = UncachedAddr(cached);
    for (unsigned i = 0; i < words; ++i)
        backing[i] = backing_word(operand, i);
    __asm__ volatile("sync" ::: "memory");
}

static bool verify_backing(const uint32_t *cached, unsigned operand, unsigned words)
{
    volatile const uint32_t *const backing = UncachedAddr(cached);
    for (unsigned i = 0; i < words; ++i)
        if (backing[i] != backing_word(operand, i))
            return false;
    return true;
}

static bool video_mode(bool closed)
{
    const uint32_t mode[] = {
        0, PhysicalAddr(accu_scratch), 320, 1023, 0, 0x03e52239,
        525, 3093, 0x0c150c15, 0, DMT_EMPTY_V, 0x000e0204, 512, 1024,
    };
    accu_vi_stop_scanout();
    for (unsigned i = 1; i < sizeof mode / sizeof *mode; ++i)
        if (i != 4)
            vi[i] = mode[i];

    if (!accu_vi_start_scanout(DMT_CLOSED_CONTROL, 0, closed ? DMT_SCAN_V : DMT_EMPTY_V))
        return false;
    if (!closed)
        accu_vi_stop_scanout();
    return true;
}

static bool snapshot(struct dmt_bus *bus, bool closed)
{
    *bus = (struct dmt_bus){vi[0], vi[9], vi[10], *ri_refresh, accu_refresh_devices_busy()};
    return bus->vi_control == (closed ? DMT_CLOSED_CONTROL : 0) && !bus->vi_h &&
           bus->vi_v == (closed ? DMT_SCAN_V : DMT_EMPTY_V) && (bus->ri & DMT_REF_ENABLE) && !bus->busy;
}

static void restore(void)
{
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(dmt_burst), ACCU_dmt_burst_BYTES);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(dmt_primary), ACCU_dmt_primary_BYTES);
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(dmt_alternate), ACCU_dmt_alternate_BYTES);
    accu_probe_restore_video();
    __asm__ volatile("mtc0 %0,$28; mtc0 %1,$29; nop; nop; nop" ::
                     "r"(DMT_PACKET.saved_lo), "r"(DMT_PACKET.saved_hi) : "memory");
}

static void patch(const struct shape *s, bool active)
{
    enum { PATCH_OFFSET = DMT_STORES, WORDS = (DMT_CLOSE - PATCH_OFFSET) / 4,
           CACHE_SLOT = (DMT_BODY - PATCH_OFFSET) / 4 };
    uint32_t slots[WORDS] = {0};
    if (s->setup == STORE_BURST)
        for (unsigned i = 0; i < 4; ++i)
            slots[i] = dmt_patch_words[PATCH_STORE] | (4 * i);
    if (s->setup == DELAY_SLOT)
        slots[CACHE_SLOT - 1] = dmt_patch_words[PATCH_BRANCH];

    if (active) {
        const uint32_t op = dmt_patch_words[s->op == HIT ? PATCH_HIT : PATCH_TAG];
        for (unsigned i = 0; i < s->lines; ++i)
            slots[CACHE_SLOT + i] = op | (16 * i);
    }
    if (s->gap) {
        slots[CACHE_SLOT + s->gap + 1] = dmt_patch_words[PATCH_MFC0];
        slots[CACHE_SLOT + s->gap + 3] = dmt_patch_words[PATCH_USE];
    }
    accu_install_code(ACCU_SCRATCH(dmt_code) + PATCH_OFFSET, slots, sizeof slots);
}

/* Read the cache metadata after the timed path. A fast maintenance operation is
 * ambiguous if the expected line was already absent. */
static void check_tags(struct dmt_row *r, const struct shape *s, uintptr_t seed)
{
    const uint32_t first_tag = (PhysicalAddr((void *)seed) >> 4) & 0xffffff00u;
    for (unsigned i = 0; i < s->lines; ++i) {
        const uint32_t before = r->sample.pre[i] & DMT_TAG_MASK;
        const uint32_t after = r->sample.post[i] & DMT_TAG_MASK;
        const uint32_t expected = seed ? first_tag | DMT_VALID_CLEAN : 0;
        const bool removed = r->enabled && s->op == HIT && r->state == MATCHING;
        if (before != expected || after != (removed ? first_tag : expected))
            r->flags |= BAD_TAG;
    }

    const uint32_t expected = !s->gap ? 0 :
        r->enabled ? r->sample.pre[0] & DMT_TAG_MASK : DMT_SENTINEL;
    if ((r->sample.consumed & DMT_TAG_MASK) != expected)
        r->flags |= BAD_VALUE;
}

static void measure(struct dmt_row *r)
{
    const struct shape *const s = &shapes[r->shape];
    void *const entry = ACCU_SCRATCH(dmt_code);
    uint32_t *const burst = (void *)ACCU_SCRATCH(dmt_burst);
    const uintptr_t operand = (uintptr_t)ACCU_SCRATCH(dmt_primary);
    const uintptr_t seed = r->state == MATCHING ? operand :
        r->state == DIFFERENT ? (uintptr_t)ACCU_SCRATCH(dmt_alternate) : 0;
    patch(s, r->enabled);
    fill(burst, 2, 4);
    DMT_LIVE.length = s->lines;
    void (*const worker)(uintptr_t, uintptr_t, struct dmt_sample *, unsigned) = entry;
    worker(operand, seed, &DMT_LIVE, r->phase);
    r->sample = DMT_LIVE;

    const uint32_t *const stamp = r->sample.stamp;
    if (!accu_count_phase_cycles(stamp, &r->clocks) ||
        2 * (stamp[2] % 3) + (stamp[1] - stamp[0]) - 1 != r->phase)
        r->flags |= BAD_PHASE;
    check_tags(r, s, seed);
    data_cache_hit_writeback_invalidate(burst, 16);
    volatile const uint32_t *const ram = UncachedAddr(burst);
    for (unsigned i = 0; i < 4; ++i)
        if (ram[i] != (s->setup == STORE_BURST ? DMT_STORE_WORD : backing_word(2, i)))
            r->flags |= BAD_VALUE;
}

static void score(struct accu_result *result)
{
    for (unsigned i = 0; i < DMT_PACKET.complete; i += 2) {
        const struct dmt_row *const a = &DMT_PACKET.rows[i], *const b = &DMT_PACKET.rows[i + 1];
        const struct dmt_row *const measured = a->enabled ? a : b;
        const struct dmt_row *const sham = a->enabled ? b : a;
        const struct shape *const shape = &shapes[measured->shape];
        /* Both VI configurations give the same fixed-window costs.
           The 16 distinct indices expose sustained issue separately
           from the single operation and TagLo read schedules. */
        const int32_t baseline = shape->setup == STORE_BURST ? 37 : 34;
        const int32_t extra = shape->op == INDEX ? 5 : measured->state == MATCHING ? 6 : 4;
        const int32_t delta = (int32_t)measured->clocks - (int32_t)sham->clocks;
        accu_timing_check(result, sham->clocks, baseline, baseline);
        accu_timing_check(result, delta, extra * shape->lines, extra * shape->lines);
    }
}

static void finish(struct accu_result *result)
{
    struct dmt_packet *const p = &DMT_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->complete, p->expected);
        accu_exact(result, p->flags, 0);
        if (p->complete == p->expected && !p->flags)
            score(result);
    }

    accu_probe_capture(DMT_ID, p, offsetof(struct dmt_packet, rows) + p->complete * sizeof(struct dmt_row));
}

static void run(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct dmt_packet *const p = &DMT_PACKET;
    uint32_t *const primary = (void *)ACCU_SCRATCH(dmt_primary);
    uint32_t *const alternate = (void *)ACCU_SCRATCH(dmt_alternate);

    const uintptr_t entry = (uintptr_t)ACCU_SCRATCH(dmt_code);
    memset(p, 0, offsetof(struct dmt_packet, rows));
    p->magic = DMT_MAGIC;
    p->version = 1;
    p->stride = sizeof(struct dmt_row);
    p->expected = DMT_ROWS;
    p->elapsed = TICKS_READ();
    p->open = entry + DMT_OPEN;
    p->body = entry + DMT_BODY;
    p->close = entry + DMT_CLOSE;
    p->primary = (uintptr_t)primary;
    p->alternate = (uintptr_t)alternate;
    p->burst = (uintptr_t)ACCU_SCRATCH(dmt_burst);
    __asm__ volatile("mfc0 %0,$28; mfc0 %1,$29" : "=r"(p->saved_lo), "=r"(p->saved_hi) :: "memory");

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_probe_save_video();
    accu_on_cleanup(restore);
    accu_after_cleanup(finish);
    if (accu_refresh_devices_busy()) {
        p->flags |= BAD_BUS;
        return;
    }
    fill(primary, 0, DMT_LINES * 4);
    fill(alternate, 1, DMT_LINES * 4);
    accu_install_code(ACCU_SCRATCH(dmt_code), dmt_image, DMT_CODE_BYTES);

    for (unsigned visit = 0; visit < DMT_VISITS; ++visit)
        for (unsigned mode = 0; mode < DMT_VIDEOS; ++mode) {
            const bool closed = visit ? !mode : mode;
            if (!video_mode(closed) || !snapshot(&p->bus[visit][closed][0], closed)) {
                p->flags |= BAD_VIDEO | BAD_BUS;
                return;
            }
            for (unsigned i = 0; i < DMT_CELLS; ++i) {
                const unsigned n = visit ? DMT_CELLS - 1 - i : i;
                struct dmt_row *const r = &p->rows[p->complete];
                memset(r, 0, offsetof(struct dmt_row, sample));
                r->visit = visit;
                r->video = closed;
                r->state = n / (2 * DMT_PHASES) % DMT_STATES;
                r->phase = 2 * (n / 2 % DMT_PHASES) + visit;
                r->shape = n / (2 * DMT_PHASES * DMT_STATES);
                r->enabled = n & 1;
                measure(r);
                ++p->complete;
                p->flags |= r->flags;
            }
            if (!snapshot(&p->bus[visit][closed][1], closed))
                p->flags |= BAD_VIDEO | BAD_BUS;
            if ((p->bus[visit][closed][0].ri ^ p->bus[visit][closed][1].ri) & ~0x10000u)
                p->flags |= BAD_BUS;
        }

    if (!verify_backing(primary, 0, DMT_LINES * 4) || !verify_backing(alternate, 1, DMT_LINES * 4))
        p->flags |= BAD_VALUE;
}

ACCU_TEST_TABLE(accu_dcache_maintenance_tests) = {
    {DMT_ID, "cpu.dcache-maintenance.delta (CPU clocks)", run, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {0},
};
