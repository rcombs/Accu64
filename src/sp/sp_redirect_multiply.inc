#include "sp_redirect_multiply_layout.h"

/* Branch and arithmetic are independent factors. Each branch arm has
   its own slot-matched ALU control and the same independent delay slot
   before either operation. */
enum { SRM_FORWARD = 0x16, SRM_REVERSE, SRM_MAGIC = 0x53524d31 /* SRM1 */ };
enum {
    SRM_CODE = IMEM + SNL_CODE_OFFSET, SRM_WORDS = SRM_BODY_BYTES / 4,
    SRM_FORMS = 2 * 2 * 2, SRM_CASES = 2 * SRTD_ROUTES * SRM_FORMS, SRM_ROWS = SRM_CASES * PHASES,
};

struct srm_case { unsigned groups, route; bool store, dependent, multiply; };
struct srm_row {
    struct snl_observation sample;
    uint32_t lo, hi, ri, end, cell, word, guards[2], clocks, flags;
    int32_t expected, multiply_excess, redirect_interaction;
};
struct srm_packet {
    uint32_t magic, version, profile, count, flags, origin, elapsed, code;
    struct snl_state before, after;
    uint32_t horizontal[2], restored;
    uint32_t original_code[SRM_WORDS];
    struct stt_bank original_banks[STT_BANKS];
    struct srm_row rows[SRM_ROWS];
};

extern const uint32_t srm_single[], srm_single_group[], srm_train[], srm_train_group[];
extern const uint32_t srm_multiply[], srm_consume[];

_Static_assert(offsetof(struct srm_row, lo) == STP_OBS_LO && offsetof(struct srm_row, hi) == STP_OBS_HI &&
               offsetof(struct srm_row, ri) == STP_OBS_RI && offsetof(struct srm_row, end) == STP_OBS_END &&
               offsetof(struct srm_packet, rows) == 636 && sizeof(struct srm_row) == 88 &&
               sizeof(struct srm_packet) <= ACCU_probe_packet_BYTES, "SRM1 capture layout");
_Static_assert(SNL_CODE_OFFSET + SRM_BODY_BYTES <= SCT_CHAIN_OFFSET - 4 &&
               !(SRM_BODY_BYTES & 31) && !(SRM_GROUP_BYTES & 31) && !(SRM_PREFIX_BYTES & 31),
               "SRM1 fixed instruction lines and guarded data are disjoint");

static struct srm_case srm_describe(unsigned which)
{
    return (struct srm_case){
        which < SRM_CASES / 2 ? 1 : SRM_TRAIN, which / SRM_FORMS % SRTD_ROUTES,
        which & 4, which & 2, which & 1,
    };
}

static void srm_patch_leg(uint32_t *leg, struct srm_case c)
{
    if (c.multiply) {
        leg[0] = srm_multiply[0];
        leg[1] = srm_multiply[1];
        leg[3] = srm_multiply[2];
    }
    if (c.dependent)
        leg[2] = *srm_consume;
}

static void srm_image(uint32_t image[SRM_WORDS], struct srm_case c)
{
    const uint32_t *const body = c.groups == 1 ? srm_single : srm_train;
    const uint32_t *const first = c.groups == 1 ? srm_single_group : srm_train_group;
    memcpy(image, body, SRM_BODY_BYTES);
    uint32_t *group = image + stt_slot(first, body);
    for (unsigned i = 0; i < c.groups; ++i, group += SRM_GROUP_BYTES / 4) {
        if (c.store)
            group[SRTD_PRE_SLOT / 4] = srtd_ops[0];
        group[SRTD_BRANCH_SLOT / 4] = srtd_branches[c.route];
        srm_patch_leg(group + SRTD_NEAR_SLOT / 4, c);
        srm_patch_leg(group + SRTD_FAR_SLOT / 4, c);
    }
}

static void srm_visit(struct srm_packet *p, struct srm_case c, unsigned cell)
{
    struct srm_row *const r = &p->rows[p->count++];
    volatile struct stt_bank *const memory = stt_bank(1);
    r->cell = cell;
    memory->before = memory->after = GUARD;
    for (unsigned i = 0; i < STT_WORDS; ++i)
        memory->words[i] = stt_initial[1][i];
    __asm__ volatile("sync" ::: "memory");
    const struct snl_plan plan = {
        .target = SRM_CODE, .data = (uintptr_t)memory->words, .seed = SNF_STORE_WORD,
        .origin = p->origin, .phase = cell % PHASES, .sample = &r->sample,
    };
    stp_call(&plan, p->code);
    r->flags = snl_check_phase(&plan, &r->clocks);
    if (r->end - r->sample.edge[0] >= STP_REFRESH_LIMIT ||
        !(r->ri & RI_BANK) || ((r->ri ^ p->before.ri) & ~RI_BANK))
        r->flags |= BAD_PHASE;

    const uint32_t tag = c.route == SRTD_FAR ? SRTD_FAR_TAG : SRTD_NEAR_TAG;
    uint32_t marker = 0;
    for (unsigned i = 0; i < c.groups; ++i)
        marker = ((marker + 1) ^ tag) << 1;
    /* Bit 31 records any product or consumer mismatch in any group.
       The low marker bits account for every delay slot and successor. */
    if (r->hi != STP_OP_A || r->lo != STP_OP_B || r->sample.value != marker)
        r->flags |= BAD_RESULT;
    r->word = memory->words[0];
    r->guards[0] = memory->before;
    r->guards[1] = memory->after;
    if (r->word != (c.store ? SNF_STORE_WORD : stt_initial[1][0]) ||
        r->guards[0] != GUARD || r->guards[1] != GUARD)
        r->flags |= BAD_DATA;
    for (unsigned i = 1; i < STT_WORDS; ++i)
        if (memory->words[i] != stt_initial[1][i])
            r->flags |= BAD_DATA;
    p->flags |= r->flags;
}

static void srm_measure(struct srm_packet *p, bool reverse)
{
    volatile uint32_t *const code = (void *)SRM_CODE;
    uint32_t image[SRM_WORDS];
    for (unsigned i = 0; i < SRM_CASES; ++i) {
        const unsigned which = reverse ? SRM_CASES - 1 - i : i;
        const struct srm_case c = srm_describe(which);
        srm_image(image, c);
        for (unsigned j = 0; j < SRM_WORDS; ++j)
            code[j] = image[j];
        __asm__ volatile("sync" ::: "memory");
        for (unsigned j = 0; j < PHASES; ++j)
            srm_visit(p, c, which * PHASES + (reverse ? PHASES - 1 - j : j));
        for (unsigned j = 0; j < SRM_WORDS; ++j)
            if (code[j] != image[j]) {
                p->flags |= BAD_IMAGE;
                return;
            }
    }
}

static int32_t srm_clocks(const struct srm_packet *p, unsigned cell, bool reverse)
{
    return p->rows[reverse ? SRM_ROWS - 1 - cell : cell].clocks;
}

static void srm_grade(struct srm_packet *p, bool reverse)
{
    for (unsigned i = 0; i < p->count; ++i) {
        struct srm_row *const r = &p->rows[i];
        const struct srm_case c = srm_describe(r->cell / PHASES);
        /* Use the enclosing SP issue model from SRTD and SRI1:
           30 clocks per CPU instruction and nine more per IMEM SW.
           FXO1 measures full MULTU overlap during sequential SP fetch. */
        const unsigned lead = SRM_PREFIX_BYTES / 4 + SRM_RETURN_WORDS;
        const unsigned group_clocks = 30 * SRM_GROUP_CLOCK_SLOTS + (c.store ? 9 : 0);
        r->expected = 5 + 30 * lead + c.groups * group_clocks - r->cell % PHASES % 3;
        if (!accu_timing_in_range(r->clocks, r->expected, r->expected))
            r->flags |= BAD_TIMING;
        if (c.multiply) {
            const unsigned line = r->cell - c.route * SRM_FORMS * PHASES;
            r->multiply_excess = (int32_t)r->clocks - srm_clocks(p, r->cell - PHASES, reverse);
            r->redirect_interaction = r->multiply_excess -
                (srm_clocks(p, line, reverse) - srm_clocks(p, line - PHASES, reverse));
            const bool overlap_ok = accu_timing_in_range(r->multiply_excess, 0, 0);
            const bool interaction_ok = accu_timing_in_range(r->redirect_interaction, 0, 0);
            if (!overlap_ok || !interaction_ok)
                r->flags |= BAD_TIMING;
        }
        p->flags |= r->flags;
    }
}

static void srm_capture(struct accu_result *result)
{
    struct srm_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    const volatile uint32_t *const code = (void *)SRM_CODE;
    p->restored = 1;
    for (unsigned i = 0; i < SRM_WORDS; ++i)
        if (code[i] != p->original_code[i])
            p->restored = 0;
    for (unsigned bank = 0; bank < STT_BANKS; ++bank) {
        const struct stt_bank now = *stt_bank(bank);
        if (memcmp(&now, &p->original_banks[bank], sizeof now))
            p->restored = 0;
    }
    if (!p->restored)
        p->flags |= BAD_DATA;
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(ID, p, offsetof(struct srm_packet, rows) + p->count * sizeof p->rows[0]);
    if (result->kind != ACCU_FAULT)
        accu_exact_scored(result, p->flags, BAD_TIMING);
}

static void srm_run(struct accu_result *result, unsigned profile)
{
    struct srm_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    accu_probe_clear_buffers(p, sizeof *p);
    p->magic = SRM_MAGIC;
    p->version = 1;
    p->profile = profile;
    p->code = (uintptr_t)(accu_scratch + SCT_CODE_OFFSET);
    p->elapsed = TICKS_READ();
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    const volatile uint32_t *const code = (void *)SRM_CODE;
    for (unsigned i = 0; i < SRM_WORDS; ++i)
        p->original_code[i] = code[i];
    for (unsigned bank = 0; bank < STT_BANKS; ++bank)
        p->original_banks[bank] = *stt_bank(bank);
    accu_after_cleanup(srm_capture);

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
        srm_measure(p, profile == SRM_REVERSE);
    }
    p->after = snl_state();
    if (!quiet(p->after) || p->before.status != p->after.status || p->before.pc != p->after.pc ||
        ((p->before.ri ^ p->after.ri) & ~RI_BANK) || vi[7] != p->horizontal[0] || vi[8] != p->horizontal[1])
        p->flags |= BAD_DEVICE;
    if (p->count != SRM_ROWS)
        p->flags |= BAD_PHASE;
    if (!p->flags)
        srm_grade(p, profile == SRM_REVERSE);
}
