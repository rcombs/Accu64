/* #4008's cross-bank SW, LW and store-train selectors. Reuse the
   sampler's cached opening and closing taps for both instruction banks. */
enum { STT_FORWARD = 8, STT_REVERSE = 9, STT_MAGIC = 0x53545431 /* STT1 */ };
enum { STT_REG, STT_SAME, STT_NEIGHBOR, STT_OTHER, STT_OTHER_NEIGHBOR, STT_FOLLOWERS };
enum {
    STT_BANKS = 2, STT_GAPS = 3, STT_LENGTHS = 3, STT_MAX_STORES = 4, STT_WORDS = 5,
    STT_SINGLE_CASES = STT_BANKS * STT_BANKS * STT_GAPS * STT_FOLLOWERS * 2,
    STT_TRAIN_CASES = STT_BANKS * STT_LENGTHS * STT_FOLLOWERS * 2,
    STT_CASES = STT_SINGLE_CASES + STT_TRAIN_CASES + 4,
    STT_ROWS = STT_CASES * PHASES,
};
enum stt_kind { STT_SINGLE, STT_TRAIN, STT_LOOP };

struct stt_case {
    enum stt_kind kind;
    unsigned issuer, bank, gap, follower, stores;
    bool offer;
};
struct stt_bank { uint32_t before, words[STT_WORDS], after; };

struct stt_row {
    struct snl_observation sample;
    uint32_t cell, words[STT_BANKS][STT_WORDS], guards[STT_BANKS][2], clocks, flags;
    int32_t contrast, expected;
};
struct stt_packet {
    uint32_t magic, version, profile, count, flags, origin, elapsed, code;
    struct snl_state before, after;
    struct stt_row rows[STT_ROWS];
};

_Static_assert(offsetof(struct stt_packet, rows) == 88 && sizeof(struct stt_row) == 112 &&
               sizeof(struct stt_packet) <= ACCU_probe_packet_BYTES, "STT1 fixed capture layout");
_Static_assert(SNL_CODE_OFFSET + SNL_BODY_BYTES <= SCT_CHAIN_OFFSET - 4 &&
               SCT_CHAIN_OFFSET - 4 + sizeof(struct stt_bank) <= IMEM - DMEM,
               "Store-stream data and guards stay in both banks outside instructions");

extern const uint32_t stt_single_body[], stt_single_follow[], stt_train_body[], stt_train_follow[];
extern const uint32_t stt_loop_body[], stt_loop_offer[], stt_loop_follow[], stt_register[];

static const uint32_t stt_initial[STT_BANKS][STT_WORDS] = {
    {0x91c3a5fe, 0x957a604d, 0xc7296ad4, 0x84391f72, 0x3ea51f26},
    {0x632dd6ab, 0x6b49fa83, 0xb87ce540, 0x4f025cb9, 0xc4b67e31},
};

static struct stt_case stt_case(unsigned which)
{
    const bool offer = which & 1;
    if (which < STT_SINGLE_CASES) {
        const unsigned group = which / (2 * STT_FOLLOWERS);
        return (struct stt_case){STT_SINGLE, group / (STT_BANKS * STT_GAPS),
                                 group / STT_GAPS % STT_BANKS, group % STT_GAPS,
                                 which / 2 % STT_FOLLOWERS, 1, offer};
    }
    if (which < STT_SINGLE_CASES + STT_TRAIN_CASES) {
        const unsigned arm = which - STT_SINGLE_CASES;
        const unsigned group = arm / (2 * STT_FOLLOWERS);
        return (struct stt_case){STT_TRAIN, group / STT_LENGTHS, 1, 0,
                                 arm / 2 % STT_FOLLOWERS, 1u << (group % STT_LENGTHS), offer};
    }
    const unsigned follower = (which - STT_SINGLE_CASES - STT_TRAIN_CASES) / 2;
    return (struct stt_case){STT_LOOP, 1, 1, 0, follower, 1, offer};
}

static volatile struct stt_bank *stt_bank(unsigned bank)
{
    return (void *)(DMEM + bank * (IMEM - DMEM) + SCT_CHAIN_OFFSET - 4);
}

static unsigned stt_read_bank(struct stt_case c)
{
    return c.bank ^ (c.follower >= STT_OTHER);
}

static unsigned stt_read_word(struct stt_case c)
{
    /* Match the last offered word or the untouched word immediately after it. */
    return c.stores - 1 + (c.follower == STT_NEIGHBOR || c.follower == STT_OTHER_NEIGHBOR);
}

static uint32_t stt_word(struct stt_case c, unsigned bank, unsigned word)
{
    return c.offer && bank == c.bank && word < c.stores ? SNF_STORE_WORD : stt_initial[bank][word];
}

static uint32_t stt_value(struct stt_case c)
{
    const uint32_t value = c.follower == STT_REG ? SNF_STORE_WORD : stt_word(c, stt_read_bank(c), stt_read_word(c));
    if (c.kind != STT_LOOP)
        return value;
    uint32_t witness = 0;
    for (unsigned i = 0; i < SNL_ITERATIONS; ++i)
        witness = (witness << 1) ^ value;
    return witness;
}

static unsigned stt_slot(const uint32_t *label, const uint32_t *body)
{
    return ((uintptr_t)label - (uintptr_t)body) / sizeof(uint32_t);
}

static void stt_image(struct stt_case c, uint32_t image[SNL_BODY_BYTES / 4])
{
    const uint32_t *const bodies[] = {stt_single_body, stt_train_body, stt_loop_body};
    const uint32_t *const followers[] = {stt_single_follow, stt_train_follow, stt_loop_follow};
    const uint32_t *const body = bodies[c.kind];
    for (unsigned i = 0; i < SNL_BODY_BYTES / 4; ++i)
        image[i] = body[i];
    const unsigned offer = c.kind == STT_TRAIN ? STT_MAX_STORES - c.stores :
                           c.kind == STT_LOOP ? stt_slot(stt_loop_offer, body) : STT_GAPS - 1 - c.gap;
    if (c.offer) {
        for (unsigned i = 0; i < c.stores; ++i)
            image[offer + i] = *spd_store | (i * sizeof(uint32_t));
    }
    const unsigned follow = stt_slot(followers[c.kind], body);
    const uintptr_t read = (uintptr_t)&stt_bank(stt_read_bank(c))->words[stt_read_word(c)];
    const uintptr_t write = (uintptr_t)stt_bank(c.bank)->words;
    image[follow] = c.follower == STT_REG ? *stt_register : *spd_lw | (uint16_t)(read - write);
}

static void stt_sample(struct stt_row *row, unsigned cell, uintptr_t target, struct stt_case c,
                       uint32_t origin, uintptr_t code, uint32_t expected)
{
    row->cell = cell;
    for (unsigned bank = 0; bank < STT_BANKS; ++bank) {
        volatile struct stt_bank *const memory = stt_bank(bank);
        memory->before = memory->after = GUARD;
        for (unsigned i = 0; i < STT_WORDS; ++i)
            memory->words[i] = stt_initial[bank][i];
    }
    __asm__ volatile("sync" ::: "memory");
    const struct snl_plan plan = {
        .target = target, .data = (uintptr_t)stt_bank(c.bank)->words,
        .seed = SNF_STORE_WORD, .origin = origin, .phase = cell % PHASES, .sample = &row->sample,
    };
    ((snl_runner *)code)(&plan, 0, code);
    row->flags = snl_check_phase(&plan, &row->clocks);
    for (unsigned bank = 0; bank < STT_BANKS; ++bank) {
        const volatile struct stt_bank *const memory = stt_bank(bank);
        row->guards[bank][0] = memory->before;
        row->guards[bank][1] = memory->after;
        if (row->guards[bank][0] != GUARD || row->guards[bank][1] != GUARD)
            row->flags |= BAD_DATA;
        for (unsigned i = 0; i < STT_WORDS; ++i) {
            row->words[bank][i] = memory->words[i];
            if (row->words[bank][i] != stt_word(c, bank, i))
                row->flags |= BAD_DATA;
        }
    }
    if (row->sample.value != expected)
        row->flags |= BAD_RESULT;
}

static void stt_measure(struct stt_packet *p, bool reverse)
{
    for (unsigned i = 0; i < STT_CASES; ++i) {
        const unsigned which = reverse ? STT_CASES - 1 - i : i;
        const struct stt_case c = stt_case(which);
        const uintptr_t target = (c.issuer ? IMEM : DMEM) + SNL_CODE_OFFSET;
        uint32_t image[SNL_BODY_BYTES / 4];
        stt_image(c, image);
        prepare_image(target, image);
        if (!check_image(target, image)) {
            p->flags |= BAD_IMAGE;
            return;
        }
        for (unsigned k = 0; k < PHASES; ++k) {
            const unsigned phase = reverse ? PHASES - 1 - k : k;
            struct stt_row *const row = &p->rows[p->count++];
            stt_sample(row, which * PHASES + phase, target, c, p->origin, p->code, stt_value(c));
            p->flags |= row->flags;
        }
        if (!check_image(target, image)) {
            p->flags |= BAD_IMAGE;
            return;
        }
    }
}

static int32_t stt_phase_zero(struct stt_case c)
{
    /* Both reciprocal console scouts agree across issuers, LW banks,
       and word offsets. The eight-trip loop adds nine clocks per SW
       against either follower. The LW still costs 27 per iteration. */
    const int32_t load = c.follower != STT_REG ? 27 : 0;
    const int32_t stores = c.offer ? c.stores : 0;
    const int32_t extra_read = load && c.offer ? 3 : 0;
    if (c.kind == STT_LOOP)
        return 1925 + SNL_ITERATIONS * (load + 9 * stores);
    if (c.kind == STT_TRAIN)
        return 365 + load + 9 * stores + extra_read;
    /* DMEM leaves the additional LW cost at gaps 0 and 1. IMEM
       leaves it only at gap 0, with a larger store-only cost. */
    const unsigned aperture = c.bank ? 1 : 2;
    return 335 + load + (c.bank ? 9 : 3) * stores + (c.gap < aperture ? extra_read : 0);
}

static void stt_grade(struct stt_packet *p, bool reverse)
{
    for (unsigned i = 0; i < p->count; ++i) {
        struct stt_row *const row = &p->rows[i];
        const unsigned phase = row->cell % PHASES;
        const unsigned which = row->cell / PHASES;
        const unsigned control = which & ~1u;
        const unsigned ref_cell = control * PHASES + phase;
        const unsigned ref = reverse ? STT_ROWS - 1 - ref_cell : ref_cell;
        const int32_t clocks = stt_phase_zero(stt_case(which));
        const int32_t difference = clocks - stt_phase_zero(stt_case(control));
        row->expected = clocks - (int32_t)(phase % 3);
        row->contrast = (int32_t)row->clocks - (int32_t)p->rows[ref].clocks;
        if ((int32_t)row->clocks != row->expected || row->contrast != difference)
            row->flags |= BAD_TIMING;
        p->flags |= row->flags;
    }
}

static void stt_run(struct accu_result *result, unsigned profile)
{
    struct stt_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    const bool reverse = profile == STT_REVERSE;
    accu_probe_clear_buffers(p, sizeof *p);
    p->magic = STT_MAGIC;
    p->version = 1;
    p->profile = profile;
    p->code = (uintptr_t)(accu_scratch + SCT_CODE_OFFSET);
    p->elapsed = TICKS_READ();
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!accu_probe_quiet_ntsc_video())
        p->flags |= BAD_DEVICE;
    p->before = snl_state();
    if (!quiet(p->before))
        p->flags |= BAD_DEVICE;
    if (!accu_guard_rcp_origin(&p->origin))
        p->flags |= BAD_PHASE;
    if (!p->flags) {
        accu_install_code((void *)(uintptr_t)p->code, sp_cpu_clock, SCT_RUNNER_BYTES);
        stt_measure(p, reverse);
    }
    p->after = snl_state();
    if (!quiet(p->after) || p->before.status != p->after.status || p->before.pc != p->after.pc ||
        ((p->before.ri ^ p->after.ri) & ~RI_BANK))
        p->flags |= BAD_DEVICE;
    if (!p->flags)
        stt_grade(p, reverse);
    p->elapsed = TICKS_READ() - p->elapsed;
    accu_probe_capture(ID, p, offsetof(struct stt_packet, rows) + p->count * sizeof *p->rows);
    accu_exact_scored(result, p->flags, BAD_TIMING);
}
