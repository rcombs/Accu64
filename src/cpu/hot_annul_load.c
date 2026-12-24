#include "hot_annul_load_layout.h"
#include "count_phase.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdram_fixtures.h"
#include "refresh.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <string.h>

enum { HAL_ID = 2863, HAL_MAGIC = 0x48414c31, PHASES = 6, GUARD = 0x23157593 };
enum { STRAIGHT, BNE, ANNUL, TAKEN, ROUTES };
enum { COUNT_CAUSE, COUNT_ONLY, OUTER_ONLY, OBSERVERS };
enum { NOP, SCALAR, LOAD };
enum { DRY, DRY_GAP, WRITE, LW_DEP, LW_INDEP, LW_DEP_GAP, LW_INDEP_GAP, SHAPES };
enum { ROWS = ROUTES * OBSERVERS * SHAPES * PHASES };
enum { BAD_SETUP = 1, BAD_PHASE = 2, BAD_VALUE = 4, BAD_TAG = 8, BAD_DMA = 16, BAD_CAUSE = 32 };
enum { OP_BNE, OP_TAKEN = 2, OP_SCALAR, OP_INDEP };

static const struct shape { uint8_t slot; bool independent, gap; } shapes[SHAPES] = {
    [DRY] = {NOP, false, false},
    [DRY_GAP] = {NOP, false, true},
    [WRITE] = {SCALAR, false, false},
    [LW_DEP] = {LOAD, false, false},
    [LW_INDEP] = {LOAD, true, false},
    [LW_DEP_GAP] = {LOAD, false, true},
    [LW_INDEP_GAP] = {LOAD, true, true},
};

struct hal_sample {
    uint32_t outer[6], inner[6], value, independent, prime, d_tag[2], i_tag[2], word;
};

struct hal_row {
    uint32_t route, observer, shape, phase, flags, outer_clocks, inner_clocks;
    struct hal_sample sample;
};

struct hal_packet {
    uint32_t magic, version, stride, parameter, count, flags, origin, entry, branch, slot, closing,
             source, elapsed, busy_before, busy_after, vi_control, h_start, v_start;
    struct hal_row rows[ROWS];
};

extern const uint32_t hal_image[], hal_compare[], hal_near_first[], hal_branch[], hal_ops[];
typedef void hal_worker(struct hal_sample *, uint32_t, void *, unsigned);

ACCU_SCRATCH_CHECK(semantic_code, HAL_CODE_BYTES, 32);
ACCU_SCRATCH_BEFORE(semantic_code, semantic_data);
ACCU_SCRATCH_BEFORE(semantic_data, probe_packet);
_Static_assert(sizeof(struct hal_sample) == HAL_SAMPLE_BYTES &&
               offsetof(struct hal_sample, inner) == HAL_INNER &&
               offsetof(struct hal_sample, d_tag) == HAL_D_TAGS &&
               offsetof(struct hal_sample, word) == HAL_WORD &&
               offsetof(struct hal_packet, rows) == 72 && sizeof(struct hal_row) == 108 &&
               sizeof(struct hal_packet) <= ACCU_probe_packet_BYTES, "HAL1 sample and wire layout");
_Static_assert(HAL_DATA_DELTA >= ACCU_semantic_data_OFFSET - ACCU_semantic_code_OFFSET &&
               HAL_STACK_DELTA <= ACCU_semantic_data_OFFSET - ACCU_semantic_code_OFFSET + ACCU_semantic_data_BYTES &&
               HAL_STACK_DELTA - 80 >= HAL_DATA_DELTA + 16 &&
               HAL_DATA_DELTA % 16 == 0 && HAL_STACK_DELTA % 16 == 0,
               "HAL1 operand and stack views");

static void install(void *entry, unsigned route, unsigned observer, unsigned index)
{
    const struct shape *const shape = &shapes[index];
    uint32_t image[HAL_CODE_BYTES / sizeof(uint32_t)];
    memcpy(image, hal_image, sizeof image);
    uint32_t *const branch = image + (hal_branch - hal_image);
    uint32_t *const opening = image + (hal_near_first - hal_image);

    if (route == STRAIGHT)
        branch[0] = 0;
    else if (route == BNE)
        branch[0] = hal_ops[OP_BNE];
    else if (route == TAKEN)
        image[hal_compare - hal_image] = hal_ops[OP_TAKEN];
    if (shape->slot != LOAD)
        branch[1] = shape->slot == SCALAR ? hal_ops[OP_SCALAR] : 0;
    if (shape->independent)
        branch[2] = hal_ops[OP_INDEP];

    /* Borrow the gap from the pad after the near bracket. The branch,
       delay slot and enclosing stamps retain their PCs in every arm. */
    if (shape->gap) {
        memmove(branch + 3, branch + 2, 5 * sizeof(*branch));
        branch[2] = 0;
    }
    uint32_t *const closing = branch + 3 + shape->gap;
    if (observer != COUNT_CAUSE)
        opening[1] = closing[1] = 0;
    if (observer == OUTER_ONLY) {
        opening[0] = opening[3] = 0;
        closing[0] = closing[3] = 0;
    }
    accu_install_code(entry, image, sizeof image);
}

static bool tag_is(uint32_t tag, uintptr_t address, unsigned state)
{
    return (tag & 0x0fffffc0u) == ((address & 0x1ffff000u) >> 4 | state);
}

static void check(struct hal_packet *p, struct hal_row *r)
{
    struct hal_sample *const s = &r->sample;
    const struct shape *const shape = &shapes[r->shape];
    const unsigned half = s->outer[1] - s->outer[0] - 1;
    const unsigned outer_phase = 2 * ((s->outer[2] - p->origin) % 3u) + half;
    if (!accu_count_phase_cycles(s->outer, &r->outer_clocks) ||
        (outer_phase + HAL_NEAR_OPEN_DELTA) % PHASES != r->phase)
        r->flags |= BAD_PHASE;

    if (r->observer == OUTER_ONLY) {
        memset(s->inner, 0, sizeof s->inner);
    } else {
        /* In SCC1 the Count reads around each Cause stamp are three
           clocks apart. The deltas identify both inner Count halves. */
        const uint32_t lo = s->inner[2] - s->inner[0], hi = s->inner[5] - s->inner[3];
        const unsigned near_half = 2 - lo;
        const unsigned near_phase = 2 * ((s->inner[2] - p->origin) % 3u) + near_half;
        if (lo < 1 || lo > 2 || hi < 1 || hi > 2 || near_phase != r->phase) {
            r->flags |= BAD_PHASE;
        } else {
            r->inner_clocks = 2 * (s->inner[3] - s->inner[2]) + hi - 1 - near_half;
        }
        if (r->observer == COUNT_ONLY)
            s->inner[1] = s->inner[4] = 0;
        /* Pending IRQ inputs can change even while interrupts are masked. */
        if ((s->inner[1] ^ s->inner[4]) & ~0xff00u)
            r->flags |= BAD_CAUSE;
    }
    const uint32_t expected = r->route == ANNUL || shape->slot == NOP ? 0 :
                              shape->slot == SCALAR ? HAL_SCALAR : HAL_INPUT;
    if (s->value != expected || s->independent != (shape->independent ? 0 : HAL_INDEP_SEED) ||
        s->prime != HAL_INPUT || s->word != HAL_INPUT)
        r->flags |= BAD_VALUE;
    if (!tag_is(s->d_tag[0], p->source, 0xc0) || !tag_is(s->d_tag[1], p->source, 0xc0) ||
        !tag_is(s->i_tag[0], p->branch, 0x80) || !tag_is(s->i_tag[1], p->branch - 4, 0x80))
        r->flags |= BAD_TAG;
    p->flags |= r->flags;
}

static void score(struct accu_result *result, const struct hal_packet *p)
{
    const struct hal_row *cells[ROUTES][OBSERVERS][SHAPES][PHASES];
    for (unsigned i = 0; i < p->count; ++i) {
        const struct hal_row *const r = &p->rows[i];
        const unsigned load_use = r->route != ANNUL && r->shape == LW_DEP;
        const unsigned inner = 4 + shapes[r->shape].gap + load_use;
        const unsigned outer = 28 + load_use;
        accu_timing_check(result, r->outer_clocks, outer, outer);
        if (r->observer != OUTER_ONLY)
            accu_timing_check(result, r->inner_clocks, inner, inner);
        cells[r->route][r->observer][r->shape][r->phase] = r;
    }
    for (unsigned i = 0; i < p->count; ++i) {
        const struct hal_row *const r = &p->rows[i];
        const struct shape *const shape = &shapes[r->shape];
        const unsigned dry = shape->gap ? DRY_GAP : DRY;
        const int load_use = r->route != ANNUL && r->shape == LW_DEP;
        if (r->shape != dry) {
            /* A canceled LW has the same span as the nullified NOP.
               The immediate live load-use is one clock longer. */
            const struct hal_row *const control = cells[r->route][r->observer][dry][r->phase];
            accu_timing_check(result, (int32_t)r->outer_clocks - (int32_t)control->outer_clocks, load_use, load_use);
            if (r->observer != OUTER_ONLY)
                accu_timing_check(result, (int32_t)r->inner_clocks - (int32_t)control->inner_clocks, load_use, load_use);
        }
        if (shape->slot == LOAD && !shape->independent) {
            const unsigned independent = shape->gap ? LW_INDEP_GAP : LW_INDEP;
            const struct hal_row *const control = cells[r->route][r->observer][independent][r->phase];
            accu_timing_check(result, (int32_t)r->outer_clocks - (int32_t)control->outer_clocks, load_use, load_use);
        }
        if (r->route != STRAIGHT) {
            const struct hal_row *const control = cells[STRAIGHT][r->observer][r->shape][r->phase];
            const int difference = r->route == ANNUL && r->shape == LW_DEP ? -1 : 0;
            accu_timing_check(result, (int32_t)r->outer_clocks - (int32_t)control->outer_clocks, difference, difference);
        }
        if (r->observer != OUTER_ONLY) {
            const struct hal_row *const control = cells[r->route][OUTER_ONLY][r->shape][r->phase];
            accu_timing_check(result, (int32_t)r->outer_clocks - (int32_t)control->outer_clocks, 0, 0);
        }
    }
}

static void finish(struct accu_result *result)
{
    struct hal_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    p->elapsed = TICKS_READ() - p->elapsed;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->count, ROWS);
        accu_exact(result, p->flags, 0);
        if (p->count == ROWS && !p->flags)
            score(result, p);
    }
    accu_probe_capture(HAL_ID, p, offsetof(struct hal_packet, rows) + p->count * sizeof(struct hal_row));
}

static void hot_annul_load(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct hal_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    void *const entry = ACCU_SCRATCH(semantic_code);
    uint32_t *const data = (void *)((uint8_t *)entry + HAL_DATA_DELTA);
    *p = (struct hal_packet){
        .magic = HAL_MAGIC, .version = 1, .stride = sizeof(struct hal_row),
        .parameter = accu_test_argument(), .entry = (uintptr_t)entry,
        .branch = (uintptr_t)entry + HAL_BRANCH_PC, .slot = (uintptr_t)entry + HAL_BRANCH_PC + 4,
        .closing = (uintptr_t)entry + HAL_CLOSE_PC, .source = (uintptr_t)data, .elapsed = TICKS_READ(),
    };
    accu_after_cleanup(finish);
    if (!accu_guard_rcp_origin(&p->origin)) {
        p->flags |= BAD_SETUP;
        return;
    }
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    if (!accu_probe_quiet_ntsc_video()) {
        p->flags |= BAD_SETUP;
        return;
    }
    volatile const uint32_t *const vi = (void *)0xa4400000;
    p->vi_control = vi[0];
    p->h_start = vi[9];
    p->v_start = vi[10];
    p->busy_before = accu_refresh_devices_busy();
    if (p->busy_before || p->vi_control || p->h_start || p->v_start != 0x03ff0000) {
        p->flags |= BAD_DMA;
        return;
    }
    const uint32_t status = C0_STATUS();
    uint32_t tag_lo, tag_hi;
    __asm__ volatile("mfc0 %0,$28; mfc0 %1,$29; mtc0 %2,$12; nop; nop; nop"
                     : "=&r"(tag_lo), "=&r"(tag_hi) : "r"(status & ~1u) : "memory");

    data[0] = HAL_INPUT;
    data[1] = data[2] = data[3] = GUARD;
    data_cache_hit_writeback_invalidate(data, 16);
    const bool reverse = p->parameter == 2;
    for (unsigned i = 0; i < ROUTES * OBSERVERS * SHAPES; ++i) {
        const unsigned group = reverse ? ROUTES * OBSERVERS * SHAPES - 1 - i : i;
        const unsigned route = group / (OBSERVERS * SHAPES);
        const unsigned observer = group / SHAPES % OBSERVERS, shape = group % SHAPES;
        install(entry, route, observer, shape);
        for (unsigned j = 0; j < PHASES; ++j) {
            const unsigned phase = reverse ? PHASES - 1 - j : j;
            struct hal_row *const r = &p->rows[p->count++];
            r->route = route;
            r->observer = observer;
            r->shape = shape;
            r->phase = phase;
            r->flags = r->inner_clocks = r->outer_clocks = 0;
            const unsigned gate = (phase + PHASES - HAL_NEAR_OPEN_DELTA % PHASES) % PHASES;
            ((hal_worker *)entry)(&r->sample, p->origin, entry, gate);
            check(p, r);
        }
    }
    __asm__ volatile("mtc0 %0,$28; mtc0 %1,$29; mtc0 %2,$12; nop; nop; nop"
                     :: "r"(tag_lo), "r"(tag_hi), "r"(status) : "memory");

    p->busy_after = accu_refresh_devices_busy();
    if (p->busy_after || vi[0] || vi[9] || vi[10] != p->v_start)
        p->flags |= BAD_DMA;
    if (data[0] != HAL_INPUT || data[1] != GUARD || data[2] != GUARD || data[3] != GUARD)
        p->flags |= BAD_VALUE;
}

static const struct accu_parameter_range ranges[] = {{1, 2, 1, "Forward or reverse hot branch sweep"}};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2863 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_hot_annul_load_tests) = {
    {HAL_ID, "cpu.branch.hot-annulled-load (CPU clocks)", hot_annul_load,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_RCP_PHASE_ENTRY, .meta = &accu_meta_2863},
    {0},
};
