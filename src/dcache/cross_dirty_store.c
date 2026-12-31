#include "cross_dirty_store_layout.h"

#include "accu64.h"
#include "cpu/count_phase.h"
#include "contention/device_overlap.h"
#include "dcache/cache_victim.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "rdp/rdp_vi.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "scratch_code.h"

#include <rdk.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum { ID = 2439, MAGIC = 0x58445331, /* XDS1 */
       PLACES = 2, PHASES = 4, PASSES = 2, VIDEO_WORDS = 14,
       GUARD = 0x169ce738 };
enum { FIRST, PAIR, TRAIN };
enum { QUIET, GAP_STORE, WALKERS, LIVE_AI };
enum { XFU_ALU = LIVE_AI + 1, XFU_USE, XFU_SAME4, XFU_SAME8, XFU_ADDR, XFU_BASE };
enum { BAD_SETUP = 1, BAD_BEAM = 2, BAD_STAMP = 4, BAD_TAG = 8, BAD_DATA = 16, BAD_DEVICE = 32 };

struct plan {
    uint8_t form, gap, dirty, stimulus;
};

static const struct plan quiet[] = {
    {FIRST, 0, 0, QUIET}, {FIRST, 0, 1, QUIET},
    {PAIR, 0, 0, QUIET}, {PAIR, 0, 1, QUIET},
    {PAIR, 4, 0, QUIET}, {PAIR, 4, 1, QUIET},
    {PAIR, 24, 0, QUIET}, {PAIR, 24, 1, QUIET},
    {TRAIN, 0, 0, QUIET}, {TRAIN, 0, 1, QUIET},
    {TRAIN, 4, 0, QUIET}, {TRAIN, 4, 1, QUIET},
    {TRAIN, 24, 0, QUIET}, {TRAIN, 24, 1, QUIET},
    {PAIR, 4, 1, GAP_STORE}, {TRAIN, 4, 1, GAP_STORE},
    {PAIR, 4, 1, WALKERS}, {TRAIN, 4, 1, WALKERS},
};

static const struct plan active[] = {
    {FIRST, 0, 1, LIVE_AI}, {PAIR, 4, 1, LIVE_AI}, {TRAIN, 4, 1, LIVE_AI},
};

enum {
    QUIET_CASES = sizeof quiet / sizeof *quiet, ACTIVE_CASES = sizeof active / sizeof *active,
    MAX_VISITS = (QUIET_CASES + ACTIVE_CASES) * PLACES * PHASES * PASSES,
};

struct work {
    uint32_t b, line, phase, origin, dirty, iter;
    uint32_t edge[2], beam[2], seed[2], pretag[2], walker_count[2], walker_value[2];
    uint32_t stamps[6], reads[2], errors, posttag[2], ordered, saved_tag[2], backing[3];
};

struct row {
    uint32_t pass, form, gap, dirty, stimulus, place, flags, clocks;
    uint32_t beam_after, ri[2], ai_len[2], ai_status[2], backing[6];
    struct work live;
};

struct packet {
    uint32_t magic, version, stride, count, done, flags, elapsed, expansion;
    uint32_t code, store, hit, a, b[2], walk[2], stack, origin, h_after, ri_after, busy_after;
    uint32_t video[VIDEO_WORDS];
    struct row rows[MAX_VISITS];
};

#define REPORT (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define WORK (*(struct work *)XDS_LIVE)
#define PC(label) (XDS_CODE + 4 * ((label) - xds_image))

_Static_assert(offsetof(struct work, edge) == XDS_EDGE && offsetof(struct work, pretag) == XDS_PRETAG &&
    offsetof(struct work, stamps) == XDS_STAMPS && offsetof(struct work, posttag) == XDS_POSTTAG &&
    sizeof(struct work) == XDS_BYTES && sizeof(struct row) == 224 &&
    offsetof(struct packet, rows) == 140 && sizeof REPORT <= ACCU_probe_packet_BYTES,
    "XDS1 wire layout");
_Static_assert((XDS_A & 0x1fff) == (XDS_B_NEAR & 0x1fff) &&
    (XDS_A & 0x1fff) == (XDS_B_FAR & 0x1fff) &&
    (XDS_A >> 20) == (XDS_B_NEAR >> 20) && (XDS_A >> 21) != (XDS_B_FAR >> 21) &&
    XDS_B_NEAR - XDS_A == 8192 && (XDS_A & 0x1fff) != (XDS_HIT & 0x1fff) &&
    (XDS_WALK0 & 0x1fff) != (XDS_A & 0x1fff) && (XDS_WALK1 & 0x1fff) != (XDS_A & 0x1fff) &&
    (XDS_WALK0 & 0x1fff) != (XDS_HIT & 0x1fff) && (XDS_WALK1 & 0x1fff) != (XDS_HIT & 0x1fff) &&
    (XDS_WALK0 & 0x1fff) != (XDS_WALK1 & 0x1fff) &&
    XDS_CODE >= ACCU_SCRATCH_BASE &&
    XDS_B_FAR + 32 < ACCU_SCRATCH_BASE + ACCU_PROBE_PACKET_OFFSET &&
    (XDS_WALK0 & 0x1fffffff) >= ACCU_EXPANSION_FIXTURE_BASE &&
    (XDS_WALK1 & 0x1fffffff) + 32 < ACCU_EXPANSION_FIXTURE_END,
    "XDS1 conflicting cached operands, row placement and scratch guards");

extern const uint32_t xds_image[], xds_end[], xds_store[], xds_walk[], xds_redirty[], xds_close[], xds_finish[];
extern const uint32_t xds_expect[], xds_verify[];
static volatile uint32_t *const vi = (void *)0xa4400000;
static volatile const uint32_t *const ai = (void *)0xa4500000;
static volatile const uint32_t *const ri = (void *)0xa4700010;

static bool wait_line(unsigned line)
{
    const uint32_t start = TICKS_READ();
    do {
        if ((vi[4] & 0x3feu) == line)
            return true;
    } while (TICKS_READ() - start < XDS_EDGE_LIMIT);
    return false;
}

static bool configure_video_origin(uint32_t *video, uint32_t v_start, uint32_t origin)
{
    const uint32_t mode[VIDEO_WORDS] = {
        0, origin,
        320, 1023, 0, 0x03e52239, 525, 3093, 0x0c150c15, 0,
        0x03ff0000, 0x000e0204, 512, 1024,
    };
    accu_vi_stop_scanout();
    for (unsigned i = 1; i < VIDEO_WORDS; ++i)
        if (i != 4)
            vi[i] = mode[i];

    if (!accu_vi_start_scanout(0x13016, 0, v_start))
        return false;
    for (unsigned i = 0; i < VIDEO_WORDS; ++i)
        video[i] = vi[i];
    return video[0] == 0x13016 && !video[9] && video[10] == v_start;
}

static bool configure_video_window(uint32_t *video, uint32_t v_start)
{
    return configure_video_origin(video, v_start, PhysicalAddr(ACCU_SCRATCH(timed_scanout)));
}

static bool configure_video(uint32_t *video)
{
    return configure_video_window(video, 0x002501ff);
}

static void install(const struct plan *p)
{
    enum {
        LW_B = 0x8e420000, LW_HIT = 0x8e630000, SW_HIT = 0xae6a0004,
        SW_B = 0xae540000, WALK_A0 = 0x8d040000, WALK_A2 = 0x8d260000,
    };
    /* The full image is installed once. Reset only the patchable
       slots between adjacent beam apertures. */
    enum { PATCH_SLOTS = 36 };
    uint32_t store[PATCH_SLOTS];
    memcpy(store, xds_store, sizeof store);
    if (p->form != FIRST) {
        store[1 + p->gap] = LW_B;
        store[2 + p->gap] = LW_HIT;
    }
    if (p->stimulus == GAP_STORE)
        store[1] = SW_HIT;

    if (p->form != TRAIN) {
        const unsigned close = p->form == FIRST ? 1 : 3 + p->gap;
        memcpy(store + close, xds_close, 7 * 4);
        const int branch = (int)(xds_finish - xds_store) - (int)(close + 8);
        store[close + 7] = 0x10000000u | (branch & 0xffffu);
        store[close + 8] = 0;
    }
    const uint32_t walkers[2] = {p->stimulus == WALKERS ? WALK_A0 : 0, p->stimulus == WALKERS ? WALK_A2 : 0};
    const uint32_t redirty = p->form == TRAIN && p->dirty ? SW_B : 0;
    accu_install_code((void *)(uintptr_t)PC(xds_store), store, sizeof store);
    accu_install_code((void *)(uintptr_t)PC(xds_walk), walkers, sizeof walkers);
    accu_install_code((void *)(uintptr_t)PC(xds_redirty), &redirty, sizeof redirty);
}

static volatile uint32_t *ram(uint32_t address)
{
    return (void *)(address | 0x20000000u);
}

static uint32_t seed(uint32_t first, int word)
{
    return word >= 0 && word < 4 ? first ^ ((unsigned)word * 0x07030101u) : GUARD;
}

static uint32_t xds_successor_value(const struct plan *p, uint32_t expected_b)
{
    if (p->form == FIRST)
        return XDS_SENTINEL;
    if (p->stimulus == XFU_ALU || p->stimulus == XFU_USE)
        return expected_b;
    if (p->stimulus == XFU_SAME4 || p->stimulus == XFU_SAME8)
        return seed(XDS_B_SEED, p->stimulus - XFU_SAME4 + 1);
    return XDS_HIT_WORD;
}

static void initialize_line(uint32_t address, uint32_t first)
{
    data_cache_hit_writeback_invalidate((void *)(address - 16), 48);
    volatile uint32_t *const alias = ram(address);
    for (int word = -4; word < 8; ++word)
        alias[word] = seed(first, word);
}

static bool tag(uint32_t measured, uint32_t address)
{
    return (measured & 0x0fffffc0u) == (((address & 0x1ffff000u) >> 4) | 0xc0u);
}

static unsigned backing(struct row *r, uint32_t b)
{
    const bool first = r->form == FIRST;
    const bool train = r->form == TRAIN;
    const uint32_t a_last = XDS_A_MARK ^ train;
    const uint32_t b_prior = r->dirty ? XDS_B_MARK ^ train : XDS_B_SEED;
    const uint32_t b_last = r->dirty ? XDS_B_MARK : XDS_B_SEED;
    const uint32_t g_last = r->stimulus == GAP_STORE ? a_last : seed(XDS_HIT_WORD, 1);
    uint32_t *const samples = r->backing;

    memcpy(samples, r->live.backing, sizeof r->live.backing);
    unsigned errors = (samples[0] != (first ? XDS_A_SEED : a_last)) +
        (samples[1] != b_prior) + (samples[2] != seed(XDS_HIT_WORD, 1));
    const uint32_t address[] = {XDS_A, b, XDS_HIT};
    const uint32_t firsts[] = {XDS_A_SEED, XDS_B_SEED, XDS_HIT_WORD};
    const uint32_t writes[] = {a_last, b_last, g_last};
    for (unsigned i = 0; i < 3; ++i) {
        const int selected = i == 2;
        samples[3 + i] = ram(address[i])[selected];

        for (int word = -4; word < 8; ++word)
            errors += ram(address[i])[word] != (word == selected ? writes[i] : seed(firsts[i], word));
    }
    return errors ? BAD_DATA : 0;
}

static void sample(struct row *r, const struct plan *p, uint32_t b)
{
    initialize_line(XDS_A, XDS_A_SEED);
    initialize_line(b, XDS_B_SEED);
    initialize_line(XDS_HIT, XDS_HIT_WORD);
    if (p->stimulus == WALKERS) {
        initialize_line(XDS_WALK0, XDS_A_SEED);
        initialize_line(XDS_WALK1, XDS_B_SEED);
    }
    WORK = (struct work){.b = b, .phase = r->live.phase, .origin = REPORT.origin,
                         .dirty = p->dirty, .iter = XDS_ITERATIONS};
    dma_barrier();
    r->ri[0] = *ri;
    r->ai_len[0] = ai[1];
    r->ai_status[0] = ai[3];

    const unsigned bad = ((unsigned (*)(struct work *))XDS_CODE)(&WORK);
    r->ai_len[1] = ai[1];
    r->ai_status[1] = ai[3];
    r->ri[1] = *ri;
    r->beam_after = vi[4];
    r->live = WORK;
    if (bad) {
        r->flags = BAD_BEAM;
        return;
    }

    const struct work *const w = &r->live;
    const bool first = p->form == FIRST, train = p->form == TRAIN, walk = p->stimulus == WALKERS;
    const uint32_t expected_b = p->dirty ? XDS_B_MARK ^ train : XDS_B_SEED;
    if (!tag(w->pretag[0], b) || !tag(w->posttag[0], first ? XDS_A : b) ||
        !tag(w->pretag[1], XDS_HIT) || !tag(w->posttag[1], XDS_HIT))
        r->flags |= BAD_TAG;
    if (w->seed[0] != XDS_A_SEED || w->seed[1] != XDS_B_SEED || w->errors ||
        w->reads[0] != (first ? XDS_SENTINEL : expected_b) ||
        w->reads[1] != xds_successor_value(p, expected_b) ||
        w->walker_value[0] != (walk ? XDS_A_SEED : XDS_SENTINEL) ||
        w->walker_value[1] != (walk ? XDS_B_SEED : XDS_SENTINEL))
        r->flags |= BAD_DATA;

    if (p->stimulus == LIVE_AI) {
        if (!r->ai_len[0] || !r->ai_len[1] || !(r->ai_status[0] & r->ai_status[1] & 0x40000000u))
            r->flags |= BAD_DEVICE;
    } else if (r->ai_len[0] || r->ai_len[1] || ((r->ai_status[0] | r->ai_status[1]) & 0xc0000000u)) {
        r->flags |= BAD_DEVICE;
    }
    if (!(r->ri[0] & 0x20000) || ((r->ri[0] ^ r->ri[1]) & ~0x10000u))
        r->flags |= BAD_DEVICE;
    if (w->beam[0] != w->line - 2 || w->beam[1] != w->line || w->edge[1] - w->edge[0] > 150 ||
        w->stamps[2] - w->edge[1] < XDS_EDGE_AGE || w->stamps[2] - w->edge[1] > XDS_EDGE_AGE + 180)
        r->flags |= BAD_BEAM;

    const uint32_t half = w->stamps[1] - w->stamps[0] - 1;
    if (!accu_count_phase_cycles(w->stamps, &r->clocks) ||
        (2 * ((w->stamps[2] - w->origin) % 3) + half) != w->phase ||
        w->ordered - w->stamps[5] > 128)
        r->flags |= BAD_STAMP;
    r->flags |= backing(r, b);
}

static void sweep(const struct plan *plans, unsigned count, bool audio)
{
    for (unsigned pass = 0; pass < PASSES; ++pass) {
        const unsigned cells = count * PLACES * PHASES;
        if (audio) {
            if (!wait_line(0)) {
                REPORT.flags |= BAD_BEAM;
                return;
            }
            accu_overlap_ai_start(true);
        }

        for (unsigned i = 0; i < cells; ++i) {
            const unsigned cell = pass ? cells - 1 - i : i;
            const struct plan *const p = &plans[(cell / PHASES) % count];
            const unsigned phase = cell % PHASES, place = cell / (count * PHASES);
            if (i % PHASES == 0)
                install(p);
            struct row *r = &REPORT.rows[REPORT.done++];
            *r = (struct row){.pass = pass, .form = p->form, .gap = p->gap, .dirty = p->dirty,
                              .stimulus = p->stimulus, .place = place, .live.phase = phase};
            sample(r, p, REPORT.b[place]);
            REPORT.flags |= r->flags;
            if (r->flags & (BAD_BEAM | BAD_DEVICE))
                return;
        }

        if (audio && !accu_overlap_ai_drain()) {
            REPORT.flags |= BAD_DEVICE;
            return;
        }
    }
}

struct band { int32_t lo, hi; };
enum { GAPS = 3, SAMPLES = PASSES * PHASES, SCORED_CASES = 16 };
static const unsigned gap_slots[GAPS] = {0, 4, 24};

static unsigned quiet_cell(unsigned form, unsigned gap, bool dirty)
{
    return (form == FIRST ? 0 : 2 + 2 * ((form - PAIR) * GAPS + gap)) + dirty;
}

static const struct row *quiet_row(unsigned place, unsigned cell, unsigned pass, unsigned phase)
{
    const unsigned forms = QUIET_CASES - (REPORT.expansion ? 0 : 2);
    const unsigned count = forms * PLACES * PHASES;
    const unsigned pos = (place * forms + cell) * PHASES + phase;
    return &REPORT.rows[pass * count + (pass ? count - 1 - pos : pos)];
}

/* A dirty eviction touches the victim address as well as the requested address.
 * Compare regions with the same store/load sequence to expose that extra traffic. */
static bool contrast(unsigned place, unsigned cell, unsigned peer_place, unsigned peer,
                     int32_t adjustment, struct band bounds)
{
    for (unsigned pass = 0; pass < PASSES; ++pass)
        for (unsigned phase = 0; phase < PHASES; ++phase) {
            const struct row *const a = quiet_row(place, cell, pass, phase);
            const struct row *const b = quiet_row(peer_place, peer, pass, phase);
            const struct work *const x = &a->live, *const y = &b->live;
            if (x->stamps[2] - x->edge[1] <= y->stamps[2] - y->edge[0] &&
                y->stamps[2] - y->edge[1] <= x->stamps[2] - x->edge[0])
                accu_timing_in_range((int32_t)a->clocks - (int32_t)b->clocks - adjustment,
                            bounds.lo, bounds.hi);
            else
                return false;
        }
    return true;
}

static __attribute__((noinline)) bool score(void)
{
    /* Original-console envelopes in CPU clocks. Each adjacent pair
       is clean B / dirty B. The last two cells are the gap-store
       controls at four slots. The walker and AI cuts retain raw
       timing and use the same state and data witnesses. */
    static const struct band absolute[PLACES][SCORED_CASES] = {
        {
            {46, 47}, {46, 47},
            {93, 94}, {106, 107}, {96, 97}, {106, 107}, {115, 117}, {108, 110},
            {1529, 1530}, {1637, 1638}, {1518, 1520}, {1611, 1613}, {1517, 1519}, {1447, 1449},
            {106, 107}, {1611, 1613},
        },
        {
            {39, 40}, {39, 40},
            {78, 79}, {91, 92}, {81, 82}, {91, 92}, {101, 103}, {101, 103},
            {1441, 1442}, {1549, 1550}, {1439, 1441}, {1513, 1515}, {1440, 1442}, {1440, 1442},
            {91, 92}, {1513, 1515},
        },
    };
    static const struct band dirty_cost[PLACES][2][GAPS] = {
        {{{13, 14}, {10, 11}, {-7, -7}}, {{108, 108}, {92, 95}, {-70, -70}}},
        {{{13, 14}, {10, 11}, {0, 0}}, {{108, 108}, {73, 76}, {0, 0}}},
    };
    static const struct band delay_cost[PLACES][2][GAPS - 1] = {
        {{{-4, -4}, {-22, -21}}, {{-26, -25}, {-190, -189}}},
        {{{-4, -4}, {-15, -13}}, {{-36, -34}, {-109, -108}}},
    };

    bool matched = true;
    for (unsigned place = 0; place < PLACES; ++place) {
        for (unsigned cell = 0; cell < SCORED_CASES; ++cell) {
            for (unsigned pass = 0; pass < PASSES; ++pass)
                for (unsigned phase = 0; phase < PHASES; ++phase)
                    accu_timing_in_range(quiet_row(place, cell, pass, phase)->clocks,
                                absolute[place][cell].lo, absolute[place][cell].hi);
        }
        matched &= contrast(place, quiet_cell(FIRST, 0, true), place, quiet_cell(FIRST, 0, false),
                            0, (struct band){0, 0});

        for (unsigned form = PAIR; form <= TRAIN; ++form)
            for (unsigned gap = 0; gap < GAPS; ++gap) {
                const unsigned dirty = quiet_cell(form, gap, true);
                matched &= contrast(place, dirty, place, quiet_cell(form, gap, false),
                                    0, dirty_cost[place][form - PAIR][gap]);
                if (gap)
                    matched &= contrast(place, dirty, place, quiet_cell(form, 0, true),
                                        form == PAIR ? gap_slots[gap] : 0, delay_cost[place][form - PAIR][gap - 1]);
            }
        matched &= contrast(place, SCORED_CASES - 2, place, quiet_cell(PAIR, 1, true), 0, (struct band){0, 0});
        matched &= contrast(place, SCORED_CASES - 1, place, quiet_cell(TRAIN, 1, true), 0, (struct band){0, 0});
    }

    const unsigned pair = quiet_cell(PAIR, 1, true), train = quiet_cell(TRAIN, 1, true);
    matched &= contrast(1, pair, 0, pair, 0, (struct band){-15, -15});
    matched &= contrast(1, train, 0, train, 0, (struct band){-98, -98});
    return matched;
}

static void capture(struct accu_result *result)
{
    (void)result;
    REPORT.elapsed = TICKS_READ() - REPORT.elapsed;
    accu_probe_capture(ID, &REPORT, offsetof(struct packet, rows) + REPORT.done * sizeof(struct row));
}

static void cross_dirty_store(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t start = TICKS_READ();
    C0_WRITE_STATUS((C0_STATUS() | 0x24000000u) & ~1u);
    if (!accu_probe_claim_ai_video(result))
        return;

    uint32_t stack;
    __asm__ volatile("move %0,$sp" : "=r"(stack));
    const bool expansion = get_memory_size() > 4 * 1024 * 1024;
    const unsigned quiet_count = QUIET_CASES - (expansion ? 0 : 2);
    REPORT = (struct packet){
        .magic = MAGIC, .version = 1, .stride = sizeof(struct row),
        .count = (quiet_count + ACTIVE_CASES) * PLACES * PHASES * PASSES,
        .elapsed = start, .expansion = expansion, .code = XDS_CODE,
        .store = PC(xds_store), .hit = XDS_HIT, .a = XDS_A, .b = {XDS_B_NEAR, XDS_B_FAR},
        .walk = {XDS_WALK0, XDS_WALK1}, .stack = stack, .origin = TICKS_READ(),
    };
    accu_after_cleanup(capture);

    if (xds_end - xds_image > XDS_CODE_MAX / 4 || accu_refresh_devices_busy() || !configure_video(REPORT.video)) {
        REPORT.flags = BAD_SETUP;
    } else {
        accu_install_code((void *)XDS_CODE, xds_image, 4 * (xds_end - xds_image));
        sweep(quiet, quiet_count, false);
        if (!REPORT.flags)
            sweep(active, ACTIVE_CASES, true);
    }
    REPORT.h_after = vi[9];
    REPORT.ri_after = *ri;
    REPORT.busy_after = accu_refresh_devices_busy();

    if (REPORT.h_after || REPORT.busy_after)
        REPORT.flags |= BAD_DEVICE;
    if (!REPORT.flags && REPORT.done == REPORT.count && !score())
        REPORT.flags |= BAD_BEAM;
    if (REPORT.flags)
        accu_exact(result, REPORT.flags, 0);
    else
        accu_exact(result, REPORT.done, REPORT.count);
}

#include "cross_dirty_first_word.inc"
#include "interleaved_dirty_walk.inc"
#include "first_dirty_pair_history.inc"
#include "dirty_walk_recurrence.inc"
#include "dirty_walk_line.inc"
#include "first_dirty_pair_origin.inc"

ACCU_TEST_TABLE(accu_cross_dirty_store_tests) = {
    {ID, "cpu.cross-region-dirty-store-load (CPU clocks)", cross_dirty_store,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {XFU_ID, "cpu.cross-region-dirty-successor (CPU clocks)", cross_dirty_first_word,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {IPD_ID, "cpu.interleaved-pointer-dirty-walk (CPU clocks)", interleaved_dirty_walk,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {FDH_ID, "cpu.first-dirty-pair-history (CPU clocks)", first_dirty_pair_history,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_2446},
    {DWR_ID, "cpu.dirty-walk-recurrence (CPU clocks)", dirty_walk_recurrence,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {DLC_ID, "cpu.dirty-walk-line-crossing (CPU clocks)", dirty_walk_line,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_2449},
    {FDO_ID, "cpu.first-dirty-pair-vi-origin (CPU clocks)", first_dirty_pair_origin,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .expansion = true, .meta = &accu_meta_2450},
    {0},
};
