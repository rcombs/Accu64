/* PIG1 uses the same Cause observer as the offset-192 PCM fixture,
 * with a fixed beam gate and a two-page-position length crossover. */
#define GRANT_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.126.pi_grant")))
#define GRANT_DATA __attribute__((section(".rodata.accu64.after_scopes.final.126.pi_grant")))

enum {
    GRANT_BASIS, GRANT_SHAM, GRANT_WORD,
    GRANT_CASES = 9, GRANT_PAGES = 2, GRANT_REPEATS = 2, GRANT_TAPS = 4,
    GRANT_VISITS = 1 + 2 * GRANT_TAPS,
    GRANT_ROWS = GRANT_CASES * GRANT_PAGES * VIDEO_MODES * GRANT_REPEATS * GRANT_VISITS,
};

static const uint16_t grant_sizes[] GRANT_DATA = {128, 160, 256, 512, 1024, 2048, 2528, 2560, 4096};
static const int16_t grant_ages[] GRANT_DATA = {-224, -48, 48, 224};
static const uint16_t grant_offsets[] GRANT_DATA = {192, 0};

struct grant_limits { uint16_t lo, hi; };
struct grant_band { uint16_t anchor; struct grant_limits irq, word; };
struct grant_delta { int16_t lo, hi; };

/* Two NTSC direct-SC64 surveys of ROM 8f48ca4d20228f4b2. The IRQ window
 * covers every clear-to-pending sham plus 18 Count. The signed and word
 * windows retain the paired phase and read uncertainty plus 24 Count.
 * The inner and outer gates use the measured quiet edge across both boots. */
static const struct grant_band grant_bands[GRANT_CASES][GRANT_PAGES][VIDEO_MODES] GRANT_DATA = {
    { /* 128 bytes */
        {{1199, {1173, 1221}, {1137, 1296}}, {1199, {1173, 1222}, {1137, 1300}}},
        {{1199, {1173, 1221}, {1137, 1296}}, {1199, {1173, 1221}, {1137, 1300}}},
    },
    { /* 160 bytes */
        {{1487, {1459, 1507}, {1425, 1584}}, {1496, {1470, 1529}, {1258, 1531}}},
        {{1487, {1459, 1507}, {1425, 1584}}, {1501, {1468, 1530}, {1258, 1539}}},
    },
    { /* 256 bytes */
        {{2324, {2296, 2344}, {2262, 2421}}, {2329, {2301, 2349}, {2266, 2426}}},
        {{2324, {2296, 2344}, {2262, 2421}}, {2328, {2301, 2349}, {2266, 2426}}},
    },
    { /* 512 bytes */
        {{4632, {4607, 4655}, {4570, 4729}}, {4642, {4614, 4662}, {4580, 4761}}},
        {{4574, {4546, 4596}, {4512, 4671}}, {4583, {4555, 4603}, {4521, 4684}}},
    },
    { /* 1024 bytes */
        {{9195, {9168, 9215}, {9133, 9293}}, {9209, {9181, 9236}, {9147, 9311}}},
        {{9137, {9109, 9157}, {9075, 9234}}, {9151, {9125, 9173}, {9088, 9251}}},
    },
    { /* 2048 bytes */
        {{18335, {18307, 18359}, {18102, 18432}}, {18376, {18334, 18398}, {18305, 18476}}},
        {{18281, {18249, 18305}, {18219, 18381}}, {18308, {18276, 18337}, {18241, 18419}}},
    },
    { /* 2528 bytes */
        {{22619, {22584, 22641}, {22552, 22716}}, {22659, {22632, 22693}, {22598, 22774}}},
        {{22556, {22528, 22583}, {22494, 22657}}, {22605, {22575, 22635}, {22364, 22645}}},
    },
    { /* 2560 bytes */
        {{22889, {22863, 22920}, {22827, 22991}}, {22939, {22911, 22972}, {22876, 23044}}},
        {{22835, {22807, 22862}, {22773, 22937}}, {22885, {22850, 22912}, {22818, 23005}}},
    },
    { /* 4096 bytes */
        {{36600, {36568, 36623}, {36534, 36698}}, {36645, {36613, 36699}, {36417, 36743}}},
        {{36515, {36489, 36546}, {36453, 36617}}, {36636, {36604, 36666}, {36399, 36727}}},
    },
};
static const struct grant_delta grant_page[GRANT_CASES][VIDEO_MODES] GRANT_DATA = {
    {{-34, 34}, {-34, 34}},
    {{-34, 34}, {-48, 47}},
    {{-34, 34}, {-34, 33}},
    {{25, 92}, {25, 91}},
    {{25, 92}, {25, 96}},
    {{16, 92}, {25, 102}},
    {{25, 97}, {11, 101}},
    {{20, 92}, {17, 96}},
    {{47, 119}, {-25, 52}},
};
static const struct grant_delta grant_visible[GRANT_CASES][GRANT_PAGES] GRANT_DATA = {
    {{-34, 34}, {-34, 34}},
    {{-25, 56}, {-25, 57}},
    {{-29, 38}, {-29, 39}},
    {{-24, 42}, {-24, 43}},
    {{-20, 51}, {-20, 47}},
    {{-2, 75}, {-11, 70}},
    {{7, 92}, {12, 93}},
    {{12, 83}, {7, 87}},
    {{12, 88}, {83, 165}},
};

struct grant_live {
    uint32_t length, age, word, beam_limit;
    struct bracket edge, issue;
    uint32_t beam_before, beam_after;
    struct cause_witness witness;
};
struct grant_row {
    uint32_t sequence, repeat, visible, offset, bytes, observer, failed, age_from_anchor;
    uint32_t delay, expected, setup_beam, h_start;
    uint32_t mask_before, mask_after, cpu_before, cpu_after;
    uint32_t mi_before, pi_before, ri_before, ri_after;
    uint32_t irq_mi, irq_pi, irq_cause, dram_end, cart_end;
    uint32_t ack_mi, ack_pi, ack_cause, hash, mismatches, guards;
    uint32_t ai_len_before, ai_status_before, ai_len_after, ai_status_after;
    struct grant_live clock;
};
struct pi_grant_report {
    uint32_t header[offsetof(struct pi_serial_report, trials) / sizeof(uint32_t)];
    uint32_t code, cause_code, issue_pc, live_address, stack_top, cases, row_words, limit;
    struct grant_row rows[GRANT_ROWS];
};
#define grant_report (*(struct pi_grant_report *)ACCU_SCRATCH(probe_packet))
#define GRANT_LIVE (*(struct grant_live *)ACCU_SCRATCH(pi_grant_live))
#define GRANT_STACK_TOP (ACCU_SCRATCH(pi_grant_stack) + PIG_STACK_BYTES)
extern const uint32_t accu_pi_grant_launch[], accu_pi_grant_store[];

_Static_assert(sizeof grant_sizes / sizeof *grant_sizes == GRANT_CASES &&
               sizeof grant_ages / sizeof *grant_ages == GRANT_TAPS &&
               sizeof grant_offsets / sizeof *grant_offsets == GRANT_PAGES &&
               sizeof(struct grant_live) == PIG_LIVE_BYTES &&
               offsetof(struct grant_live, witness) == PIG_WITNESS &&
               offsetof(struct grant_live, issue) == PIG_ISSUE_LO &&
               sizeof(struct grant_row) == 56 * 4 &&
               offsetof(struct pi_grant_report, rows) == 36 * 4 &&
               sizeof grant_report <= ACCU_probe_packet_BYTES, "PI grant wire layout");
ACCU_SCRATCH_CHECK(pi_grant_code, PIG_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(pi_grant_live, PIG_LIVE_BYTES, 16);
ACCU_SCRATCH_CHECK(pi_grant_stack, PIG_STACK_BYTES, 16);
ACCU_SCRATCH_BEFORE(pi_grant_code, pi_grant_live);
ACCU_SCRATCH_BEFORE(pi_grant_live, pi_grant_stack);
ACCU_SCRATCH_BEFORE(pi_grant_stack, probe_packet);
_Static_assert(sizeof destination + sizeof scanout + 512 <= ACCU_pi_grant_code_OFFSET,
               "The timed image and workspace follow the PI destination and VI framebuffer");

static GRANT_CODE bool grant_measure(struct grant_row *r)
{
    struct trial settle = {.video = r->visible};
    struct transfer block = {.bytes = r->bytes, .cart = report.source_base + r->offset};
    r->expected = phase_last_word(&block);
    prepare_buffer(destination);
    if (!settle_video(&settle)) {
        r->failed |= BAD_BEAM;
        return false;
    }
    r->setup_beam = settle.setup_beam;
    const uint32_t before_h = vi[9];
    r->mask_before = *mi_mask;
    r->cpu_before = cpu_status();
    r->mi_before = *mi;
    r->pi_before = pi[REG_STATUS];
    r->ai_len_before = ai[1];
    r->ai_status_before = ai[3];
    volatile const uint32_t *const ri = (void *)0xa4700010u;
    r->ri_before = *ri;
    if ((r->pi_before & 15) || (r->mi_before & MI_PI) || (cpu_cause() & CAUSE_IP2) ||
        r->ai_len_before || (r->ai_status_before & 0xc0000000u) ||
        (r->cpu_before & 0xff07) != CAUSE_IP2 || r->mask_before != MI_PI ||
        (before_h != (r->visible ? VI_VISIBLE : 0))) {
        r->failed |= BAD_SETUP;
        return false;
    }
    pi[REG_DRAM] = report.dest;
    pi[REG_CART] = block.cart;
    sync_bus();

    const uintptr_t code = grant_report.code;
    const uint32_t tap = r->observer == GRANT_WORD ? (0xa0000000u | (report.dest + block.bytes - 4)) : 0;
    GRANT_LIVE = (struct grant_live){.length = block.bytes - 1, .age = r->delay,
                                    .word = tap, .beam_limit = TICKS_FROM_MS(40)};
    if (!((bool (*)(struct grant_live *, uintptr_t, uintptr_t, void *))code)(
            &GRANT_LIVE, code, grant_report.cause_code, GRANT_STACK_TOP)) {
        r->failed |= BAD_BEAM;
        return false;
    }
    r->clock = GRANT_LIVE;
    r->irq_mi = *mi;
    r->irq_pi = pi[REG_STATUS];
    r->irq_cause = cpu_cause();
    r->dram_end = pi[REG_DRAM];
    r->cart_end = pi[REG_CART];
    r->mask_after = *mi_mask;
    r->cpu_after = cpu_status();
    r->h_start = vi[9];
    r->ri_after = *ri;
    r->ai_len_after = ai[1];
    r->ai_status_after = ai[3];
    if ((r->irq_pi & 15) != PI_IRQ || !(r->irq_mi & MI_PI) || !(r->irq_cause & CAUSE_IP2)) {
        r->failed |= BAD_IRQ;
        return false;
    }
    pi[REG_STATUS] = PI_ACK;
    sync_bus();
    r->ack_pi = pi[REG_STATUS];
    r->ack_mi = *mi;
    r->ack_cause = cpu_cause();
    if ((r->ack_pi & 15) || (r->ack_mi & MI_PI) || (r->ack_cause & CAUSE_IP2))
        r->failed |= BAD_DELIVERY;
    if (r->mask_after != MI_PI || (r->cpu_after & 0xff07) != CAUSE_IP2 ||
        r->ai_len_after || (r->ai_status_after & 0xc0000000u) || r->h_start != before_h)
        r->failed |= BAD_SETUP;

    const struct grant_live *const c = &r->clock;
    const struct cause_witness *const w = &c->witness;
    if ((c->beam_before & 0x3fe) != PIG_LINE || (c->beam_after & 0x3fe) != PIG_LINE ||
        c->edge.hi - c->edge.lo > 96 || c->issue.lo - c->edge.hi < PIG_ISSUE_DELAY ||
        c->issue.hi - c->edge.hi > PIG_ISSUE_DELAY + 64)
        r->failed |= BAD_BEAM;
    if (c->issue.hi - c->issue.lo > 48 || (w->cause_clear & CAUSE_IP2) ||
        !(w->cause_set & CAUSE_IP2) || w->edge.lo - c->issue.hi > 0xffffu ||
        w->edge.hi - c->issue.hi > 0xffffu ||
        w->edge.hi - w->edge.lo > (r->observer == GRANT_WORD ? 128 : 16) ||
        w->before_lo - c->issue.hi < r->delay || w->after_hi - c->issue.hi > r->delay + 128 ||
        w->read_lo - w->before_lo > 32 || w->read_hi - w->read_lo > 128 ||
        w->after_hi - w->read_hi > 32)
        r->failed |= BAD_ISSUE;

    verify_data(&block);
    r->hash = block.data_hash;
    r->mismatches = block.mismatches;
    r->guards = block.guard_errors;
    r->failed |= block.failed;
    if (r->dram_end != report.dest + r->bytes || r->cart_end != block.cart + r->bytes ||
        (tap ? w->value != LAST_SENTINEL && w->value != r->expected : w->value != 0))
        r->failed |= BAD_DATA;
    return true;
}

static GRANT_CODE bool grant_trial(unsigned repeat, unsigned visible, unsigned offset, unsigned bytes,
                                  unsigned observer, int age, const struct grant_band *band)
{
    struct grant_row *const r = &grant_report.rows[report.completed];
    *r = (struct grant_row){.sequence = report.completed + 1, .repeat = repeat, .visible = visible,
                           .offset = offset, .bytes = bytes, .observer = observer,
                           .age_from_anchor = age, .delay = observer ? band->anchor + age : 96};
    const bool complete = grant_measure(r);
    report.failed |= r->failed;
    report.completed += complete;
    return complete && !r->failed;
}

static GRANT_CODE void run_grant(void)
{
    /* The copied Cause procedure is position-independent, including its
     * stack prologue. The fixed launch warms it before the timed offer. */
    const unsigned bytes = (uintptr_t)accu_pi_cause_poll_end - (uintptr_t)accu_pi_cause_poll;
    if (!bytes || bytes % 32 || bytes > PIG_CAUSE_BYTES) {
        report.failed |= BAD_SETUP;
        return;
    }
    uint8_t *const code = ACCU_SCRATCH(pi_grant_code);
    uint8_t *const cause = code + PIG_LAUNCH_BYTES;
    accu_install_code(code, accu_pi_grant_launch, PIG_LAUNCH_BYTES);
    accu_install_code(cause, (const void *)accu_pi_cause_poll, bytes);
    grant_report.code = (uintptr_t)code;
    grant_report.cause_code = (uintptr_t)cause;
    grant_report.issue_pc = (uintptr_t)code + 4 * (accu_pi_grant_store - accu_pi_grant_launch);
    grant_report.live_address = (uintptr_t)&GRANT_LIVE;
    grant_report.stack_top = (uintptr_t)GRANT_STACK_TOP;
    grant_report.cases = GRANT_ROWS;
    grant_report.row_words = sizeof(struct grant_row) / 4;
    grant_report.limit = 0x10000;
    report.launch_line = PIG_LINE;
    report.first = PIG_ISSUE_DELAY;
    report.step = 0;
    for (unsigned n = 0; n < GRANT_REPEATS; ++n) {
        for (unsigned j = 0; j < GRANT_CASES * GRANT_PAGES; ++j) {
            const unsigned at = n ? GRANT_CASES * GRANT_PAGES - 1 - j : j;
            const unsigned offset = grant_offsets[at % GRANT_PAGES];
            const unsigned len = grant_sizes[at / GRANT_PAGES];
            const struct grant_band *const bands = grant_bands[at / GRANT_PAGES][at % GRANT_PAGES];
            for (unsigned v = 0; v < VIDEO_MODES; ++v)
                if (!grant_trial(n, v ^ n, offset, len, GRANT_BASIS, 0, &bands[v ^ n]))
                    return;
            for (unsigned k = 0; k < 2 * GRANT_TAPS; ++k) {
                const unsigned pass = n ? 2 * GRANT_TAPS - 1 - k : k;
                const unsigned observer = pass & 1 ? GRANT_WORD : GRANT_SHAM;
                for (unsigned v = 0; v < VIDEO_MODES; ++v)
                    if (!grant_trial(n, v ^ n, offset, len, observer, grant_ages[pass / 2], &bands[v ^ n]))
                        return;
            }
        }
    }
}

static GRANT_CODE struct signed_window grant_irq(const struct grant_row *r)
{
    return (struct signed_window){
        (int32_t)(r->clock.witness.edge.lo - r->clock.issue.hi),
        (int32_t)(r->clock.witness.edge.hi - r->clock.issue.lo),
    };
}

static GRANT_CODE struct signed_window grant_phase(const struct grant_row *r)
{
    return (struct signed_window){
        (int32_t)(r->clock.issue.lo - r->clock.edge.hi),
        (int32_t)(r->clock.issue.hi - r->clock.edge.lo),
    };
}

static GRANT_CODE void grant_score_row(struct grant_row *r, const struct grant_band *band)
{
    bool passing = true;
    if (r->observer != GRANT_WORD) {
        const struct signed_window irq = grant_irq(r);
        passing = accu_timing_overlaps(irq.lo, irq.hi, band->irq.lo, band->irq.hi);
    } else if (band->word.hi) {
        const struct cause_witness *const w = &r->clock.witness;
        if (w->value == LAST_SENTINEL)
            passing = accu_timing_at_most((int32_t)(w->read_lo - r->clock.issue.hi), band->word.hi);
        else
            passing = accu_timing_at_least((int32_t)(w->read_hi - r->clock.issue.lo), band->word.lo);
    }
    if (!passing)
        r->failed |= BAD_RAW_TIMING;
    report.failed |= r->failed;
}

static GRANT_CODE void grant_score_contrast(struct grant_row *treatment, const struct grant_row *control,
                                          struct grant_delta delta)
{
    const struct signed_window t_phase = grant_phase(treatment), c_phase = grant_phase(control);
    if (t_phase.lo > c_phase.hi || c_phase.lo > t_phase.hi) {
        treatment->failed |= BAD_BEAM;
    } else {
        const struct signed_window t = grant_irq(treatment), c = grant_irq(control);
        if (!accu_timing_overlaps(t.lo - c.hi, t.hi - c.lo, delta.lo, delta.hi))
            treatment->failed |= BAD_RAW_TIMING;
    }
    report.failed |= treatment->failed;
}

static GRANT_CODE void score_grant(void)
{
    const unsigned placements = GRANT_CASES * GRANT_PAGES;
    const unsigned group_size = VIDEO_MODES * GRANT_VISITS;
    for (unsigned n = 0; n < GRANT_REPEATS; ++n) {
        for (unsigned j = 0; j < placements; ++j) {
            const unsigned at = n ? placements - 1 - j : j;
            const struct grant_band *const bands = grant_bands[at / GRANT_PAGES][at % GRANT_PAGES];
            const struct grant_delta delta = grant_visible[at / GRANT_PAGES][at % GRANT_PAGES];
            struct grant_row *const rows = &grant_report.rows[(n * placements + j) * group_size];
            grant_score_contrast(&rows[1 ^ n], &rows[n], delta);
            if (at % GRANT_PAGES == 0) {
                const struct grant_row *const aligned = &grant_report.rows[
                    (n * placements + (j ^ 1)) * group_size];
                for (unsigned v = 0; v < VIDEO_MODES; ++v)
                    grant_score_contrast(&rows[v ^ n], &aligned[v ^ n], grant_page[at / GRANT_PAGES][v]);
            }
            for (unsigned i = 0; i < group_size; ++i)
                grant_score_row(&rows[i], &bands[rows[i].visible]);
        }
    }
}
