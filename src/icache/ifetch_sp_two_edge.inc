/* Use the SLP1 entry and common tail for each cut. The copied pairs
   preserve the taken long branch, its delay slot and slot alignment.
   Only the terminal pair can contain a different load/store schedule. */
enum {
    SLT_FORWARD = 0x148, SLT_REVERSE, SLT_ALT_FORWARD, SLT_ALT_REVERSE,
    SLT_HOLD_FORWARD, SLT_HOLD_REVERSE,
    SLT_PREFIX_FORWARD, SLT_PREFIX_REVERSE,
    SLT_MAGIC = 0x534c5431,
    SLT_ALT_TOTAL = 2047,
    SLT_PAIR_WORDS = SLP_SHORT_WORDS + SLP_LONG_WORDS,
    SLT_PAIR_STRIDE = 32,
    SLT_PAIRS = 11,
    SLT_IMAGE_WORDS = 8 + SLT_PAIRS * SLT_PAIR_STRIDE + 10,
    SLT_DISPLACED = SLP_DEPENDENT + 1, SLT_STORE_SHAM, SLT_FORMS,
};
enum { SLT_CHAIN, SLT_ORIGINAL, SLT_SUFFIX, SLT_TAPPED };
enum { SLT_SUFFIX_WORDS = 12 };
extern const uint32_t slp_suffix_tap[];
enum { SLT_AGES = 5, SLT_CUTS = 6, SLT_SWEEP = SLT_FORMS * SLT_AGES * SLT_CUTS };
static const unsigned slt_cuts[SLT_CUTS] = {12, 13, 14, 15, 16, 17};
static const unsigned slt_prefix_cuts[SLT_CUTS] = {7, 8, 9, 10, 12, 13};
static const unsigned slt_quiet_cuts[] = {12, 14, 15, 16, 17};
static const unsigned slt_holdouts[] = {4, 16, 256};
enum { SLT_QUIET = sizeof slt_quiet_cuts / sizeof *slt_quiet_cuts };
enum { SLT_ROWS = SLT_SWEEP + 2 * SLT_QUIET + 3 * SLP_FORMS + 2 * SLT_FORMS + 2 * SLT_AGES };
enum {
    SLT_LONG_ROWS = 2 * SLP_FORMS * (sizeof slt_holdouts / sizeof *slt_holdouts),
    SLT_HOLD_ROWS = SLT_LONG_ROWS + SLP_FOCUS,
};

struct slt_row {
    struct slp_row visit;
    uint32_t arm, pair, slot, shape;
    uint32_t started, checksum;
    int32_t quiet;
};

struct slt_packet {
    struct spa_header header;
    uint32_t complete, expected, stride, restored, saved;
    uint32_t original_image[SLT_IMAGE_WORDS + 2], original_data[SLP_DATA_WORDS];
    struct spa_clock clock;
    struct slt_row rows[SLT_ROWS];
};

#define SLT_PACKET (*(struct slt_packet *)ACCU_SCRATCH(probe_packet))
#define SLT_FIT (*(struct local_fit *)(&SLT_PACKET + 1))

_Static_assert(sizeof SLT_PACKET <= 0x40000 &&
               sizeof SLT_PACKET + sizeof SLT_FIT <= ACCU_probe_packet_BYTES &&
               SCR_IMEM + 4 * (SLT_IMAGE_WORDS + 1) < 0xa4002000,
               "SLT1 image and mailbox fit their scratch ranges");

static void slt_save_memories(uint32_t *image, uint32_t *data)
{
    for (unsigned i = 0; i < SLT_IMAGE_WORDS + 2; ++i)
        image[i] = slp_imem[i];
    for (unsigned i = 0; i < SLP_DATA_WORDS; ++i)
        data[i] = slp_dmem[i];
}

static bool slt_restore_memories(const uint32_t *image, const uint32_t *data)
{
    for (unsigned i = 0; i < SLT_IMAGE_WORDS + 2; ++i)
        slp_imem[i] = image[i];
    for (unsigned i = 0; i < SLP_DATA_WORDS; ++i)
        slp_dmem[i] = data[i];
    __asm__ volatile("sync" ::: "memory");
    bool restored = true;
    for (unsigned i = 0; i < SLT_IMAGE_WORDS + 2; ++i)
        restored &= slp_imem[i] == image[i];
    for (unsigned i = 0; i < SLP_DATA_WORDS; ++i)
        restored &= slp_dmem[i] == data[i];
    return restored;
}

static void slt_restore(void)
{
    struct slt_packet *const p = &SLT_PACKET;
    spa_resume();
    if (p->saved)
        p->restored = slt_restore_memories(p->original_image, p->original_data);
    spa_cleanup();
}

static void slt_coordinates(struct slt_row *r, unsigned cell, const struct spa_clock *g, unsigned profile)
{
    struct slp_row *const v = &r->visit;
    const bool alternate = g->horizontal == SLT_ALT_TOTAL;
    const unsigned age = alternate ? 2172 : 1960;
    r->pair = alternate ? 6 : 8;
    r->arm = SLP_DEPENDENT;
    v->run.automatic = true;
    v->run.phase = 5;
    v->age = age;
    v->trips = alternate ? 18 : 2 * SLT_PAIRS;
    v->edges = 2;

    if (profile == SLT_HOLD_FORWARD || profile == SLT_HOLD_REVERSE) {
        r->shape = SLT_ORIGINAL;
        if (cell >= SLT_LONG_ROWS) {
            const unsigned focus = 4 * SLP_FORMS * (sizeof slp_spans / sizeof *slp_spans);
            slp_long_coordinates(v, focus + cell - SLT_LONG_ROWS, g);
            r->arm = SLP_FETCH;
        } else {
            r->arm = cell / (2 * (sizeof slt_holdouts / sizeof *slt_holdouts));
            v->parity = cell & 1;
            v->edges = slt_holdouts[(cell / 2) % (sizeof slt_holdouts / sizeof *slt_holdouts)];
            const unsigned stop = v->age + (2 * v->edges - 1) * g->period;
            v->trips = 2 * ((stop - 542) / slp_pair_clocks(r->arm));
        }
    } else if (cell < SLT_SWEEP) {
        const unsigned *const cuts = profile >= SLT_PREFIX_FORWARD ? slt_prefix_cuts : slt_cuts;
        r->arm = cell % SLT_FORMS;
        r->slot = cuts[cell / (SLT_FORMS * SLT_AGES)];
        v->age = age - SLT_AGES / 2 + cell / SLT_FORMS % SLT_AGES;
    } else {
        cell -= SLT_SWEEP;
        if (cell < 2 * SLT_QUIET) {
            /* Execute the terminal-pair variants far ahead of the
               first edge to isolate instruction and data costs. */
            r->pair = 0;
            r->slot = slt_quiet_cuts[cell % SLT_QUIET];
            r->arm = cell / SLT_QUIET ? SLT_DISPLACED : SLP_DEPENDENT;
            v->age = 3350;
            v->edges = 0;
        } else if ((cell -= 2 * SLT_QUIET) < 3 * SLP_FORMS) {
            r->arm = cell % SLP_FORMS;
            r->shape = cell / SLP_FORMS == 0 ? SLT_ORIGINAL : SLT_CHAIN;
            v->parity = cell / SLP_FORMS == 2;
        } else if ((cell -= 3 * SLP_FORMS) < 2 * SLT_FORMS) {
            r->arm = cell % SLT_FORMS;
            r->slot = 17;
            v->run.automatic = cell >= SLT_FORMS;
        } else {
            cell -= 2 * SLT_FORMS;
            /* Keep the same launch sweep and stop in the quiet
               interval after the first crossing. */
            r->arm = SLP_INDEPENDENT + cell % 2;
            r->pair = 2;
            r->slot = 17;
            v->edges = 1;
            v->age = age - SLT_AGES / 2 + cell / 2;
        }
    }
    v->form = r->arm < SLP_DEPENDENT ? r->arm : SLP_DEPENDENT;
    v->cut = r->slot ? r->pair * SLT_PAIR_WORDS + r->slot : 0;
}

static uint32_t slt_branch(uint32_t instruction, unsigned from, unsigned target)
{
    return (instruction & 0xffff0000u) | ((target - from - 1) & 0xffffu);
}

static void slt_mix(uint32_t *part, unsigned form)
{
    part[1] = slp_ops[0];
    if (form == SLP_DEPENDENT)
        part[2] = slp_ops[1];
    part[3] = slp_ops[form == SLP_DEPENDENT ? 3 : 2];
}

static void slt_stage(struct slt_row *r, uint32_t image[SLT_IMAGE_WORDS])
{
    const unsigned head = slp_trip - slp_image;
    const unsigned tail = slp_tail_end - slp_tail;
    memcpy(image, slp_image, head * sizeof *image);
    image[slp_count_word - slp_image] |= r->visit.trips;
    const unsigned pairs = r->visit.trips / 2;
    for (unsigned pair = 0; pair < pairs; ++pair) {
        const unsigned start = head + pair * SLT_PAIR_STRIDE;
        uint32_t *const words = image + start;
        memcpy(words, slp_trip, SLT_PAIR_WORDS * sizeof *words);
        const unsigned short_branch = SLP_SHORT_WORDS - 2;
        const unsigned long_branch = SLT_PAIR_WORDS - 2;
        words[short_branch] = slt_branch(words[short_branch], start + short_branch,
                                         head + pairs * SLT_PAIR_STRIDE);
        words[long_branch] = slt_branch(words[long_branch], start + long_branch,
                                        start + SLT_PAIR_STRIDE);
        if (r->visit.form != SLP_FETCH) {
            const unsigned prefix_form = r->slot ? SLP_DEPENDENT : r->visit.form;
            slt_mix(words, prefix_form);
            slt_mix(words + SLP_SHORT_WORDS, prefix_form);
        }
        if (r->slot && pair == r->pair) {
            /* Use a second sink only in the subject trip, so its store
               is independently visible even when every prior store ran. */
            uint32_t *const subject = words + SLP_SHORT_WORDS;
            if (r->visit.form != SLP_FETCH) {
                slt_mix(subject, r->visit.form);
                subject[3] += sizeof(uint32_t);
            }
            if (r->arm == SLT_DISPLACED) {
                const uint32_t independent = subject[5];
                memmove(subject + 2, subject + 1, 4 * sizeof *subject);
                subject[1] = independent;
            } else if (r->arm == SLT_STORE_SHAM) {
                subject[3] = slp_long_trip[3];
            }
            uint32_t *const cut = words + r->slot;
            const unsigned suffix = r->shape >= SLT_SUFFIX ? SLT_SUFFIX_WORDS : 0;
            for (unsigned i = 0; i < suffix; ++i)
                cut[i] = slp_long_trip[6];
            if (r->shape == SLT_TAPPED)
                cut[0] = *slp_suffix_tap;
            memcpy(cut + suffix, slp_tail, tail * sizeof *image);
            break;
        }
        if (pair == pairs - 1)
            memcpy(words + SLT_PAIR_WORDS, slp_tail, tail * sizeof *image);
    }

    slp_imem[0] = slp_imem[SLT_IMAGE_WORDS + 1] = scs_word(SLP_DATA_WORDS);
    for (unsigned i = 0; i < SLT_IMAGE_WORDS; ++i)
        slp_imem[i + 1] = image[i];
    for (unsigned i = 0; i < SLP_DATA_WORDS; ++i)
        slp_dmem[i] = scs_word(i);
    __asm__ volatile("sync" ::: "memory");
}

static unsigned slt_after_load(const struct slt_row *r)
{
    return SLP_SHORT_WORDS + (r->arm == SLT_DISPLACED ? 3 : 2);
}

static unsigned slt_after_store(const struct slt_row *r)
{
    return slt_after_load(r) + 2;
}

static void slt_verify(struct slt_row *r, const uint32_t image[SLT_IMAGE_WORDS])
{
    struct slp_row *const v = &r->visit;
    const bool mixed = v->form != SLP_FETCH;
    const uint32_t operand = mixed ? scs_word(1) : SCR_PRIME_WORD;
    const struct scr_sample *const sample = &v->run.s;
    const unsigned checksum_slot = SLP_SHORT_WORDS + (r->arm == SLT_DISPLACED ? 6 : 5);
    const unsigned started = r->slot ? 2 * r->pair + 1 + (r->slot > SLP_SHORT_WORDS) : v->trips;
    const unsigned completed = r->slot ? 2 * r->pair + 1 + (r->slot >= checksum_slot) : v->trips;
    if (sample->edge[0] != started || sample->edge[1] != completed * operand)
        v->run.flags |= SLP_BAD_COUNT;
    for (unsigned i = 0; i < SLP_DATA_WORDS; ++i) {
        const bool stored = mixed && (i == 5 || (i == 6 && r->slot >= slt_after_store(r) &&
                                                r->arm != SLT_STORE_SHAM));
        v->words[i] = slp_dmem[i];
        if (v->words[i] != (stored ? operand : scs_word(i)))
            v->run.flags |= SCR_BAD_WORD;
    }
    for (unsigned i = 0; i < SLT_IMAGE_WORDS; ++i)
        if (slp_imem[i + 1] != image[i])
            v->run.flags |= SCR_BAD_CODE;
    if (slp_imem[0] != scs_word(SLP_DATA_WORDS) || slp_imem[SLT_IMAGE_WORDS + 1] != scs_word(SLP_DATA_WORDS))
        v->run.flags |= SCR_BAD_CODE;
}

static int slt_quiet(const struct slt_row *r)
{
    if (!r->slot)
        return slp_quiet(&r->visit);

    unsigned data = 0;
    if (r->visit.form != SLP_FETCH) {
        data = 30 * (2 * r->pair + 1);
        if (r->slot >= slt_after_load(r))
            data += 27;
        if (r->slot >= slt_after_store(r) && r->arm != SLT_STORE_SHAM)
            data += 3;
    }
    const unsigned suffix = r->shape >= SLT_SUFFIX ? SLT_SUFFIX_WORDS : 0;
    return 542 + 30 * (r->visit.cut + suffix) + data + smt_launch_bias(r->visit.run.phase);
}

static int slt_expected(struct slt_row *r, const struct spa_clock *g)
{
    struct slp_row *const v = &r->visit;
    const int quiet = r->quiet;
    if (!r->slot)
        return slp_expected(v, g);
    v->reset_expected = -1;
    if (v->run.edge[0] > 2 * quiet + 8)
        return quiet;
    if (!v->run.automatic || r->arm != SLP_FETCH || v->edges != 2)
        return -1;

    /* Apply the established fetch-only rule only when the next edge
       is clear of the complete cut, or both are clear of the tail. */
    if (v->edge_last[0] > 2 * (quiet + 3) + 8 &&
        v->run.edge[1] < 2 * (quiet - 240)) {
        const int first = spa_crossing_excess(v->run.edge[0], v->run.edge[1],
                                              smt_launch_bias(v->run.phase));
        return first < 0 ? -1 : quiet + first;
    }
    if (v->edge_last[1] < 2 * (quiet - 240)) {
        const int extra = slp_fetch_excess(v, g, true);
        return extra < 0 ? -1 : quiet + extra;
    }
    return -1;
}

static void slt_capture(struct accu_result *result)
{
    struct slt_packet *const p = &SLT_PACKET;
    if (!p->restored || p->complete != p->expected)
        p->header.flags |= SCR_BAD_RESTORE;
    spa_finish(&p->header, result);
    if (!p->header.flags && result->kind != ACCU_FAULT) {
        for (unsigned i = 0; i < p->complete; ++i) {
            struct slt_row *const r = &p->rows[i];
            struct slp_row *const v = &r->visit;
            r->quiet = slt_quiet(r);
            v->expected = slt_expected(r, &p->clock);
            if (v->expected >= 0)
                accu_timing_check(result, v->run.clocks, v->expected, v->expected);
        }
    }
    accu_probe_capture(PROBE_ID, p, offsetof(struct slt_packet, rows) + p->complete * sizeof p->rows[0]);
}

static void slt_run(struct accu_result *result, unsigned profile)
{
    if (!spa_selected(profile)) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    struct slt_packet *const p = &SLT_PACKET;
    const bool hold = profile == SLT_HOLD_FORWARD || profile == SLT_HOLD_REVERSE;
    const bool alternate = profile == SLT_ALT_FORWARD || profile == SLT_ALT_REVERSE;
    accu_probe_clear_buffers(p, sizeof *p);
    p->header = (struct spa_header){.magic = SLT_MAGIC, .version = 1, .profile = profile};
    p->expected = hold ? SLT_HOLD_ROWS : SLT_ROWS;
    p->stride = sizeof p->rows[0];
    if (!spa_prepare(result, &p->header, slt_capture))
        return;
    accu_on_cleanup(slt_restore);
    slt_save_memories(p->original_image, p->original_data);
    p->saved = true;

    struct spa_clock *const g = &p->clock;
    struct refresh_vi_horizontal saved;
    if (!spa_train_waveform(g, &SLT_FIT, &saved, alternate ? SLT_ALT_TOTAL : REFRESH_NTSC_TOTAL)) {
        p->header.flags |= g->flags;
        refresh_vi_restore_horizontal(&saved);
        return;
    }

    const int64_t rate = spa_rate(g);
    for (unsigned i = 0; i < p->expected; ++i) {
        const unsigned cell = profile & 1 ? p->expected - 1 - i : i;
        struct slt_row *const r = &p->rows[p->complete++];
        struct slp_row *const v = &r->visit;
        uint32_t image[SLT_IMAGE_WORDS] = {0};
        struct local_bound clock;
        slt_coordinates(r, cell, g, profile);
        if (r->shape == SLT_ORIGINAL)
            slp_stage(v, image);
        else
            slt_stage(r, image);
        if (slp_visit_begin(v, g, &SLT_FIT, &clock, cell, rate, alternate)) {
            r->started = v->run.s.edge[0];
            r->checksum = v->run.s.edge[1];
            if (r->shape == SLT_ORIGINAL)
                slp_verify(v, image);
            else
                slt_verify(r, image);
            slp_visit_end(v, g, &clock, cell, rate, r->slot);
        }
        p->header.flags |= v->run.flags;
    }
    refresh_vi_restore_horizontal(&saved);
}
