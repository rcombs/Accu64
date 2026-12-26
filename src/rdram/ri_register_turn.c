#include "cpu/count_phase.h"
#include "fault.h"
#include "probe_capture.h"
#include "rdp/rdp_test.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "refresh_hw.h"
#include "ri_register_turn_layout.h"
#include "scope_mailbox.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>

enum {
    ID = 4002, MAGIC = 0x52555431, /* RUT1 */
    BANK = 0x10000, ENABLE = 0x20000,
    RI_REFRESH = 0xa4700010u, RI_SELECT = 0xa470000cu,
    VI_CONTROL = 0xa4400000u, FAST_TOTAL = 1023, FAST_LEAP = 0x03ff03ff,
    COMPACT = 0, FORWARD = 1, REVERSE = 2,
};
enum { REFRESH, SELECT, RESIDENT, PORTS };
enum { BEFORE, LOAD, USE, ONE, TWO, FOUR, CUTS };
enum {
    PHASES = 6, AGES = 2, BANKS = 2, NODES = 64, RAM_WORDS = 8, GUARD_WORDS = 4,
    /* At H_SYNC 1023 the line is about 986 Count. Keep the final
       RI read inside 940 Count of the earliest anchor endpoint. */
    QUIET_END = 940, HOT_WORD = 0x36514e83,
    BAD_SETUP = 1, BAD_PROGRESS = 2, BAD_PHASE = 4, BAD_BANK = 8,
    BAD_VALUE = 16, BAD_RING = 32, BAD_TAG = 64, BAD_RESTORE = 128,
};

struct placement { uint8_t before, separated, after; };
static const struct placement placements[] = {
    {0, 0, 0},                   /* Exact old 8+1 loop. */
    {0, 0, 3}, {1, 0, 2}, {2, 0, 1}, {3, 0, 0},
    {0, 1, 2}, {1, 1, 1}, {2, 1, 0},
};
enum {
    PLACEMENTS = sizeof placements / sizeof *placements,
    COMPACT_ROWS = CUTS * PHASES * AGES * BANKS,
    SWEEP_ROWS = PLACEMENTS * CUTS * PHASES * AGES * PORTS,
};
static const uint16_t ages[AGES] = {160, 288};
static const uintptr_t ports[PORTS] = {RI_REFRESH, RI_SELECT, RUT_RESIDENT};
static const uint8_t trips[CUTS] = {1, 1, 1, 1, 2, 4};
static const uint16_t video_regs[] = {0, 12, 24, 28, 32, 36, 40};
enum { VIDEO_WORDS = sizeof video_regs / sizeof *video_regs };

struct read { uint32_t lo, hi, word; };
struct transition { struct read previous, next; };
struct trace {
    uint32_t stage, stamp[6];
    uint32_t pointer, word, used, changes, left, tag_before, tag_after;
    struct transition pre[RUT_PRE_EDGES];
    struct read initial;
    struct transition post;
};
struct live {
    struct trace trace;
    uint32_t lead, phase, bank, origin, entry, trips;
    uint64_t saved[9];
    uint32_t tag[2];
};
struct row {
    struct trace trace;
    uint32_t flags, clocks;
};
struct packet {
    uint32_t magic, version, parameter, flags, count, expected, stride, elapsed;
    uint32_t code, port_pc, resident, ring, origin;
    uint32_t ri_before, select_before, ri_after, select_after, busy_before, busy_after;
    uint32_t saved[VIDEO_WORDS], active[VIDEO_WORDS], restored[VIDEO_WORDS];
    struct row row[SWEEP_ROWS];
};
struct arm { unsigned placement, cut, phase, age, port, bank; };

enum {
    ACCU_rut_code_OFFSET = ACCU_refresh_field_code_OFFSET, ACCU_rut_code_BYTES = RUT_CODE_BYTES,
    ACCU_rut_live_OFFSET = ACCU_rut_code_OFFSET + RUT_CODE_BYTES, ACCU_rut_live_BYTES = RUT_WORK_BYTES,
    /* Keep the full trace below the mailbox. The legacy ring lies
       inside the ordinary probe-packet scratch range. */
    ACCU_rut_packet_OFFSET = ACCU_probe_packet_OFFSET - ACCU_probe_packet_BYTES,
    ACCU_rut_packet_BYTES = sizeof(struct packet),
};
#define PACKET (*(struct packet *)ACCU_SCRATCH(rut_packet))
#define LIVE ((volatile struct live *)UncachedAddr(ACCU_SCRATCH(rut_live)))
#define RING ((volatile uint32_t *)UncachedAddr(ACCU_SCRATCH(refresh_memory)))

extern const uint32_t rut_image[], rut_return[];
extern const uint32_t rut_lw_ring[], rut_lw_port[], rut_use[], rut_fold[], rut_loop[], rut_branch[], rut_sync[];
extern const uint32_t rut_close[], rut_jump[], rut_close_end[];

ACCU_SCRATCH_CHECK(rut_code, RUT_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(rut_live, RUT_WORK_BYTES, 8);
ACCU_SCRATCH_BEFORE(rut_code, rut_live);
ACCU_SCRATCH_BEFORE(rut_live, cache_pressure_sink);
ACCU_SCRATCH_CHECK(rut_packet, sizeof(struct packet), 16);
ACCU_SCRATCH_BEFORE(cache_pressure_sink, rut_packet);
ACCU_SCRATCH_BEFORE(rut_packet, probe_packet);
_Static_assert(ACCU_rut_packet_OFFSET + ACCU_rut_packet_BYTES + GUARD_WORDS * sizeof(uint32_t)
               <= ACCU_refresh_memory_OFFSET, "RUT1 capture and ring guards are disjoint");
_Static_assert(RUT_CODE == ACCU_SCRATCH_BASE + ACCU_rut_code_OFFSET &&
               RUT_RESIDENT == ACCU_SCRATCH_BASE + ACCU_cache_pressure_sink_OFFSET &&
               RUT_PRE_EDGES == 2 && RAM_WORDS * sizeof(uint32_t) == 32 &&
               RUT_PORT_OFF > (RAM_WORDS + 3) * sizeof(uint32_t) &&
               RUT_RETURN_OFF >= RUT_PORT_OFF + 32 * sizeof(uint32_t) &&
               RUT_RETURN_OFF < RUT_CODE_BYTES, "RUT1 scratch geometry");
_Static_assert(sizeof(struct trace) == RUT_TRACE_BYTES && sizeof(struct live) == RUT_WORK_BYTES &&
               offsetof(struct trace, stamp) == RUT_OPEN &&
               offsetof(struct trace, pointer) == RUT_POINTER &&
               offsetof(struct trace, pre) == RUT_PRE &&
               offsetof(struct trace, initial) == RUT_INITIAL &&
               offsetof(struct trace, post) == RUT_POST &&
               offsetof(struct live, lead) == RUT_LEAD && offsetof(struct live, saved) == RUT_SAVED &&
               offsetof(struct live, tag) == RUT_TAG_SAVE && sizeof(struct transition) == RUT_EDGE_BYTES &&
               offsetof(struct packet, row) == 160 && sizeof(struct row) == 148 &&
               sizeof(PACKET) <= ACCU_probe_packet_BYTES, "RUT1 raw capture layout");

static struct arm arm_at(unsigned parameter, unsigned index)
{
    if (parameter == COMPACT) {
        return (struct arm){.cut = index / (PHASES * AGES * BANKS),
                            .phase = index / (AGES * BANKS) % PHASES,
                            .age = index / BANKS % AGES, .bank = index % BANKS};
    }
    const unsigned cell = parameter == REVERSE ? SWEEP_ROWS - 1 - index : index;
    const unsigned age = cell / PORTS % AGES;
    return (struct arm){.port = cell % PORTS, .age = age, .bank = age ^ (parameter == REVERSE),
                        .phase = cell / (PORTS * AGES) % PHASES,
                        .cut = cell / (PORTS * AGES * PHASES) % CUTS,
                        .placement = cell / (PORTS * AGES * PHASES * CUTS)};
}

/* Every source uses the same LW PC. Move the eight RAM LWs and the
   loop target together so the pre-pad and post-pad arms keep the
   same executed instruction count. Leave the cold prefix untouched
   up to its designated cut. */
static uintptr_t install(struct arm arm)
{
    uint32_t image[RUT_CODE_BYTES / sizeof(uint32_t)];
    memcpy(image, rut_image, sizeof image);
    uint32_t *const port = image + RUT_PORT_OFF / sizeof(uint32_t);
    const struct placement place = placements[arm.placement];
    uint32_t *const first = port - RAM_WORDS - place.before;
    for (unsigned i = 0; i < RAM_WORDS; ++i)
        first[i] = rut_lw_ring[0];

    uint32_t *cursor = port;
    if (arm.cut != BEFORE)
        *cursor++ = rut_lw_port[0];
    if (arm.cut >= USE) {
        cursor += place.separated;
        *cursor++ = rut_use[0];
    }
    if (arm.cut >= ONE) {
        const size_t fold = rut_loop - rut_fold;
        memcpy(cursor, rut_fold, fold * sizeof *cursor);
        cursor += fold + place.after;
        const size_t loop = rut_sync - rut_loop;
        memcpy(cursor, rut_loop, loop * sizeof *cursor);
        uint32_t *const branch = cursor + (rut_branch - rut_loop);
        *branch = (*branch & 0xffff0000u) | (uint16_t)(first - (branch + 1));
        cursor += loop;
        *cursor++ = rut_sync[0];
    }

    memcpy(cursor, rut_close, (rut_close_end - rut_close) * sizeof *cursor);
    const uintptr_t ret = RUT_CODE + (rut_return - rut_image) * sizeof *cursor;
    cursor[rut_jump - rut_close] = 0x08000000u | ((ret >> 2) & 0x03ffffffu);
    accu_install_code(ACCU_SCRATCH(rut_code), image, sizeof image);
    return RUT_CODE + (first - image) * sizeof *first;
}

static uint32_t ring_word(int index)
{
    if (index >= 0 && index < NODES * 4 && !(index & 3))
        return (uintptr_t)RING + ((index + 4) % (NODES * 4)) * sizeof(uint32_t);
    return 0x285e74c6u ^ (uint32_t)index;
}

static void setup_data(void)
{
    uint32_t *const cached = ACCU_SCRATCH_ARRAY(refresh_memory, uint32_t);
    data_cache_hit_writeback_invalidate(cached - GUARD_WORDS, (NODES * 4 + 2 * GUARD_WORDS) * sizeof *cached);
    for (int i = -GUARD_WORDS; i < NODES * 4 + GUARD_WORDS; ++i)
        RING[i] = ring_word(i);
    uint32_t *const word = (void *)RUT_RESIDENT;
    data_cache_hit_writeback_invalidate(word, 16);
    *(volatile uint32_t *)UncachedAddr(word) = HOT_WORD;
}

static bool check_data(void)
{
    for (int i = -GUARD_WORDS; i < NODES * 4 + GUARD_WORDS; ++i)
        if (RING[i] != ring_word(i))
            return false;
    return *(volatile uint32_t *)UncachedAddr((void *)RUT_RESIDENT) == HOT_WORD;
}

static bool valid_read(const struct read *read, uint32_t ri)
{
    return !((read->word ^ ri) & ~BANK) && read->hi - read->lo <= 128;
}

static bool valid_transition(const struct transition *e, uint32_t ri)
{
    return valid_read(&e->previous, ri) && valid_read(&e->next, ri) &&
           (e->previous.word ^ e->next.word) == BANK &&
           e->next.hi - e->previous.lo <= 256;
}

static unsigned check(struct row *row, struct arm arm)
{
    struct packet *const p = &PACKET;
    const struct trace *const t = &row->trace;
    if (t->stage != 2 || !accu_count_phase_cycles(t->stamp, &row->clocks))
        return BAD_PROGRESS;

    const struct transition *const anchor = &t->pre[RUT_PRE_EDGES - 1];
    const uint32_t midpoint = anchor->previous.lo + (anchor->next.hi - anchor->previous.lo) / 2;
    const unsigned phase = 2 * ((t->stamp[2] - p->origin) % 3) + t->stamp[1] - t->stamp[0] - 1;
    unsigned flags = 0;
    if (phase != arm.phase || t->stamp[2] - midpoint - ages[arm.age] > 2)
        flags |= BAD_PHASE;

    for (unsigned i = 0; i < RUT_PRE_EDGES; ++i)
        if (!valid_transition(&t->pre[i], p->ri_before))
            flags |= BAD_BANK;
    if (!valid_read(&t->initial, p->ri_before) || !valid_transition(&t->post, p->ri_before) ||
        !!(anchor->next.word & BANK) != arm.bank || t->initial.word != anchor->next.word ||
        t->initial.lo - t->stamp[5] > 24 || t->initial.hi - anchor->previous.lo >= QUIET_END ||
        t->post.next.hi - anchor->next.hi < QUIET_END || t->post.previous.word != t->initial.word)
        flags |= BAD_BANK;

    const uint32_t word = arm.cut == BEFORE ? 0 : arm.port == REFRESH ? anchor->next.word :
                          arm.port == SELECT ? p->select_before : HOT_WORD;
    const unsigned used = arm.cut < USE ? 0 : arm.cut == USE ? word >> 16 : (word >> 16) & 1;
    const unsigned changes = arm.cut < ONE ? 0 : arm.bank ^ used;
    const unsigned left = arm.cut < ONE ? 1 : 0;
    if (t->word != word || t->used != used || t->changes != changes)
        flags |= BAD_VALUE;
    if (t->pointer != (uintptr_t)RING + RAM_WORDS * trips[arm.cut] * 16 || t->left != left)
        flags |= BAD_RING;
    const uint32_t tag = ((RUT_RESIDENT & 0x1ffff000u) >> 4) | 0xc0u;
    if ((t->tag_before & 0x0fffffc0u) != tag || (t->tag_after & 0x0fffffc0u) != tag)
        flags |= BAD_TAG;
    return flags;
}

/* Both quiet flanks agree in the reciprocal original-console sweeps.
   Eight uncached dependent words cost 33 clocks each. One or two
   resident pre-slots absorb a clock of the RI turn. The resident
   control admits its LW in one clock at every pad placement. */
static unsigned expected_clocks(struct arm arm)
{
    const struct placement place = placements[arm.placement];
    unsigned clocks = RAM_WORDS * 33 + place.before;
    if (arm.cut >= LOAD) {
        const bool absorbed = place.before == 1 || place.before == 2;
        clocks += arm.port == RESIDENT ? 1 : 23 - absorbed;
    }
    if (arm.cut >= USE)
        clocks += 2;  /* SRL plus the interlock or the moved NOP. */
    if (arm.cut >= ONE) {
        clocks += 8 + place.after;  /* Seven loop slots and SYNC. */
        /* Every complete turn re-enters the RAM train on the
           three-clock bus grid. The first cut has separate bookends. */
        const unsigned body = clocks - clocks % 3;
        clocks += (trips[arm.cut] - 1) * body;
    }
    return clocks + 4 - arm.phase % 3;
}

static void video(uint32_t words[VIDEO_WORDS])
{
    for (unsigned i = 0; i < VIDEO_WORDS; ++i)
        words[i] = refresh_read(VI_CONTROL + video_regs[i]);
}

static void restore(void)
{
    struct accu_result state = {0};
    accu_refresh_cleanup(&state);
    if (state.kind == ACCU_DIFFERENT)
        PACKET.flags |= BAD_RESTORE;
}

static void capture(struct accu_result *result)
{
    struct packet *const p = &PACKET;
    p->elapsed = refresh_count() - p->elapsed;
    p->ri_after = refresh_read(RI_REFRESH);
    p->select_after = refresh_read(RI_SELECT);
    p->busy_after = accu_refresh_devices_busy();
    video(p->restored);
    if (memcmp(p->saved, p->restored, sizeof p->saved) || p->busy_before != p->busy_after ||
        p->select_before != p->select_after || ((p->ri_before ^ p->ri_after) & ~BANK))
        p->flags |= BAD_RESTORE;
    if (p->flags && result->kind != ACCU_FAULT)
        accu_exact(result, p->flags, 0);
    const size_t bytes = offsetof(struct packet, row) + p->count * sizeof p->row[0];
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(ID, p, bytes);
}

static void test(struct accu_result *result)
{
    struct accu_scope_selection selection;
    const unsigned parameter = accu_test_argument();
    if (!accu_scope_read_selection(&selection) || selection.version != ACCU_SCOPE_CONFIG_VERSION ||
        selection.id != ID || selection.parameter != parameter || sys_reset_type() != RESET_COLD) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }

    struct packet *const p = &PACKET;
    memset(p, 0, offsetof(struct packet, row));
    p->magic = MAGIC;
    p->version = 2;
    p->parameter = parameter;
    p->expected = parameter == COMPACT ? COMPACT_ROWS : SWEEP_ROWS;
    p->stride = sizeof(struct row);
    p->elapsed = refresh_count();
    p->code = RUT_CODE;
    p->port_pc = RUT_CODE + RUT_PORT_OFF;
    p->resident = RUT_RESIDENT;
    p->ring = (uintptr_t)RING;
    p->ri_before = refresh_read(RI_REFRESH);
    p->select_before = refresh_read(RI_SELECT);
    p->busy_before = accu_refresh_devices_busy();
    video(p->saved);
    accu_after_cleanup(capture);
    if (p->busy_before || p->saved[0] || !(p->ri_before & ENABLE)) {
        p->flags |= BAD_SETUP;
        return;
    }

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_on_cleanup(restore);
    if (!accu_refresh_quiet_begin(result) || !accu_rdp_entry_phase(&p->origin)) {
        p->flags |= BAD_SETUP;
        return;
    }
    video(p->active);
    if (p->active[0] || p->active[3] != FAST_TOTAL || p->active[4] != FAST_LEAP ||
        p->active[5] || p->active[6] != 0x03ff0000u) {
        p->flags |= BAD_SETUP;
        return;
    }

    setup_data();
    unsigned installed = PLACEMENTS * CUTS;
    uintptr_t entry = 0;
    for (unsigned i = 0; i < p->expected; ++i) {
        const struct arm arm = arm_at(parameter, i);
        const unsigned image = arm.placement * CUTS + arm.cut;
        if (image != installed) {
            entry = install(arm);
            installed = image;
        }
        memset((void *)LIVE, 0, sizeof LIVE->trace);
        LIVE->lead = ages[arm.age];
        LIVE->phase = arm.phase;
        LIVE->bank = arm.bank;
        LIVE->origin = p->origin;
        LIVE->entry = entry;
        LIVE->trips = trips[arm.cut];
        ((void (*)(volatile struct live *, uintptr_t, void *, uintptr_t))RUT_CODE)
            (LIVE, (uintptr_t)RING, ACCU_SCRATCH(rut_code), ports[arm.port]);
        struct row *const row = &p->row[p->count++];
        row->trace = LIVE->trace;
        row->clocks = 0;
        row->flags = check(row, arm);
        p->flags |= row->flags;
    }

    if (!check_data())
        p->flags |= BAD_RING;
    accu_exact(result, p->flags, 0);
    if (p->flags)
        return;
    for (unsigned i = 0; i < p->count; ++i) {
        const unsigned clocks = expected_clocks(arm_at(parameter, i));
        accu_timing_check(result, p->row[i].clocks, clocks, clocks);
    }
}

static const struct accu_parameter_range ranges[] = {
    {COMPACT, COMPACT, 1, "Cold legacy 8+1 schedule"},
    {FORWARD, REVERSE, 1, "Cold RI turn and dependency sweep"},
};
static const struct accu_parameters parameters = {
    .ranges = ranges, .range_count = sizeof ranges / sizeof *ranges,
};
const struct accu_test_meta accu_meta_4002 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_ri_register_turn_tests) = {
    ACCU_ON_DEMAND(ID, "ri.uncached-register-turn (CPU clocks)", test,
                   .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4002),
    {0},
};
