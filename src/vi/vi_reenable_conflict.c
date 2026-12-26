#include "vi_reenable_conflict_layout.h"

#include "accu64.h"
#include "fault.h"
#include "probe_capture.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "refresh_hw.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>
#include <stdint.h>

enum {
    ID = 4006, MAGIC = 0x56464331, /* VFC1 */
    PHASES = 6, ARMS = 4, STAGES = 3, CUTS = 5, ROWS = PHASES * ARMS * STAGES,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_TAG = 4, BAD_DATA = 8, BAD_REFRESH = 16,
    RECORDED = 1106, CONTROL = 1110, VRE_ROWS_OFFSET = 288, VRE_ROW_BYTES = 100,
    MASK = 0x1fff, SEED = 0x491eac16, UNWRITTEN = 0x829cb7a4, ENABLE = 0x20000,
};
enum { COMPLETE, AFTER_LOG, AFTER_DEMAND };

#define RI_REFRESH 0xa4700010u
#define CODE ACCU_SCRATCH(cache_pressure_code)
#define WORK ((struct vrc_work *)ACCU_SCRATCH(cache_pressure_live))
#define ADDRESS(index) (ACCU_SCRATCH_BASE + ACCU_PROBE_PACKET_OFFSET + VRE_ROWS_OFFSET + (index) * VRE_ROW_BYTES)
#define VICTIM (ACCU_SCRATCH_BASE + PRESS_LIVE_OFFSET + VRC_VICTIM)
/* Retain the VRE1 output addresses and use the start of its capture arena
   for this smaller packet. Neither destination overlaps the witness rows. */
#define PACKET ((struct vrc_packet *)UncachedAddr(ACCU_SCRATCH(probe_packet)))

struct vrc_work {
    uint32_t dest, origin, phase, stop, dirty, seed;
    uint32_t pre[4], post[4], open[3], cuts[CUTS][2], word, current, backing[2];
};

struct vrc_row {
    uint32_t arm, stage, phase, flags, edge[2], ri[2], clocks[CUTS], output[5];
    struct vrc_work work;
};

struct vrc_packet {
    uint32_t magic, version, stride, selector, count, flags, elapsed, origin;
    uint32_t code, first_store, reload, drain, victim, dest[2];
    struct vrc_row row[ROWS];
};

_Static_assert(sizeof(struct vrc_work) == VRC_WORK_BYTES &&
               offsetof(struct vrc_work, pre) == VRC_PRE && offsetof(struct vrc_work, post) == VRC_POST &&
               offsetof(struct vrc_work, open) == VRC_OPEN && offsetof(struct vrc_work, cuts) == VRC_CUTS &&
               offsetof(struct vrc_work, word) == VRC_WORD &&
               offsetof(struct vrc_work, current) == VRC_CURRENT &&
               offsetof(struct vrc_work, backing) == VRC_BACKING && offsetof(struct vrc_packet, row) == 60 &&
               sizeof(struct vrc_row) == 196 && sizeof(struct vrc_work) < VRC_VICTIM &&
               VRC_VICTIM + 32 <= VRC_FRAME && VRC_FRAME + 80 <= PRESS_LIVE_BYTES &&
               (ADDRESS(RECORDED) & MASK) == (VICTIM & MASK) + 8 &&
               (ADDRESS(CONTROL) & MASK) == (ADDRESS(RECORDED) & MASK) + 400 &&
               (ADDRESS(CONTROL) / 0x800) == (ADDRESS(RECORDED) / 0x800) &&
               VRE_ROW_BYTES * RECORDED > sizeof(struct vrc_packet) &&
               VRE_ROW_BYTES * CONTROL + VRE_ROWS_OFFSET + 32 <= ACCU_probe_packet_BYTES,
               "VFC1 fixture and capture layout");

extern const uint32_t vrc_image[], vrc_end[], vrc_first_store[], vrc_reload[], vrc_drain[];
typedef void vrc_worker(struct vrc_work *, void *);

static uint32_t tag(uintptr_t address)
{
    /* Index Load Tag reports valid for both clean and dirty lines.
       Check the backing words separately for the dirty writeback. */
    return ((address & 0x1ffff000) >> 4) | 0xc0;
}

static bool check_tags(const struct vrc_row *row, bool conflict)
{
    const struct vrc_work *const w = &row->work;
    for (unsigned i = 0; i < 2; ++i) {
        const uint32_t src = tag(VICTIM + 16 * i);
        const uint32_t dst = tag(w->dest + 8 * i);
        const uint32_t pre_out = conflict ? src : dst;
        const uint32_t post_src = conflict && !(i && row->stage == AFTER_DEMAND) ? dst : src;
        const uint32_t post_out = conflict ? post_src : dst;
        if ((w->pre[i] & 0x0fffffc0) != src || (w->pre[i + 2] & 0x0fffffc0) != pre_out ||
            (w->post[i] & 0x0fffffc0) != post_src || (w->post[i + 2] & 0x0fffffc0) != post_out)
            return false;
    }
    return true;
}

static bool check_clock_cuts(struct vrc_row *row)
{
    const struct vrc_work *const w = &row->work;
    const uint32_t half = w->open[1] - w->open[0] - 1;
    const uint32_t phase = (2 * ((w->open[2] - w->origin) % 3) + half) % PHASES;
    if (half > 1 || w->open[2] - w->open[0] != 4 || phase != w->phase)
        return false;

    const unsigned cuts = row->stage ? row->stage : CUTS;
    uint32_t previous = 0;
    for (unsigned i = 0; i < cuts; ++i) {
        const uint32_t close_half = w->cuts[i][1] - w->cuts[i][0] - 1;
        const uint32_t elapsed = w->cuts[i][0] - w->open[2];
        const uint32_t clocks = 2 * elapsed + close_half - half;
        if (close_half > 1 || elapsed > 256 || clocks <= previous || clocks > 512)
            return false;
        row->clocks[i] = clocks - previous;
        previous = clocks;
    }
    return true;
}

static void reset_lines(uint32_t *victim, uint32_t *output, bool dirty)
{
    data_cache_hit_writeback_invalidate(victim, 32);
    data_cache_hit_writeback_invalidate(output - 2, 32);
    volatile uint32_t *const a = UncachedAddr(victim);
    volatile uint32_t *const b = UncachedAddr(output);
    for (unsigned i = 0; i < 8; ++i)
        a[i] = dirty && (i == 0 || i == 5) ? UNWRITTEN : SEED;
    for (unsigned i = 0; i < 6; ++i)
        b[i] = UNWRITTEN;
    __asm__ volatile("sync" ::: "memory");
}

static bool measure(struct accu_result *result, struct vrc_packet *p, struct vrc_row *r)
{
    const bool dirty = r->arm & 1, conflict = r->arm & 2;
    uint32_t *const victim = (void *)p->victim;
    uint32_t *const output = (void *)p->dest[conflict];
    reset_lines(victim, output, dirty);
    *WORK = (struct vrc_work){.dest = (uintptr_t)output, .origin = p->origin,
                             .phase = r->phase, .stop = r->stage, .dirty = dirty, .seed = SEED};

    struct accu_refresh_edge edge;
    if (!accu_refresh_window(result, false, &edge))
        return false;
    const uint32_t before = refresh_read(RI_REFRESH);
    ((vrc_worker *)CODE)(WORK, CODE);
    const uint32_t after = refresh_read(RI_REFRESH);
    if (!accu_refresh_resume(result))
        return false;
    r->work = *WORK;
    r->edge[0] = edge.lower;
    r->edge[1] = edge.upper;
    r->ri[0] = before;
    r->ri[1] = after;

    data_cache_hit_writeback_invalidate(victim, 32);
    data_cache_hit_writeback_invalidate(output - 2, 32);
    const volatile uint32_t *const logged = UncachedAddr(output);
    for (unsigned i = 0; i < 5; ++i)
        r->output[i] = logged[i];

    if (before != after || (before & ENABLE) || edge.upper - edge.lower >= 160)
        r->flags |= BAD_REFRESH;
    if (!check_tags(r, conflict))
        r->flags |= BAD_TAG;
    if (!check_clock_cuts(r))
        r->flags |= BAD_PHASE;
    const uint32_t backing = dirty && !conflict ? UNWRITTEN : SEED;
    const uint32_t word = r->stage == AFTER_LOG ? 0 : SEED;
    if (r->work.backing[0] != backing || r->work.backing[1] != backing || r->work.word != word ||
        (!r->stage && (r->work.current & 0x3fe)))
        r->flags |= BAD_DATA;
    for (unsigned i = 0; i < 5; ++i) {
        if (r->output[i] != (i == 4 && r->stage ? UNWRITTEN : SEED))
            r->flags |= BAD_DATA;
    }
    return true;
}

static void score(struct accu_result *result, const struct vrc_row *row)
{
    /* Matched original-console sweeps retain both Count halves for
       each of the three DPC residues. Prefixes use the same cuts. */
    static const uint8_t expected[3][3][CUTS] = {
        {{10, 10, 8, 5, 29}, {10, 10, 8, 5, 29}, {10, 10, 8, 5, 30}},
        {{86, 43, 55, 5, 29}, {85, 43, 55, 5, 29}, {84, 43, 55, 5, 29}},
        {{96, 47, 54, 5, 29}, {95, 47, 54, 5, 29}, {96, 46, 55, 5, 29}},
    };
    const unsigned placement = row->arm & 2 ? 1 + (row->arm & 1) : 0;
    const uint8_t *const clocks = expected[placement][row->phase % 3];
    const unsigned cuts = row->stage ? row->stage : CUTS;
    for (unsigned i = 0; i < cuts; ++i)
        accu_timing_check(result, row->clocks[i], clocks[i], clocks[i]);
}

static void test(struct accu_result *result)
{
    struct vrc_packet *const p = PACKET;
    const unsigned selector = accu_test_argument();
    const uint32_t start = TICKS_READ();
    *p = (struct vrc_packet){
        .magic = MAGIC, .version = 1, .stride = sizeof(struct vrc_row), .selector = selector,
        .code = (uintptr_t)CODE, .victim = VICTIM, .dest = {ADDRESS(CONTROL), ADDRESS(RECORDED)},
    };
    p->first_store = p->code + (vrc_first_store - vrc_image) * 4;
    p->reload = p->code + (vrc_reload - vrc_image) * 4;
    p->drain = p->code + (vrc_drain - vrc_image) * 4;
    const size_t bytes = (vrc_end - vrc_image) * 4;
    if (bytes > ACCU_cache_pressure_code_BYTES || !accu_guard_rcp_origin(&p->origin) || !accu_refresh_begin(result)) {
        p->flags = BAD_SETUP;
    } else {
        accu_install_code(CODE, vrc_image, bytes);
        for (unsigned i = 0; i < ROWS; ++i) {
            const unsigned visit = selector ? ROWS - i - 1 : i;
            struct vrc_row *const r = &p->row[p->count++];
            *r = (struct vrc_row){.phase = visit % PHASES, .arm = visit / PHASES % ARMS,
                                  .stage = visit / (PHASES * ARMS)};
            if (!measure(result, p, r)) {
                p->flags |= BAD_SETUP;
                break;
            }
            p->flags |= r->flags;
        }
        accu_refresh_cleanup(result);
    }
    if (result->kind != ACCU_DIFFERENT && result->kind != ACCU_FAULT) {
        accu_exact(result, p->flags, 0);
        if (!p->flags) {
            for (unsigned i = 0; i < p->count; ++i)
                score(result, &p->row[i]);
        }
    }
    p->elapsed = TICKS_READ() - start;
    accu_probe_capture(ID, p, offsetof(struct vrc_packet, row) + p->count * sizeof p->row[0]);
}

static const struct accu_parameter_range ranges[] = {{1, 1, 1, "Reverse order"}};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = 1};
const struct accu_test_meta accu_meta_4006 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_vi_reenable_conflict_tests) = {
    {ID, "vi.reenable-followup-cache-conflict (CPU clocks)", test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_4006},
    {0},
};
