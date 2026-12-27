enum {
    SPD_FORWARD = 6, SPD_REVERSE = 7, SPD_MAGIC = 0x50534454, /* PSDT */
};
enum {
    SPD_REGISTER, SPD_LBU_SAME, SPD_LBU_NEIGHBOR, SPD_LBU_OTHER,
    SPD_LW_SAME, SPD_LW_NEIGHBOR, SPD_LW_OTHER, SPD_FOLLOWERS,
};
enum {
    SPD_FETCH_CASES = 4 * 2 * SPD_FOLLOWERS,
    SPD_TAIL_VARIANTS = 5, SPD_CASES = SPD_FETCH_CASES + 4 * SPD_TAIL_VARIANTS,
    SPD_ROWS = SPD_CASES * PHASES,
};

struct spd_row {
    struct snl_observation sample;
    uint32_t cell, word[2][2], guard[2][2], clocks, flags;
    int32_t contrast, expected;
};

struct spd_packet {
    uint32_t magic, version, profile, count, flags, origin, elapsed, code;
    struct snl_state before, after;
    struct spd_row rows[SPD_ROWS];
};

struct spd_case {
    unsigned bank, gap, follower, slot;
    bool store, tail, sp_link;
};

extern const uint32_t spd_load_body[], spd_follow_slots[];
extern const uint32_t spd_return_body[], spd_return_slots[], spd_return_delay[];
extern const uint32_t spd_store[], spd_register[], spd_lbu[], spd_lw[], spd_consume[], spd_sp_link[];

_Static_assert(offsetof(struct spd_packet, rows) == 88 && sizeof(struct spd_row) == 88 &&
               sizeof(struct spd_packet) + sizeof(struct snl_packet) <= ACCU_probe_packet_BYTES,
               "Posted-store distance trace fits in the fixed probe workspace");

static const uint32_t spd_initial[2][2] = {
    {0x91c3a5feu, 0x957a604du},
    {0x632dd6abu, 0x6b49fa83u},
};

struct spd_bank { uint32_t before, words[2], after; };

static volatile struct spd_bank *spd_data(unsigned bank)
{
    return (void *)(DMEM + SCT_CHAIN_OFFSET - sizeof(uint32_t) + bank * (IMEM - DMEM));
}

static struct spd_case spd_case(unsigned which)
{
    if (which < SPD_FETCH_CASES) {
        const unsigned group = which / (2 * SPD_FOLLOWERS);
        return (struct spd_case){.bank = group == 3, .gap = group % 3,
                                 .follower = which / 2 % SPD_FOLLOWERS, .store = which & 1};
    }
    const unsigned tail = which - SPD_FETCH_CASES;
    const unsigned slot = tail % SPD_TAIL_VARIANTS;
    return (struct spd_case){.bank = tail / (2 * SPD_TAIL_VARIANTS), .slot = slot,
                             .store = slot != 0, .tail = true,
                             .sp_link = tail / SPD_TAIL_VARIANTS % 2};
}

static unsigned spd_read_bank(struct spd_case c)
{
    return c.bank ^ (c.follower == SPD_LBU_OTHER || c.follower == SPD_LW_OTHER);
}

static unsigned spd_read_word(struct spd_case c)
{
    return c.follower == SPD_LBU_NEIGHBOR || c.follower == SPD_LW_NEIGHBOR;
}

static bool spd_byte(struct spd_case c)
{
    return c.follower >= SPD_LBU_SAME && c.follower <= SPD_LBU_OTHER;
}

static void spd_image(struct spd_case c, uint32_t image[SNL_BODY_BYTES / 4])
{
    const uint32_t *const body = c.tail ? spd_return_body : spd_load_body;
    for (unsigned i = 0; i < SNL_BODY_BYTES / 4; ++i)
        image[i] = body[i];

    if (c.tail) {
        if (c.sp_link) {
            image[1] = spd_sp_link[0];
            image[2] = spd_sp_link[1];
        }
        /* VR4300 UM p. 438: the JR delay instruction executes before
           fetching the selected continuation. Its store stays in bounds. */
        if (c.store) {
            const unsigned slot = c.slot == 4 ? spd_return_delay - spd_return_body :
                                  spd_return_slots - spd_return_body + 3 - c.slot;
            image[slot] = *spd_store;
        }
        return;
    }

    if (c.store)
        image[0] = *spd_store;
    const unsigned slot = spd_follow_slots - spd_load_body + c.gap;
    if (c.follower == SPD_REGISTER) {
        image[slot] = *spd_register;
    } else {
        const uintptr_t read = (uintptr_t)&spd_data(spd_read_bank(c))->words[spd_read_word(c)];
        const uintptr_t write = (uintptr_t)spd_data(c.bank)->words;
        image[slot] = (spd_byte(c) ? *spd_lbu : *spd_lw) | (uint16_t)(read - write);
    }
    image[slot + 1] = *spd_consume;
}

static void spd_visit(struct spd_packet *p, unsigned which, unsigned phase, struct spd_case c)
{
    struct spd_row *const row = &p->rows[p->count++];
    row->cell = which * PHASES + phase;
    for (unsigned bank = 0; bank < 2; ++bank) {
        volatile struct spd_bank *const memory = spd_data(bank);
        memory->before = GUARD;
        memory->words[0] = spd_initial[bank][0];
        memory->words[1] = spd_initial[bank][1];
        memory->after = GUARD;
    }
    __asm__ volatile("sync" ::: "memory");
    const struct snl_plan plan = {
        .target = DMEM + SNL_CODE_OFFSET, .data = (uintptr_t)spd_data(c.bank)->words,
        .seed = SNF_STORE_WORD, .origin = p->origin, .phase = phase, .sample = &row->sample,
    };
    ((snl_runner *)(uintptr_t)p->code)(&plan, 0, p->code);
    row->flags = snl_check_phase(&plan, &row->clocks);

    /* Publish the data observations only after the closing triplet.
       Check the destination as well as the untouched neighboring word
       and both guards in each SP bank. */
    for (unsigned bank = 0; bank < 2; ++bank) {
        const volatile struct spd_bank *const memory = spd_data(bank);
        row->word[bank][0] = memory->words[0];
        row->word[bank][1] = memory->words[1];
        row->guard[bank][0] = memory->before;
        row->guard[bank][1] = memory->after;
        const uint32_t first = c.store && c.bank == bank ? SNF_STORE_WORD : spd_initial[bank][0];
        if (row->word[bank][0] != first || row->word[bank][1] != spd_initial[bank][1] ||
            row->guard[bank][0] != GUARD || row->guard[bank][1] != GUARD)
            row->flags |= BAD_DATA;
    }

    uint32_t expected = SNF_STORE_WORD & 255;
    if (!c.tail && c.follower != SPD_REGISTER) {
        const unsigned bank = spd_read_bank(c), word = spd_read_word(c);
        expected = c.store && bank == c.bank && !word ? SNF_STORE_WORD : spd_initial[bank][word];
        if (spd_byte(c))
            expected >>= 24;
    }
    if (row->sample.value != expected)
        row->flags |= BAD_RESULT;
    p->flags |= row->flags;
}

static void spd_measure(struct spd_packet *p, bool reverse)
{
    const uintptr_t target = DMEM + SNL_CODE_OFFSET;
    for (unsigned i = 0; i < SPD_CASES; ++i) {
        const unsigned which = reverse ? SPD_CASES - 1 - i : i;
        const struct spd_case c = spd_case(which);
        uint32_t image[SNL_BODY_BYTES / 4];
        spd_image(c, image);
        prepare_image(target, image);
        if (!check_image(target, image)) {
            p->flags |= BAD_IMAGE;
            break;
        }
        for (unsigned k = 0; k < PHASES; ++k)
            spd_visit(p, which, reverse ? PHASES - 1 - k : k, c);
        if (!check_image(target, image)) {
            p->flags |= BAD_IMAGE;
            break;
        }
    }
}

static int32_t spd_phase_zero(struct spd_case c)
{
    /* Whole-call observations from both reciprocal console boots.
       Each calibrated row has the same 0/-1/-2 pattern on both halves. */
    static const uint16_t follower[4][2][2] = {
        {{215, 218}, {242, 248}}, /* DMEM store, gap zero. */
        {{215, 218}, {242, 248}}, /* DMEM store, gap one. */
        {{215, 218}, {242, 245}}, /* DMEM store, gap two. */
        {{215, 224}, {242, 254}}, /* IMEM store, gap zero. */
    };
    static const uint16_t tail[2][2][SPD_TAIL_VARIANTS] = {
        {
            {275, 275, 279, 278, 275}, /* DMEM store, straight to cached continuation. */
            {335, 338, 338, 338, 335}, /* DMEM store, then the DMEM stub. */
        },
        {
            {275, 275, 284, 284, 275}, /* IMEM store, straight to cached continuation. */
            {335, 344, 344, 344, 335}, /* IMEM store, then the DMEM stub. */
        },
    };
    if (c.tail)
        return tail[c.bank][c.sp_link][c.slot];
    return follower[c.bank ? 3 : c.gap][c.follower != SPD_REGISTER][c.store];
}

static void spd_grade(struct spd_packet *p, bool reverse)
{
    for (unsigned i = 0; i < p->count; ++i) {
        struct spd_row *const row = &p->rows[i];
        const unsigned which = row->cell / PHASES;
        const struct spd_case c = spd_case(which);
        const unsigned control = which - (c.tail ? c.slot : c.store);
        const unsigned phase = row->cell % PHASES;
        const unsigned ref_cell = control * PHASES + phase;
        const unsigned ref = reverse ? SPD_ROWS - 1 - ref_cell : ref_cell;
        const int32_t difference = spd_phase_zero(c) - spd_phase_zero(spd_case(control));
        row->expected = spd_phase_zero(c) - (int32_t)(phase % 3);
        row->contrast = (int32_t)row->clocks - (int32_t)p->rows[ref].clocks;
        const bool clocks_ok = accu_timing_in_range(row->clocks, row->expected, row->expected);
        const bool contrast_ok = accu_timing_in_range(row->contrast, difference, difference);
        if (!clocks_ok || !contrast_ok)
            row->flags |= BAD_TIMING;
        p->flags |= row->flags;
    }
}

static size_t spd_collect(struct spd_packet *p, unsigned profile)
{
    accu_probe_clear_buffers(p, sizeof *p);
    p->magic = SPD_MAGIC;
    p->version = 1;
    p->profile = profile;
    p->code = (uintptr_t)(accu_scratch + SCT_CODE_OFFSET);
    p->elapsed = TICKS_READ();
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    /* Default enters after SNL1 has already settled the video window. */
    if (profile && !accu_probe_quiet_ntsc_video())
        p->flags |= BAD_DEVICE;
    p->before = snl_state();
    if (!quiet(p->before))
        p->flags |= BAD_DEVICE;
    if (!accu_guard_rcp_origin(&p->origin))
        p->flags |= BAD_PHASE;
    if (!p->flags) {
        accu_install_code((void *)(uintptr_t)p->code, sp_cpu_clock, SCT_RUNNER_BYTES);
        spd_measure(p, profile == SPD_REVERSE);
    }
    p->after = snl_state();
    if (!quiet(p->after) || p->before.status != p->after.status ||
        p->before.pc != p->after.pc || ((p->before.ri ^ p->after.ri) & ~RI_BANK))
        p->flags |= BAD_DEVICE;
    if (!p->flags)
        spd_grade(p, profile == SPD_REVERSE);
    p->elapsed = TICKS_READ() - p->elapsed;
    return offsetof(struct spd_packet, rows) + p->count * sizeof *p->rows;
}

static void spd_run(struct accu_result *result, unsigned profile)
{
    struct spd_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    const size_t bytes = spd_collect(p, profile);
    accu_probe_capture(ID, p, bytes);
    accu_exact_scored(result, p->flags, BAD_TIMING);
}
