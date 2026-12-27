#include "sp_store_phase_layout.h"

/* All six openings share the STT1 sampler. The independent and dependent
   arms store the same words at the same PCs from a fixed IMEM image. */
enum { STP_FORWARD = 12, STP_REVERSE = 13, STP_MAGIC = 0x53545031 /* STP1 */ };
enum { STP_NONE, STP_ONE, STP_TWO, STP_DEPENDENT, STP_RETURN_MULTU, STP_MODES };
enum {
    STP_MASKS = 4, STP_LENGTHS = 2,
    STP_CASES = STP_LENGTHS * STP_MODES * STT_BANKS * STP_MASKS,
    STP_ROWS = STP_CASES * PHASES,
    STP_BLOCK_CODE = IMEM + SNL_CODE_OFFSET,
    STP_REFRESH_LIMIT = 2048,
};

struct stp_case { unsigned length, mode, bank, mask; };
struct stp_row {
    struct snl_observation sample;
    uint32_t lo, hi, ri, end, cell, words[STT_BANKS][STT_WORDS], guards[STT_BANKS][2], clocks, flags;
    int32_t expected, contrast;
};
struct stp_packet {
    uint32_t magic, version, profile, count, flags, origin, elapsed, code;
    struct snl_state before, after;
    uint32_t horizontal[2];
    struct stp_row rows[STP_ROWS];
};

extern const uint32_t stp_single[], stp_single_group[], stp_train[], stp_train_group[], stp_patches[];
extern const uint32_t stp_single_return_slot[], stp_train_return_slot[];
extern void stp_call(const struct snl_plan *, uintptr_t);

_Static_assert(offsetof(struct stp_row, lo) == STP_OBS_LO && offsetof(struct stp_row, hi) == STP_OBS_HI &&
               offsetof(struct stp_row, ri) == STP_OBS_RI && offsetof(struct stp_row, end) == STP_OBS_END &&
               offsetof(struct stp_packet, rows) == 96 && sizeof(struct stp_row) == 128 &&
               sizeof(struct stp_packet) <= ACCU_probe_packet_BYTES, "STP1 capture layout");
_Static_assert(SNL_CODE_OFFSET + STP_BODY_BYTES <= SCT_CHAIN_OFFSET - 4,
               "STP1 code, data and guards are disjoint");

static struct stp_case stp_describe(unsigned which)
{
    const unsigned length = which / (STP_MODES * STT_BANKS * STP_MASKS);
    return (struct stp_case){length, which / (STT_BANKS * STP_MASKS) % STP_MODES,
                             which / STP_MASKS % STT_BANKS, which % STP_MASKS};
}

static void stp_image(uint32_t *image, struct stp_case c)
{
    const uint32_t *const body = c.length ? stp_train : stp_single;
    const uint32_t *const group = c.length ? stp_train_group : stp_single_group;
    const unsigned groups = c.length ? SNL_ITERATIONS : 1;
    memcpy(image, body, STP_BODY_BYTES);
    uint32_t *slot = image + stt_slot(group, body);
    for (unsigned i = 0; i < groups; ++i, slot += STP_GROUP_WORDS) {
        if (c.mode == STP_TWO)
            slot[0] = stp_patches[0];
        if (c.mode != STP_NONE && c.mode != STP_RETURN_MULTU)
            slot[1] = stp_patches[0];
        if (c.mode == STP_DEPENDENT) {
            slot[2] = stp_patches[1];
            slot[4] = stp_patches[3];
        }
        if (c.mask & 1)
            slot[3] = stp_patches[2];
        if (c.mask & 2)
            slot[5] = stp_patches[4];
    }
    if (c.mode == STP_RETURN_MULTU) {
        const uint32_t *const return_slot = c.length ? stp_train_return_slot : stp_single_return_slot;
        image[stt_slot(return_slot, body)] = stp_patches[0];
    }
}

static void stp_visit(struct stp_packet *p, struct stp_case c, unsigned cell)
{
    struct stp_row *const r = &p->rows[p->count++];
    r->cell = cell;
    for (unsigned bank = 0; bank < STT_BANKS; ++bank) {
        volatile struct stt_bank *const memory = stt_bank(bank);
        memory->before = memory->after = GUARD;
        for (unsigned i = 0; i < STT_WORDS; ++i)
            memory->words[i] = stt_initial[bank][i];
    }
    __asm__ volatile("sync" ::: "memory");
    const struct snl_plan plan = {
        .target = STP_BLOCK_CODE, .data = (uintptr_t)stt_bank(c.bank)->words, .origin = p->origin,
        .phase = cell % PHASES, .sample = &r->sample,
    };
    stp_call(&plan, p->code);
    r->flags = snl_check_phase(&plan, &r->clocks);
    /* At H_SYNC 3093, the next BANK transition is about 2978 Count
       after this rise. Keep the post-close observation inside it. */
    if (r->end - r->sample.edge[0] >= STP_REFRESH_LIMIT ||
        (r->ri & RI_BANK) == 0 || ((r->ri ^ p->before.ri) & ~RI_BANK))
        r->flags |= BAD_PHASE;
    const uint64_t product = (uint64_t)STP_OP_A * STP_OP_B;
    const uint32_t lo = (uint32_t)product, hi = product >> 32;
    if (r->lo != (c.mode == STP_NONE ? 0 : lo) || r->hi != (c.mode == STP_NONE ? 0 : hi) ||
        r->sample.value != (lo ^ hi ^ STP_DRAIN_XOR))
        r->flags |= BAD_RESULT;
    for (unsigned bank = 0; bank < STT_BANKS; ++bank) {
        const volatile struct stt_bank *const memory = stt_bank(bank);
        r->guards[bank][0] = memory->before;
        r->guards[bank][1] = memory->after;
        if (r->guards[bank][0] != GUARD || r->guards[bank][1] != GUARD)
            r->flags |= BAD_DATA;
        for (unsigned i = 0; i < STT_WORDS; ++i) {
            const bool written = bank == c.bank && i < 2 && (c.mask & (1u << i));
            r->words[bank][i] = memory->words[i];
            if (r->words[bank][i] != (written ? (i ? hi : lo) : stt_initial[bank][i]))
                r->flags |= BAD_DATA;
        }
    }
    p->flags |= r->flags;
}

static void stp_measure(struct stp_packet *p, bool reverse)
{
    volatile uint32_t *const code = (void *)STP_BLOCK_CODE;
    for (unsigned i = 0; i < STP_CASES; ++i) {
        const unsigned which = reverse ? STP_CASES - 1 - i : i;
        const struct stp_case c = stp_describe(which);
        uint32_t image[STP_BODY_BYTES / 4];
        stp_image(image, c);
        for (unsigned word = 0; word < STP_BODY_BYTES / 4; ++word)
            code[word] = image[word];
        __asm__ volatile("sync" ::: "memory");
        for (unsigned k = 0; k < PHASES; ++k) {
            const unsigned phase = reverse ? PHASES - 1 - k : k;
            stp_visit(p, c, which * PHASES + phase);
        }
        for (unsigned word = 0; word < STP_BODY_BYTES / 4; ++word)
            if (code[word] != image[word])
                p->flags |= BAD_IMAGE;
    }
}

static void stp_grade(struct stp_packet *p, bool reverse)
{
    for (unsigned i = 0; i < p->count; ++i) {
        struct stp_row *const r = &p->rows[i];
        const struct stp_case c = stp_describe(r->cell / PHASES);
        const unsigned phase = r->cell % PHASES;
        const unsigned ref_cell = r->cell - c.mask * PHASES;
        const unsigned ref = reverse ? STP_ROWS - 1 - ref_cell : ref_cell;
        const unsigned repeats = c.length ? SNL_ITERATIONS : 1;
        const unsigned stores = (c.mask & 1) + (c.mask >> 1);
        const int32_t excess = repeats * stores * (c.bank ? 9 : 3);
        /* The reciprocal original-console matrix gives the same totals
           for all in-train multiply arms. Moving the multiply to the
           return delay slot adds four clocks in every matched cell. */
        const int32_t base = (c.length ? 1865 : 605) + (c.mode == STP_RETURN_MULTU ? 4 : 0);
        r->expected = base - (int32_t)(phase % 3) + excess;
        r->contrast = (int32_t)r->clocks - (int32_t)p->rows[ref].clocks;
        if ((int32_t)r->clocks != r->expected || r->contrast != excess)
            r->flags |= BAD_TIMING;
        p->flags |= r->flags;
    }
}

static void stp_run(struct accu_result *result, unsigned profile)
{
    struct stp_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    accu_probe_clear_buffers(p, sizeof *p);
    p->magic = STP_MAGIC;
    p->version = 3;
    p->profile = profile;
    p->code = (uintptr_t)(accu_scratch + SCT_CODE_OFFSET);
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
        stp_measure(p, profile == STP_REVERSE);
    }
    p->after = snl_state();
    if (!quiet(p->after) || p->before.status != p->after.status || p->before.pc != p->after.pc ||
        ((p->before.ri ^ p->after.ri) & ~RI_BANK) || vi[7] != p->horizontal[0] || vi[8] != p->horizontal[1])
        p->flags |= BAD_DEVICE;
    if (!p->flags)
        stp_grade(p, profile == STP_REVERSE);
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(ID, p, offsetof(struct stp_packet, rows) + p->count * sizeof *p->rows);
    accu_exact_scored(result, p->flags, BAD_TIMING);
}
