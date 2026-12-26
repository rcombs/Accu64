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
    MASK = 0x1fff, SEED = 0x491eac16, UNWRITTEN = 0x829cb7a4, BANK = 0x10000, ENABLE = 0x20000,
    REUSE_MAGIC = 0x56465331, REUSE_OFFSET = 0x1c000, ALTERNATE = 0x40, ALT_WORD = 0x674ac281,
};
enum { COMPLETE, AFTER_LOG, AFTER_DEMAND };
enum { SAME_STORE, COLD_STORE, HOT_STORE = VRC_RESIDENT, COLD_LOAD, SUCCESSORS };
static const uint8_t gaps[] = {0, 1, 2, 3, 4, 6, 8, 10, 12, 15, 18};
enum { REUSE_ROWS = sizeof gaps * SUCCESSORS * 2 * PHASES };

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

struct vrc_next {
    uint32_t addr, pre, post, value, backing;
};

#define NEXT ((struct vrc_next *)((uint8_t *)WORK + VRC_NEXT))

struct vrc_row {
    uint32_t arm, stage, phase, flags, edge[2], ri[2], clocks[CUTS], output[5];
    struct vrc_work work;
};

struct vrc_header {
    uint32_t magic, version, stride, selector, count, flags, elapsed, origin;
    uint32_t code, first_store, reload, drain, victim, dest[2];
};

struct vrc_packet {
    struct vrc_header h;
    struct vrc_row row[ROWS];
};

struct vrc_reuse_row {
    struct vrc_row base;
    struct vrc_next next;
    uint32_t gap, kind, successor_phase, final_word;
};

struct vrc_reuse_packet {
    struct vrc_header h;
    uint32_t branch, successor;
    struct vrc_reuse_row row[REUSE_ROWS];
};

#define REUSE_PACKET ((struct vrc_reuse_packet *)((uint8_t *)PACKET + REUSE_OFFSET))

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

_Static_assert(VRC_WORK_BYTES == VRC_NEXT && VRC_NEXT + sizeof(struct vrc_next) <= VRC_VICTIM &&
               VRC_NEXT + offsetof(struct vrc_next, pre) == VRC_NEXT_PRE &&
               VRC_NEXT + offsetof(struct vrc_next, post) == VRC_NEXT_POST &&
               VRC_NEXT + offsetof(struct vrc_next, value) == VRC_NEXT_VALUE &&
               VRC_NEXT + offsetof(struct vrc_next, backing) == VRC_NEXT_BACKING &&
               (ADDRESS(RECORDED) + ALTERNATE) / 0x800 == ADDRESS(RECORDED) / 0x800 &&
               ((ADDRESS(RECORDED) + ALTERNATE) & MASK & ~15u) >= (VICTIM & MASK) + 32 &&
               ((ADDRESS(RECORDED) + ALTERNATE) & MASK) < (VICTIM & MASK) - VRC_VICTIM + VRC_FRAME &&
               ADDRESS(CONTROL) + ALTERNATE + 16 < ACCU_SCRATCH_BASE + ACCU_PROBE_PACKET_OFFSET + REUSE_OFFSET &&
               REUSE_OFFSET + sizeof(struct vrc_reuse_packet) <= ACCU_probe_packet_BYTES &&
               offsetof(struct vrc_reuse_packet, row) == 68 && sizeof(struct vrc_reuse_row) == 232,
               "VFS1 successor witness and capture layout");

extern const uint32_t vrc_image[], vrc_end[], vrc_first_store[], vrc_reload[], vrc_drain[];
extern const uint32_t vrc_before_prime[], vrc_reuse_pre[], vrc_after_reload[], vrc_reuse_entry[];
extern const uint32_t vrc_successor[], vrc_successor_read[], vrc_reuse_drain[];
extern const uint32_t vrc_header_tail[];
typedef void vrc_worker(struct vrc_work *, void *, unsigned);

static uintptr_t code_at(const uint32_t *word)
{
    return (uintptr_t)CODE + (word - vrc_image) * 4;
}

static void patch_branch(const uint32_t *from, const uint32_t *to)
{
    const uint32_t branch = 0x10000000u | (uint16_t)(to - from - 1);
    accu_install_code((void *)code_at(from), &branch, sizeof branch);
}

static uint32_t tag(uintptr_t address)
{
    /* Index Load Tag reports valid for both clean and dirty lines.
       Check the backing words separately for the dirty writeback. */
    return ((address & 0x1ffff000) >> 4) | 0xc0;
}

static bool check_tags(const struct vrc_row *row, bool conflict, bool relog, bool clean_displaced)
{
    const struct vrc_work *const w = &row->work;
    for (unsigned i = 0; i < 2; ++i) {
        const uint32_t src = tag(VICTIM + 16 * i);
        const uint32_t dst = tag(w->dest + 8 * i);
        const uint32_t pre_src = clean_displaced ? dst : src;
        const uint32_t pre_out = conflict ? pre_src : dst;
        const uint32_t post_src = conflict && (!i || row->stage == AFTER_LOG || relog) ? dst : src;
        const uint32_t post_out = conflict ? post_src : dst;
        if ((w->pre[i] & 0x0fffffc0) != pre_src || (w->pre[i + 2] & 0x0fffffc0) != pre_out ||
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

static void reset_lines(uint32_t *victim, uint32_t *output, unsigned dirty, bool clean_displaced)
{
    data_cache_hit_writeback_invalidate(victim, 32);
    data_cache_hit_writeback_invalidate(output - 2, 32);
    volatile uint32_t *const a = UncachedAddr(victim);
    volatile uint32_t *const b = UncachedAddr(output);
    for (unsigned i = 0; i < 8; ++i)
        a[i] = ((i == 0 && (dirty & 1)) || (i == 5 && (dirty & 2))) ? UNWRITTEN : SEED;
    for (unsigned i = 0; i < 6; ++i)
        b[i] = clean_displaced && i < 4 ? SEED : UNWRITTEN;
    __asm__ volatile("sync" ::: "memory");
}

static bool capture_visit(struct accu_result *result, struct vrc_row *r, uintptr_t entry, unsigned parameter,
                          bool rising_bank)
{
    struct accu_refresh_edge edge;
    const bool paused = rising_bank ? accu_refresh_rising_window(result, false, &edge)
                                    : accu_refresh_window(result, false, &edge);
    if (!paused)
        return false;
    const uint32_t before = refresh_read(RI_REFRESH);
    ((vrc_worker *)entry)(WORK, CODE, parameter);
    const uint32_t after = refresh_read(RI_REFRESH);
    if (!accu_refresh_resume(result))
        return false;
    r->work = *WORK;
    r->edge[0] = edge.lower;
    r->edge[1] = edge.upper;
    r->ri[0] = before;
    r->ri[1] = after;
    if (before != after || (before & ENABLE) || (rising_bank && !(before & BANK)) || edge.upper - edge.lower >= 160)
        r->flags |= BAD_REFRESH;
    return true;
}

static void check_successor(struct vrc_reuse_row *reuse, bool clean_displaced)
{
    struct vrc_row *const r = &reuse->base;
    const struct vrc_next *const next = &reuse->next;
    const bool same = reuse->kind == SAME_STORE, load = reuse->kind == COLD_LOAD;
    const uint32_t read_value = same ? UNWRITTEN : ALT_WORD;
    const uint32_t valid = 0x0fffffc0u, new_tag = tag(next->addr);
    const uint32_t before = next->pre & valid;
    if ((same && before != (clean_displaced ? new_tag : tag(VICTIM + 16))) ||
        (reuse->kind == HOT_STORE && before != new_tag) ||
        (!same && reuse->kind != HOT_STORE && (before & 0xc0)) || (next->post & valid) != new_tag)
        r->flags |= BAD_TAG;
    if (next->value != (load ? read_value : 0) || next->backing != read_value)
        r->flags |= BAD_DATA;

    uint32_t *const addr = (void *)next->addr;
    data_cache_hit_writeback_invalidate((void *)((uintptr_t)addr & ~15u), 16);
    reuse->final_word = *(volatile uint32_t *)UncachedAddr(addr);
    if (reuse->final_word != (load ? read_value : SEED))
        r->flags |= BAD_DATA;

    /* The first Count of cut two is followed by three clocks to its
       second stamp, ADDIU, branch and delay slot. The successor issues
       one clock later, plus the runway. Count runs at half CPU rate
       (VR4300 User's Manual, §6.3.3). */
    const uint32_t *const close = r->work.cuts[1];
    const uint32_t half = close[1] - close[0] - 1;
    reuse->successor_phase = (2 * ((close[0] - r->work.origin) % 3) + half + 7 + reuse->gap) % PHASES;
}

static bool measure(struct accu_result *result, const struct vrc_header *p, struct vrc_row *r,
                    struct vrc_reuse_row *reuse)
{
    const bool dirty = r->arm & 1, conflict = r->arm & 2;
    const bool relog = !r->stage && (!reuse || reuse->kind == SAME_STORE);
    const bool clean_displaced = p->selector >= 4;
    uint32_t *const victim = (void *)p->victim;
    uint32_t *const output = (void *)p->dest[conflict];
    reset_lines(victim, output, dirty ? 3 : 0, clean_displaced);
    uintptr_t entry = p->code;
    if (reuse) {
        uint32_t *const next = (void *)((uintptr_t)output + (relog ? 16 : ALTERNATE));
        if (!relog) {
            data_cache_hit_writeback_invalidate((void *)((uintptr_t)next & ~15u), 16);
            *(volatile uint32_t *)UncachedAddr(next) = ALT_WORD;
        }
        *NEXT = (struct vrc_next){.addr = (uintptr_t)next};
        patch_branch(vrc_after_reload, vrc_successor - reuse->gap);
        const uint32_t *const instruction = reuse->kind == COLD_LOAD ? vrc_successor_read : vrc_successor;
        accu_install_code((void *)code_at(vrc_successor), instruction, 4);
        entry = code_at(vrc_reuse_entry);
    }
    *WORK = (struct vrc_work){.dest = (uintptr_t)output, .origin = p->origin,
                             .phase = r->phase, .stop = r->stage, .dirty = dirty, .seed = SEED};

    const unsigned parameter = reuse ? reuse->kind | (clean_displaced ? VRC_CLEAN_DISPLACED : 0) : 0;
    if (!capture_visit(result, r, entry, parameter, false))
        return false;
    if (reuse)
        reuse->next = *NEXT;

    data_cache_hit_writeback_invalidate(victim, 32);
    data_cache_hit_writeback_invalidate(output - 2, 32);
    const volatile uint32_t *const logged = UncachedAddr(output);
    for (unsigned i = 0; i < 5; ++i)
        r->output[i] = logged[i];

    if (!check_tags(r, conflict, relog, clean_displaced))
        r->flags |= BAD_TAG;
    if (!check_clock_cuts(r))
        r->flags |= BAD_PHASE;
    const uint32_t backing = dirty && !conflict ? UNWRITTEN : SEED;
    const uint32_t word = r->stage == AFTER_LOG ? 0 : SEED;
    if (r->work.backing[0] != backing || r->work.backing[1] != backing || r->work.word != word ||
        (!r->stage && (r->work.current & 0x3fe)))
        r->flags |= BAD_DATA;
    for (unsigned i = 0; i < 5; ++i) {
        if (r->output[i] != (i == 4 && !relog ? UNWRITTEN : SEED))
            r->flags |= BAD_DATA;
    }
    if (reuse)
        check_successor(reuse, clean_displaced);
    return true;
}

static const uint8_t *compact_clocks(const struct vrc_row *row)
{
    /* Matched original-console sweeps retain both Count halves for
       each of the three DPC residues. Prefixes use the same cuts. */
    static const uint8_t expected[3][3][CUTS] = {
        {{10, 10, 8, 5, 29}, {10, 10, 8, 5, 29}, {10, 10, 8, 5, 30}},
        {{86, 43, 55, 5, 29}, {85, 43, 55, 5, 29}, {84, 43, 55, 5, 29}},
        {{96, 47, 54, 5, 29}, {95, 47, 54, 5, 29}, {96, 46, 55, 5, 29}},
    };
    const unsigned placement = row->arm & 2 ? 1 + (row->arm & 1) : 0;
    return expected[placement][row->phase % 3];
}

static void score(struct accu_result *result, const struct vrc_row *row, unsigned cuts)
{
    const uint8_t *const clocks = compact_clocks(row);
    for (unsigned i = 0; i < cuts; ++i)
        accu_timing_check(result, row->clocks[i], clocks[i], clocks[i]);
}

static void score_reuse(struct accu_result *result, const struct vrc_reuse_row *r, bool clean_displaced)
{
    const struct vrc_row *const row = &r->base;
    const uint8_t *const prefix = compact_clocks(row);
    const unsigned log = clean_displaced ? 6 : prefix[0];
    const unsigned demand = clean_displaced ? 43 + (row->phase % 3 == 0) : prefix[1];
    accu_timing_check(result, row->clocks[0], log, log);
    accu_timing_check(result, row->clocks[1], demand, demand);
    const unsigned initial = (row->phase + log + demand + 7) % PHASES;
    const unsigned phase = (initial + r->gap) % PHASES;
    accu_timing_check(result, r->successor_phase, phase, phase);

    /* Grade the measured time envelope without attributing the early
       bound to a controller, a writeback policy or a dependency. */
    const unsigned settled = 45 + (phase % 3 == 1);
    const unsigned early = 54 + initial % 3 - r->gap;
    unsigned successor = !clean_displaced && early > settled ? early : settled;
    if (r->kind == COLD_LOAD)
        successor -= 3;
    if (r->kind == HOT_STORE)
        successor = 8;
    const unsigned next_cut = successor + r->gap + 1;
    const unsigned current = 29 + ((phase + successor + 4) % 3 == 1);
    accu_timing_check(result, row->clocks[2], next_cut, next_cut);
    accu_timing_check(result, row->clocks[3], 5, 5);
    accu_timing_check(result, row->clocks[4], current, current);
}

static bool prepare(struct accu_result *result, struct vrc_header *p, unsigned selector, bool reuse)
{
    *p = (struct vrc_header){
        .magic = reuse ? REUSE_MAGIC : MAGIC, .version = 1,
        .stride = reuse ? sizeof(struct vrc_reuse_row) : sizeof(struct vrc_row), .selector = selector,
        .code = (uintptr_t)CODE, .victim = VICTIM, .dest = {ADDRESS(CONTROL), ADDRESS(RECORDED)},
        .first_store = code_at(vrc_first_store), .reload = code_at(vrc_reload),
        .drain = code_at(reuse ? vrc_reuse_drain : vrc_drain),
    };
    const size_t bytes = (vrc_end - vrc_image) * 4;
    if (bytes > ACCU_cache_pressure_code_BYTES || !accu_guard_rcp_origin(&p->origin) || !accu_refresh_begin(result)) {
        p->flags = BAD_SETUP;
        return false;
    }
    accu_install_code(CODE, vrc_image, bytes);
    if (reuse)
        patch_branch(vrc_before_prime, vrc_reuse_pre);
    if (reuse && selector >= 4) {
        const uint32_t nops[3] = {0};
        accu_install_code((void *)code_at(vrc_first_store), nops, 4);
        accu_install_code((void *)code_at(vrc_header_tail), nops, sizeof nops);
    }
    return true;
}

static bool result_ready(struct accu_result *result, unsigned flags)
{
    if (result->kind == ACCU_DIFFERENT || result->kind == ACCU_FAULT)
        return false;
    accu_exact(result, flags, 0);
    return !flags;
}

static void reuse_test(struct accu_result *result, unsigned selector)
{
    struct vrc_reuse_packet *const p = REUSE_PACKET;
    struct vrc_header *const h = &p->h;
    const uint32_t start = TICKS_READ();
    const bool clean_displaced = selector >= 4;
    const unsigned dirtiness = clean_displaced ? 1 : 2;
    const unsigned rows = REUSE_ROWS / 2 * dirtiness;
    if (prepare(result, h, selector, true)) {
        for (unsigned i = 0; i < rows; ++i) {
            const unsigned visit = selector & 1 ? rows - i - 1 : i;
            const unsigned cell = visit / PHASES, arm = 2 + (cell / SUCCESSORS % dirtiness);
            struct vrc_reuse_row *const r = &p->row[h->count++];
            *r = (struct vrc_reuse_row){.base = {.phase = visit % PHASES, .arm = arm},
                                        .kind = cell % SUCCESSORS, .gap = gaps[cell / (dirtiness * SUCCESSORS)]};
            if (!measure(result, h, &r->base, r)) {
                h->flags |= BAD_SETUP;
                break;
            }
            h->flags |= r->base.flags;
        }
        accu_refresh_cleanup(result);
    }
    p->branch = code_at(vrc_after_reload);
    p->successor = code_at(vrc_successor);
    if (result_ready(result, h->flags))
        for (unsigned i = 0; i < h->count; ++i)
            score_reuse(result, &p->row[i], clean_displaced);
    h->elapsed = TICKS_READ() - start;
    accu_probe_capture(ID, p, offsetof(struct vrc_reuse_packet, row) + h->count * sizeof p->row[0]);
}

#include "vi_reenable_header.inc"

static void test(struct accu_result *result)
{
    const unsigned selector = accu_test_argument();
    if (selector >= 6) {
        header_test(result, selector);
        return;
    }
    if (selector >= 2) {
        reuse_test(result, selector);
        return;
    }
    struct vrc_packet *const p = PACKET;
    struct vrc_header *const h = &p->h;
    const uint32_t start = TICKS_READ();
    const bool prepared = prepare(result, h, selector, false);
    h->version = 2;
    if (prepared) {
        for (unsigned i = 0; i < ROWS; ++i) {
            unsigned visit = selector ? ROWS - i - 1 : i;
            /* Let the scored header-only control establish the worker's
               steady entry state before timing the first VI_CURRENT reply. */
            if (!visit)
                visit = PHASES * ARMS;
            else if (visit == PHASES * ARMS)
                visit = 0;
            struct vrc_row *const r = &p->row[h->count++];
            *r = (struct vrc_row){.phase = visit % PHASES, .arm = visit / PHASES % ARMS,
                                  .stage = visit / (PHASES * ARMS)};
            if (!measure(result, h, r, NULL)) {
                h->flags |= BAD_SETUP;
                break;
            }
            h->flags |= r->flags;
        }
        accu_refresh_cleanup(result);
    }
    if (result_ready(result, h->flags)) {
        for (unsigned i = 0; i < h->count; ++i) {
            const struct vrc_row *const r = &p->row[i];
            score(result, r, r->stage ? r->stage : CUTS);
        }
    }
    h->elapsed = TICKS_READ() - start;
    accu_probe_capture(ID, p, offsetof(struct vrc_packet, row) + h->count * sizeof p->row[0]);
}

static const struct accu_parameter_range ranges[] = {
    {1, 1, 1, "Reverse compact order"}, {2, 2, 1, "Refill reuse spacing"},
    {3, 3, 1, "Reverse refill reuse spacing"},
    {4, 4, 1, "Clean displaced-line spacing"}, {5, 5, 1, "Reverse clean displaced-line spacing"},
    {6, 6, 1, "Header-store and demand spacing"}, {7, 7, 1, "Reverse header-store and demand spacing"},
};
static const struct accu_parameters parameters = {
    .ranges = ranges, .range_count = sizeof ranges / sizeof ranges[0],
};
const struct accu_test_meta accu_meta_4006 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_vi_reenable_conflict_tests) = {
    {ID, "vi.reenable-followup-cache-conflict (CPU clocks)", test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_QUIET_FIELD_ENTRY | ACCU_TEST_RCP_PHASE_ENTRY,
     .meta = &accu_meta_4006},
    {0},
};
