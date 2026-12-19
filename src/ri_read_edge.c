#include "count_phase.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "refresh_hw.h"
#include "ri_read_edge_layout.h"
#include "scratch_code.h"

#include <libdragon.h>
#include <stddef.h>

enum {
    ID = 1588, MAGIC = 0x52524531, /* RRE1 */
    RI_REFRESH = 0xa4700010u, RI_SELECT = 0xa470000cu,
    VI_BASE = 0xa4400000u, NORMAL = 3093, SHORT = 2047,
    RESIDENT = 0, REFRESH_ONE, REFRESH_TWO, SELECT_ONE, SELECT_TWO, SOURCES,
    SCHEDULES = 2, HALVES = 2, PHASES = 3, PASSES = 6,
    CELLS = SOURCES * SCHEDULES * HALVES, ROWS = CELLS * PASSES,
    EDGE_COUNT = 96, SETTINGS = 2, SHOT_GATES = 7, SHOT_REPEATS = 6,
    SHOTS = SHOT_GATES * SHOT_REPEATS * 2, EDGE_AGE = 160,
    BAD_SETUP = 1, BAD_TAG = 2, BAD_VALUE = 4, BAD_COUNT = 8, BAD_EDGE = 16, BAD_MATCH = 32,
};

struct read { uint32_t lo, word, hi; };
struct live {
    uint32_t addr[2], phase, age;
    uint32_t stamp[6], value[2], used[2], edge[2], anchored;
    uint32_t i_pre[RRE_I_LINES], i_post[RRE_I_LINES], d_pre, d_post, saved[2];
};
struct row {
    uint32_t pass, source, adjacent, half, phase, clocks, flags;
    struct live live;
};
struct edge {
    struct read reads[3];
    uint32_t captured, tag;
};
struct shot {
    uint32_t port, gate;
    struct read load, confirm;
    uint32_t sham, visit, slot;
    struct edge anchor;
};
struct packet {
    uint32_t magic, version, count, complete, flags, stride, elapsed;
    uint32_t code, body, poll_lw, shot_lw, live, seed;
    uint32_t refresh, select, refresh_after, select_after, busy_before, busy_after;
    uint32_t normal_h, other_h, leap, quiet_vi, saved_h, saved_leap, restored_h, restored_leap;
    uint32_t edge_count[SETTINGS], shots, shot_stride, edge_stride;
    struct row rows[ROWS];
    struct edge edges[SETTINGS][EDGE_COUNT];
    struct shot shot[SHOTS];
};

#define LIVE (*(struct live *)ACCU_SCRATCH(isolated_fill_live))
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define SEED (*(volatile uint32_t *)ACCU_SCRATCH(cache_pressure_sink))
#define PC(symbol) (RRE_CODE + 4 * ((symbol) - rre_image))

extern const uint32_t rre_image[], rre_body[], rre_poll[], rre_poll_lw[], rre_shot[], rre_shot_lw[], rre_end[];
static volatile uint32_t *const vi = (void *)VI_BASE;
static const int8_t offsets[SHOT_GATES] = {-48, -32, -16, 0, 16, 32, 48};

_Static_assert(RRE_CODE == ACCU_SCRATCH_BASE + ACCU_cache_pressure_code_OFFSET &&
               RRE_LIVE == ACCU_SCRATCH_BASE + ACCU_isolated_fill_live_OFFSET &&
               RRE_DATA == ACCU_SCRATCH_BASE + ACCU_cache_pressure_sink_OFFSET &&
               (RRE_CODE & 31) == 0 && (RRE_DATA & 15) == 0 &&
               (RRE_LIVE & 0x1fff) + sizeof(LIVE) <= (RRE_DATA & 0x1fff) &&
               sizeof(struct shot) <= ACCU_isolated_fill_live_BYTES &&
               sizeof(PACKET) + 64 <= ACCU_probe_packet_BYTES, "RRE1 fixed scratch layout");
_Static_assert(offsetof(struct live, stamp) == RRE_STAMP && offsetof(struct live, edge) == RRE_ANCHOR &&
               offsetof(struct live, i_pre) == RRE_IPRE && offsetof(struct live, saved) == RRE_SAVED &&
               offsetof(struct edge, captured) == RRE_EDGE_CAT && offsetof(struct edge, tag) == RRE_EDGE_TAG &&
               sizeof(struct read) == RRE_EDGE_READ_BYTES && offsetof(struct shot, load) == RRE_SHOT_TEST &&
               offsetof(struct shot, confirm) == RRE_SHOT_CONFIRM && offsetof(struct shot, sham) == RRE_SHOT_CONTROL &&
               sizeof(struct row) == 144 && sizeof(struct edge) == 44 && sizeof(struct shot) == 88 &&
               offsetof(struct packet, rows) == 128, "RRE1 sampler and packet layout");

static bool tag_is(uint32_t raw, uintptr_t address, uint32_t state)
{
    return (raw & 0x0fffffc0u) == (((address & 0x1ffff000u) >> 4) | state);
}

static uint32_t expected(uint32_t port)
{
    if (port == RI_REFRESH)
        return PACKET.refresh;
    return port == RI_SELECT ? PACKET.select : SEED;
}

static bool valid_read(uint32_t port, uint32_t value)
{
    const uint32_t differ = port == RI_REFRESH ? RRE_BANK : 0;
    return !((expected(port) ^ value) & ~differ);
}

static void patch(bool adjacent)
{
    const uint32_t nop = 0, and_first = 0x00587024, and_second = 0x00787824;
    volatile uint32_t *const body = UncachedAddr((void *)(RRE_CODE + RRE_BODY));
    /* LW v0,0(a2) and LW v1,0(a3). AND t6/v0 and t7/v1 use the
       same mask register. The independent slot is an explicit NOP. */
    body[0] = 0x8cc20000;
    body[1] = adjacent ? and_first : nop;
    body[2] = adjacent ? nop : and_first;
    body[3] = 0x8ce30000;
    body[4] = adjacent ? and_second : nop;
    body[5] = adjacent ? nop : and_second;
    __asm__ volatile("sync" ::: "memory");
    inst_cache_hit_invalidate((void *)(RRE_CODE + RRE_BODY), 32);
}

static unsigned inspect(struct row *r, uint32_t origin)
{
    const struct live *const s = &r->live;
    unsigned flags = 0;
    for (unsigned i = 0; i < RRE_I_LINES; ++i) {
        const uintptr_t address = RRE_CODE + RRE_I_FIRST + i * 32;
        if (!tag_is(s->i_pre[i], address, 0x80) || !tag_is(s->i_post[i], address, 0x80))
            flags |= BAD_TAG;
    }
    if (!tag_is(s->d_pre, RRE_DATA, 0xc0) || !tag_is(s->d_post, RRE_DATA, 0xc0))
        flags |= BAD_TAG;
    for (unsigned i = 0; i < 2; ++i)
        if (!valid_read(s->addr[i], s->value[i]) || s->used[i] != (s->value[i] & RRE_BANK))
            flags |= BAD_VALUE;
    if (!accu_count_phase_cycles(s->stamp, &r->clocks) || s->stamp[1] - s->stamp[0] != 1 + r->half)
        flags |= BAD_COUNT;
    if (!s->anchored || s->stamp[2] - s->edge[1] < s->age || s->stamp[2] - s->edge[1] - s->age >= 48 ||
        s->edge[1] - s->edge[0] > 96)
        flags |= BAD_EDGE;
    const unsigned phase = 2 * ((s->stamp[2] - origin) % PHASES) + r->half;
    if (phase != s->phase)
        flags |= BAD_COUNT;
    r->phase = phase % PHASES;
    return flags;
}

static void measure(struct row *r, unsigned pass, unsigned cell, uint32_t origin)
{
    const unsigned half = cell % HALVES, adjacent = cell / HALVES % SCHEDULES;
    const unsigned source = cell / (HALVES * SCHEDULES);
    const uint32_t first[] = {RRE_DATA, RI_REFRESH, RI_REFRESH, RI_SELECT, RI_SELECT};
    const uint32_t second[] = {RRE_DATA, RRE_DATA, RI_REFRESH, RRE_DATA, RI_SELECT};
    *r = (struct row){.pass = pass, .source = source, .adjacent = adjacent, .half = half};
    patch(adjacent);
    LIVE = (struct live){
        .addr = {first[source], second[source]}, .phase = 2 * (pass % PHASES) + half,
        .age = EDGE_AGE + 2 * (pass % PHASES),
    };
    ((void (*)(struct live *, uint32_t))RRE_CODE)(&LIVE, origin);
    r->live = LIVE;
    r->flags = inspect(r, origin);
}

static bool edge_valid(const struct edge *e)
{
    if (!e->captured || !tag_is(e->tag, PACKET.poll_lw, 0x80))
        return false;
    for (unsigned i = 0; i < 3; ++i)
        if (!valid_read(RI_REFRESH, e->reads[i].word) || e->reads[i].hi - e->reads[i].lo > 64)
            return false;
    return !((e->reads[0].word ^ e->reads[1].word) & RRE_BANK) &&
           ((e->reads[1].word ^ e->reads[2].word) & RRE_BANK) &&
           e->reads[1].lo - e->reads[0].hi < 96 && e->reads[2].lo - e->reads[1].hi < 96;
}

static void observe_edge(struct edge *e)
{
    struct edge *const scratch = (void *)&LIVE;
    scratch->captured = 0;
    ((void (*)(struct edge *))PC(rre_poll))(scratch);
    *e = *scratch;
}

static bool collect(unsigned setting)
{
    for (unsigned i = 0; i < EDGE_COUNT; ++i) {
        struct edge *const e = &PACKET.edges[setting][i];
        observe_edge(e);
        ++PACKET.edge_count[setting];
        if (!edge_valid(e))
            return false;
        if (i) {
            const struct edge *const previous = e - 1;
            if (!(RRE_BANK & (previous->reads[2].word ^ e->reads[2].word)) ||
                e->reads[1].lo - previous->reads[2].hi > 16000)
                return false;
        }
    }
    return true;
}

static bool shot(unsigned visit, unsigned slot, bool sham)
{
    struct shot *const s = &PACKET.shot[PACKET.shots++];
    struct shot *const scratch = (void *)&LIVE;
    *s = (struct shot){.port = sham ? RRE_DATA : RI_REFRESH, .sham = sham, .visit = visit, .slot = slot};
    observe_edge(&s->anchor);
    if (!edge_valid(&s->anchor))
        return false;
    /* 3093+1 video clocks are approximately 2979 Count at NTSC.
       The gate uses an observed aperture, so retain both raw bounds. */
    const struct read *const old = &s->anchor.reads[1], *const fresh = &s->anchor.reads[2];
    s->gate = old->lo + (fresh->hi - old->lo) / 2 + 2979 + offsets[slot];
    scratch->port = s->port;
    scratch->gate = s->gate;
    ((void (*)(struct shot *))PC(rre_shot))(scratch);
    s->load = scratch->load;
    s->confirm = scratch->confirm;
    return valid_read(s->port, s->load.word) && valid_read(RI_REFRESH, s->confirm.word) &&
           s->load.lo - s->gate < 32 && s->load.hi - s->load.lo < 64 &&
           s->confirm.lo - s->gate - RRE_SHOT_DELAY < 32 && s->confirm.hi - s->confirm.lo < 64;
}

static const struct row *cell_at(unsigned pass, unsigned source, unsigned adjacent, unsigned half)
{
    const unsigned cell = (source * SCHEDULES + adjacent) * HALVES + half;
    return &PACKET.rows[pass * CELLS + (pass & 1 ? CELLS - 1 - cell : cell)];
}

static bool matched(const struct row *a, const struct row *b)
{
    const struct live *const x = &a->live, *const y = &b->live;
    return a->half == b->half && a->phase == b->phase &&
           x->stamp[2] - x->edge[1] <= y->stamp[2] - y->edge[0] &&
           y->stamp[2] - y->edge[1] <= x->stamp[2] - x->edge[0];
}

static void score_edges(struct accu_result *result)
{
    for (unsigned setting = 0; setting < SETTINGS; ++setting) {
        const int32_t line = setting ? 1972 : 2979;
        int32_t longest = 0;
        for (unsigned i = 1; i < EDGE_COUNT; ++i) {
            const struct read *const previous = PACKET.edges[setting][i - 1].reads;
            const struct read *const current = PACKET.edges[setting][i].reads;
            const int32_t lo = current[1].lo - previous[2].hi;
            const int32_t hi = current[2].hi - previous[1].lo;
            const int32_t lines = (lo + hi + line) / (2 * line);
            /* Score opportunities, allowing an observed edge to miss a
               line. The raw poll aperture is part of this interval. */
            const int32_t target = (lines > 0 ? lines : 1) * line;
            accu_timing_overlaps(2 * lo, 2 * hi, 2 * target - 64, 2 * target + 64);
            if (hi > longest)
                longest = hi;
        }
        if (!setting)
            accu_timing_check(result, 2 * longest, 4 * line - 96, 32000);
    }
}

static void score(struct accu_result *result)
{
    static const int8_t port_clocks[SOURCES] = {0, 21, 42, 21, 42};
    for (unsigned i = 0; i < ROWS; ++i) {
        const struct row *const r = &PACKET.rows[i];
        /* U10504EJ7V0UM00 §4.6.5 and Figure 4-17 describe one extra
           clock for an immediate cached use. RI bus service is measured. */
        const int32_t expected_clocks = RRE_SLOTS + 2 + 2 * r->adjacent + port_clocks[r->source];
        accu_timing_check(result, r->clocks, expected_clocks, expected_clocks + (r->source != RESIDENT));
        /* The original SRU1 aperture is in whole Count ticks. Use CPU
           clocks as the result row's common unit. */
        accu_timing_check(result, 2 * (r->live.edge[1] - r->live.edge[0]), 60, 64);
    }
    for (unsigned source = 1; source < SOURCES; ++source)
        for (unsigned half = 0; half < HALVES; ++half) {
            unsigned common = 0;
            for (unsigned pass = 0; pass < PASSES; ++pass) {
                const struct row *const dependent = cell_at(pass, source, 1, half);
                for (unsigned other = 0; other < PASSES; ++other) {
                    const struct row *const separated = cell_at(other, source, 0, half);
                    if (matched(dependent, separated)) {
                        common |= 1u << dependent->phase;
                        const unsigned upper = source == REFRESH_ONE || source == SELECT_ONE ? 2 : 3;
                        accu_timing_check(result, (int32_t)(dependent->clocks - separated->clocks), 2, upper);
                        break;
                    }
                }
            }
            if (!common)
                PACKET.flags |= BAD_MATCH;
        }
    score_edges(result);
}

static void restore(void)
{
    accu_probe_restore_video();
    PACKET.restored_h = vi[7];
    PACKET.restored_leap = vi[8];
}

static void finish(struct accu_result *result)
{
    PACKET.elapsed = TICKS_READ() - PACKET.elapsed;
    if (PACKET.restored_h != PACKET.saved_h || PACKET.restored_leap != PACKET.saved_leap)
        PACKET.flags |= BAD_SETUP;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, PACKET.flags, 0);
        if (!PACKET.flags) {
            score(result);
            if (PACKET.flags)
                accu_exact(result, PACKET.flags, 0);
        }
    }
    accu_probe_capture(ID, &PACKET, sizeof PACKET);
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t start = TICKS_READ();
    memset(&PACKET, 0, sizeof PACKET);
    PACKET.magic = MAGIC;
    PACKET.version = 2;
    PACKET.count = ROWS;
    PACKET.stride = sizeof(struct row);
    PACKET.edge_stride = sizeof(struct edge);
    PACKET.shot_stride = sizeof(struct shot);
    PACKET.elapsed = start;
    PACKET.code = RRE_CODE;
    PACKET.body = PC(rre_body);
    PACKET.poll_lw = PC(rre_poll_lw);
    PACKET.shot_lw = PC(rre_shot_lw);
    PACKET.live = RRE_LIVE;
    PACKET.seed = RRE_DATA;
    PACKET.saved_h = vi[7];
    PACKET.saved_leap = vi[8];
    PACKET.busy_before = accu_refresh_devices_busy();
    PACKET.refresh = refresh_read(RI_REFRESH);
    PACKET.select = refresh_read(RI_SELECT);
    if (PACKET.busy_before || !(PACKET.refresh & RRE_ENABLE)) {
        PACKET.flags |= BAD_SETUP;
        accu_exact(result, PACKET.flags, 0);
        accu_probe_capture(ID, &PACKET, sizeof PACKET);
        return;
    }

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_probe_save_video();
    accu_on_cleanup(restore);
    accu_after_cleanup(finish);
    if (!accu_probe_quiet_ntsc_video() ||
        4 * (rre_end - rre_image) > ACCU_cache_pressure_code_BYTES) {
        PACKET.flags |= BAD_SETUP;
        return;
    }
    PACKET.quiet_vi = vi[0];
    PACKET.normal_h = vi[7];
    PACKET.leap = vi[8];
    if (PACKET.quiet_vi || PACKET.normal_h != NORMAL || PACKET.leap != 0x0c150c15 ||
        vi[9] || vi[10] != 0x03ff0000) {
        PACKET.flags |= BAD_SETUP;
        return;
    }

    SEED = 0x7651a42d;
    accu_install_code((void *)RRE_CODE, rre_image, 4 * (rre_end - rre_image));
    for (unsigned pass = 0; pass < PASSES; ++pass)
        for (unsigned i = 0; i < CELLS; ++i) {
            const unsigned cell = pass & 1 ? CELLS - 1 - i : i;
            struct row *const r = &PACKET.rows[PACKET.complete++];
            measure(r, pass, cell, start);
            PACKET.flags |= r->flags;
        }
    if (!collect(0)) {
        PACKET.flags |= BAD_EDGE;
        goto done;
    }
    for (unsigned v = 0; v < SHOT_REPEATS; ++v)
        for (unsigned i = 0; i < SHOT_GATES; ++i) {
            const unsigned slot = v & 1 ? SHOT_GATES - 1 - i : i;
            if (!shot(v, slot, v & 1) || !shot(v, slot, !(v & 1))) {
                PACKET.flags |= BAD_EDGE;
                goto done;
            }
        }
    refresh_write(VI_BASE + 28, SHORT);
    PACKET.other_h = vi[7];
    if (PACKET.other_h != SHORT || vi[8] != PACKET.leap)
        PACKET.flags |= BAD_SETUP;
    else if (!collect(1))
        PACKET.flags |= BAD_EDGE;
done:
    PACKET.busy_after = accu_refresh_devices_busy();
    PACKET.refresh_after = refresh_read(RI_REFRESH);
    PACKET.select_after = refresh_read(RI_SELECT);
    if (PACKET.busy_after || ((PACKET.refresh ^ PACKET.refresh_after) & ~RRE_BANK) ||
        PACKET.select != PACKET.select_after)
        PACKET.flags |= BAD_SETUP;
}

ACCU_TEST_TABLE(accu_ri_read_edge_tests) = {
    {ID, "ri.refresh-read-and-bank-edge (CPU clocks)", test, .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI},
    {0},
};
