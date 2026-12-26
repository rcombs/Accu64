#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp/rdp_vi.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "scratch_code.h"
#include "vi_refill_victim_layout.h"

#include <rdk.h>

enum {
    ID = 1582, SHORT_ID = 1583, MAGIC = 0x56525631, /* VRV1 */
    START = 1160, STEP = 8, AGES = 17, PASSES = 2,
    DIRTY = 1, RESIDENT = 2, STATES = 3,
    MODES = 2, GAPS = 2, REPEATS = 2,
    ARMS = MODES * GAPS * STATES * AGES * REPEATS, ROWS = PASSES * ARMS,
    SHORT_START = 1232, SHORT_STEP = 32, SHORT_LATE = SHORT_START + SHORT_STEP,
    SHORT_AGES = 2, SHORT_STATES = 2,
    SCAN = 0x560000, WIDTH = 320, HEIGHT = 240, WORDS = WIDTH * HEIGHT / 2,
    CONTROL = 0x13016, H_START = 0x006c02ec, V_VISIBLE = 0x002501ff, V_EMPTY = 0x03ff0000,
    GUARD = 0x2f315c67, COLOR = 0x39cf39cf,
};
enum { BAD_SETUP = 1, BAD_EDGE = 2, BAD_TIME = 4, BAD_TAG = 8, BAD_DATA = 16, BAD_PEER = 32, BAD_MATCH = 64 };

struct read { uint32_t lo, beam, hi; };
struct edge { struct read last, first; };
struct interval { uint32_t open, close; };
struct live {
    struct edge edge, after;
    uint32_t gate, prime_open, prime_close, prime_value;
    struct interval load[3];
    uint32_t value[3], ordered, pre[3], post[3], completed;
    uint32_t origin, cause_lo, cause_hi, cause_clear, cause_rise, open_pair[2];
};
struct row {
    uint32_t visit, visible, gap, state, age, flags, ri_before, ri_after, backing;
    struct live sample;
};
struct packet {
    uint32_t magic, version, stride, expected, completed, flags, elapsed;
    uint32_t code, pc[3], demand, victim, prime, scan;
    uint32_t beam, h_start, v_visible, v_empty, prime_lead, start, step, ages;
    uint32_t scan_guard[2];
    struct row rows[ROWS];
};

#define LIVE (*(struct live *)ACCU_SCRATCH(cache_pressure_live))
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define PHYS(addr) ((addr) & 0x1fffffffu)
#define DATA_INDEX(addr) ((addr) & 0x1fffu)
#define PRIME_CACHED (0x80000000u | PHYS(VRV_PRIME))

_Static_assert(sizeof LIVE <= ACCU_cache_pressure_live_BYTES &&
               VRV_CODE_BYTES <= ACCU_cache_pressure_code_BYTES &&
               sizeof PACKET + 64 <= ACCU_probe_packet_BYTES &&
               offsetof(struct packet, rows) == 100 &&
               sizeof(struct row) == 196 &&
               offsetof(struct live, edge) == VRV_EDGE &&
               offsetof(struct live, after) == VRV_AFTER &&
               offsetof(struct live, gate) == VRV_GATE &&
               offsetof(struct live, load) == VRV_STAMPS &&
               offsetof(struct live, value) == VRV_VALUES &&
               offsetof(struct live, ordered) == VRV_ORDERED &&
               offsetof(struct live, pre) == VRV_PRE_TAGS &&
               offsetof(struct live, post) == VRV_POST_TAGS &&
               offsetof(struct live, completed) == VRV_COMPLETE &&
               offsetof(struct live, origin) == VRV_ORIGIN &&
               offsetof(struct live, cause_lo) == VRV_CAUSE_LO &&
               offsetof(struct live, cause_rise) == VRV_CAUSE_RISE &&
               offsetof(struct live, open_pair) == VRV_OPEN_PAIR,
               "VRV1 packet and fixed scratch layout");
_Static_assert(DATA_INDEX(VRV_CACHED) == DATA_INDEX(VRV_CACHED + VRV_ALIAS) &&
               DATA_INDEX(PRIME_CACHED) + 16 <= DATA_INDEX(ACCU_SCRATCH_BASE + ACCU_cache_pressure_live_OFFSET) &&
               ((VRV_CACHED ^ PRIME_CACHED) & ~0x7ffu) == 0,
               "The demand and same-page prime occupy disjoint D-cache indices from the observer");
ACCU_SCRATCH_BEFORE(cache_pressure_code, cache_pressure_live);

extern const uint32_t accu_vi_refill_victim_image[];
extern const uint32_t accu_vi_refill_victim_pcs[3];

static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const ri = (void *)0xa4700010u;
static volatile uint32_t *const mi_mask = (void *)0xa430000cu;
static uint32_t saved_mask;
static const uintptr_t lines[] = {
    VRV_CACHED, VRV_CACHED + 16, VRV_CACHED + 32, PRIME_CACHED,
    VRV_CACHED + VRV_ALIAS, VRV_CACHED + VRV_ALIAS + 16, VRV_CACHED + VRV_ALIAS + 32,
};

static uint32_t seed(uintptr_t addr, unsigned word)
{
    return (uint32_t)addr ^ (0x351fd6acu + word * 0x01030507u);
}

static void setup_data(volatile uint32_t *scan)
{
    for (unsigned i = 0; i < sizeof lines / sizeof *lines; ++i) {
        data_cache_hit_writeback_invalidate((void *)lines[i], 16);
        volatile uint32_t *const ram = UncachedAddr((void *)lines[i]);
        for (unsigned word = 0; word < 4; ++word)
            ram[word] = seed(lines[i], word);
    }
    data_cache_hit_writeback_invalidate((void *)(0x80000000u | (SCAN - 16)), WORDS * 4 + 32);

    for (unsigned i = 0; i < WORDS; ++i)
        scan[i + 1] = COLOR;
    scan[0] = scan[WORDS + 1] = GUARD;
    __asm__ volatile("sync" ::: "memory");
}

static bool configure_video(bool visible)
{
    static const uint32_t setup[] = {
        0, SCAN, WIDTH, VRV_BEAM, 0, 0x03e52239, 525, 3093,
        0x0c150c15, H_START, V_EMPTY, 0x000e0204, 512, 1024,
    };
    accu_vi_stop_scanout();
    for (unsigned i = 1; i < sizeof setup / sizeof *setup; ++i)
        if (i != 4)
            vi[i] = setup[i];
    return accu_vi_start_scanout(CONTROL, H_START, visible ? V_VISIBLE : V_EMPTY);
}

static void restore(void)
{
    accu_probe_restore_video();
    uint32_t command = 0;
    for (unsigned i = 0; i < 6; ++i)
        command |= (saved_mask & (1u << i) ? 2u : 1u) << (2 * i);
    *mi_mask = command;
}

static bool phase_row(const struct row *r)
{
    return r->state != RESIDENT && !r->gap && (r->age == SHORT_START || r->age == SHORT_LATE);
}

static bool tag_is(uint32_t tag, uintptr_t addr)
{
    return (tag & 0x0fffffc0u) == ((PHYS(addr) & 0x1ffff000u) >> 4 | 0xc0);
}

static bool edge_ok(const struct edge *e, unsigned line)
{
    return (e->last.beam & 0x3fe) == line - 2 && (e->first.beam & 0x3fe) == line &&
           e->last.hi - e->last.lo < 128 && e->first.hi - e->first.lo < 128 &&
           e->first.hi - e->last.lo < 192;
}

/* Verify the victim selected for replacement. Even a refill from the intended
 * page can have a different cost if the displaced line differs. */
static unsigned inspect(struct row *r)
{
    const struct live *const s = &r->sample;
    unsigned flags = 0;
    if (!s->completed || !edge_ok(&s->edge, VRV_BEAM) || !edge_ok(&s->after, VRV_BEAM + 2) ||
        s->after.last.lo - s->edge.first.hi < 2700 ||
        s->after.first.hi - s->edge.last.lo > 3250)
        flags |= BAD_EDGE;
    uint32_t edge = s->edge.last.lo + (s->edge.first.hi - s->edge.last.lo) / 2;
    unsigned prime_lead = VRV_PRIME_LEAD, opening_delay = 0, opening_slack = 16;
    if (phase_row(r)) {
        /* The first two reads are three CPU clocks apart. The opening
           read is eight clocks after the first, on the same Count half. */
        const unsigned half = s->open_pair[1] - s->open_pair[0] - 1;
        const unsigned phase = (2 * ((s->load[0].open - s->origin) % 3) + half) % 6;
        if ((s->cause_clear & 0x400) || !(s->cause_rise & 0x400) ||
            s->cause_hi - s->cause_lo > 8 || s->cause_lo - s->edge.last.lo > 160 ||
            s->edge.first.hi - s->cause_hi > 64 || s->load[0].open - s->open_pair[0] != 4 ||
            half > 1 || phase != VRV_PHASE)
            flags |= BAD_TIME;
        edge = s->cause_lo + (s->cause_hi - s->cause_lo) / 2;
        prime_lead = VRV_PHASE_PRIME_LEAD;
        opening_delay = VRV_PHASE_SETTLE;
        opening_slack = 2;
    }

    if (s->gate != edge + r->age || s->prime_open - (s->gate - prime_lead) > 16 ||
        s->prime_close - s->prime_open >= prime_lead || s->load[0].open - s->gate - opening_delay > opening_slack ||
        s->load[0].open - s->prime_close > prime_lead ||
        s->ordered - s->load[2].close > 128 || s->after.last.lo - s->ordered > 3000)
        flags |= BAD_TIME;
    if (s->prime_value != seed(PRIME_CACHED, 0))
        flags |= BAD_DATA;
    for (unsigned i = 0; i < 3; ++i) {
        const uintptr_t addr = VRV_CACHED + 16 * i;

        if (!tag_is(s->pre[i], addr + (r->state == RESIDENT ? 0 : VRV_ALIAS)) ||
            !tag_is(s->post[i], addr))
            flags |= BAD_TAG;
        if (s->value[i] != (seed(addr, 0) ^ 0xabcd))
            flags |= BAD_DATA;
        const unsigned gap = i == 1 ? r->gap / 2 : 0;
        if (s->load[i].close - s->load[i].open >= 128 ||
            (i && s->load[i].open - s->load[i - 1].close - gap > 16))
            flags |= BAD_TIME;
    }

    for (unsigned i = 0; i < sizeof lines / sizeof *lines; ++i) {
        volatile uint32_t *const ram = UncachedAddr((void *)lines[i]);
        for (unsigned j = 0; j < 4; ++j) {
            uint32_t expected = seed(lines[i], j);
            if (lines[i] == VRV_CACHED + VRV_ALIAS && j == 1) {
                r->backing = ram[j];
                if (r->state == DIRTY)
                    expected = VRV_DIRTY_VALUE;
                if (r->backing != expected)
                    flags |= BAD_DATA;
                ram[j] = seed(lines[i], j);
            } else if (ram[j] != expected) {
                flags |= BAD_DATA;
            }
        }
    }

    if (!(r->ri_before & 0x20000u) || ((r->ri_before ^ r->ri_after) & ~0x10000u))
        flags |= BAD_PEER;
    return flags;
}

static bool common_age(const struct live *a, uint32_t stamp_a, const struct live *b, uint32_t stamp_b)
{
    return stamp_a - a->cause_hi <= stamp_b - b->cause_lo &&
           stamp_b - b->cause_hi <= stamp_a - a->cause_lo;
}

static void score(struct packet *p, unsigned mode_rows)
{
    for (unsigned i = 0; i < p->completed; ++i) {
        struct row *const r = &p->rows[i];
        const struct live *const s = &r->sample;
        if (r->state == RESIDENT) {
            for (unsigned j = 0; j < 3; ++j)
                (void)accu_timing_in_range(s->load[j].close - s->load[j].open, 2, 2);
            continue;
        }

        if (!r->visible) {
            /* The quiet first return has the same band with either victim.
               The adjacent successor exposes the write buffer wait (§4.9). */
            (void)accu_timing_in_range(s->load[0].close - s->load[0].open, 18, 19);
            const unsigned second = r->state == DIRTY ? (r->gap ? 25 : 33) : 18;
            (void)accu_timing_in_range(s->load[1].close - s->load[1].open, second, second + 1);
            (void)accu_timing_in_range(s->load[2].close - s->load[2].open, 18, 19);
        } else if (phase_row(r)) {
            /* The reciprocal sweep reverses both video blocks. Pair each
               repeat with its corresponding empty-window visit. */
            const unsigned off_index = r->visit ? i + mode_rows : i - mode_rows;
            const struct live *const off = &p->rows[off_index].sample;
            if (!common_age(s, s->load[0].open, off, off->load[0].open) ||
                !common_age(s, s->prime_close, off, off->prime_close)) {
                r->flags |= BAD_MATCH;
                p->flags |= BAD_MATCH;
                continue;
            }
            const int32_t first = (int32_t)(s->load[0].close - s->load[0].open) -
                                  (int32_t)(off->load[0].close - off->load[0].open);
            const int32_t second = (int32_t)(s->load[1].close - s->load[1].open) -
                                   (int32_t)(off->load[1].close - off->load[1].open);
            const int32_t third = (int32_t)(s->load[2].close - s->load[2].open) -
                                  (int32_t)(off->load[2].close - off->load[2].open);
            const int32_t tail = (int32_t)(s->load[2].close - s->load[0].close) -
                                 (int32_t)(off->load[2].close - off->load[0].close);
            const bool early = r->age == SHORT_START;
            const bool dirty_second = early && r->state == DIRTY;
            const bool clean_third = early && r->state != DIRTY;
            (void)accu_timing_in_range(first, early ? -1 : 4, early ? 1 : 24);
            (void)accu_timing_in_range(tail, early ? 10 : -2, early ? 24 : 2);
            /* With the first refill still unaffected at +1232, the dirty
               victim's write-buffer wait precedes the second return
               (VR4300 UM §§4.9, 11.3.2). These bounds grade which observed
               interval carries the extra scanout cost in both BANKs. */
            (void)accu_timing_in_range(second, dirty_second ? 17 : -2, dirty_second ? 25 : 2);
            (void)accu_timing_in_range(third, clean_third ? 10 : -2, clean_third ? 17 : 2);
        }
    }
}

static void run_scope(struct accu_result *result, bool compact)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_EXPANSION);
        return;
    }

    const uint32_t start = TICKS_READ();
    uint32_t origin;
    if (accu_refresh_devices_busy() || !accu_guard_rcp_origin(&origin)) {
        accu_exact(result, BAD_PEER, 0);
        return;
    }
    accu_probe_save_video();
    saved_mask = *mi_mask;
    accu_on_cleanup(restore);
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    *mi_mask = 0x595; /* Deliver VI to IP2 while CPU interrupt dispatch is disabled. */

    struct packet *const p = &PACKET;
    const unsigned states = compact ? SHORT_STATES : STATES;
    const unsigned gaps = compact ? 1 : GAPS;
    const unsigned passes = compact ? 1 : PASSES;
    const unsigned repeats = compact ? 1 : REPEATS;
    void *const code = ACCU_SCRATCH(cache_pressure_code);
    memset(p, 0, offsetof(struct packet, rows));
    p->magic = MAGIC;
    p->version = compact ? 4 : 5;
    p->stride = sizeof(struct row);
    p->code = (uintptr_t)code;

    for (unsigned i = 0; i < 3; ++i)
        p->pc[i] = p->code + accu_vi_refill_victim_pcs[i];
    p->demand = PHYS(VRV_CACHED);
    p->victim = PHYS(VRV_CACHED + VRV_ALIAS);
    p->prime = PHYS(VRV_PRIME);
    p->scan = SCAN;
    p->beam = VRV_BEAM;
    p->h_start = H_START;
    p->v_visible = V_VISIBLE;
    p->v_empty = V_EMPTY;
    p->prime_lead = compact ? VRV_PHASE_PRIME_LEAD : VRV_PRIME_LEAD;
    p->start = compact ? SHORT_START : START;
    p->step = compact ? SHORT_STEP : STEP;
    p->ages = compact ? SHORT_AGES : AGES;

    const unsigned mode_arms = states * gaps * p->ages;
    const unsigned arms = MODES * mode_arms;
    p->expected = arms * passes * repeats;
    volatile uint32_t *const scan = (void *)(0xa0000000u | (SCAN - 4));
    setup_data(scan);
    accu_install_code(code, accu_vi_refill_victim_image, VRV_CODE_BYTES);
    void (*const sample)(struct live *, unsigned, unsigned) = code;

    unsigned last_mode = MODES;
    for (unsigned visit = 0; visit < passes; ++visit) {
        for (unsigned i = 0; i < arms * repeats; ++i) {
            const unsigned cell = visit ? arms - 1 - i / repeats : i / repeats;
            const unsigned mode = cell / mode_arms;
            if (mode != last_mode && !configure_video(mode)) {
                p->flags |= BAD_SETUP;
                goto done;
            }
            last_mode = mode;
            struct row *const r = &p->rows[p->completed++];
            *r = (struct row){
                .visit = visit, .visible = mode, .gap = (cell / states % gaps) * VRV_GAP_NOPS,
                .state = cell % states, .age = p->start + (cell / (states * gaps) % p->ages) * p->step,
                .ri_before = *ri,
            };
            LIVE.completed = 0;
            LIVE.origin = origin;
            LIVE.cause_lo = LIVE.cause_hi = LIVE.cause_clear = LIVE.cause_rise = 0;
            LIVE.open_pair[0] = LIVE.open_pair[1] = 0;
            sample(&LIVE, r->age, r->state | (r->gap ? VRV_GAP_FLAG : 0) | (phase_row(r) ? VRV_PHASE_FLAG : 0));
            r->ri_after = *ri;
            r->sample = LIVE;
            r->flags = inspect(r);
            p->flags |= r->flags;
            if (!LIVE.completed)
                goto done;
        }
    }
done:
    p->scan_guard[0] = scan[0];
    p->scan_guard[1] = scan[WORDS + 1];

    if (scan[0] != GUARD || scan[WORDS + 1] != GUARD || scan[1] != COLOR || scan[WORDS] != COLOR)
        p->flags |= BAD_DATA;
    if (accu_refresh_devices_busy() || (last_mode < MODES &&
        (vi[0] != CONTROL || vi[1] != SCAN || vi[2] != WIDTH ||
         vi[9] != H_START || vi[10] != (last_mode ? V_VISIBLE : V_EMPTY))))
        p->flags |= BAD_PEER;
    p->elapsed = TICKS_READ() - start;
    C0_WRITE_STATUS(status);

    if (!p->flags && p->completed == p->expected)
        score(p, mode_arms * repeats);
    if (p->flags)
        accu_exact(result, p->flags, 0);
    else
        accu_exact(result, p->completed, p->expected);
    accu_probe_capture(compact ? SHORT_ID : ID, p,
                       offsetof(struct packet, rows) + p->completed * sizeof(struct row));
}

static void run(struct accu_result *result) { run_scope(result, false); }
static void run_compact(struct accu_result *result) { run_scope(result, true); }

ACCU_TEST_TABLE(accu_vi_refill_victim_tests) = {
    ACCU_ON_DEMAND(ID, "vi.same-page-refill-victim-interval", run,
                   .expansion = true, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI | ACCU_TEST_RCP_PHASE_ENTRY),
    ACCU_EXPANSION_TEST(SHORT_ID, "vi.same-page-refill-victim-edge (Count)", run_compact,
                        .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI | ACCU_TEST_RCP_PHASE_ENTRY),
    {0},
};
