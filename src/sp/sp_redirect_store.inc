#include "sp_redirect_store_layout.h"

/* How much does a CPU SW to SP memory cost when its next fetch is a
   branch target? Both store slots stay at the same PCs for every route.
   VR4300 UM §3.2.2 and the BEQ, LW and SW instruction entries specify
   alignment and delay-slot execution; the SP port's service is measured. */
enum { SRTD_FORWARD = 16, SRTD_REVERSE, SRTD_MAGIC = 0x53525444 /* SRTD */ };
enum { SRTD_LINE, SRTD_NEXT, SRTD_UNTAKEN, SRTD_FAR, SRTD_ROUTES };
enum { SRTD_ALU, SRTD_SAME, SRTD_OTHER, SRTD_SAME_GAP, SRTD_OTHER_GAP, SRTD_FOLLOWERS };
enum {
    SRTD_SINGLE_FOLLOWERS = 2 * SRTD_FOLLOWERS, SRTD_TRAIN_FOLLOWERS = 3,
    SRTD_SINGLE_CASES = SRTD_ROUTES * 2 * STT_BANKS * SRTD_SINGLE_FOLLOWERS * 2,
    SRTD_TRAIN_CASES = SRTD_ROUTES * 2 * STT_BANKS * SRTD_TRAIN_FOLLOWERS * 2,
    SRTD_CASES = SRTD_SINGLE_CASES + SRTD_TRAIN_CASES,
    SRTD_ROWS = SRTD_CASES * PHASES,
    SRTD_CODE = IMEM + SNL_CODE_OFFSET,
};

struct srtd_case {
    unsigned groups, route, position, bank, gap, follower;
    bool offer;
};
struct srtd_row {
    struct snl_observation sample;
    uint32_t lo, hi, ri, end, cell;
    uint32_t words[STT_BANKS], guards[STT_BANKS][2], clocks, flags;
    int32_t expected, contrast, interaction;
};
struct srtd_packet {
    uint32_t magic, version, profile, count, flags, origin, elapsed, code;
    struct snl_state before, after;
    uint32_t horizontal[2], restored;
    uint32_t original_code[SRTD_BODY_BYTES / 4];
    struct stt_bank original_banks[STT_BANKS];
    struct srtd_row rows[SRTD_ROWS];
};

extern const uint32_t srtd_single[], srtd_single_group[], srtd_train[], srtd_train_group[];
extern const uint32_t srtd_branches[], srtd_ops[];

_Static_assert(offsetof(struct srtd_row, lo) == STP_OBS_LO && offsetof(struct srtd_row, hi) == STP_OBS_HI &&
               offsetof(struct srtd_row, ri) == STP_OBS_RI && offsetof(struct srtd_row, end) == STP_OBS_END &&
               offsetof(struct srtd_packet, rows) == 604 && sizeof(struct srtd_row) == 100 &&
               sizeof(struct srtd_packet) <= ACCU_probe_packet_BYTES, "SRTD capture layout");
_Static_assert(SNL_CODE_OFFSET + SRTD_BODY_BYTES <= SCT_CHAIN_OFFSET - 4 &&
               !(SRTD_GROUP_BYTES & 31) && !(SRTD_FAR_SLOT & 31) && !(SRTD_NEAR_SLOT & 31),
               "SRTD instruction lines and guarded words are disjoint");

static const unsigned srtd_train_followers[] = {SRTD_ALU, SRTD_SAME, SRTD_FOLLOWERS + SRTD_OTHER_GAP};

static struct srtd_case srtd_describe(unsigned which)
{
    const bool train = which >= SRTD_SINGLE_CASES;
    const unsigned n = train ? SRTD_TRAIN_FOLLOWERS : SRTD_SINGLE_FOLLOWERS;
    const unsigned arm = train ? which - SRTD_SINGLE_CASES : which;
    const unsigned group = arm / (2 * n);
    unsigned follower = arm / 2 % n;
    if (train)
        follower = srtd_train_followers[follower];
    return (struct srtd_case){train ? SRTD_TRAIN : 1, group / (2 * STT_BANKS), group / STT_BANKS % 2,
                              group % STT_BANKS, follower / SRTD_FOLLOWERS, follower % SRTD_FOLLOWERS, arm & 1};
}

static unsigned srtd_read_bank(struct srtd_case c)
{
    return c.bank ^ (c.follower == SRTD_OTHER || c.follower == SRTD_OTHER_GAP);
}

static uint32_t srtd_word(struct srtd_case c, unsigned bank)
{
    return c.offer && c.bank == bank ? SNF_STORE_WORD : stt_initial[bank][0];
}

static uint32_t srtd_value(struct srtd_case c)
{
    const uint32_t operand = c.follower == SRTD_ALU ? SNF_STORE_WORD : srtd_word(c, srtd_read_bank(c));
    const uint32_t tag = c.route == SRTD_FAR ? SRTD_FAR_TAG : SRTD_NEAR_TAG;
    uint32_t value = 0;
    for (unsigned i = 0; i < c.groups; ++i)
        value = (value << 1) ^ (operand ^ SNF_STORE_WORD) ^ tag;
    return value;
}

static void srtd_image(struct srtd_case c, uint32_t image[SRTD_BODY_BYTES / 4])
{
    const uint32_t *const body = c.groups == 1 ? srtd_single : srtd_train;
    const uint32_t *const first = c.groups == 1 ? srtd_single_group : srtd_train_group;
    memcpy(image, body, SRTD_BODY_BYTES);
    uint32_t *group = image + stt_slot(first, body);
    const unsigned read_bank = srtd_read_bank(c);
    const uint16_t offset = ((int)read_bank - (int)c.bank) * (int)(IMEM - DMEM);
    const unsigned consumer = c.gap + 1 + (c.follower >= SRTD_SAME_GAP);

    for (unsigned i = 0; i < c.groups; ++i, group += SRTD_GROUP_BYTES / 4) {
        if (c.offer)
            group[(c.position ? SRTD_DELAY_SLOT : SRTD_PRE_SLOT) / 4] = srtd_ops[0];
        group[SRTD_BRANCH_SLOT / 4] = srtd_branches[c.route];
        uint32_t *follow = group + (c.route == SRTD_FAR ? SRTD_FAR_SLOT : SRTD_NEAR_SLOT) / 4;
        follow[c.gap] = c.follower == SRTD_ALU ? srtd_ops[1] : srtd_ops[2] | offset;
        follow[consumer] = srtd_ops[3];
    }
}

static void srtd_visit(struct srtd_packet *p, struct srtd_case c, unsigned cell)
{
    struct srtd_row *const r = &p->rows[p->count++];
    r->cell = cell;
    for (unsigned bank = 0; bank < STT_BANKS; ++bank) {
        volatile struct stt_bank *const memory = stt_bank(bank);
        memory->before = memory->after = GUARD;
        for (unsigned i = 0; i < STT_WORDS; ++i)
            memory->words[i] = stt_initial[bank][i];
    }
    __asm__ volatile("sync" ::: "memory");

    /* stp_call enters the fixed sampler, which preloads the plan and
       warms the sampler before bracketing BANK and gating on DPC phase.
       From the opening triplet to the closing triplet it touches only
       registers and the selected SP fetch, SW and LW. The RI read and
       sample-buffer writes follow the closing triplet. */
    const struct snl_plan plan = {
        .target = SRTD_CODE, .data = (uintptr_t)stt_bank(c.bank)->words, .seed = SNF_STORE_WORD,
        .origin = p->origin, .phase = cell % PHASES, .sample = &r->sample,
    };
    stp_call(&plan, p->code);
    r->flags = snl_check_phase(&plan, &r->clocks);
    if (r->end - r->sample.edge[0] >= STP_REFRESH_LIMIT ||
        (r->ri & RI_BANK) == 0 || ((r->ri ^ p->before.ri) & ~RI_BANK))
        r->flags |= BAD_PHASE;
    if (r->lo || r->hi || r->sample.value != srtd_value(c))
        r->flags |= BAD_RESULT;

    for (unsigned bank = 0; bank < STT_BANKS; ++bank) {
        const volatile struct stt_bank *const memory = stt_bank(bank);
        r->words[bank] = memory->words[0];
        r->guards[bank][0] = memory->before;
        r->guards[bank][1] = memory->after;
        if (r->words[bank] != srtd_word(c, bank) || r->guards[bank][0] != GUARD || r->guards[bank][1] != GUARD)
            r->flags |= BAD_DATA;
        for (unsigned i = 1; i < STT_WORDS; ++i)
            if (memory->words[i] != stt_initial[bank][i])
                r->flags |= BAD_DATA;
    }
    p->flags |= r->flags;
}

static void srtd_measure(struct srtd_packet *p, bool reverse)
{
    volatile uint32_t *const code = (void *)SRTD_CODE;
    uint32_t image[SRTD_BODY_BYTES / 4];
    for (unsigned i = 0; i < SRTD_CASES; ++i) {
        const unsigned which = reverse ? SRTD_CASES - 1 - i : i;
        const struct srtd_case c = srtd_describe(which);
        srtd_image(c, image);
        for (unsigned j = 0; j < SRTD_BODY_BYTES / 4; ++j)
            code[j] = image[j];
        __asm__ volatile("sync" ::: "memory");
        for (unsigned j = 0; j < PHASES; ++j)
            srtd_visit(p, c, which * PHASES + (reverse ? PHASES - 1 - j : j));
        for (unsigned j = 0; j < SRTD_BODY_BYTES / 4; ++j) {
            if (code[j] != image[j]) {
                p->flags |= BAD_IMAGE;
                return;
            }
        }
    }
}

static struct srtd_row *srtd_row_for(struct srtd_packet *p, unsigned cell, bool reverse)
{
    return &p->rows[reverse ? SRTD_ROWS - 1 - cell : cell];
}

static int32_t srtd_store_cost(struct srtd_case c)
{
    if (!c.offer)
        return 0;
    /* Same bank and other bank have identical service in this fixture.
       The extra three clocks survive different amounts of spacing
       for the two store banks. Both use the later store slot. */
    const bool load = c.follower != SRTD_ALU;
    const bool immediate = c.follower == SRTD_SAME || c.follower == SRTD_OTHER;
    const bool overlap = c.position && load && (c.bank ? !c.gap && immediate : !c.gap || immediate);
    return (c.bank ? 9 : 3) + 3 * overlap;
}

static void srtd_grade(struct srtd_packet *p, bool reverse)
{
    for (unsigned cell = 0; cell < SRTD_ROWS; ++cell) {
        struct srtd_row *const r = srtd_row_for(p, cell, reverse);
        const struct srtd_case c = srtd_describe(cell / PHASES);
        const unsigned phase = cell % PHASES;
        const unsigned followers = c.groups == 1 ? SRTD_SINGLE_FOLLOWERS : SRTD_TRAIN_FOLLOWERS;
        const unsigned line = cell - c.route * 2 * STT_BANKS * followers * 2 * PHASES;
        const unsigned control = c.offer ? cell - PHASES : cell;
        const unsigned line_control = c.offer ? line - PHASES : line;
        const int32_t read_cost = c.follower == SRTD_ALU ? 0 : 27;
        const int32_t store_cost = srtd_store_cost(c);
        const int32_t per_group = 480 + read_cost + store_cost;

        /* Two opposite-order console matrices yielded a 305-clock
           intercept and 480 clocks per padded register-only group.
           Each opening half has the same three-residue correction. */
        r->expected = 305 + (int32_t)c.groups * per_group - (int32_t)(phase % 3);
        r->contrast = (int32_t)r->clocks - (int32_t)srtd_row_for(p, control, reverse)->clocks;
        r->interaction = r->contrast - ((int32_t)srtd_row_for(p, line, reverse)->clocks -
                                        (int32_t)srtd_row_for(p, line_control, reverse)->clocks);
        if ((int32_t)r->clocks != r->expected || r->contrast != (int32_t)c.groups * store_cost || r->interaction)
            r->flags |= BAD_TIMING;
        if (c.groups == SRTD_TRAIN) {
            const unsigned arm = cell / PHASES - SRTD_SINGLE_CASES;
            const unsigned shape = arm / (2 * SRTD_TRAIN_FOLLOWERS);
            const unsigned follower = srtd_train_followers[arm / 2 % SRTD_TRAIN_FOLLOWERS];
            const unsigned single = ((shape * SRTD_SINGLE_FOLLOWERS + follower) * 2 + c.offer) * PHASES + phase;
            if ((int32_t)r->clocks - (int32_t)srtd_row_for(p, single, reverse)->clocks != (SRTD_TRAIN - 1) * per_group)
                r->flags |= BAD_TIMING;
        }
        p->flags |= r->flags;
    }
}

static void srtd_capture(struct accu_result *result)
{
    struct srtd_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    const volatile uint32_t *const code = (void *)SRTD_CODE;
    p->restored = 1;
    for (unsigned i = 0; i < SRTD_BODY_BYTES / 4; ++i)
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
    accu_probe_capture(ID, p, offsetof(struct srtd_packet, rows) + p->count * sizeof *p->rows);
    if (result->kind != ACCU_FAULT)
        accu_exact_scored(result, p->flags, BAD_TIMING);
}

static void srtd_run(struct accu_result *result, unsigned profile)
{
    struct srtd_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    accu_probe_clear_buffers(p, sizeof *p);
    p->magic = SRTD_MAGIC;
    p->version = 2;
    p->profile = profile;
    p->code = (uintptr_t)(accu_scratch + SCT_CODE_OFFSET);
    p->elapsed = TICKS_READ();
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    const volatile uint32_t *const code = (void *)SRTD_CODE;
    for (unsigned i = 0; i < SRTD_BODY_BYTES / 4; ++i)
        p->original_code[i] = code[i];
    for (unsigned bank = 0; bank < STT_BANKS; ++bank)
        p->original_banks[bank] = *stt_bank(bank);
    accu_after_cleanup(srtd_capture);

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
        srtd_measure(p, profile == SRTD_REVERSE);
    }
    p->after = snl_state();
    if (!quiet(p->after) || p->before.status != p->after.status || p->before.pc != p->after.pc ||
        ((p->before.ri ^ p->after.ri) & ~RI_BANK) || vi[7] != p->horizontal[0] || vi[8] != p->horizontal[1])
        p->flags |= BAD_DEVICE;
    if (p->count != SRTD_ROWS)
        p->flags |= BAD_PHASE;
    if (!p->flags)
        srtd_grade(p, profile == SRTD_REVERSE);
}
