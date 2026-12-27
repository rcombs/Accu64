#include "sp_read_pairs_layout.h"

/* Compare the extra cost of a second independent read with its matched
   single-load control. Both operands come from the selected SP bank,
   and all four arms issue CPU instructions from the same IMEM PCs. */
enum {
    SRP_FORWARD = 14, SRP_REVERSE = 15, SRP_MAGIC = 0x53525031, /* SRP1 */
    SRP_CODE = IMEM + SNL_CODE_OFFSET,
    SRP_NONE = 0, SRP_FIRST = 1, SRP_SECOND = 2, SRP_BOTH = 3, SRP_MASKS = 4,
    SRP_CASES = 2 * STT_BANKS * 2 * 2 * SRP_MASKS, SRP_ROWS = SRP_CASES * PHASES,
};

struct srp_case { unsigned groups, bank, gap, word, mask; };
struct srp_row {
    struct snl_observation sample;
    uint32_t lo, hi, ri, end, cell, words[STT_BANKS][STT_WORDS], guards[STT_BANKS][2], clocks, flags;
    uint32_t expected;
    int32_t interaction;
};
struct srp_packet {
    uint32_t magic, version, profile, count, flags, origin, elapsed, code;
    struct snl_state before, after;
    uint32_t horizontal[2];
    struct srp_row rows[SRP_ROWS];
};

extern const uint32_t srp_single[], srp_single_group[], srp_train[], srp_train_group[], srp_loads[];

/* Use the existing STP sampler wrapper for the post-close HI/LO and
   BANK observations. The loads in each body do not depend on it. */
_Static_assert(offsetof(struct srp_row, lo) == STP_OBS_LO && offsetof(struct srp_row, hi) == STP_OBS_HI &&
               offsetof(struct srp_row, ri) == STP_OBS_RI && offsetof(struct srp_row, end) == STP_OBS_END &&
               offsetof(struct srp_packet, rows) == 96 && sizeof(struct srp_row) == 128 &&
               sizeof(struct srp_packet) <= ACCU_probe_packet_BYTES, "SRP1 capture layout");
_Static_assert(SNL_CODE_OFFSET + SRP_BODY_BYTES <= SCT_CHAIN_OFFSET - 4, "SRP1 code and data are disjoint");

static struct srp_case srp_describe(unsigned which)
{
    return (struct srp_case){
        which < SRP_CASES / 2 ? 1 : SNL_ITERATIONS,
        (which / (4 * SRP_MASKS)) % STT_BANKS,
        (which / (2 * SRP_MASKS)) % 2,
        (which / SRP_MASKS) % 2,
        which % SRP_MASKS,
    };
}

static void srp_image(uint32_t *image, struct srp_case c)
{
    const uint32_t *const body = c.groups == 1 ? srp_single : srp_train;
    const uint32_t *const group = c.groups == 1 ? srp_single_group : srp_train_group;
    memcpy(image, body, SRP_BODY_BYTES);
    uint32_t *slot = image + stt_slot(group, body);
    for (unsigned i = 0; i < c.groups; ++i, slot += SRP_GROUP_WORDS) {
        if (c.mask & SRP_FIRST)
            slot[0] = srp_loads[0];
        if (c.mask & SRP_SECOND)
            slot[1 + c.gap] = srp_loads[1 + c.word];
    }
}

static void srp_visit(struct srp_packet *p, struct srp_case c, unsigned cell)
{
    struct srp_row *const r = &p->rows[p->count++];
    r->cell = cell;
    for (unsigned bank = 0; bank < STT_BANKS; ++bank) {
        volatile struct stt_bank *const memory = stt_bank(bank);
        memory->before = memory->after = GUARD;
        for (unsigned i = 0; i < STT_WORDS; ++i)
            memory->words[i] = stt_initial[bank][i];
    }
    __asm__ volatile("sync" ::: "memory");
    const struct snl_plan plan = {
        .target = SRP_CODE, .data = (uintptr_t)stt_bank(c.bank)->words, .origin = p->origin,
        .phase = cell % PHASES, .sample = &r->sample,
    };
    stp_call(&plan, p->code);
    r->flags = snl_check_phase(&plan, &r->clocks);
    /* Use the same quiet portion of the rising BANK interval as STP1.
       The wrapper reads RI after the sampler has closed all Count taps. */
    if (r->end - r->sample.edge[0] >= STP_REFRESH_LIMIT ||
        (r->ri & RI_BANK) == 0 || ((r->ri ^ p->before.ri) & ~RI_BANK))
        r->flags |= BAD_PHASE;

    const uint32_t first = c.mask & SRP_FIRST ? stt_initial[c.bank][0] : SRP_FIRST_SEED;
    const uint32_t second = c.mask & SRP_SECOND ? stt_initial[c.bank][c.word] : SRP_SECOND_SEED;
    uint32_t witness = 0;
    for (unsigned i = 0; i < c.groups; ++i)
        witness = ((witness << 1) + first) ^ second;
    if (r->hi != first || r->lo != second || r->sample.value != witness)
        r->flags |= BAD_RESULT;
    for (unsigned bank = 0; bank < STT_BANKS; ++bank) {
        const volatile struct stt_bank *const memory = stt_bank(bank);
        r->guards[bank][0] = memory->before;
        r->guards[bank][1] = memory->after;
        if (r->guards[bank][0] != GUARD || r->guards[bank][1] != GUARD)
            r->flags |= BAD_DATA;
        for (unsigned i = 0; i < STT_WORDS; ++i) {
            r->words[bank][i] = memory->words[i];
            if (r->words[bank][i] != stt_initial[bank][i])
                r->flags |= BAD_DATA;
        }
    }
    p->flags |= r->flags;
}

static void srp_measure(struct srp_packet *p, bool reverse)
{
    volatile uint32_t *const code = (void *)SRP_CODE;
    for (unsigned i = 0; i < SRP_CASES; ++i) {
        const unsigned which = reverse ? SRP_CASES - 1 - i : i;
        const struct srp_case c = srp_describe(which);
        uint32_t image[SRP_BODY_BYTES / 4];
        srp_image(image, c);
        for (unsigned word = 0; word < SRP_BODY_BYTES / 4; ++word)
            code[word] = image[word];
        __asm__ volatile("sync" ::: "memory");
        for (unsigned k = 0; k < PHASES; ++k) {
            const unsigned phase = reverse ? PHASES - 1 - k : k;
            srp_visit(p, c, which * PHASES + phase);
        }
        for (unsigned word = 0; word < SRP_BODY_BYTES / 4; ++word)
            if (code[word] != image[word])
                p->flags |= BAD_IMAGE;
    }
}

static const struct srp_row *srp_cell(const struct srp_packet *p, unsigned cell, bool reverse)
{
    return &p->rows[reverse ? SRP_ROWS - 1 - cell : cell];
}

static void srp_grade(struct srp_packet *p, bool reverse)
{
    for (unsigned i = 0; i < p->count; ++i) {
        struct srp_row *const r = &p->rows[i];
        const struct srp_case c = srp_describe(r->cell / PHASES);
        const unsigned phase = r->cell % PHASES;
        const unsigned loads = (c.mask & SRP_FIRST) + (c.mask >> 1);
        /* Original console, on both Count halves, takes 30 clocks
           per additional IMEM instruction and 27 per independent LW.
           Use the one-group baseline and check the eight-group slope. */
        const unsigned basis = 455 + (c.groups - 1) * SRP_GROUP_WORDS * 30;
        r->expected = basis - phase % 3 + c.groups * loads * 27;
        if (c.mask == SRP_BOTH) {
            const unsigned base = r->cell - SRP_BOTH * PHASES;
            const int32_t neither = srp_cell(p, base + SRP_NONE * PHASES, reverse)->clocks;
            const int32_t first = srp_cell(p, base + SRP_FIRST * PHASES, reverse)->clocks;
            const int32_t second = srp_cell(p, base + SRP_SECOND * PHASES, reverse)->clocks;
            r->interaction = (int32_t)r->clocks - first - second + neither;
        }
        if (r->clocks != r->expected || r->interaction != 0)
            r->flags |= BAD_TIMING;
        p->flags |= r->flags;
    }
}

static void srp_run(struct accu_result *result, unsigned profile)
{
    struct srp_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    accu_probe_clear_buffers(p, sizeof *p);
    p->magic = SRP_MAGIC;
    p->version = 2;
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
        srp_measure(p, profile == SRP_REVERSE);
    }
    p->after = snl_state();
    if (!quiet(p->after) || p->before.status != p->after.status || p->before.pc != p->after.pc ||
        ((p->before.ri ^ p->after.ri) & ~RI_BANK) || vi[7] != p->horizontal[0] || vi[8] != p->horizontal[1])
        p->flags |= BAD_DEVICE;
    if (!p->flags)
        srp_grade(p, profile == SRP_REVERSE);
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(ID, p, offsetof(struct srp_packet, rows) + p->count * sizeof *p->rows);
    accu_exact_scored(result, p->flags, BAD_TIMING);
}
