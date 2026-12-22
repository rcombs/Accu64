#include "accu64.h"
#include "count_phase.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "scratch_code.h"
#include "sh_pointer_layout.h"
#include "test_policy.h"

#include <rdk.h>

enum {
    SHP_ID = 1577, SHP_MAGIC = 0x53485031, /* SHP1 */
    VI_REGS = 14, VI_CONTROL = 0x13016, H_OPEN = 0x006c02ec,
    V_EMPTY = 0x03ff0000, V_OPEN = 0x002501ff,
    MODES = 2, VISITS = 2, FIRST_LINE = 64, FULL_STEP = 4, COMPACT_STEP = 20, FULL_PROFILE = 1,
    REFRESH_ENABLED = 0x20000,
};
enum { WARM, COLD, DIRTY_ALIAS, COLD_SOURCE, STATES };
enum { SHAM, LOAD, STORE_ONE, STORE_THREE, SHAPES, SPACED_SHAM = SHAPES, SPACED_THREE };
enum { BAD_DEVICE = 1, BAD_BEAM = 2, BAD_TAG = 4, BAD_DATA = 8, BAD_STAMP = 16, BAD_PAIR = 32 };
static const uint32_t lengths[] = {1, 2, SHP_NODES};
enum {
    LENGTHS = sizeof lengths / sizeof *lengths,
    PRIMARY = STATES * LENGTHS * SHAPES,
    CELLS = PRIMARY + 2,
    MAX_ROWS = MODES * VISITS * CELLS,
};
#define SHP_CELL(state, length, shape) (((state) * LENGTHS + (length)) * SHAPES + (shape))
#define SHP_TRAIN(state) \
    SHP_CELL(state, 2, SHAM), SHP_CELL(state, 2, LOAD), \
    SHP_CELL(state, 2, STORE_ONE), SHP_CELL(state, 2, STORE_THREE)
static const uint8_t compact_cells[] = {
    SHP_TRAIN(WARM), PRIMARY, PRIMARY + 1,
    SHP_CELL(COLD, 0, LOAD), SHP_CELL(COLD, 0, STORE_ONE), SHP_TRAIN(COLD),
    SHP_CELL(DIRTY_ALIAS, 0, LOAD), SHP_CELL(DIRTY_ALIAS, 0, STORE_ONE), SHP_TRAIN(DIRTY_ALIAS),
    SHP_TRAIN(COLD_SOURCE),
};
#undef SHP_TRAIN

static volatile uint32_t *const vi = (void *)0xa4400000u, *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const dp = (void *)0xa4100000u, *const sp = (void *)0xa4040010u;
static volatile const uint32_t *const mi = (void *)0xa4300008u, *const pi = (void *)0xa4600010u;
static volatile const uint32_t *const si = (void *)0xa4800018u, *const ri = (void *)0xa4700010u;
struct devices {
    uint32_t sp, dpc, start, end, current, clock, cmd_busy, pipe_busy, ai_len, ai_status, pi, si, mi;
};
#include "../../tests/dcache_zero_vi/quiet-vi.inc"

struct shp_tags { uint32_t source, destination; };
struct shp_sample {
    uint32_t line, edge_lo, edge_hi, previous, current;
    uint32_t stamp[6], ordered, beam, beam_end, pointer, load_xor;
    struct shp_tags before[SHP_NODES], after[SHP_NODES];
};
struct shp_row {
    uint32_t visit, visible, state, shape, nodes, flags, clocks;
    uint32_t ri_before, ri_after, h_before, h_after, v_before, v_after;
    struct devices before, after;
    struct shp_sample sample;
    uint32_t target_before_flush, victim_before_flush, target_settled, victim_settled;
    uint32_t tag_errors, data_errors;
};
struct shp_packet {
    uint32_t magic, version, complete, flags, stride, cells, elapsed;
    uint32_t source, target, victim, screen, code, body, delay, screen_hash;
    uint32_t vi[VI_REGS];
    struct shp_row row[MAX_ROWS];
};
struct shp_record { uint32_t next, destination, guard[2]; };

_Static_assert(sizeof(struct shp_record) == SHP_LINE_BYTES &&
               offsetof(struct shp_sample, stamp) == SHP_STAMPS &&
               offsetof(struct shp_sample, before) == SHP_PRE_TAGS &&
               offsetof(struct shp_sample, after) == SHP_POST_TAGS &&
               sizeof(struct shp_sample) == SHP_SAMPLE_BYTES, "Pointer image sample ABI");
_Static_assert(sizeof(struct shp_row) == 372 && offsetof(struct shp_packet, row) == 116 &&
               sizeof(struct shp_packet) <= ACCU_probe_packet_BYTES, "SHP1 packet");
_Static_assert(SHP_CODE_BYTES <= ACCU_cache_probe_arena_BYTES &&
               (ACCU_cache_probe_arena_OFFSET + SHP_BODY_OFFSET) % 32 == 0,
               "One warmed instruction window");
_Static_assert((SHP_TARGET_PHYS ^ SHP_VICTIM_PHYS) == 0x2000 &&
               ((SHP_PREP_PHYS | SHP_TARGET_PHYS | SHP_VICTIM_PHYS) & (SHP_LINE_BYTES - 1)) == 0 &&
               (SHP_PREP_PHYS & 0x1fff) != (SHP_TARGET_PHYS & 0x1fff) &&
               SHP_TARGET_PHYS - 16 >= ACCU_EXPANSION_FIXTURE_BASE &&
               SHP_VICTIM_PHYS + (SHP_NODES + 1) * SHP_LINE_BYTES < SHP_SCREEN_PHYS &&
               SHP_SCREEN_PHYS + 320 * 240 * 2 <= ACCU_EXPANSION_FIXTURE_END &&
               FIRST_LINE + FULL_STEP * (CELLS - 1) < 500 &&
               FIRST_LINE + COMPACT_STEP * (sizeof compact_cells - 1) < 500,
               "Disjoint inputs and active scanlines");

extern const uint32_t sh_pointer_image[];
typedef unsigned (*shp_worker)(const struct shp_record *, const uint32_t *, unsigned,
                               volatile struct shp_sample *);

static struct shp_record *const records = (void *)(0x80000000u | SHP_PREP_PHYS);
static uint32_t *const target = (void *)(0x80000000u | SHP_TARGET_PHYS);
static uint32_t *const victim = (void *)(0x80000000u | SHP_VICTIM_PHYS);
static uint16_t *const screen = (void *)(0x80000000u | SHP_SCREEN_PHYS);

static unsigned row_index(unsigned visible, unsigned visit, unsigned cells, unsigned index)
{
    return (visible * VISITS + visit) * cells + index;
}

static void select_row(volatile struct shp_row *row, unsigned visible, unsigned visit,
                       unsigned cell, unsigned line)
{
    row->visit = visit;
    row->visible = visible;
    row->state = cell < PRIMARY ? cell / (LENGTHS * SHAPES) : WARM;
    row->shape = cell < PRIMARY ? cell % SHAPES : cell - PRIMARY + SPACED_SHAM;
    row->nodes = cell < PRIMARY ? lengths[cell / SHAPES % LENGTHS] : SHP_NODES;
    row->sample.line = line;
}

static void install_slots(uint32_t *code, unsigned shape)
{
    uint32_t *const body = code + SHP_BODY_OFFSET / sizeof *code;
    volatile uint32_t *const slots = UncachedAddr(body);
    for (unsigned i = 2; i <= 8; ++i)
        slots[i] = 0;
    slots[shape >= SPACED_SHAM ? 8 : 5] = 0x8c840000; /* LW a0,0(a0) */
    if (shape == LOAD)
        slots[2] = 0x8d090000; /* LW t1,0(t0) */
    if (shape == STORE_ONE || shape == STORE_THREE || shape == SPACED_THREE)
        slots[2] = 0xa5090000; /* SH t1,0(t0), t1 initially zero */
    if (shape == STORE_THREE || shape == SPACED_THREE) {
        slots[shape == STORE_THREE ? 3 : 4] = 0xa5090002;
        slots[shape == STORE_THREE ? 4 : 6] = 0xa5090004;
    }
    fence();
    inst_cache_hit_invalidate(body, 2 * 32);
}

static uint32_t seed(bool alias, int word)
{
    return (alias ? 0xfedb0917u : 0x1a942bc3u) + (uint32_t)word * 0x1267bu;
}

static void prepare(unsigned state)
{
    volatile struct shp_record *const list = UncachedAddr(records);
    volatile uint32_t *const demand = UncachedAddr(target), *const alias = UncachedAddr(victim);
    for (unsigned i = 0; i < SHP_NODES; ++i)
        __asm__ volatile("cache 0x01,0(%0)\n\tcache 0x01,0(%1)"
                         :: "r"(records + i), "r"(target + 4 * i) : "memory");
    fence();
    for (int word = -4; word < 4 * SHP_NODES + 4; ++word) {
        demand[word] = seed(false, word);
        alias[word] = seed(true, word);
    }

    for (unsigned i = 0; i < SHP_NODES; ++i) {
        list[i].next = (uintptr_t)&records[i + 1];
        list[i].destination = (uintptr_t)(target + 4 * i);
        list[i].guard[0] = seed(false, 2 * i + 0x100);
        list[i].guard[1] = seed(false, 2 * i + 0x101);
    }
    fence();
    for (unsigned i = 0; i < SHP_NODES; ++i) {
        if (state != COLD_SOURCE)
            (void)((volatile struct shp_record *)records)[i].next;

        if (state == WARM || state == COLD_SOURCE)
            (void)((volatile uint32_t *)target)[4 * i];
        if (state == DIRTY_ALIAS)
            ((volatile uint32_t *)victim)[4 * i + 3] = seed(true, 4 * i + 3) ^ 0xffffffffu;
    }
    fence();
}

static bool tag_is(uint32_t raw, uint32_t physical)
{
    /* U10504EJ7V0UM00 Figure 5-18: Index Load Tag reports either valid
     * state as 11. Check dirtiness through independent backing words. */
    return physical ? (raw & 0xffffffc0u) == ((physical >> 4 & ~0xffu) | 0xc0u)
                    : !(raw & 0xc0u);
}

static uint32_t stored_word(unsigned shape, int word)
{
    const uint32_t initial = seed(false, word);
    if (shape == STORE_ONE && word % 4 == 0)
        return initial & 0xffff;
    if (shape == STORE_THREE || shape == SPACED_THREE) {
        if (word % 4 == 0)
            return 0;
        if (word % 4 == 1)
            return initial & 0xffff;
    }
    return initial;
}

static void check_payload(volatile struct shp_row *row)
{
    const unsigned nodes = row->nodes, shape = row->shape, state = row->state;
    const bool accesses = shape != SHAM && shape != SPACED_SHAM;
    const volatile uint32_t *const demand = UncachedAddr(target), *const alias = UncachedAddr(victim);
    const volatile struct shp_record *const list = UncachedAddr(records);
    const uint32_t source_pre = state == COLD_SOURCE ? 0 : SHP_PREP_PHYS;
    const uint32_t dest_pre = state == DIRTY_ALIAS ? SHP_VICTIM_PHYS : state == COLD ? 0 : SHP_TARGET_PHYS;
    unsigned tag_errors = 0, data_errors = 0;

    uint32_t expected_xor = 0;
    for (unsigned i = 0; i < SHP_NODES; ++i) {
        const bool touched = i < nodes;
        tag_errors += !tag_is(row->sample.before[i].source, source_pre);
        tag_errors += !tag_is(row->sample.before[i].destination, dest_pre);
        tag_errors += !tag_is(row->sample.after[i].source, touched ? SHP_PREP_PHYS : source_pre);
        tag_errors += !tag_is(row->sample.after[i].destination, touched && accesses ? SHP_TARGET_PHYS : dest_pre);
        data_errors += list[i].next != (uintptr_t)&records[i + 1];
        data_errors += list[i].destination != (uintptr_t)(target + 4 * i);
        data_errors += list[i].guard[0] != seed(false, 2 * i + 0x100);
        data_errors += list[i].guard[1] != seed(false, 2 * i + 0x101);

        if (touched && shape == LOAD)
            expected_xor ^= seed(false, 4 * i);
    }
    data_errors += row->sample.pointer != (uintptr_t)&records[nodes];
    data_errors += row->sample.load_xor != expected_xor;
    row->target_before_flush = demand[0];
    row->victim_before_flush = alias[3];
    data_errors += row->target_before_flush != seed(false, 0);

    /* Snapshot the evicted half before the fixed explicit drain. Remaining
     * dirty victims must still be private until the post-capture flush. */
    for (int word = -4; word < 4 * SHP_NODES + 4; ++word) {
        const bool evicted = state == DIRTY_ALIAS && accesses && word >= 0 &&
                             word < 4 * (int)nodes && word % 4 == 3;
        data_errors += alias[word] != (seed(true, word) ^ (evicted ? 0xffffffffu : 0));
    }
    data_cache_hit_writeback_invalidate(target, SHP_NODES * SHP_LINE_BYTES);
    data_cache_hit_writeback_invalidate(victim, SHP_NODES * SHP_LINE_BYTES);
    fence();
    row->target_settled = demand[0];
    row->victim_settled = alias[3];

    for (int word = -4; word < 4 * SHP_NODES + 4; ++word) {
        const bool dirty = state == DIRTY_ALIAS && word >= 0 && word < 4 * SHP_NODES && word % 4 == 3;
        const bool touched = word >= 0 && word < 4 * (int)nodes;
        data_errors += alias[word] != (seed(true, word) ^ (dirty ? 0xffffffffu : 0));
        data_errors += demand[word] != (touched ? stored_word(shape, word) : seed(false, word));
    }
    row->tag_errors = tag_errors;
    row->data_errors = data_errors;
    if (tag_errors)
        row->flags |= BAD_TAG;

    if (data_errors)
        row->flags |= BAD_DATA;
}

static void measure(volatile struct shp_row *row, uint32_t *code)
{
    install_slots(code, row->shape);
    prepare(row->state);
    sample_devices(&row->before);
    row->ri_before = *ri;
    row->h_before = vi[9];
    row->v_before = vi[10];
    if (!quiet(&row->before) || !(row->ri_before & REFRESH_ENABLED)) {
        row->flags = BAD_DEVICE;
        return;
    }

    if (((shp_worker)code)(records, target, row->nodes, &row->sample)) {
        row->flags = BAD_BEAM;
        return;
    }
    sample_devices(&row->after);
    row->ri_after = *ri;
    row->h_after = vi[9];
    row->v_after = vi[10];
    if (!quiet(&row->after) || row->before.start != row->after.start ||
        row->before.end != row->after.end || row->before.current != row->after.current ||
        ((row->ri_before ^ row->ri_after) & ~0x10000u))
        row->flags |= BAD_DEVICE;

    const volatile struct shp_sample *const s = &row->sample;
    if (row->h_before != (row->visible ? H_OPEN : 0) || row->h_after != row->h_before ||
        row->v_before != (row->visible ? V_OPEN : V_EMPTY) || row->v_after != row->v_before ||
        (s->previous & 0x3fe) != s->line - 2 || (s->current & 0x3fe) != s->line ||
        (s->beam & 0x3fe) != s->line || s->stamp[2] - s->edge_hi < SHP_AGE ||
        s->stamp[2] - s->edge_lo > SHP_AGE + 160 || s->beam_end - s->ordered > 512)
        row->flags |= BAD_BEAM;
    uint32_t clocks;
    if (!accu_count_phase_cycles(s->stamp, &clocks) || s->ordered - s->stamp[5] > 256)
        row->flags |= BAD_STAMP;
    else
        row->clocks = clocks;
    check_payload(row);
}

static bool apertures_overlap(const volatile struct shp_row *a, const volatile struct shp_row *b)
{
    const volatile struct shp_sample *const x = &a->sample, *const y = &b->sample;
    return x->stamp[2] - x->edge_hi <= y->stamp[2] - y->edge_lo &&
           y->stamp[2] - y->edge_hi <= x->stamp[2] - x->edge_lo;
}

/* Original-console brackets from the empty vertical window control. Keep
 * the phase-sensitive visible miss values in the packet. These ranges are
 * for complete pointer iterations, including both pointer loads. */
static const uint16_t empty_lw_sh[STATES][LENGTHS][2][2] = {
    [COLD] = {
        {{56, 58}, {59, 61}}, {{103, 105}, {109, 111}}, {{390, 393}, {415, 417}},
    },
    [DIRTY_ALIAS] = {
        {{55, 58}, {59, 61}}, {{127, 129}, {130, 132}}, {{549, 552}, {553, 555}},
    },
    [COLD_SOURCE] = {
        {{56, 58}, {56, 58}}, {{104, 106}, {104, 106}}, {{392, 395}, {392, 394}},
    },
};

/* The halfword store updates only part of the line. Use the following pointer
 * access to expose the allocation left by that store. */
static void score_visit(struct accu_result *result, volatile struct shp_packet *packet,
                        const volatile struct shp_row *const rows, bool full)
{
    const volatile struct shp_row *by_cell[CELLS] = {0};
    for (unsigned i = 0; i < packet->cells; ++i)
        by_cell[full ? i : compact_cells[i]] = &rows[i];
    /* U10504EJ7V0UM00 §§3.2.1 and 4.6.7: each hit store
     * delays the immediately following D-cache user by one CPU clock.
     * The three adjacent SHs are followed by two SHs and the next LW.
     * An intervening slot removes each conflict. Table 11-1 models
     * replacement separately and excludes external memory timing. */
    for (unsigned state = 0; state < STATES; ++state) {
        for (unsigned len = 0; len < LENGTHS; ++len) {
            const volatile struct shp_row *const *const group = &by_cell[SHP_CELL(state, len, SHAM)];
            for (unsigned shape = SHAM; shape < SHAPES; ++shape) {
                const volatile struct shp_row *const row = group[shape];
                if (!row)
                    continue;
                const volatile struct shp_row *const control = group[SHAM] ? group[SHAM] : group[LOAD];
                if (!apertures_overlap(row, control))
                    packet->flags |= BAD_PAIR;
                if (state == WARM) {
                    const int32_t extra = shape == STORE_THREE ? 3 * lengths[len] : 0;
                    const int32_t absolute = 2 + SHP_LOOP_SLOTS * lengths[len] + extra;
                    accu_timing_check(result, row->clocks, absolute, absolute);
                }
            }
            if (group[LOAD] && group[STORE_ONE] && !group[LOAD]->visible) {
                /* Original-console extrema across reciprocal cold runs.
                 * The paired openings have a common horizontal aperture
                 * but the RI bank bit can differ. Leave a clock of margin
                 * on each miss contrast, as for the absolute bands. */
                static const int8_t measured[STATES][LENGTHS][2] = {
                    [WARM] = {{0, 0}, {0, 0}, {0, 0}},
                    [COLD] = {{3, 4}, {5, 6}, {24, 25}},
                    [DIRTY_ALIAS] = {{2, 4}, {2, 3}, {3, 4}},
                    [COLD_SOURCE] = {{0, 0}, {-1, 0}, {-1, 0}},
                };
                const int32_t low = measured[state][len][0], high = measured[state][len][1];
                const int32_t margin = state != WARM;
                const int32_t delta = (int32_t)group[STORE_ONE]->clocks - (int32_t)group[LOAD]->clocks;
                if (!apertures_overlap(group[STORE_ONE], group[LOAD]))
                    packet->flags |= BAD_PAIR;
                accu_timing_check(result, delta, low - margin, high + margin);
                if (state != WARM) {
                    for (unsigned shape = LOAD; shape <= STORE_ONE; ++shape) {
                        const uint16_t *band = empty_lw_sh[state][len][shape - LOAD];
                        accu_timing_check(result, group[shape]->clocks, band[0], band[1]);
                    }
                }
            }
        }
    }

    if (!apertures_overlap(by_cell[PRIMARY], by_cell[PRIMARY + 1]))
        packet->flags |= BAD_PAIR;
    const int32_t spaced = 2 + SHP_LOOP_SLOTS * SHP_NODES;
    for (unsigned i = PRIMARY; i < CELLS; ++i)
        accu_timing_check(result, by_cell[i]->clocks, spaced, spaced);
}

static void score(struct accu_result *result, volatile struct shp_packet *packet, bool full)
{
    const unsigned cells = packet->cells;
    const unsigned expected = MODES * VISITS * cells;
    const unsigned failures = packet->flags | (packet->complete != expected ? BAD_PAIR : 0);
    accu_exact(result, failures, 0);
    if (failures)
        return;
    for (unsigned mode = 0; mode < MODES; ++mode)
        for (unsigned visit = 0; visit < VISITS; ++visit)
            score_visit(result, packet, &packet->row[row_index(mode, visit, cells, 0)], full);

    if (packet->flags)
        accu_exact(result, packet->flags, 0);
}

static uint32_t screen_witness(void)
{
    const volatile uint32_t *const pixels = UncachedAddr(screen);
    uint32_t hash = 2166136261u;
    for (unsigned i = 0; i < 240; i += 8)
        hash = (hash ^ pixels[i * 160]) * 16777619u;
    return hash;
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_ai_video(result))
        return;
    const uint32_t start = TICKS_READ();

    const bool full = accu_test_argument() == FULL_PROFILE;
    const unsigned cells = full ? CELLS : sizeof compact_cells;
    const unsigned stride = full ? FULL_STEP : COMPACT_STEP;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    volatile struct shp_packet *const packet = UncachedAddr(ACCU_SCRATCH(probe_packet));
    uint32_t *const code = (void *)ACCU_SCRATCH(cache_probe_arena);
    const size_t bytes = offsetof(struct shp_packet, row) + MODES * VISITS * cells * sizeof(struct shp_row);
    memset((void *)packet, 0, bytes);
    packet->magic = SHP_MAGIC;
    packet->version = 1;
    packet->stride = sizeof(struct shp_row);
    packet->cells = cells;
    packet->source = SHP_PREP_PHYS;
    packet->target = SHP_TARGET_PHYS;
    packet->victim = SHP_VICTIM_PHYS;
    packet->screen = SHP_SCREEN_PHYS;
    packet->code = (uintptr_t)code;
    packet->body = (uintptr_t)code + SHP_BODY_OFFSET;
    packet->delay = SHP_AGE;

    if (!drain_empty_ai()) {
        packet->flags = BAD_DEVICE;
        goto done;
    }
    memset(screen, 0x39, 320 * 240 * sizeof *screen);
    data_cache_hit_writeback_invalidate(screen, 320 * 240 * sizeof *screen);
    fence();
    packet->screen_hash = screen_witness();
    if (!accu_probe_quiet_ntsc_video() || !configure_vi_at(packet->vi, SHP_SCREEN_PHYS)) {
        packet->flags = BAD_BEAM;
        goto done;
    }
    accu_install_code(code, sh_pointer_image, SHP_CODE_BYTES);

    for (unsigned visible = 0; visible < MODES; ++visible) {
        for (unsigned visit = 0; visit < VISITS; ++visit) {
            if (!wait_line(522)) {
                packet->flags |= BAD_BEAM;
                goto done;
            }
            vi[9] = visible ? H_OPEN : 0;
            vi[10] = visible ? V_OPEN : V_EMPTY;
            fence();
            if (!wait_line(0)) {
                packet->flags |= BAD_BEAM;
                goto done;
            }
            for (unsigned slot = 0; slot < cells; ++slot) {
                const unsigned index = visit ? cells - 1 - slot : slot;
                const unsigned cell = full ? index : compact_cells[index];
                volatile struct shp_row *const row = &packet->row[row_index(visible, visit, cells, index)];
                select_row(row, visible, visit, cell, FIRST_LINE + slot * stride);
                measure(row, code);
                packet->flags |= row->flags;
                ++packet->complete;
                if (row->flags & (BAD_DEVICE | BAD_BEAM))
                    goto done;
            }
        }
    }

    if (packet->screen_hash != screen_witness())
        packet->flags |= BAD_DATA;
done:
    packet->elapsed = TICKS_READ() - start;
    score(result, packet, full);
    accu_probe_capture(SHP_ID, (const void *)packet, bytes);
}

static const struct accu_parameter_range profiles[] = {
    {FULL_PROFILE, FULL_PROFILE, 1, "Full pointer-allocation sweep"},
};
static const struct accu_parameters parameters = {
    .ranges = profiles, .range_count = sizeof profiles / sizeof *profiles,
};
const struct accu_test_meta accu_meta_1577 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_sh_pointer_tests) = {
    ACCU_EXPANSION_TEST(SHP_ID, "cpu.sh-pointer-write-allocation (CPU clocks)", test,
                        .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_1577),
    {0},
};
