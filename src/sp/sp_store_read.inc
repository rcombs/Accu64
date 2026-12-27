#include "sp_store_read_layout.h"

/* Paired write and read issue at the same IMEM PCs across the four masks.
   Each consumer receives the same operands in its dependent and
   independent arms. Only the source of those operands changes. */
enum {
    SRI_FORWARD = 18, SRI_REVERSE, SRI_MAGIC = 0x53524931, /* SRI1 */
    SRI_CODE = IMEM + SNL_CODE_OFFSET, SRI_DATA = IMEM + SCT_CHAIN_OFFSET,
    SRI_NONE = 0, SRI_WRITE = 1, SRI_READ = 2, SRI_BOTH = 3, SRI_MASKS = 4,
};
enum { SRI_ALU, SRI_ALU_DEP, SRI_MULT, SRI_MULT_DEP, SRI_MODES };
enum {
    SRI_GUARD_A, SRI_WRITE_A, SRI_WRITE_B, SRI_GUARD_B, SRI_OLD_A, SRI_OLD_B,
    SRI_GUARD_C, SRI_PRODUCT_LO, SRI_PRODUCT_HI, SRI_GUARD_D, SRI_WORDS,
    SRI_CASES = 2 * SRI_MODES * 2 * SRI_MASKS, SRI_ROWS = SRI_CASES * PHASES,
};

struct sri_case { unsigned groups, mode, old, mask; };
struct sri_row {
    struct snl_observation sample;
    uint32_t lo, hi, ri, end, cell, words[SRI_WORDS], clocks, flags;
    int32_t expected, interaction, dependency;
};
struct sri_packet {
    uint32_t magic, version, profile, count, flags, origin, elapsed, code;
    struct snl_state before, after;
    uint32_t horizontal[2];
    struct sri_row rows[SRI_ROWS];
};

extern const uint32_t sri_single[], sri_single_operands[], sri_single_group[];
extern const uint32_t sri_train[], sri_train_operands[], sri_train_group[];
extern const uint32_t sri_stores[], sri_loads[][2], sri_consume[], sri_multiply[];

static const uint32_t sri_initial[SRI_WORDS] = {
    [SRI_GUARD_A] = GUARD, [SRI_WRITE_A] = 0xc518729a, [SRI_WRITE_B] = 0xd467a3bd,
    [SRI_GUARD_B] = GUARD, [SRI_OLD_A] = 0xe297584d, [SRI_OLD_B] = 0xf31b8647,
    [SRI_GUARD_C] = GUARD, [SRI_PRODUCT_LO] = 0x427ac945, [SRI_PRODUCT_HI] = 0x3a7152de,
    [SRI_GUARD_D] = GUARD,
};

_Static_assert(offsetof(struct sri_row, lo) == STP_OBS_LO && offsetof(struct sri_row, hi) == STP_OBS_HI &&
               offsetof(struct sri_row, ri) == STP_OBS_RI && offsetof(struct sri_row, end) == STP_OBS_END &&
               offsetof(struct sri_packet, rows) == 96 && sizeof(struct sri_row) == 116 &&
               sizeof(struct sri_packet) <= ACCU_probe_packet_BYTES, "SRI1 capture layout");
_Static_assert(SRI_CODE + SRI_BODY_BYTES <= SRI_DATA - 4 &&
               SRI_DATA - 4 + sizeof sri_initial <= IMEM + (IMEM - DMEM) &&
               4 * (SRI_OLD_A - SRI_WRITE_A) == SRI_OLD_A_OFFSET &&
               4 * (SRI_OLD_B - SRI_WRITE_A) == SRI_OLD_B_OFFSET &&
               4 * (SRI_PRODUCT_LO - SRI_WRITE_A) == SRI_PRODUCT_LO_OFFSET &&
               4 * (SRI_PRODUCT_HI - SRI_WRITE_A) == SRI_PRODUCT_HI_OFFSET,
               "SRI1 fixed instruction span and guarded IMEM operands");

static struct sri_case sri_describe(unsigned cell)
{
    const unsigned which = cell / PHASES;
    return (struct sri_case){
        which < SRI_CASES / 2 ? 1 : SRI_TRAIN_GROUPS,
        which / (2 * SRI_MASKS) % SRI_MODES, which / SRI_MASKS % 2, which % SRI_MASKS,
    };
}

static uint32_t sri_read(struct sri_case c, bool second)
{
    if (!(c.mask & SRI_READ))
        return second ? SRI_SEED_B : SRI_SEED_A;
    if (c.old)
        return sri_initial[SRI_OLD_A + second];
    if (c.mask & SRI_WRITE)
        return second ? SRI_STORE_B : SRI_STORE_A;
    return sri_initial[SRI_WRITE_A + second];
}

static void sri_image(uint32_t image[SRI_BODY_BYTES / 4], struct sri_case c)
{
    const bool single = c.groups == 1;
    const uint32_t *const body = single ? sri_single : sri_train;
    const uint32_t *const operands = single ? sri_single_operands : sri_train_operands;
    const uint32_t *const group = single ? sri_single_group : sri_train_group;
    memcpy(image, body, SRI_BODY_BYTES);
    uint32_t *const patch = image + stt_slot(operands, body);
    const uint32_t first = sri_read(c, false), second = sri_read(c, true);
    patch[0] |= first >> 16;
    patch[1] |= first & 0xffff;
    patch[2] |= second >> 16;
    patch[3] |= second & 0xffff;
    uint32_t *slot = image + stt_slot(group, body);
    for (unsigned i = 0; i < c.groups; ++i, slot += SRI_GROUP_WORDS) {
        if (c.mask & SRI_WRITE) {
            slot[0] = sri_stores[0];
            slot[2] = sri_stores[1];
        }
        if (c.mask & SRI_READ) {
            slot[5] = sri_loads[c.old][0];
            slot[6] = sri_loads[c.old][1];
        }
        if (c.mode == SRI_ALU_DEP) {
            slot[7] = *sri_consume;
        } else if (c.mode >= SRI_MULT) {
            memcpy(slot + 7, sri_multiply, 5 * sizeof *slot);
            if (c.mode == SRI_MULT_DEP)
                slot[7] = sri_multiply[5];
            /* Product words are witnessed by their guarded destination
               stores. Retain the two load comparisons in every group. */
            slot[16] = slot[17] = 0;
        }
    }
}

static void sri_visit(struct sri_packet *p, struct sri_case c, unsigned cell)
{
    struct sri_row *const r = &p->rows[p->count++];
    volatile uint32_t *const words = (void *)(SRI_DATA - 4);
    r->cell = cell;
    for (unsigned i = 0; i < SRI_WORDS; ++i)
        words[i] = sri_initial[i];
    __asm__ volatile("sync" ::: "memory");
    const struct snl_plan plan = {
        .target = SRI_CODE, .data = SRI_DATA, .origin = p->origin,
        .phase = cell % PHASES, .sample = &r->sample,
    };
    stp_call(&plan, p->code);
    r->flags = snl_check_phase(&plan, &r->clocks);
    if (r->end - r->sample.edge[0] >= STP_REFRESH_LIMIT ||
        !(r->ri & RI_BANK) || ((r->ri ^ p->before.ri) & ~RI_BANK))
        r->flags |= BAD_PHASE;

    const bool multiply = c.mode >= SRI_MULT;
    const uint32_t first = sri_read(c, false), second = sri_read(c, true);
    const uint64_t product = multiply ? (uint64_t)first * second : 0;
    const uint32_t lo = product, hi = product >> 32;
    if (r->hi != first || r->lo != second || r->sample.value)
        r->flags |= BAD_RESULT;
    uint32_t expected[SRI_WORDS];
    memcpy(expected, sri_initial, sizeof expected);
    if (c.mask & SRI_WRITE) {
        expected[SRI_WRITE_A] = SRI_STORE_A;
        expected[SRI_WRITE_B] = SRI_STORE_B;
    }
    if (multiply) {
        expected[SRI_PRODUCT_LO] = lo;
        expected[SRI_PRODUCT_HI] = hi;
    }
    for (unsigned i = 0; i < SRI_WORDS; ++i) {
        r->words[i] = words[i];
        if (r->words[i] != expected[i])
            r->flags |= BAD_DATA;
    }
    p->flags |= r->flags;
}

static void sri_measure(struct sri_packet *p, bool reverse)
{
    volatile uint32_t *const code = (void *)SRI_CODE;
    for (unsigned i = 0; i < SRI_CASES; ++i) {
        const unsigned which = reverse ? SRI_CASES - 1 - i : i;
        const struct sri_case c = sri_describe(which * PHASES);
        uint32_t image[SRI_BODY_BYTES / 4];
        sri_image(image, c);
        for (unsigned j = 0; j < SRI_BODY_BYTES / 4; ++j)
            code[j] = image[j];
        __asm__ volatile("sync" ::: "memory");
        for (unsigned k = 0; k < PHASES; ++k) {
            const unsigned phase = reverse ? PHASES - 1 - k : k;
            sri_visit(p, c, which * PHASES + phase);
        }
        for (unsigned j = 0; j < SRI_BODY_BYTES / 4; ++j)
            if (code[j] != image[j])
                p->flags |= BAD_IMAGE;
    }
}

static int32_t sri_clocks(const struct sri_packet *p, unsigned cell, bool reverse)
{
    return p->rows[reverse ? SRI_ROWS - 1 - cell : cell].clocks;
}

static void sri_grade(struct sri_packet *p, bool reverse)
{
    for (unsigned i = 0; i < p->count; ++i) {
        struct sri_row *const r = &p->rows[i];
        const struct sri_case c = sri_describe(r->cell);
        const unsigned phase = r->cell % PHASES;
        /* Predict the enclosing Count window from STP1 and SRP1. The
           16 prologue and four return instructions execute once. */
        const int32_t basis = 5 + 30 * (20 + SRI_GROUP_WORDS * c.groups) - phase % 3;
        const int32_t write = c.mask & SRI_WRITE ? 18 : 0;
        const int32_t read = c.mask & SRI_READ ? 54 : 0;
        const int32_t post = c.mode >= SRI_MULT ? 18 : 0;
        r->expected = basis + c.groups * (write + read + post);
        if (!accu_timing_in_range(r->clocks, r->expected, r->expected))
            r->flags |= BAD_TIMING;
        if (c.mask == SRI_BOTH) {
            const unsigned base = r->cell - SRI_BOTH * PHASES;
            r->interaction = (int32_t)r->clocks - sri_clocks(p, base + SRI_WRITE * PHASES, reverse) -
                sri_clocks(p, base + SRI_READ * PHASES, reverse) + sri_clocks(p, base, reverse);
            if (!accu_timing_in_range(r->interaction, 0, 0))
                r->flags |= BAD_TIMING;
        }
        if (c.mode == SRI_ALU_DEP || c.mode == SRI_MULT_DEP) {
            r->dependency = (int32_t)r->clocks - sri_clocks(p, r->cell - 2 * SRI_MASKS * PHASES, reverse);
            if (!accu_timing_in_range(r->dependency, 0, 0))
                r->flags |= BAD_TIMING;
        }
        p->flags |= r->flags;
    }
}

static void sri_run(struct accu_result *result, unsigned profile)
{
    struct sri_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    accu_probe_clear_buffers(p, sizeof *p);
    p->magic = SRI_MAGIC;
    p->version = 2;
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
        sri_measure(p, profile == SRI_REVERSE);
    }
    p->after = snl_state();
    if (!quiet(p->after) || p->before.status != p->after.status || p->before.pc != p->after.pc ||
        ((p->before.ri ^ p->after.ri) & ~RI_BANK) || vi[7] != p->horizontal[0] || vi[8] != p->horizontal[1])
        p->flags |= BAD_DEVICE;
    if (p->count != SRI_ROWS && !p->flags)
        p->flags |= BAD_RESULT;
    if (!p->flags)
        sri_grade(p, profile == SRI_REVERSE);
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(ID, p, offsetof(struct sri_packet, rows) + p->count * sizeof *p->rows);
    accu_exact_scored(result, p->flags, BAD_TIMING);
}
