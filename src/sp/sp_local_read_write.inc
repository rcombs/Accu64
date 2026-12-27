#include "sp_local_read_write_layout.h"

enum {
    LRW_FORWARD = 0x14, LRW_REVERSE, LRW_MAGIC = 0x4c525731, /* LRW1 */
};
enum {
    LRW_ALU, LRW_STORE, LRW_LOAD, LRW_BOTH, LRW_EQUAL, LRW_DEP, LRW_ARMS,
    LRW_SHAPES = 2 * 2 * 2 * 2, /* Length, prefix, alias and gap. */
    LRW_ROWS = LRW_SHAPES * LRW_ARMS * PHASES,
    LRW_CODE = IMEM + SNL_CODE_OFFSET, LRW_DATA = IMEM + SCT_CHAIN_OFFSET,
};
enum { LRW_DATA_WORDS = LRW_DATA_BYTES / 4 };

struct lrw_case { unsigned groups, prefix, alias, gap, arm; };
struct lrw_row {
    struct snl_observation sample;
    uint32_t prefix, primary, ri, end, cell, clocks, flags;
    uint32_t source_after[LRW_TRAIN_GROUPS], dest_after[LRW_TRAIN_GROUPS];
    int32_t expected, interaction, dependency;
};
struct lrw_packet {
    uint32_t magic, version, profile, count, flags, origin, elapsed, code;
    struct snl_state before, after;
    uint32_t horizontal[2];
    struct lrw_row rows[LRW_ROWS];
};

extern const uint32_t lrw_single[], lrw_single_expect[], lrw_single_group[];
extern const uint32_t lrw_train[], lrw_train_expect[], lrw_train_group[];
extern const uint32_t lrw_reads[], lrw_writes[][3], lrw_use_old[];

static const uint32_t lrw_initial[LRW_DATA_WORDS] = {
    GUARD, LRW_OLD, GUARD, 0x17b3d824, GUARD, LRW_PREFIX_OLD, GUARD,
};
_Static_assert(offsetof(struct lrw_row, prefix) == STP_OBS_LO &&
               offsetof(struct lrw_row, primary) == STP_OBS_HI &&
               offsetof(struct lrw_row, ri) == STP_OBS_RI &&
               offsetof(struct lrw_row, end) == STP_OBS_END &&
               offsetof(struct lrw_packet, rows) == 96 && sizeof(struct lrw_row) == 108 &&
               sizeof(struct lrw_packet) <= ACCU_probe_packet_BYTES,
               "LRW1 capture layout");
_Static_assert(LRW_CODE + LRW_BODY_BYTES <= LRW_DATA &&
               LRW_DATA + LRW_TRAIN_GROUPS * LRW_DATA_BYTES <= IMEM + (IMEM - DMEM),
               "LRW1 instruction image and guarded IMEM words");

static struct lrw_case lrw_describe(unsigned cell)
{
    const unsigned shape = cell / (PHASES * LRW_ARMS);
    return (struct lrw_case){
        .groups = shape & 8 ? LRW_TRAIN_GROUPS : 1, .prefix = (shape >> 2) & 1,
        .alias = (shape >> 1) & 1, .gap = shape & 1, .arm = cell / PHASES % LRW_ARMS,
    };
}

static bool lrw_load(unsigned arm)
{
    return arm >= LRW_LOAD;
}

static void lrw_image(uint32_t image[LRW_BODY_BYTES / 4], struct lrw_case c)
{
    const bool single = c.groups == 1;
    const uint32_t *const body = single ? lrw_single : lrw_train;
    const uint32_t *const expect = single ? lrw_single_expect : lrw_train_expect;
    const uint32_t *const group = single ? lrw_single_group : lrw_train_group;
    memcpy(image, body, LRW_BODY_BYTES);
    uint32_t *const patch = image + stt_slot(expect, body);
    const uint32_t prefix_value = c.prefix ? LRW_PREFIX_OLD : LRW_PREFIX_SEED;
    if (lrw_load(c.arm))
        patch[0] = *lrw_use_old;
    patch[1] |= prefix_value >> 16;
    patch[2] |= prefix_value & 0xffff;
    uint32_t *slot = image + stt_slot(group, body);
    for (unsigned i = 0; i < c.groups; ++i, slot += LRW_GROUP_WORDS) {
        if (c.prefix)
            slot[2] = lrw_reads[0];
        if (lrw_load(c.arm))
            slot[3] = lrw_reads[1];
        if (c.arm == LRW_STORE || c.arm >= LRW_BOTH)
            slot[4 + c.gap] = lrw_writes[c.alias][c.arm > LRW_BOTH ? c.arm - LRW_BOTH : 0];
    }
}

static void lrw_visit(struct lrw_packet *p, struct lrw_case c, unsigned cell)
{
    struct lrw_row *const r = &p->rows[p->count++];
    volatile uint32_t (*const words)[LRW_DATA_WORDS] = (void *)LRW_DATA;
    r->cell = cell;
    for (unsigned i = 0; i < LRW_TRAIN_GROUPS; ++i)
        for (unsigned j = 0; j < LRW_DATA_WORDS; ++j)
            words[i][j] = lrw_initial[j];
    __asm__ volatile("sync" ::: "memory");
    const struct snl_plan plan = {
        .target = LRW_CODE, .data = LRW_DATA, .origin = p->origin,
        .phase = cell % PHASES, .sample = &r->sample,
    };
    /* The copied SCT1 runner warms itself before acquiring BANK.
       After launch, the unrolled body uses only registers and IMEM.
       The runner copies the witness and stp_call reads BANK after close. */
    stp_call(&plan, p->code);
    r->flags = snl_check_phase(&plan, &r->clocks);
    if (r->end - r->sample.edge[0] >= STP_REFRESH_LIMIT ||
        !(r->ri & RI_BANK) || ((r->ri ^ p->before.ri) & ~RI_BANK))
        r->flags |= BAD_PHASE;
    if (r->primary != (lrw_load(c.arm) ? LRW_OLD : LRW_SEED) ||
        r->prefix != (c.prefix ? LRW_PREFIX_OLD : LRW_PREFIX_SEED) || r->sample.value)
        r->flags |= BAD_RESULT;

    const unsigned dest = (c.alias ? LRW_PRIMARY : LRW_DEST) / 4;
    const bool store = c.arm == LRW_STORE || c.arm >= LRW_BOTH;
    for (unsigned i = 0; i < LRW_TRAIN_GROUPS; ++i) {
        for (unsigned j = 0; j < LRW_DATA_WORDS; ++j) {
            const uint32_t actual = words[i][j];
            const uint32_t expected = (i < c.groups && j == dest && store)
                ? (c.arm >= LRW_EQUAL ? LRW_OLD : LRW_NEW) : lrw_initial[j];
            if (actual != expected)
                r->flags |= BAD_DATA;
            if (j == LRW_PRIMARY / 4)
                r->source_after[i] = actual;
            if (j == LRW_DEST / 4)
                r->dest_after[i] = actual;
        }
    }
    p->flags |= r->flags;
}

static const struct lrw_row *lrw_row(const struct lrw_packet *p, unsigned cell)
{
    return &p->rows[p->profile == LRW_REVERSE ? LRW_ROWS - 1 - cell : cell];
}

static bool lrw_phase_match(const struct lrw_packet *p, unsigned none)
{
    uint32_t lower = 0, upper = UINT32_MAX;
    for (unsigned arm = 0; arm < LRW_ARMS; ++arm) {
        const struct snl_observation *const s = &lrw_row(p, none + arm * PHASES)->sample;
        const uint32_t lo = s->stamp[2] - s->edge[1], hi = s->stamp[2] - s->edge[0];
        if (lo > lower)
            lower = lo;
        if (hi < upper)
            upper = hi;
    }
    return lower <= upper;
}

static void lrw_grade(struct lrw_packet *p)
{
    for (unsigned i = 0; i < p->count; ++i) {
        struct lrw_row *const r = &p->rows[i];
        const struct lrw_case c = lrw_describe(r->cell);
        const unsigned phase = r->cell % PHASES;
        const unsigned none = r->cell - c.arm * PHASES;
        const bool store = c.arm == LRW_STORE || c.arm >= LRW_BOTH;
        /* Phase bias and independent SP port costs from STP1/SRP1.
           Eight prologue and four return instructions execute once. */
        const int32_t basis = 5 + 30 * (12 + LRW_GROUP_WORDS * c.groups) - phase % 3;
        r->expected = basis + c.groups * (27 * (c.prefix + lrw_load(c.arm)) + 9 * store);
        if (r->clocks != (uint32_t)r->expected)
            r->flags |= BAD_TIMING;
        if (c.arm >= LRW_BOTH) {
            r->interaction = (int32_t)r->clocks -
                (int32_t)lrw_row(p, none + LRW_LOAD * PHASES)->clocks -
                (int32_t)lrw_row(p, none + LRW_STORE * PHASES)->clocks + (int32_t)lrw_row(p, none)->clocks;
            if (r->interaction)
                r->flags |= BAD_TIMING;
        }
        if (c.arm == LRW_DEP) {
            r->dependency = (int32_t)r->clocks - (int32_t)lrw_row(p, none + LRW_EQUAL * PHASES)->clocks;
            if (r->dependency)
                r->flags |= BAD_TIMING;
        }
        if (c.arm == LRW_ALU && !lrw_phase_match(p, none))
            r->flags |= BAD_PHASE;
        p->flags |= r->flags;
    }
}

static void lrw_run(struct accu_result *result, unsigned profile)
{
    struct lrw_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    accu_probe_clear_buffers(p, sizeof *p);
    p->magic = LRW_MAGIC;
    p->version = 1;
    p->profile = profile;
    p->code = (uintptr_t)accu_scratch + SCT_CODE_OFFSET;
    p->elapsed = TICKS_READ();
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!accu_probe_quiet_ntsc_video())
        p->flags |= BAD_DEVICE;
    p->before = snl_state();
    p->horizontal[0] = vi[7];
    p->horizontal[1] = vi[8];
    if (!quiet(p->before) || p->horizontal[0] != 3093 || p->horizontal[1] != 0x0c150c15)
        p->flags |= BAD_DEVICE;
    if (!accu_guard_rcp_origin(&p->origin))
        p->flags |= BAD_PHASE;
    if (!p->flags) {
        accu_install_code((void *)(uintptr_t)p->code, sp_cpu_clock, SCT_RUNNER_BYTES);
        const bool reverse = profile == LRW_REVERSE;
        volatile uint32_t *const code = (void *)LRW_CODE;
        for (unsigned i = 0; i < LRW_SHAPES * LRW_ARMS; ++i) {
            const unsigned first = (reverse ? LRW_SHAPES * LRW_ARMS - 1 - i : i) * PHASES;
            const struct lrw_case c = lrw_describe(first);
            uint32_t image[LRW_BODY_BYTES / 4];
            lrw_image(image, c);
            for (unsigned j = 0; j < LRW_BODY_BYTES / 4; ++j)
                code[j] = image[j];
            __asm__ volatile("sync" ::: "memory");
            for (unsigned j = 0; j < PHASES; ++j)
                lrw_visit(p, c, first + (reverse ? PHASES - 1 - j : j));
            for (unsigned j = 0; j < LRW_BODY_BYTES / 4; ++j)
                if (code[j] != image[j])
                    p->flags |= BAD_IMAGE;
        }
    }
    p->after = snl_state();
    if (!quiet(p->after) || p->before.status != p->after.status || p->before.pc != p->after.pc ||
        ((p->before.ri ^ p->after.ri) & ~RI_BANK) || vi[7] != p->horizontal[0] || vi[8] != p->horizontal[1])
        p->flags |= BAD_DEVICE;
    if (!p->flags)
        lrw_grade(p);
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(ID, p, offsetof(struct lrw_packet, rows) + p->count * sizeof *p->rows);
    accu_exact_scored(result, p->flags, BAD_TIMING);
}
